#include "debugger.h"

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "z80.h"
#include "ula.h"
#include "memory.h"
#include "models.h"
#include "disassembler.h"
#include "tape_saver.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define OPCODE_CALL        0xcd
#define OPCODE_RET         0xc9
#define OPCODE_LD_SP_NN    0x31
#define OPCODE_LD_SP_HL    0xf9
#define OPCODE_ED_LD_SP_MM 0x7b
#define PREFIX_ED          0xed
#define PREFIX_DD          0xdd
#define PREFIX_FD          0xfd

#define ADDRESS_COUNT      0x10000

// Here the instant load writes a whole block (spectrum.c)
#define LD_BYTES_TRAP      0x056c
#define FLAG_CARRY         0x01

typedef enum
{
    MODE_RUN       = 0,
    MODE_STEP_INTO = 1,
    MODE_STEP_OVER = 2,
    MODE_STEP_OUT  = 3,
    MODE_RUN_TO    = 4
} Mode;

typedef enum
{
    KIND_OTHER   = 0,
    KIND_CALL    = 1, // Also RST
    KIND_RET     = 2,
    KIND_LOAD_SP = 3
} Kind;

// The machine before the last instruction
typedef struct
{
    uint16_t pc;
    uint16_t sp;
    bool iff1;
    int tact;
    int64_t tacts;
    uint32_t fetch_count;
    uint16_t ix;
    bool is_verifying; // In LD-BYTES: without carry in F'
    bool is_hit; // A breakpoint was going to stop there
    Kind kind;
} Before;

bool Debugger_active = false;
bool Debugger_stopped = false;
int Debugger_breakpoint_count = 0;

static Mode mode = MODE_RUN;
static bool started;            // The order has already seen its first instruction
static Before before;
static uint16_t target_address; // Run to it, or the instruction after the one that is stepped over
static uint16_t other_address;  // Also run to it: the same one if there is only one
static uint16_t target_sp;      // With the stack at this height or above: not inside a deeper call of the same routine
static bool has_target;
static uint16_t start_address;
static uint16_t routine_sp;     // Step out: the stack when it started. The address where the routine returns is there or above
static bool in_call;            // The routine has called another one, or there is an interrupt
static uint16_t call_sp;        // Where the address of its return is
static bool stack_moved;        // The routine uses SP for something else, as to read data with POP, until it's back in own_sp
static uint16_t own_sp;

static Debugger_Breakpoint breakpoints[DEBUGGER_BREAKPOINTS_MAX];
static uint8_t address_kinds[ADDRESS_COUNT]; // A bit for each kind
static uint8_t low_port_kinds[0x100];
static int access_count = 0;                 // The ones that need to know what each instruction reads and writes
static bool has_interrupt_breakpoint = false;
static bool has_tact_breakpoint = false;
static Debugger_Breakpoint reason;
static bool has_reason = false;
static bool breakpoints_enabled = false;
static bool is_breakpoint_interrupted = false; // An interrupt came before its instruction, or while a block one repeats: going back to it isn't another hit
static uint16_t interrupted_address;
static uint16_t interrupted_sp;

static void update_active(void)
{
    const bool active = Debugger_stopped || mode != MODE_RUN || (breakpoints_enabled && Debugger_breakpoint_count > 0);
    if (active && !Debugger_active)
    {
        started = false; // What it remembers is old
    }
    Debugger_active = active;
}

static void set_mode(Mode new_mode)
{
    mode = new_mode;
    started = false;
    Debugger_stopped = false;
    has_reason = false;
    update_active();
}

// The tables are made again from the list, which only changes with a click
static void update_breakpoints(void)
{
    memset(address_kinds, 0, sizeof(address_kinds));
    memset(low_port_kinds, 0, sizeof(low_port_kinds));
    access_count = 0;
    has_interrupt_breakpoint = false;
    has_tact_breakpoint = false;

    for (int i = 0; i < Debugger_breakpoint_count; i++)
    {
        const Debugger_Breakpoint* breakpoint = &breakpoints[i];
        if (breakpoint->kind == DEBUGGER_BREAKPOINT_INTERRUPT)
        {
            has_interrupt_breakpoint = true;
            continue;
        }
        if (breakpoint->kind == DEBUGGER_BREAKPOINT_TACT)
        {
            has_tact_breakpoint = true;
            continue;
        }

        uint8_t* kinds = breakpoint->any_high_byte ? &low_port_kinds[breakpoint->address] : &address_kinds[breakpoint->address];
        *kinds |= (uint8_t)(1 << breakpoint->kind);
        access_count += breakpoint->kind != DEBUGGER_BREAKPOINT_EXECUTE ? 1 : 0;
    }

    update_active();
}

