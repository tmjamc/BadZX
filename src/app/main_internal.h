#ifndef MAIN_INTERNAL_H
#define MAIN_INTERNAL_H

// Shared by main.c (the emulation thread) and main_rzx.c (the RZX recordings and the rewind, for the player). Most are steps of the loop of the thread

#include <stdbool.h>
#include "rzx.h"

void Main_set_rzx_name(const char* file_name);
void Main_start_rzx_playback(Rzx_Recording* recording);

void Main_update_rewind(void);
void Main_update_rzx_seek(void);
void Main_update_rzx_key_wait(void);
void Main_update_rzx_end(void);
void Main_notify_rzx_playback(void);
void Main_notify_rzx_recording(void);
void Main_update_rzx_autosave(bool paused);

#endif
