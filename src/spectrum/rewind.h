#ifndef REWIND_H
#define REWIND_H

#include <stdint.h>
#include <stdbool.h>

// The states of the last minute, in memory, to go back to any of them, with the tape and the disk controllers. A reset doesn't forget them, but
// changing the model or loading something does (Model_set), also inserting or ejecting a disk, and what is written to one, which can't be undone.
// There are none while an RZX plays or is being recorded, nor while a block is saved to a tape

#define REWIND_STATE_FRAMES 25 // Between two of them
#define REWIND_STATE_COUNT  120

extern uint32_t Rewind_frame_number; // Of the last frame emulated. It goes back with the states

// After each frame. If the machine went back, what was after that point is forgotten here
void Rewind_frame(void);
void Rewind_clear(void);

int Rewind_count(void); // From the oldest one, 0
uint32_t Rewind_get_frame_number(int index);
// Leaves the machine, the tape and the disk controllers as they were. The states are kept until the next Rewind_frame
void Rewind_restore(int index);

#endif
