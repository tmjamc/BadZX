#include "machine_state.h"

#include <stdlib.h>
#include <string.h>
#include "memory.h"
#include "beeper.h"
#include "dac.h"
#include "rzx.h"
#include "settings.h"
#include "models.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define INVES_UNDER_ROM_PAGE 3
#define INVES_UNDER_ROM_BANK 3 // Of the snapshot, after the 48K

static void set_what_snapshot_lacks(const Machine_State* state)
{
    if (Model_current->id == MODEL_INVES_SPECTRUM_PLUS_ID)
    {
        // The writes to the ROM go to it
        for (int i = 0; i < SNAPSHOT_BANK_SIZE; i++)
        {
            Memory_write((uint16_t)i, state->snapshot->ram[INVES_UNDER_ROM_BANK * SNAPSHOT_BANK_SIZE + i]);
        }
    }

    // The Beta disk may have been turned off since then
    if (state->snapshot->trdos_paged && Settings_current.devices.beta_disk)
    {
        Memory_set_beta_disk_rom(true);
    }

    DivMMC_set_state(state->divmmc);

    Z80_set_internal_state(&state->z80);
    ULA_set_internal_state(&state->ula);
    AY_set_state(&state->ay);
    DAC_sample = state->dac_sample;
    ZX_printer_set_state(&state->printer);
}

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

    state->snapshot->model = Model_current;
    if (Model_current->id == MODEL_INVES_SPECTRUM_PLUS_ID)
    {
        memcpy(state->snapshot->ram + INVES_UNDER_ROM_BANK * SNAPSHOT_BANK_SIZE, Memory_get_ram_page(INVES_UNDER_ROM_PAGE), SNAPSHOT_BANK_SIZE);
    }

    state->z80 = Z80_get_internal_state();
    ULA_get_internal_state(&state->ula);
    AY_get_state(&state->ay);
    state->dac_sample = DAC_sample;
    ZX_printer_get_state(&state->printer);
    state->divmmc = Rzx_playing ? NULL : DivMMC_get_state();
    return state;
}

void Machine_state_apply(const Machine_State* state)
{
    if (state->snapshot->model == Model_current)
    {
        Snapshot_z80_restore(state->snapshot);
    }
    else
    {
        Snapshot_z80_apply(state->snapshot);
    }

    set_what_snapshot_lacks(state);
    Beeper_init(); // It measures from the clock, which has changed
}

void Machine_state_return(const Machine_State* state)
{
    Snapshot_z80_return(state->snapshot);
    set_what_snapshot_lacks(state);
}

void Machine_state_free(Machine_State* state)
{
    if (state != NULL)
    {
        Snapshot_z80_free(state->snapshot);
        free(state->divmmc);
        free(state);
    }
}
