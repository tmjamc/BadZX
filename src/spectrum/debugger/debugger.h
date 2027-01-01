#ifndef DEBUGGER_H
#define DEBUGGER_H

#include <stdint.h>
#include <stdbool.h>

// When the machine has to stop: at any instruction, also in the middle of a frame. The orders can be given at any time, and they count from
// the next instruction that the CPU runs. Spectrum_emulate_frame asks before each one, but only while there is a reason to stop

typedef enum
{
    DEBUGGER_BREAKPOINT_EXECUTE   = 0,
    DEBUGGER_BREAKPOINT_READ      = 1,
    DEBUGGER_BREAKPOINT_WRITE     = 2,
    DEBUGGER_BREAKPOINT_IN        = 3,
    DEBUGGER_BREAKPOINT_OUT       = 4,
    DEBUGGER_BREAKPOINT_INTERRUPT = 5,
    DEBUGGER_BREAKPOINT_TACT      = 6,
    DEBUGGER_BREAKPOINT_COUNT     = 7
} Debugger_BreakpointKind;

typedef struct
{
    Debugger_BreakpointKind kind;
    uint16_t address;   // Or the port. 0 in an interrupt or a T-state
    bool any_high_byte; // Only the low byte of the port counts
    int tact;           // Of the frame, from the interrupt. 0 in the others
} Debugger_Breakpoint;

#define DEBUGGER_BREAKPOINTS_MAX 1000

extern bool Debugger_active;  // There is a reason to stop, or it's stopped
extern bool Debugger_stopped;
extern int Debugger_breakpoint_count;

void Debugger_stop(void);     // At the next instruction
void Debugger_go_back(void);  // Stopped at an earlier moment, without anything to remember
void Debugger_continue(void); // Until a breakpoint
void Debugger_step_into(void); // One instruction, or the interrupt if it comes before. A HALT ends when its interrupt is taken
void Debugger_step_over(void); // As one instruction: a CALL or RST with its routine, a block instruction, a HALT, and the interrupts that come meanwhile
void Debugger_step_out(void);  // Until the current routine returns
void Debugger_run_to(uint16_t address);
void Debugger_run_to_either(uint16_t address, uint16_t other); // Whichever comes first
bool Debugger_has_order(void); // A step, or running to an address, hasn't finished

// By address, whatever page is there. They also stop the steps. They're kept until BadZX is closed, and only stop while they're enabled.
// The ones of a memory address or a port stop before the instruction that is going to use it, and the ones of an interrupt at its routine.
// Reading the instructions themselves doesn't count. The ones of a T-state stop once in each frame, at the first instruction that starts in it or later
bool Debugger_has_breakpoint(uint16_t address); // To execute it
void Debugger_toggle_breakpoint(uint16_t address);
void Debugger_add_breakpoint(Debugger_Breakpoint breakpoint);
Debugger_Breakpoint Debugger_get_breakpoint(int index); // In order of kind and address
void Debugger_remove_breakpoint(int index);
void Debugger_remove_breakpoints(void);
void Debugger_enable_breakpoints(bool enabled);
const Debugger_Breakpoint* Debugger_get_reason(void); // What has stopped it, with the whole port, or NULL if it wasn't a breakpoint

int Debugger_get_tact(void); // Of the frame, from the interrupt

// Before each instruction. Returns true if the machine must stop there
bool Debugger_check(void);

#endif
