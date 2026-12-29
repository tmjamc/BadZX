#ifndef MACHINE_STATE_H
#define MACHINE_STATE_H

#include <stdint.h>
#include <stdbool.h>
#include "snapshot.h"
#include "z80.h"
#include "ula.h"
#include "ay_3_8912.h"

// The exact state of the machine at any instruction, only in memory: a snapshot and what its formats can't hold. Without the tape and the
// disk drives: applying it stops the tape and resets the controllers, as a snapshot does. Not for the Inves nor the custom models yet:
// the snapshot turns them into the 48K and their base.
typedef struct
{
    Snapshot_Z80* snapshot;
    Z80_InternalState z80;
    ULA_InternalState ula;
    AY_State ay;
    int16_t dac_sample;
} Machine_State;

// NULL without memory
Machine_State* Machine_state_capture(void);
void Machine_state_apply(const Machine_State* state);
void Machine_state_free(Machine_State* state);

#endif
