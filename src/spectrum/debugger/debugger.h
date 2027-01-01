#ifndef DEBUGGER_H
#define DEBUGGER_H

#include <stdint.h>
#include <stdbool.h>

// When the machine has to stop: at any instruction, also in the middle of a frame. The orders can be given at any time, and they count from
// the next instruction that the CPU runs. Spectrum_emulate_frame asks before each one, but only while there is a reason to stop

extern bool Debugger_active;  // There is a reason to stop, or it's stopped
extern bool Debugger_stopped;
extern int Debugger_breakpoint_count;

void Debugger_stop(void);     // At the next instruction
void Debugger_continue(void); // Until a breakpoint
void Debugger_step_into(void); // One instruction, or the interrupt if it comes before. A HALT ends when its interrupt is taken
void Debugger_step_over(void); // As one instruction: a CALL or RST with its routine, a block instruction, a HALT, and the interrupts that come meanwhile
void Debugger_step_out(void);  // Until the current routine returns
void Debugger_run_to(uint16_t address);
bool Debugger_has_order(void); // A step, or running to an address, hasn't finished

// By address, whatever page is there. They also stop the steps. They're kept until BadZX is closed, and only stop while they're enabled
bool Debugger_has_breakpoint(uint16_t address);
int Debugger_find_breakpoint(int address); // The first one from there on, or -1
void Debugger_toggle_breakpoint(uint16_t address);
void Debugger_remove_breakpoints(void);
void Debugger_enable_breakpoints(bool enabled);

// Before each instruction. Returns true if the machine must stop there
bool Debugger_check(void);

#endif