static int get_sort_key(const Debugger_Breakpoint* breakpoint)
{
    // Only the ones of a T-state, which are the last ones, can be longer than an address
    return (int)breakpoint->kind * ADDRESS_COUNT * 2 + breakpoint->tact + (breakpoint->any_high_byte ? 0 : ADDRESS_COUNT) + breakpoint->address;
}

// The stack grows down, and it can go past the end of the memory
static bool is_sp_above(uint16_t sp, uint16_t other)
{
    return (int16_t)(sp - other) > 0;
}

static uint16_t read_word(uint16_t address)
{
    return (uint16_t)(Memory_read(address) | (Memory_read((uint16_t)(address + 1)) << 8));
}

static bool is_call(uint8_t opcode)
{
    return opcode == OPCODE_CALL || (opcode & 0xc7) == 0xc4 || (opcode & 0xc7) == 0xc7;
}

static Kind get_kind(uint16_t address)
{
    const uint8_t opcode = Memory_read(address);
    const uint8_t next = Memory_read((uint16_t)(address + 1));

    if (is_call(opcode))
    {
        return KIND_CALL;
    }

    if (opcode == OPCODE_RET || (opcode & 0xc7) == 0xc0 || (opcode == PREFIX_ED && (next & 0xc7) == 0x45))
    {
        return KIND_RET;
    }

    if (opcode == OPCODE_LD_SP_NN || opcode == OPCODE_LD_SP_HL || (opcode == PREFIX_ED && next == OPCODE_ED_LD_SP_MM) ||
        ((opcode == PREFIX_DD || opcode == PREFIX_FD) && next == OPCODE_LD_SP_HL))
    {
        return KIND_LOAD_SP;
    }

    return KIND_OTHER;
}

static bool is_repeating_block(uint16_t address)
{
    return Memory_read(address) == PREFIX_ED && (Memory_read((uint16_t)(address + 1)) & 0xf4) == 0xb0;
}

// CALL, RST, HALT and the block instructions that repeat
static bool has_to_be_stepped_over(uint16_t address)
{
    const uint8_t opcode = Memory_read(address);
    return is_call(opcode) || opcode == Z80_OPCODE_HALT || is_repeating_block(address);
}

static void read_bytes(uint16_t address, uint8_t bytes[DISASSEMBLER_BYTES_MAX])
{
    for (int i = 0; i < DISASSEMBLER_BYTES_MAX; i++)
    {
        bytes[i] = Memory_read((uint16_t)(address + i));
    }
}

static uint16_t get_next_address(uint16_t address)
{
    uint8_t bytes[DISASSEMBLER_BYTES_MAX];
    read_bytes(address, bytes);

    char text[DISASSEMBLER_TEXT_SIZE];
    return (uint16_t)(address + Disassembler_get_text(bytes, address, text));
}

static void remember(bool is_hit)
{
    before = (Before){ Z80_registers.pc.w, Z80_registers.sp.w, Z80_registers.iff1, ULA_current_tact, ULA_tacts, Z80_fetch_count, Z80_registers.ix.w, !(Z80_registers.af_.b.l & FLAG_CARRY), is_hit, mode == MODE_STEP_OUT ? get_kind(Z80_registers.pc.w) : KIND_OTHER };
}

static void start(void)
{
    started = true;
    start_address = Z80_registers.pc.w;
    routine_sp = Z80_registers.sp.w;
    in_call = false;
    stack_moved = false;

    has_target = mode == MODE_STEP_OVER && has_to_be_stepped_over(start_address);
    if (has_target)
    {
        target_address = get_next_address(start_address);
        target_sp = Z80_registers.sp.w;
    }
}

// The end of a frame of a recording, or waiting for a key to be released in the instant saving, aren't instructions
static bool has_run_something(void)
{
    return Z80_registers.pc.w != before.pc || Z80_registers.sp.w != before.sp ||
           (ULA_current_tact != before.tact && Z80_fetch_count != before.fetch_count);
}

