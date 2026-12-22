#include "tape_accel.h"

#include <stdint.h>
#include <string.h>
#include "z80.h"
#include "ula.h"
#include "memory.h"
#include "models.h"
#include "tape_player.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// Accelerates the loops of the loaders while a tape loads fast. A skipped iteration doesn't run the instructions, but it
// passes through the ULA in the same way (contention, devices, screen), so the machine ends in the same state, in the
// same T-state, as without acceleration. On the frames that aren't drawn, the ULA counts the T-states and runs them at
// once (ULA_start_deferred_clock), which is where the time is saved:
// - Edge loops: from one read of the ULA port to the next one, they only change A, F, R and a counter. The iterations
//   are skipped while the EAR bit can't change, until the counter would change the flags that the loop tests.
// - Delay loops: DEC r with JR NZ or JP NZ, or DJNZ, jumping to themselves.
// Nothing is skipped with interrupts enabled or past the end of the frame.

#define TRACE_SIZE           16
#define MAX_OPS              (TRACE_SIZE * 8)
#define MAX_CONTENTION_TACTS 7
#define JR_INTERNAL_TACTS    5
#define NO_COUNTER           (-1)
#define NO_PC                (-1)

typedef enum
{
    OP_M1,          // Opcode fetch
    OP_PREFIX,      // Opcode fetch after a prefix
    OP_READ,        // Memory read
    OP_MEMORY,      // Memory cycle of a JR not taken
    OP_INTERNAL,    // Internal cycles with an address on the bus
    OP_INTERNAL_IR, // Internal cycle with IR on the bus
    OP_PORT_READ    // Read of the ULA port
} OpKind;

typedef struct
{
    uint8_t kind;
    uint8_t tacts;
    uint16_t addr;
} Op;

typedef enum
{
    FLAGS_KEPT,
    FLAGS_PARTIAL,
    FLAGS_ALL
} FlagEffect;

bool Tape_accel_active = false;

static uint16_t trace[TRACE_SIZE];
static int trace_length = 0;
static bool trace_valid = false;
static Z80_Registers trace_registers;
static int previous_pc = NO_PC;

static Op ops[MAX_OPS];
static int op_count;
static int iteration_max_tacts;

static void add_op(OpKind kind, uint16_t addr, int tacts)
{
    ops[op_count++] = (Op){ (uint8_t)kind, (uint8_t)tacts, addr };

    switch (kind)
    {
        case OP_M1:
        case OP_PREFIX:
            iteration_max_tacts += 4 + MAX_CONTENTION_TACTS;
            break;

        case OP_READ:
            iteration_max_tacts += 3 + MAX_CONTENTION_TACTS;
            break;

        case OP_PORT_READ:
            iteration_max_tacts += 4 + MAX_CONTENTION_TACTS * 4;
            break;

        default:
            iteration_max_tacts += tacts + MAX_CONTENTION_TACTS;
            break;
    }
}

static void add_jr_ops(uint16_t pc, bool taken)
{
    if (taken)
    {
        add_op(OP_READ, (uint16_t)(pc + 1), 0);
        for (int i = 0; i < JR_INTERNAL_TACTS; i++)
        {
            add_op(OP_INTERNAL, (uint16_t)(pc + 1), 1);
        }
    }
    else
    {
        add_op(OP_MEMORY, (uint16_t)(pc + 1), 3);
    }
}

// The same calls to the ULA as the instructions, and the same increments of R
static void replay_ops(void)
{
    for (int i = 0; i < op_count; i++)
    {
        const Op* op = &ops[i];
        switch (op->kind)
        {
            case OP_M1:
                ULA_m1_t4_tact(op->addr);
                Z80_registers.r++;
                break;

            case OP_PREFIX:
                ULA_memory_tacts(op->addr, 4);
                Z80_registers.r++;
                break;

            case OP_READ:
                ULA_memory_access_tacts(op->addr, 2);
                break;

            case OP_MEMORY:
                ULA_memory_tacts(op->addr, op->tacts);
                break;

            case OP_INTERNAL:
                ULA_internal_tacts(op->addr, op->tacts);
                break;

            case OP_INTERNAL_IR:
                ULA_internal_tacts((uint16_t)((Z80_registers.i << 8) | (Z80_registers.r7 & 0x80) | (Z80_registers.r & 0x7f)), 1);
                break;

            case OP_PORT_READ:
                ULA_io_pre_tacts(op->addr);
                ULA_io_post_tacts(op->addr);
                ULA_run_deferred_clock();
                Tape_player_loop_read();
                ULA_plain_tacts(1);
                break;
        }
    }
}

