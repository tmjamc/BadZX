#ifndef TAPE_EAR_TRACKER_H
#define TAPE_EAR_TRACKER_H

#include <stdint.h>
#include <stdbool.h>

#define TAPE_EAR_TRACKER_REGISTERS 12

// The bits of a register that come from the last IN
typedef struct
{
    uint8_t ear;
    uint8_t keys;
} Tape_EarSource;

typedef struct
{
    bool active;
    bool just_read;
    int instruction_count;
    Tape_EarSource sources[TAPE_EAR_TRACKER_REGISTERS];
    Tape_EarSource shadow_sources[TAPE_EAR_TRACKER_REGISTERS];
} Tape_EarTrackerState;

// Follows the EAR bit that an IN instruction reads from port 0xfe, to know if the program checks it
extern bool Tape_ear_tracker_active;

// The ULA has been read by the current instruction
void Tape_ear_tracker_start(void);
void Tape_ear_tracker_stop(void);

// To call before each instruction while it's active. Returns true if the instruction checks the EAR bit alone, without the keys: it stops then
bool Tape_ear_tracker_step(void);

void Tape_ear_tracker_get_state(Tape_EarTrackerState* state);
void Tape_ear_tracker_set_state(const Tape_EarTrackerState* state);

#endif