// No instruction turns the interrupts off and pushes
static bool is_interrupt_taken(void)
{
    return before.iff1 && !Z80_registers.iff1 && Z80_registers.sp.w == (uint16_t)(before.sp - 2);
}

static bool is_target_reached(void)
{
    return Z80_registers.pc.w == target_address && !is_sp_above(target_sp, Z80_registers.sp.w);
}

static bool is_step_over_done(void)
{
    if (has_target)
    {
        if (!is_target_reached())
        {
            return false;
        }

        // Back from an interrupt that came before the instruction
        has_target = false;
        return target_address != start_address;
    }

    if (is_interrupt_taken())
    {
        has_target = true;
        target_address = read_word(Z80_registers.sp.w);
        target_sp = before.sp;
        return false;
    }

    return true;
}

static bool is_step_out_done(void)
{
    const uint16_t sp = Z80_registers.sp.w;

    if (before.kind == KIND_LOAD_SP)
    {
        if (!stack_moved)
        {
            own_sp = before.sp;
        }
        stack_moved = sp != own_sp;
        return false;
    }

    if (stack_moved)
    {
        return false;
    }

    if (is_interrupt_taken() || (before.kind == KIND_CALL && sp == (uint16_t)(before.sp - 2)))
    {
        if (!in_call || is_sp_above(sp, call_sp))
        {
            in_call = true;
            call_sp = sp;
        }
        return false;
    }

    if (before.kind != KIND_RET || sp != (uint16_t)(before.sp + 2))
    {
        return false;
    }

    // From the routine that it called, or from a deeper one
    if (in_call && !is_sp_above(before.sp, call_sp))
    {
        in_call = before.sp != call_sp;
        return false;
    }

    // A return below it only jumps to an address that the routine has just pushed
    in_call = false;
    return !is_sp_above(routine_sp, before.sp);
}

static bool is_order_done(void)
{
    switch (mode)
    {
        case MODE_STEP_INTO: return Z80_registers.pc.w != before.pc || !Z80_get_internal_state().halted;
        case MODE_STEP_OVER: return is_step_over_done();
        case MODE_STEP_OUT:  return is_step_out_done();
        case MODE_RUN_TO:    return Z80_registers.pc.w == target_address || Z80_registers.pc.w == other_address;
        default:             return false;
    }
}

static bool is_address_hit(Debugger_BreakpointKind kind, uint16_t address, Debugger_Breakpoint* hit)
{
    const bool is_port = kind == DEBUGGER_BREAKPOINT_IN || kind == DEBUGGER_BREAKPOINT_OUT;
    const uint8_t kinds = (uint8_t)(address_kinds[address] | (is_port ? low_port_kinds[address & 0xff] : 0));
    if (!(kinds & (1 << kind)))
    {
        return false;
    }

    *hit = (Debugger_Breakpoint){ kind, address, false, 0 };
    return true;
}

// What the next instruction is going to read and write
static bool is_access_hit(Debugger_Breakpoint* hit)
{
    static const Debugger_BreakpointKind KINDS[] =
    {
        [DISASSEMBLER_ACCESS_READ]  = DEBUGGER_BREAKPOINT_READ,
        [DISASSEMBLER_ACCESS_WRITE] = DEBUGGER_BREAKPOINT_WRITE,
        [DISASSEMBLER_ACCESS_IN]    = DEBUGGER_BREAKPOINT_IN,
        [DISASSEMBLER_ACCESS_OUT]   = DEBUGGER_BREAKPOINT_OUT
    };

    // It doesn't read anything again
    if (access_count == 0 || Z80_get_internal_state().halted)
    {
        return false;
    }

    uint8_t bytes[DISASSEMBLER_BYTES_MAX];
    read_bytes(Z80_registers.pc.w, bytes);

    Disassembler_Access accesses[DISASSEMBLER_ACCESSES_MAX];
    const int count = Disassembler_get_accesses(bytes, &Z80_registers, accesses);
    for (int i = 0; i < count; i++)
    {
        if (is_address_hit(KINDS[accesses[i].type], accesses[i].address, hit))
        {
            return true;
        }
    }

    return false;
}

