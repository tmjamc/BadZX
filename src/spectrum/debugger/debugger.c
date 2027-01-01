#include "debugger.h"

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "z80.h"
#include "ula.h"
#include "memory.h"
#include "disassembler.h"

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
    uint32_t fetch_count;
    Kind kind;
} Before;

bool Debugger_active = false;
bool Debugger_stopped = false;
int Debugger_breakpoint_count = 0;

static Mode mode = MODE_RUN;
static bool started;            // The order has already seen its first instruction
static Before before;
static uint16_t target_address; // Run to it, or the instruction after the one that is stepped over
static uint16_t target_sp;      // With the stack at this height or above: not inside a deeper call of the same routine
static bool has_target;
static uint16_t start_address;
static uint16_t routine_sp;     // Step out: the stack when it started. The address where the routine returns is there or above
static bool in_call;            // The routine has called another one, or there is an interrupt
static uint16_t call_sp;        // Where the address of its return is
static bool stack_moved;        // The routine uses SP for something else, as to read data with POP, until it's back in own_sp
static uint16_t own_sp;

static bool breakpoints[ADDRESS_COUNT];
static bool breakpoints_enabled = false;
static bool is_breakpoint_interrupted = false; // An interrupt came before its instruction, or while a block one repeats: going back to it isn't another hit
static uint16_t interrupted_address;
static uint16_t interrupted_sp;

static void update_active(void)
{
    Debugger_active = Debugger_stopped || mode != MODE_RUN || (breakpoints_enabled && Debugger_breakpoint_count > 0);
}

static void set_mode(Mode new_mode)
{
    mode = new_mode;
    started = false;
    Debugger_stopped = false;
    update_active();
}

void Debugger_stop(void)
{
    mode = MODE_RUN;
    Debugger_stopped = true;
    update_active();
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
    set_mode(MODE_RUN_TO);
    target_address = address;
}

bool Debugger_has_order(void)
{
    return mode != MODE_RUN;
}

bool Debugger_has_breakpoint(uint16_t address)
{
    return breakpoints[address];
}

int Debugger_find_breakpoint(int address)
{
    while (address < ADDRESS_COUNT && !breakpoints[address])
    {
        address++;
    }

    return address < ADDRESS_COUNT ? address : -1;
}

void Debugger_toggle_breakpoint(uint16_t address)
{
    breakpoints[address] = !breakpoints[address];
    Debugger_breakpoint_count += breakpoints[address] ? 1 : -1;
    update_active();
}

void Debugger_remove_breakpoints(void)
{
    memset(breakpoints, 0, sizeof(breakpoints));
    Debugger_breakpoint_count = 0;
    update_active();
}

void Debugger_enable_breakpoints(bool enabled)
{
    breakpoints_enabled = enabled;
    update_active();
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

static uint16_t get_next_address(uint16_t address)
{
    uint8_t bytes[DISASSEMBLER_BYTES_MAX];
    for (int i = 0; i < DISASSEMBLER_BYTES_MAX; i++)
    {
        bytes[i] = Memory_read((uint16_t)(address + i));
    }

    char text[DISASSEMBLER_TEXT_SIZE];
    return (uint16_t)(address + Disassembler_get_text(bytes, address, text));
}

static void remember(void)
{
    before = (Before){ Z80_registers.pc.w, Z80_registers.sp.w, Z80_registers.iff1, ULA_current_tact, Z80_fetch_count, mode == MODE_STEP_OUT ? get_kind(Z80_registers.pc.w) : KIND_OTHER };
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
        case MODE_RUN_TO:    return Z80_registers.pc.w == target_address;
        default:             return false;
    }
}

// A HALT that waits, or a block instruction that repeats, only stops when the program gets to it
static bool is_breakpoint_reached(void)
{
    if (!breakpoints_enabled || Debugger_breakpoint_count == 0)
    {
        return false;
    }

    const uint16_t pc = Z80_registers.pc.w;
    if (breakpoints[before.pc] && is_interrupt_taken() && read_word(Z80_registers.sp.w) == before.pc)
    {
        is_breakpoint_interrupted = true;
        interrupted_address = before.pc;
        interrupted_sp = before.sp;
    }

    if (!breakpoints[pc] || (pc == before.pc && (Z80_get_internal_state().halted || is_repeating_block(pc))))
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

bool Debugger_check(void)
{
    if (Debugger_stopped)
    {
        return true;
    }

    if (!started)
    {
        start();
    }
    else if (has_run_something())
    {
        // Both are asked always, as they keep track of the interrupts
        const bool order_done = is_order_done();
        if (is_breakpoint_reached() || order_done)
        {
            Debugger_stop();
            return true;
        }
    }

    remember();
    return false;
}
