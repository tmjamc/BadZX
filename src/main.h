#ifndef MAIN_H
#define MAIN_H

#include <stdbool.h>
#include "paths.h"

extern bool Main_paused;
extern float Main_frame_time;
extern char Main_rzx_name[PATHS_SIZE]; // The last recording played or recorded, without its path. Empty if there is none

bool Main_init(void);
void Main_clean_up(void);
void Main_reset(void);
void Main_load_snapshot(const char* file_name);
void Main_save_snapshot(const char* file_name);
// A snapshot in the only file of the quick save, which it replaces, and back to it. They tell it
void Main_quick_save(void);
void Main_quick_load(void);
// Reads an RZX recording in a job and plays it
void Main_play_rzx(const char* file_name);
// Starts an RZX recording, written to the file when it stops. While a recording plays, goes on recording from that point
void Main_record_rzx(const char* file_name);
// Saves with another name the recording that could not be written
void Main_save_rzx(const char* file_name);
bool Main_start(void);
void Main_stop(void);
void Main_set_paused(bool paused);

#endif
