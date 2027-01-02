#ifndef MAIN_INTERNAL_H
#define MAIN_INTERNAL_H

// Shared by main.c (the emulation thread) and main_rzx.c (the RZX recordings and the rewind, for the player). Most are steps of the loop of the thread

#include <stdbool.h>
#include "rzx.h"

void Main_set_rzx_name(const char* file_name); // The one shown in the RZX manager, and the path of the file
void Main_start_rzx_playback(Rzx_Recording* recording); // Instead of what was running

// Once in each turn of the loop, also while paused. Only Main_update_rzx_end needs an emulated frame
void Main_update_rewind(void); // The key of the rewind, and going on from there
void Main_update_rzx_seek(void); // A piece of the way to the point chosen in the RZX manager
void Main_update_rzx_key_wait(void); // Starts recording when the player presses a key
void Main_update_rzx_end(void); // After each one: pauses at the end of a playback
void Main_notify_rzx_playback(void); // Shows when it starts or ends, and why
void Main_notify_rzx_recording(void); // The same
void Main_update_rzx_autosave(bool paused); // Each minute

#endif
