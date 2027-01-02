#ifndef MACHINE_STATE_H
#define MACHINE_STATE_H

#include <stdint.h>
#include <stdbool.h>
#include "snapshot.h"
#include "z80.h"
#include "ula.h"
#include "ay_3_8912.h"
#include "divmmc.h"
#include "zx_printer.h"

// The exact state of the machine at any instruction, only in memory: a snapshot and what its formats can't hold. Without the tape and the
// disk drives: applying it stops the tape and resets the controllers, as a snapshot does. The snapshot has the current model, also the Inves and
// the custom ones, that the files can't have; a custom model can't be applied after changing to another one.
typedef struct
{
    Snapshot_Z80* snapshot;
    Z80_InternalState z80;
    ULA_InternalState ula;
    AY_State ay;
    int16_t dac_sample;
    ZX_PrinterState printer;
    DivMMC_State* divmmc; // NULL without it
} Machine_State;

// NULL without memory
Machine_State* Machine_state_capture(void);
void Machine_state_apply(const Machine_State* state);
// The same machine, which has only run a few frames since then: nothing starts again, so it's faster, and the tape, the disk controllers, the
// sound and the keys being typed stay as they are
void Machine_state_return(const Machine_State* state);
void Machine_state_free(Machine_State* state);

#endif
