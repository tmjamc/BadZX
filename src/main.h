#ifndef MAIN_H
#define MAIN_H

#include <stdbool.h>

extern bool Main_paused;
extern float Main_frame_time;
extern volatile bool Main_frame_audio_sync_active;

bool Main_init(void);
void Main_clean_up(void);
void Main_reset(void);
void Main_load_snapshot(const char* file_name);
void Main_save_snapshot(const char* file_name);
bool Main_start(void);
void Main_stop(void);
void Main_set_paused(bool paused);

#endif
