#ifndef AUDIO_H
#define AUDIO_H

#include <stdbool.h>
#include "miniaudio.h"

#define AY_MAX_AMPLITUDE     7000
#define BEEPER_MAX_AMPLITUDE 7000
#define TAPE_MAX_AMPLITUDE   4000

extern ma_device_info* Audio_playback_devices_infos;
extern int Audio_playback_devices_count;

bool Audio_init(void);
void Audio_clean_up(void);
void Audio_set_muted(bool value);
bool Audio_take_next_frame_request(void);
void Audio_start_frame(void);
void Audio_tact(void);
void Audio_end_frame(void);
void Audio_clear_buffers(void);
void Audio_update_playback_devices(void);

#endif
