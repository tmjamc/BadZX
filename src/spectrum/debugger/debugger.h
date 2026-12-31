#ifndef DEBUGGER_H
#define DEBUGGER_H

#include <stdint.h>
#include <stdbool.h>

// When the machine has to stop: at any instruction, also in the middle of a frame. The orders can be given at any time, and they count from
// the next instruction that the CPU runs. Spectrum_emulate_frame asks before each one, but only while there is a reason to stop

extern bool Debugger_active;  // There is a reason to stop, or it's stopped
extern bool Debugger_stopped;

void Debugger_stop(void);     // At the next instruction
void Debugger_continue(void); // Without stopping again
void Debugger_step_into(void); // One instruction, or the interrupt if it comes before. A HALT ends when its interrupt is taken
void Debugger_step_over(void); // As one instruction: a CALL or RST with its routine, a block instruction, a HALT, and the interrupts that come meanwhile
void Debugger_step_out(void);  // Until the current routine returns
void Debugger_run_to(uint16_t address);

// Before each instruction. Returns true if the machine must stop there
bool Debugger_check(void);

#endif
