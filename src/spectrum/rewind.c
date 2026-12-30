#include "rewind.h"

#include <stdlib.h>
#include "machine_state.h"
#include "ula.h"
#include "beeper.h"
#include "tape_player.h"
#include "tape_saver.h"
#include "wd_1793.h"
#include "u_pd_765_a.h"
#include "rzx.h"
#include "random.h"
#include "pokes.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

typedef struct
{
    uint32_t frame_number;
    Machine_State* machine;
    int64_t tacts; // ULA_tacts: the disk controllers and the tape measure from it
    uint32_t random; // The disk of the +3 turns with it
    Tape_PlayerState tape;
    void* wd;
    void* upd;
    void* pokes; // Which trainers were on
} State;

uint32_t Rewind_frame_number = 0;
bool Rewind_previewing = false;

static State states[REWIND_STATE_COUNT]; // In a ring
static State present; // Where the machine was before going back
static int first_state = 0;
static int state_count = 0;
static int frames_since_state = 0;
static int restored_index = -1; // -1 when the machine hasn't gone back

static State* get_state(int index)
{
    return index == state_count ? &present : &states[(first_state + index) % REWIND_STATE_COUNT];
}

static void free_state(State* state)
{
    Machine_state_free(state->machine);
    free(state->wd);
    free(state->upd);
    free(state->pokes);
    *state = (State){ 0 };
}

static void truncate_states(int count)
{
    while (state_count > count)
    {
        free_state(get_state(state_count - 1));
        state_count--;
    }
}

void Rewind_clear(void)
{
    if (Rewind_previewing)
    {
        return; // The states are being used, and nothing has changed
    }

    truncate_states(0);
    free_state(&present);
    frames_since_state = 0;
    restored_index = -1;
}

static bool capture(State* state)
{
    state->machine = Machine_state_capture();
    if (state->machine == NULL)
    {
        return false;
    }

    state->frame_number = Rewind_frame_number;
    state->tacts = ULA_tacts;
    state->random = Random_get_state();
    Tape_player_get_state(&state->tape);
    state->wd = WD_get_state();
    state->upd = UPD_get_state();
    state->pokes = Pokes_get_state();
    return true;
}

static void add_state(void)
{
    State state = { 0 };
    if (!capture(&state))
    {
        return;
    }

    if (state_count == REWIND_STATE_COUNT)
    {
        free_state(&states[first_state]);
        first_state = (first_state + 1) % REWIND_STATE_COUNT;
        state_count--;
    }

    state_count++;
    *get_state(state_count - 1) = state;
    frames_since_state = 0;
}

void Rewind_frame(void)
{
    if (Rzx_playing || Rzx_recording)
    {
        Rewind_clear();
        return;
    }

    if (restored_index >= 0)
    {
        truncate_states(restored_index + 1);
        restored_index = -1;
        frames_since_state = 0;
    }

    Rewind_frame_number++;
    if (++frames_since_state >= REWIND_STATE_FRAMES && !Tape_saver_is_saving)
    {
        add_state();
    }
}

int Rewind_count(void)
{
    return state_count;
}

uint32_t Rewind_get_frame_number(int index)
{
    return get_state(index)->frame_number;
}

const uint8_t* Rewind_get_screen(int index)
{
    return Snapshot_get_screen(get_state(index)->machine->snapshot);
}

bool Rewind_save_present(void)
{
    Rewind_forget_present();
    return !Tape_saver_is_saving && capture(&present);
}

bool Rewind_has_present(void)
{
    return present.machine != NULL;
}

void Rewind_forget_present(void)
{
    free_state(&present);
}

void Rewind_restore(int index)
{
    const State* state = get_state(index);
    Machine_state_apply(state->machine);
    ULA_tacts = state->tacts;
    Beeper_init(); // It measures from the clock
    Tape_player_set_state(&state->tape);
    WD_set_state(state->wd);
    UPD_set_state(state->upd);
    Pokes_set_state(state->pokes);
    Random_set_state(state->random);
    Rewind_frame_number = state->frame_number;
    restored_index = index < state_count ? index : -1;
}
