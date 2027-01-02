#ifndef REWIND_H
#define REWIND_H

#include <stdint.h>
#include <stdbool.h>

// The states of the last minute, in memory, to go back to any of them, with the tape and the disk controllers. A reset doesn't forget them, but
// changing the model or loading something does (Model_set), also inserting or ejecting a disk, and what is written to one, which can't be undone.
// There are none while an RZX plays or is being recorded, nor while a block is saved to a tape

#define REWIND_STATE_FRAMES 25 // Between two of them
#define REWIND_STATE_COUNT  120
#define REWIND_STEP_COUNT   200 // Of the debugger

extern uint32_t Rewind_frame_number; // Of the last frame emulated. It goes back with the states
extern bool Rewind_previewing; // A few frames run only to be drawn: they aren't heard, and nothing is written to a disk or a tape

// After each frame. If the machine went back, what was after that point is forgotten here
void Rewind_frame(void);
void Rewind_clear(void);

int Rewind_count(void); // From the oldest one, 0
uint32_t Rewind_get_frame_number(int index);
// Leaves the machine, the tape and the disk controllers as they were. The states are kept until the next Rewind_frame
void Rewind_restore(int index);
const uint8_t* Rewind_get_screen(int index); // Its screen memory

// Where the machine is now, to come back after going to the others: it's the one that follows the last, Rewind_count(). False without memory or
// while the Spectrum saves to a tape. Rewind_clear also forgets it
bool Rewind_save_present(void);
bool Rewind_has_present(void);
void Rewind_forget_present(void);

// Around the frames of run-ahead, which leave no trace: the machine goes back to where it was, exactly. False without memory or while the
// Spectrum saves to a tape
bool Rewind_start_run_ahead(void);
void Rewind_end_run_ahead(void);

// The steps of the debugger: the machine before each order, at any instruction, with its picture. Going back takes out the last one. They follow
// the same rules as the states above, and saving to a tape also forgets them, so that going back never undoes more than one order
void Rewind_save_step(bool in_frame); // In the middle of a frame (spectrum.c)
bool Rewind_step_back(bool* in_frame); // False if there is none
int Rewind_get_step_count(void);
void Rewind_forget_steps(void);

#endif
