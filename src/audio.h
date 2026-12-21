#ifndef AUDIO_H
#define AUDIO_H

#include <stdint.h>
#include <stdbool.h>

#define AY_MAX_AMPLITUDE     7000
#define BEEPER_MAX_AMPLITUDE 7000
#define TAPE_MAX_AMPLITUDE   4000

#define AUDIO_WAVE_SIZE      9000

typedef enum
{
    AUDIO_WAVE_BEEPER,
    AUDIO_WAVE_AY_A,
    AUDIO_WAVE_AY_B,
    AUDIO_WAVE_AY_C,
    AUDIO_WAVE_TAPE,
    AUDIO_WAVE_COUNT
} Audio_Wave;

// Samples of each source in the last emulated frame, with the volume applied. Only for the emulation thread (UI included).
extern int16_t Audio_waves[AUDIO_WAVE_COUNT][AUDIO_WAVE_SIZE];
extern int Audio_wave_sample_count;

bool Audio_init(void);
void Audio_clean_up(void);
void Audio_set_paused(bool paused);
bool Audio_take_next_frame_request(void);
void Audio_start_frame(void);
void Audio_tact(void);
void Audio_end_frame(void);
void Audio_clear_buffers(void);

#endif
