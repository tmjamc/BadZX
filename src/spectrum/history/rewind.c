#include "rewind.h"

#include <stdlib.h>
#include "compiler.h"
#include "machine_state.h"
#include "ula.h"
#include "beeper.h"
#include "zx_printer.h"
#include "tape_player.h"
#include "tape_saver.h"
#include "wd_1793.h"
#include "u_pd_765_a.h"
#include "rzx.h"
#include "random.h"
#include "pokes.h"
#include "miniz.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// The fastest level: a picture is packed in each step, and the key can be held
#define PACK_FLAGS ((int)TDEFL_GREEDY_PARSING_FLAG | 1)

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

    // Only in the steps
    void* picture; // ULA_Picture, packed
    size_t picture_length;
    bool in_frame;
} State;

uint32_t Rewind_frame_number = 0;
bool Rewind_previewing = false;

static State states[REWIND_STATE_COUNT]; // In a ring
static State present; // Where the machine was before going back
static State run_ahead; // And before the frames of run-ahead
static Beeper_State run_ahead_beeper;
static int first_state = 0;
static int state_count = 0;
static int frames_since_state = 0;
static int restored_index = -1; // -1 when the machine hasn't gone back

static State steps[REWIND_STEP_COUNT]; // In a ring
static int first_step = 0;
static int step_count = 0;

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
    free(state->picture);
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

// After Machine_state_apply or Machine_state_return
static void restore_rest(const State* state)
{
    ULA_replace_clock(state->tacts);
    ZX_printer_sync_clock();
    Tape_player_set_state(&state->tape);
    WD_set_state(state->wd);
    UPD_set_state(state->upd);
    Pokes_set_state(state->pokes);
    Random_set_state(state->random);
    Rewind_frame_number = state->frame_number;
}

static void restore(const State* state)
{
    Machine_state_apply(state->machine);
    restore_rest(state);
    Beeper_init(); // It measures from the clock
}

static State* get_step(int index)
{
    return &steps[(first_step + index) % REWIND_STEP_COUNT];
}

static bool capture_step(State* state)
{
    ULA_Picture* picture = malloc(sizeof(ULA_Picture));
    if (picture == NULL)
    {
        return false;
    }

    ULA_get_picture(picture);
    state->picture = tdefl_compress_mem_to_heap(picture, sizeof(ULA_Picture), &state->picture_length, PACK_FLAGS);
    free(picture);
    return state->picture != NULL && capture(state);
}

// The states that are now in the future
static void forget_later_states(void)
{
    while (state_count > 0 && get_state(state_count - 1)->frame_number > Rewind_frame_number)
    {
        truncate_states(state_count - 1);
    }

    restored_index = min(restored_index, state_count - 1);
    frames_since_state = state_count > 0 ? (int)(Rewind_frame_number - get_state(state_count - 1)->frame_number) : 0;
}

void Rewind_clear(void)
{
    if (Rewind_previewing)
    {
        return; // The states are being used, and nothing has changed
    }

    truncate_states(0);
    Rewind_forget_steps();
    free_state(&present);
    frames_since_state = 0;
    restored_index = -1;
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
    restore(get_state(index));
    restored_index = index < state_count ? index : -1;
}

bool Rewind_start_run_ahead(void)
{
    if (Tape_saver_is_saving || !capture(&run_ahead))
    {
        return false;
    }

    Beeper_get_state(&run_ahead_beeper);
    Rewind_previewing = true;
    return true;
}

void Rewind_end_run_ahead(void)
{
    Machine_state_return(run_ahead.machine);
    restore_rest(&run_ahead);
    Beeper_set_state(&run_ahead_beeper);
    Rewind_previewing = false;
    free_state(&run_ahead);
}

void Rewind_forget_steps(void)
{
    while (step_count > 0)
    {
        free_state(get_step(--step_count));
    }
}

void Rewind_save_step(bool in_frame)
{
    State state = { 0 };
    if (Rzx_playing || Rzx_recording || Tape_saver_is_saving || !capture_step(&state))
    {
        free_state(&state);
        Rewind_forget_steps();
        return;
    }
    state.in_frame = in_frame;

    if (step_count == REWIND_STEP_COUNT)
    {
        free_state(get_step(0));
        first_step = (first_step + 1) % REWIND_STEP_COUNT;
        step_count--;
    }

    *get_step(step_count++) = state;
}

int Rewind_get_step_count(void)
{
    return Rzx_playing || Rzx_recording ? 0 : step_count;
}

bool Rewind_step_back(bool* in_frame)
{
    if (Rewind_get_step_count() == 0)
    {
        return false;
    }

    State* step = get_step(step_count - 1);
    ULA_Picture* picture = malloc(sizeof(ULA_Picture));
    if (picture == NULL || tinfl_decompress_mem_to_mem(picture, sizeof(ULA_Picture), step->picture, step->picture_length, 0) != sizeof(ULA_Picture))
    {
        free(picture);
        return false;
    }

    restore(step);
    ULA_set_picture(picture);
    free(picture);
    *in_frame = step->in_frame;

    free_state(step);
    step_count--;
    forget_later_states();
    return true;
}
