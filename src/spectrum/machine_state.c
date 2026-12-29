#include "machine_state.h"

#include <stdlib.h>
#include "memory.h"
#include "beeper.h"
#include "dac.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

Machine_State* Machine_state_capture(void)
{
    Machine_State* state = calloc(1, sizeof(Machine_State));
    if (state == NULL)
    {
        return NULL;
    }

    state->snapshot = Snapshot_z80_capture();
    if (state->snapshot == NULL)
    {
        free(state);
        return NULL;
    }

    state->z80 = Z80_get_internal_state();
    ULA_get_internal_state(&state->ula);
    AY_get_state(&state->ay);
    state->dac_sample = DAC_sample;
    return state;
}

void Machine_state_apply(const Machine_State* state)
{
    Snapshot_z80_apply(state->snapshot);

    // The Beta disk may have been turned off since then
    if (state->snapshot->trdos_paged && Settings_current.devices.beta_disk)
    {
        Memory_set_beta_disk_rom(true);
    }

    Z80_set_internal_state(&state->z80);
    ULA_set_internal_state(&state->ula);
    Beeper_init(); // It measures from the clock, which has changed
    AY_set_state(&state->ay);
    DAC_sample = state->dac_sample;
}

void Machine_state_free(Machine_State* state)
{
    if (state != NULL)
    {
        Snapshot_z80_free(state->snapshot);
        free(state);
    }
}
