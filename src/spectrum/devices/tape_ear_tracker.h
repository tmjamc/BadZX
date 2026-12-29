#ifndef TAPE_EAR_TRACKER_H
#define TAPE_EAR_TRACKER_H

#include <stdbool.h>

// Follows the EAR bit that an IN instruction reads from port 0xfe, to know if the program checks it
extern bool Tape_ear_tracker_active;

// The ULA has been read by the current instruction
void Tape_ear_tracker_start(void);
void Tape_ear_tracker_stop(void);

// To call before each instruction while it's active. Returns true if the instruction checks the EAR bit alone, without the keys: it stops then
bool Tape_ear_tracker_step(void);

#endif
