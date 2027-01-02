#include "beeper.h"

#include <stdbool.h>
#include "audio.h"
#include "ula.h"
#include "models.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define PORT_FE_MIC         0x08
#define PORT_FE_SPEAKER     0x10
#define SAMPLE_TACT_SHIFT   4

int16_t Beeper_sample;

static int64_t sample_start_tact;
static int high_tacts;

static inline bool is_speaker_high(void)
{
    const bool speaker = (ULA_port_data & PORT_FE_SPEAKER) != 0;
    const bool mic = (ULA_port_data & PORT_FE_MIC) != 0;
    return Model_current->id == MODEL_INVES_SPECTRUM_PLUS_ID ? speaker != mic : speaker;
}

void Beeper_init(void)
{
    sample_start_tact = ULA_tacts;
    high_tacts = 0;
    Beeper_sample = 0;
}

void Beeper_update_port(void)
{
    if (is_speaker_high())
    {
        high_tacts += (int)(ULA_tacts - sample_start_tact);
    }

    sample_start_tact = ULA_tacts;
}

void Beeper_update_sample(void)
{
    const int64_t sample_end_tact = ULA_tacts + 1;
    const int high = high_tacts + (is_speaker_high() ? (int)(sample_end_tact - sample_start_tact) : 0);

    Beeper_sample = (int16_t)((high * BEEPER_MAX_AMPLITUDE) >> SAMPLE_TACT_SHIFT);
    high_tacts = 0;
    sample_start_tact = sample_end_tact;
}

void Beeper_get_state(Beeper_State* state)
{
    *state = (Beeper_State){ Beeper_sample, sample_start_tact, high_tacts };
}

void Beeper_set_state(const Beeper_State* state)
{
    Beeper_sample = state->sample;
    sample_start_tact = state->start_tact;
    high_tacts = state->high_tacts;
}