// The interrupt saves PC in the stack, and in the mode 2 it reads the address of its routine
static bool is_interrupt_hit(Debugger_Breakpoint* hit)
{
    if (has_interrupt_breakpoint)
    {
        *hit = (Debugger_Breakpoint){ DEBUGGER_BREAKPOINT_INTERRUPT, 0, false, 0 };
        return true;
    }

    const uint16_t sp = Z80_registers.sp.w;
    if (is_address_hit(DEBUGGER_BREAKPOINT_WRITE, (uint16_t)(sp + 1), hit) || is_address_hit(DEBUGGER_BREAKPOINT_WRITE, sp, hit))
    {
        return true;
    }

    const uint16_t vector = (uint16_t)((Z80_registers.i << 8) | 0xff);
    return Z80_registers.im == 2 && (is_address_hit(DEBUGGER_BREAKPOINT_READ, vector, hit) || is_address_hit(DEBUGGER_BREAKPOINT_READ, (uint16_t)(vector + 1), hit));
}

// The instant load and saving have used a whole block from IX, without instructions
static bool is_instant_tape_hit(Debugger_Breakpoint* hit)
{
    if (access_count == 0 || (before.pc != LD_BYTES_TRAP && before.pc != TAPE_SAVER_START_ADDRESS) || Z80_registers.ix.w == before.ix)
    {
        return false;
    }

    // SA-BYTES leaves IX one byte after the end
    const bool is_saving = before.pc == TAPE_SAVER_START_ADDRESS;
    const uint16_t end = (uint16_t)(Z80_registers.ix.w - (is_saving ? 1 : 0));
    const Debugger_BreakpointKind kind = is_saving || before.is_verifying ? DEBUGGER_BREAKPOINT_READ : DEBUGGER_BREAKPOINT_WRITE;
    for (uint16_t address = before.ix; address != end; address++)
    {
        if (is_address_hit(kind, address, hit))
        {
            return true;
        }
    }

    return false;
}

// The last instruction has gone past its T-state, or ended just in it
static bool is_tact_hit(Debugger_Breakpoint* hit)
{
    const int frame_tacts = Model_current->tacts_per_frame;
    const int64_t elapsed = ULA_tacts - before.tacts;
    if (!has_tact_breakpoint || elapsed <= 0 || elapsed >= frame_tacts) // Another machine, if it isn't there
    {
        return false;
    }

    const int tact = Debugger_get_tact();
    for (int i = Debugger_breakpoint_count - 1; i >= 0 && breakpoints[i].kind == DEBUGGER_BREAKPOINT_TACT; i--)
    {
        // The ones of a longer frame never come
        if (breakpoints[i].tact < frame_tacts && (tact - breakpoints[i].tact + frame_tacts) % frame_tacts < elapsed)
        {
            *hit = breakpoints[i];
            return true;
        }
    }

    return false;
}

// A HALT that waits, or a block instruction that repeats, only stops when the program gets to it, but each repetition has its own accesses
static bool is_breakpoint_reached(bool is_next_hit, Debugger_Breakpoint* hit)
{
    const uint16_t pc = Z80_registers.pc.w;
    const bool interrupt_taken = is_interrupt_taken();
    if (interrupt_taken && before.is_hit && read_word(Z80_registers.sp.w) == before.pc)
    {
        is_breakpoint_interrupted = true;
        interrupted_address = before.pc;
        interrupted_sp = before.sp;
    }

    if (interrupt_taken ? is_interrupt_hit(hit) : is_instant_tape_hit(hit))
    {
        return true;
    }

    const bool is_repeated = pc == before.pc && (Z80_get_internal_state().halted || is_repeating_block(pc));
    if (!is_next_hit || (is_repeated && hit->kind == DEBUGGER_BREAKPOINT_EXECUTE && !is_access_hit(hit)))
    {
        return false;
    }

    if (is_breakpoint_interrupted && pc == interrupted_address && Z80_registers.sp.w == interrupted_sp)
    {
        is_breakpoint_interrupted = false;
        return false;
    }

    return true;
}

void Debugger_stop(void)
{
    mode = MODE_RUN;
    Debugger_stopped = true;
    has_reason = false;
    update_active();
}

void Debugger_go_back(void)
{
    Debugger_stop();
    is_breakpoint_interrupted = false;
}