// B, C, D, E, H and L, in the order of the opcodes
static uint8_t* get_register(Z80_Registers* registers, int index)
{
    switch (index)
    {
        case 0:  return &registers->bc.b.h;
        case 1:  return &registers->bc.b.l;
        case 2:  return &registers->de.b.h;
        case 3:  return &registers->de.b.l;
        case 4:  return &registers->hl.b.h;
        default: return &registers->hl.b.l;
    }
}

static bool can_skip(void)
{
    return !Z80_registers.iff1 && ULA_current_tact + iteration_max_tacts < Model_current->tacts_per_frame;
}

// Adds the cycles of one instruction of an edge loop. Returns false if it isn't allowed in one
static bool add_edge_instruction(uint16_t pc, uint16_t next_pc, int counter, bool* counter_op, FlagEffect* flags)
{
    const uint8_t opcode = Memory_read(pc);
    const uint8_t operand = Memory_read((uint16_t)(pc + 1));
    const int target = (Memory_read((uint16_t)(pc + 2)) << 8) | operand;

    *counter_op = false;
    *flags = FLAGS_KEPT;

    add_op(OP_M1, pc, 0);

    switch (opcode)
    {
        case 0x00: // NOP
            return next_pc == (uint16_t)(pc + 1);

        case 0x07: // RLCA
        case 0x0f: // RRCA
        case 0x17: // RLA
        case 0x1f: // RRA
            *flags = FLAGS_PARTIAL;
            return next_pc == (uint16_t)(pc + 1);

        case 0x04: case 0x0c: case 0x14: case 0x1c: case 0x24: case 0x2c: case 0x3c: // INC r
        case 0x05: case 0x0d: case 0x15: case 0x1d: case 0x25: case 0x2d: case 0x3d: // DEC r
            *counter_op = (opcode >> 3) == counter;
            *flags = FLAGS_PARTIAL;
            return next_pc == (uint16_t)(pc + 1);

        case 0x3e: // LD A,n
            add_op(OP_READ, (uint16_t)(pc + 1), 0);
            return next_pc == (uint16_t)(pc + 2);

        case 0xe6: // AND n
        case 0xee: // XOR n
        case 0xf6: // OR n
        case 0xfe: // CP n
            add_op(OP_READ, (uint16_t)(pc + 1), 0);
            *flags = FLAGS_ALL;
            return next_pc == (uint16_t)(pc + 2);

        case 0xc0: case 0xc8: case 0xd0: case 0xd8: case 0xe0: case 0xe8: case 0xf0: case 0xf8: // RET cc, not taken
            add_op(OP_INTERNAL_IR, 0, 1);
            return next_pc == (uint16_t)(pc + 1);

        case 0x18: case 0x20: case 0x28: case 0x30: case 0x38: // JR e, JR cc,e
        {
            // A jump to the next instruction would look as not taken
            const bool taken = next_pc != (uint16_t)(pc + 2);
            add_jr_ops(pc, taken);
            return operand != 0 && (taken ? next_pc == (uint16_t)(pc + 2 + (int8_t)operand) : opcode != 0x18);
        }

        case 0xc3: case 0xc2: case 0xca: case 0xd2: case 0xda: case 0xe2: case 0xea: case 0xf2: case 0xfa: // JP nn, JP cc,nn
            add_op(OP_READ, (uint16_t)(pc + 1), 0);
            add_op(OP_READ, (uint16_t)(pc + 2), 0);
            return next_pc == target || (opcode != 0xc3 && next_pc == (uint16_t)(pc + 3));

        default:
            break;
    }

    // ALU operations on A with a register: AND, XOR, OR, CP (not with (HL), nor with the counter)
    if (opcode >= 0xa0 && opcode <= 0xbf && (opcode & 0x07) != 6 && (opcode & 0x07) != counter)
    {
        *flags = FLAGS_ALL;
        return next_pc == (uint16_t)(pc + 1);
    }

    return false;
}

