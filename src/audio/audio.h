#ifndef AUDIO_H
#define AUDIO_H

#include <stdint.h>
#include <stdbool.h>

#define AY_MAX_AMPLITUDE     7000
#define BEEPER_MAX_AMPLITUDE 7000
// From its lowest to its highest value, centred at 0: unlike the beeper, samples seldom use the whole range. The sum of all the sources, with two channels
// of an AY on a side, fits in 16 bits
#define DAC_MAX_AMPLITUDE    17500

#define AUDIO_WAVE_SIZE      9000

typedef enum
{
    AUDIO_WAVE_BEEPER,
    AUDIO_WAVE_AY_A,
    AUDIO_WAVE_AY_B,
    AUDIO_WAVE_AY_C,
    AUDIO_WAVE_DAC,
    AUDIO_WAVE_COUNT
} Audio_Wave;

// Samples of each source in the last emulated frame, with the volume applied. Only for the emulation thread (UI included).
extern int16_t Audio_waves[AUDIO_WAVE_COUNT][AUDIO_WAVE_SIZE];
extern int Audio_wave_sample_count;

bool Audio_init(void);
void Audio_clean_up(void);
void Audio_set_paused(bool paused); // Silence, but the requests go on
bool Audio_take_next_frame_request(void); // Returns true once for each frame that the audio device has asked for

// For the frames that follow the pace of the monitor instead of the requests of the audio device. Only for the emulation thread
void Audio_set_queue_enabled(bool enabled);
bool Audio_is_queue_full(void); // The next frame can wait

void Audio_start_frame(void); // Before the first Audio_tact of a frame
void Audio_tact(void); // Called every 16 T-states: a sample of all the sources. It also moves the tape
void Audio_end_frame(void); // Makes the sound of the frame for the audio device, or for the queue
void Audio_clear_buffers(void); // So that nothing of the machine before is heard

#endif
