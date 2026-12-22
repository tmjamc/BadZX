#include "tape_accel.h"

#include <stdint.h>
#include <string.h>
#include "z80.h"
#include "ula.h"
#include "memory.h"
#include "settings.h"
#include "models.h"
#include "tape_player.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// Brings the tape edges to the loaders while a tape loads at the fastest speed. Instead of running the iterations of a
// loop that waits for the next edge, the edge moves closer by the T-states of those iterations, and the registers that
// the loop changes (its counter, the flags the counter sets and R) are left as the iterations would leave them. The
// loader measures the same pulse lengths and loads the same data in much less emulated time. It isn't exact: the
// position in the frame, the interrupts and the border stripes during the load differ from a normal load.
// - Edge loops: from one read of the ULA port to the next one, they only change A, F, R and a counter.
// - Delay loops: DEC r with JR NZ or JP NZ, or DJNZ, jumping to themselves.
// The skipped iterations are whole ones that end before the edge, so the loop reads the edge in the same iteration. Their
// length is calculated from their bus cycles and the contention at each position of the frame (the ports and part of
// the memory are contended during the screen lines), and the calculation must give the length measured in the last
// iteration that ran.
// Nothing is skipped with interrupts enabled: they come once per frame, and a frame would cover more of the tape, so the
// interrupt routines would take time from more pulses than in a normal load.

#define TRACE_SIZE        16
#define MAX_OPS           (TRACE_SIZE * 8)
#define JR_INTERNAL_TACTS 5
#define NO_COUNTER        (-1)
#define NO_PC             (-1)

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
static int64_t trace_tact;
static int trace_position;

// The last two instructions, for the delay loops
static int previous_pc = NO_PC;
static int64_t previous_tact;
static int previous_position;
static int earlier_pc = NO_PC;
static int64_t earlier_tact;
static int earlier_position;

// The bus cycles of one iteration
static Op ops[MAX_OPS];
static int op_count;
static int r_increments;