static void try_skip_edge_loop(void)
{
    if (trace_length < 2 || !Tape_player_loop_is_steady())
    {
        return;
    }

    // The counter is the only register of B, C, D, E, H and L that changed in the iteration, by one
    int counter = NO_COUNTER;
    int delta = 0;
    for (int i = 0; i < 6; i++)
    {
        const int change = (uint8_t)(*get_register(&Z80_registers, i) - *get_register(&trace_registers, i));
        if (change == 0)
        {
            continue;
        }

        if (counter != NO_COUNTER || (change != 0x01 && change != 0xff))
        {
            return;
        }

        counter = i;
        delta = change == 0x01 ? 1 : -1;
    }

    // The port read starts the trace
    op_count = 0;
    iteration_max_tacts = 0;

    const uint16_t in_pc = trace[0];
    const uint16_t second_pc = trace_length > 1 ? trace[1] : in_pc;
    if (Memory_read(in_pc) == 0xdb) // IN A,(n)
    {
        const uint8_t port_low = Memory_read((uint16_t)(in_pc + 1));
        if ((port_low & 0x01) || second_pc != (uint16_t)(in_pc + 2))
        {
            return;
        }

        add_op(OP_M1, in_pc, 0);
        add_op(OP_READ, (uint16_t)(in_pc + 1), 0);
        add_op(OP_PORT_READ, (uint16_t)((trace_registers.af.b.h << 8) | port_low), 0);
    }
    else // IN A,(C)
    {
        if ((Z80_registers.bc.b.l & 0x01) || counter == 0 || counter == 1 || second_pc != (uint16_t)(in_pc + 2))
        {
            return;
        }

        add_op(OP_M1, in_pc, 0);
        add_op(OP_PREFIX, (uint16_t)(in_pc + 1), 0);
        add_op(OP_PORT_READ, Z80_registers.bc.w, 0);
    }

    // The flags at the end of the iteration: rewritten after the counter changes them, or left as the counter sets them
    int counter_position = NO_COUNTER;
    bool flags_rewritten = false;
    bool flags_changed = false;
    for (int i = 1; i < trace_length; i++)
    {
        bool counter_op;
        FlagEffect flags;
        if (!add_edge_instruction(trace[i], i + 1 < trace_length ? trace[i + 1] : in_pc, counter, &counter_op, &flags))
        {
            return;
        }

        if (counter_op)
        {
            if (counter_position != NO_COUNTER)
            {
                return;
            }

            counter_position = i;
            flags_rewritten = false;
            flags_changed = false;
        }
        else if (flags == FLAGS_ALL)
        {
            flags_rewritten = true;
        }
        else if (flags == FLAGS_PARTIAL)
        {
            flags_changed = true;
        }
    }

    // INC for a counter that goes up, DEC for one that goes down (the opcodes of DEC are odd)
    if (counter != NO_COUNTER && (counter_position == NO_COUNTER || (Memory_read(trace[counter_position]) & 0x01) != (delta < 0)))
    {
        return;
    }

    const bool flags_from_counter = counter != NO_COUNTER && !flags_rewritten;
    if (flags_from_counter && flags_changed)
    {
        return;
    }

    // Q keeps the flags of the counter if it changes them just before the port read
    const bool counter_last = counter_position == trace_length - 1;

    // Apart from the counter and R, the iteration must leave every register as it found it
    Z80_Registers registers;
    memcpy(&registers, &Z80_registers, sizeof(registers));
    registers.r = trace_registers.r;
    if (counter != NO_COUNTER)
    {
        *get_register(&registers, counter) = *get_register(&trace_registers, counter);
    }
    if (flags_from_counter)
    {
        registers.af.b.l = trace_registers.af.b.l;
    }
    if (counter_last)
    {
        registers.q = trace_registers.q;
    }
    if (memcmp(&registers, &trace_registers, sizeof(registers)) != 0)
    {
        return;
    }

    // The counter can't reach a value that changes the zero, sign or overflow flags that the loop may test
    int max_iterations = INT32_MAX;
    if (counter != NO_COUNTER)
    {
        const int value = *get_register(&Z80_registers, counter);
        if (delta > 0)
        {
            max_iterations = (value == 0x00 || value == 0x80) ? 0 : (value < 0x80 ? 0x7f - value : 0xff - value);
        }
        else
        {
            max_iterations = (value == 0x00 || value == 0x7f) ? 0 : (value >= 0x80 ? value - 0x80 : value - 1);
        }
    }

    int iterations = 0;
    ULA_start_deferred_clock();
    while (iterations < max_iterations && can_skip() && Tape_player_signal_steady_until(ULA_tacts + iteration_max_tacts))
    {
        replay_ops();
        ULA_run_deferred_clock();
        iterations++;
    }
    ULA_stop_deferred_clock();

    if (iterations == 0 || counter == NO_COUNTER)
    {
        return;
    }

    uint8_t* value = get_register(&Z80_registers, counter);
    if (!flags_from_counter)
    {
        *value = (uint8_t)(*value + delta * iterations);
        return;
    }

    // The last change of the counter also sets the flags
    const uint8_t q = Z80_registers.q;
    *value = (uint8_t)(*value + delta * (iterations - 1));
    if (delta > 0)
    {
        Z80_inc_byte_register(value);
    }
    else
    {
        Z80_dec_byte_register(value);
    }

    if (!counter_last)
    {
        Z80_registers.q = q;
    }
}