void Debugger_continue(void)
{
    set_mode(MODE_RUN);
}

void Debugger_step_into(void)
{
    set_mode(MODE_STEP_INTO);
}

void Debugger_step_over(void)
{
    set_mode(MODE_STEP_OVER);
}

void Debugger_step_out(void)
{
    set_mode(MODE_STEP_OUT);
}

void Debugger_run_to(uint16_t address)
{
    Debugger_run_to_either(address, address);
}

void Debugger_run_to_either(uint16_t address, uint16_t other)
{
    set_mode(MODE_RUN_TO);
    target_address = address;
    other_address = other;
}

bool Debugger_has_order(void)
{
    return mode != MODE_RUN;
}

bool Debugger_has_breakpoint(uint16_t address)
{
    return (address_kinds[address] & (1 << DEBUGGER_BREAKPOINT_EXECUTE)) != 0;
}

void Debugger_add_breakpoint(Debugger_Breakpoint breakpoint)
{
    if (breakpoint.any_high_byte)
    {
        breakpoint.address &= 0xff;
    }

    const int key = get_sort_key(&breakpoint);
    int index = 0;
    while (index < Debugger_breakpoint_count && get_sort_key(&breakpoints[index]) < key)
    {
        index++;
    }

    const bool exists = index < Debugger_breakpoint_count && get_sort_key(&breakpoints[index]) == key;
    if (exists || Debugger_breakpoint_count == DEBUGGER_BREAKPOINTS_MAX)
    {
        return;
    }

    memmove(&breakpoints[index + 1], &breakpoints[index], (size_t)(Debugger_breakpoint_count - index) * sizeof(breakpoints[0]));
    breakpoints[index] = breakpoint;
    Debugger_breakpoint_count++;
    update_breakpoints();
}

Debugger_Breakpoint Debugger_get_breakpoint(int index)
{
    return breakpoints[index];
}

void Debugger_remove_breakpoint(int index)
{
    if (index < 0 || index >= Debugger_breakpoint_count)
    {
        return;
    }

    Debugger_breakpoint_count--;
    memmove(&breakpoints[index], &breakpoints[index + 1], (size_t)(Debugger_breakpoint_count - index) * sizeof(breakpoints[0]));
    update_breakpoints();
}

void Debugger_toggle_breakpoint(uint16_t address)
{
    if (!Debugger_has_breakpoint(address))
    {
        Debugger_add_breakpoint((Debugger_Breakpoint){ DEBUGGER_BREAKPOINT_EXECUTE, address, false, 0 });
        return;
    }

    // They are the first ones
    int index = 0;
    while (breakpoints[index].address != address)
    {
        index++;
    }
    Debugger_remove_breakpoint(index);
}

void Debugger_remove_breakpoints(void)
{
    Debugger_breakpoint_count = 0;
    update_breakpoints();
}

const Debugger_Breakpoint* Debugger_get_reason(void)
{
    return has_reason ? &reason : NULL;
}

void Debugger_enable_breakpoints(bool enabled)
{
    breakpoints_enabled = enabled;
    update_active();
}

int Debugger_get_tact(void)
{
    const int frame_tacts = Model_current->tacts_per_frame;
    return (ULA_current_tact - Model_current->interrupt_tact + frame_tacts) % frame_tacts;
}

bool Debugger_check(void)
{
    if (Debugger_stopped)
    {
        return true;
    }

    Debugger_Breakpoint hit = { DEBUGGER_BREAKPOINT_EXECUTE, Z80_registers.pc.w, false, 0 };
    const bool has_breakpoints = breakpoints_enabled && Debugger_breakpoint_count > 0;
    const bool is_next_hit = has_breakpoints && (Debugger_has_breakpoint(hit.address) || is_access_hit(&hit));

    if (!started)
    {
        start();
    }
    else if (has_run_something())
    {
        // Both are asked always, as they keep track of the interrupts
        const bool order_done = is_order_done();
        const bool reached = has_breakpoints && (is_breakpoint_reached(is_next_hit, &hit) || is_tact_hit(&hit));
        if (reached || order_done)
        {
            Debugger_stop();
            reason = hit;
            has_reason = reached;
            return true;
        }
    }

    remember(is_next_hit);
    return false;
}