static void add_op(OpKind kind, uint16_t addr, int tacts)
{
    ops[op_count++] = (Op){ (uint8_t)kind, (uint8_t)tacts, addr };
    if (kind == OP_M1 || kind == OP_PREFIX)
    {
        r_increments++;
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

// The length of an iteration without contention
static int get_uncontended_iteration_tacts(void)
{
    int tacts = 0;
    for (int i = 0; i < op_count; i++)
    {
        switch (ops[i].kind)
        {
            case OP_M1:
            case OP_PREFIX:
            case OP_PORT_READ:   tacts += 4; break;
            case OP_READ:        tacts += 3; break;
            case OP_INTERNAL_IR: tacts += 1; break;
            default:             tacts += ops[i].tacts; break;
        }
    }

    return tacts;
}

// The length of an iteration that starts at this position of the frame
static int get_iteration_tacts(int position)
{
    const uint16_t ir = (uint16_t)(Z80_registers.i << 8);
    int tacts = 0;
    for (int i = 0; i < op_count; i++)
    {
        const Op* op = &ops[i];
        const int at = position + tacts;
        switch (op->kind)
        {
            case OP_M1:          tacts += ULA_get_cycle_tacts(at, op->addr, 1, true) + 3; break;
            case OP_PREFIX:      tacts += ULA_get_cycle_tacts(at, op->addr, 4, true); break;
            case OP_READ:        tacts += ULA_get_cycle_tacts(at, op->addr, 1, true) + 2; break;
            case OP_MEMORY:      tacts += ULA_get_cycle_tacts(at, op->addr, op->tacts, true); break;
            case OP_INTERNAL:    tacts += ULA_get_cycle_tacts(at, op->addr, op->tacts, false); break;
            case OP_INTERNAL_IR: tacts += ULA_get_cycle_tacts(at, ir, 1, false); break;
            case OP_PORT_READ:   tacts += ULA_get_io_read_tacts(at, op->addr); break;
        }
    }

    return tacts;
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

// Skips the iterations that end before the next edge, at most max_iterations, if the length calculated for the last
// iteration is the one measured. Returns the number skipped
static int skip_iterations(int64_t measured_tacts, int measured_position, int max_iterations)
{
    if (max_iterations <= 0 || Z80_registers.iff1 || !Tape_player_loop_is_steady())
    {
        return 0;
    }

    const int uncontended_tacts = get_uncontended_iteration_tacts();
    const int expected_tacts = ULA_get_uncontended_tacts(measured_position) >= uncontended_tacts ? uncontended_tacts : get_iteration_tacts(measured_position);
    if (expected_tacts != measured_tacts)
    {
        return 0;
    }

    const int64_t tacts_to_edge = Tape_player_get_tacts_to_edge();
    const int tacts_per_frame = Model_current->tacts_per_frame;
    int at = ULA_current_tact;
    int64_t tacts = 0;
    int iterations = 0;
    while (iterations < max_iterations)
    {
        // Outside the contended part of the frame, the iterations that fit before it are skipped at once
        const int64_t fitting = (int64_t)ULA_get_uncontended_tacts(at) / uncontended_tacts;
        if (fitting > 0)
        {
            int64_t count = (tacts_to_edge - tacts) / uncontended_tacts;
            count = count < fitting ? count : fitting;
            count = count < max_iterations - iterations ? count : max_iterations - iterations;
            if (count == 0)
            {
                break;
            }
            tacts += count * uncontended_tacts;
            iterations += (int)count;
            at = (int)((at + count * uncontended_tacts) % tacts_per_frame);
            continue;
        }

        const int iteration_tacts = get_iteration_tacts(at);
        if (tacts + iteration_tacts > tacts_to_edge)
        {
            break;
        }
        tacts += iteration_tacts;
        iterations++;
        at += iteration_tacts;
        if (at >= tacts_per_frame)
        {
            at -= tacts_per_frame;
        }
    }

    if (iterations > 0)
    {
        Tape_player_pull(tacts);
        Z80_registers.r = (uint8_t)(Z80_registers.r + iterations * r_increments);
    }

    return iterations;
}

// Adds the bus cycles of one instruction of an edge loop. Returns false if it isn't allowed in one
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

// Called at the port read that starts the loop, after one iteration has run since the previous one
static void try_skip_edge_loop(void)
{
    if (trace_length < 2)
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
    r_increments = 0;
    const uint16_t in_pc = trace[0];
    if (Memory_read(in_pc) == 0xdb) // IN A,(n)
    {
        const uint8_t port_low = Memory_read((uint16_t)(in_pc + 1));
        if ((port_low & 0x01) || trace[1] != (uint16_t)(in_pc + 2))
        {
            return;
        }

        add_op(OP_M1, in_pc, 0);
        add_op(OP_READ, (uint16_t)(in_pc + 1), 0);
        add_op(OP_PORT_READ, (uint16_t)((trace_registers.af.b.h << 8) | port_low), 0);
    }
    else // IN A,(C)
    {
        if ((Z80_registers.bc.b.l & 0x01) || counter == 0 || counter == 1 || trace[1] != (uint16_t)(in_pc + 2))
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

    const int iterations = skip_iterations(ULA_tacts - trace_tact, trace_position, max_iterations);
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
    uint8_t* value;
    int64_t measured_tacts;
    int measured_position;

    op_count = 0;
    r_increments = 0;
    if (opcode == 0x10) // DJNZ
    {
        if (Memory_read((uint16_t)(pc + 1)) != 0xfe || previous_pc != pc)
        {
            return;
        }

        value = &Z80_registers.bc.b.h;
        measured_tacts = ULA_tacts - previous_tact;
        measured_position = previous_position;
        add_op(OP_M1, pc, 0);
        add_op(OP_INTERNAL_IR, 0, 1);
        add_jr_ops(pc, true);
    }
    else if ((opcode & 0xc7) == 0x05 && opcode != 0x35) // DEC r
    {
        const uint8_t jump = Memory_read((uint16_t)(pc + 1));
        const bool jr_nz = jump == 0x20 && Memory_read((uint16_t)(pc + 2)) == 0xfd;
        const bool jp_nz = jump == 0xc2 && ((Memory_read((uint16_t)(pc + 3)) << 8) | Memory_read((uint16_t)(pc + 2))) == pc;
        if ((!jr_nz && !jp_nz) || previous_pc != pc + 1 || earlier_pc != pc)
        {
            return;
        }

        value = opcode == 0x3d ? &Z80_registers.af.b.h : get_register(&Z80_registers, opcode >> 3);
        measured_tacts = ULA_tacts - earlier_tact;
        measured_position = earlier_position;
        const uint16_t jump_pc = (uint16_t)(pc + 1);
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
    else
    {
        return;
    }

    // The last iteration, which doesn't jump, always runs
    const int start_value = *value;
    const int iterations = skip_iterations(measured_tacts, measured_position, start_value == 0 ? 0xff : start_value - 1);
    if (iterations == 0)
    {
        return;
    }

    if (opcode == 0x10)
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
    Tape_accel_active = Settings_current.devices.tape_instant_loading && Tape_player_is_fast_loading();
    trace_valid = false;
    previous_pc = NO_PC;
    earlier_pc = NO_PC;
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
        trace_tact = ULA_tacts;
        trace_position = ULA_current_tact;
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

    earlier_pc = previous_pc;
    earlier_tact = previous_tact;
    earlier_position = previous_position;
    previous_pc = pc;
    previous_tact = ULA_tacts;
    previous_position = ULA_current_tact;
}