// DEC r with JR NZ or JP NZ to it, or DJNZ to itself. Called at its start, after one iteration has run
static void try_skip_delay_loop(uint16_t pc, uint8_t opcode)
{
    const bool djnz = opcode == 0x10 && Memory_read((uint16_t)(pc + 1)) == 0xfe && previous_pc == pc;
    const bool dec = (opcode & 0xc7) == 0x05 && opcode != 0x35 && previous_pc == pc + 1;
    if (!djnz && !dec)
    {
        return;
    }

    op_count = 0;
    iteration_max_tacts = 0;

    uint8_t* value;
    if (djnz)
    {
        value = &Z80_registers.bc.b.h;
        add_op(OP_M1, pc, 0);
        add_op(OP_INTERNAL_IR, 0, 1);
        add_jr_ops(pc, true);
    }
    else
    {
        const uint16_t jump_pc = (uint16_t)(pc + 1);
        const uint8_t jump = Memory_read(jump_pc);
        const bool jr_nz = jump == 0x20 && Memory_read((uint16_t)(pc + 2)) == 0xfd;
        const bool jp_nz = jump == 0xc2 && ((Memory_read((uint16_t)(pc + 3)) << 8) | Memory_read((uint16_t)(pc + 2))) == pc;
        if (!jr_nz && !jp_nz)
        {
            return;
        }

        value = opcode == 0x3d ? &Z80_registers.af.b.h : get_register(&Z80_registers, opcode >> 3);
        add_op(OP_M1, pc, 0);
        add_op(OP_M1, jump_pc, 0);
        if (jr_nz)
        {
            add_jr_ops(jump_pc, true);
        }
        else
        {
            add_op(OP_READ, (uint16_t)(jump_pc + 1), 0);
            add_op(OP_READ, (uint16_t)(jump_pc + 2), 0);
        }
    }

    // The last iteration, which doesn't jump, always runs
    const int start_value = *value;
    const int max_iterations = start_value == 0 ? 0xff : start_value - 1;

    int iterations = 0;
    ULA_start_deferred_clock();
    while (iterations < max_iterations && can_skip())
    {
        replay_ops();
        ULA_run_deferred_clock();
        iterations++;
    }
    ULA_stop_deferred_clock();

    if (iterations == 0)
    {
        return;
    }

    if (djnz)
    {
        *value = (uint8_t)(start_value - iterations);
        return;
    }

    // The last DEC also sets the flags
    const uint8_t q = Z80_registers.q;
    *value = (uint8_t)(start_value - iterations + 1);
    Z80_dec_byte_register(value);
    Z80_registers.q = q;
}

void Tape_accel_begin_frame(void)
{
    Tape_accel_active = Tape_player_is_fast_loading();
    trace_valid = false;
    previous_pc = NO_PC;
}

void Tape_accel_step(void)
{
    const uint16_t pc = Z80_registers.pc.w;
    const uint8_t opcode = Memory_read(pc);

    if (opcode == 0xdb || (opcode == 0xed && Memory_read((uint16_t)(pc + 1)) == 0x78)) // IN A,(n), IN A,(C)
    {
        if (trace_valid && trace[0] == pc)
        {
            try_skip_edge_loop();
        }

        // Each port read starts a new iteration
        trace[0] = pc;
        trace_length = 1;
        trace_valid = true;
        memcpy(&trace_registers, &Z80_registers, sizeof(trace_registers));
    }
    else
    {
        if (previous_pc == pc || previous_pc == pc + 1)
        {
            try_skip_delay_loop(pc, opcode);
        }

        if (trace_valid)
        {
            if (trace_length < TRACE_SIZE)
            {
                trace[trace_length++] = pc;
            }
            else
            {
                trace_valid = false;
            }
        }
    }

    previous_pc = pc;
}
