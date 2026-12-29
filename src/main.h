#ifndef MAIN_H
#define MAIN_H

#include <stdint.h>
#include <stdbool.h>
#include "paths.h"

extern bool Main_paused;
extern float Main_frame_time;
extern char Main_rzx_name[PATHS_SIZE]; // The last recording played or recorded, without its path. Empty if there is none
extern char Main_rzx_path[PATHS_SIZE];

bool Main_init(void);
void Main_clean_up(void);
void Main_reset(void);
void Main_load_snapshot(const char* file_name);
void Main_save_snapshot(const char* file_name);
// A snapshot in the only file of the quick save, which it replaces, and back to it. They tell it
void Main_quick_save(void);
void Main_quick_load(void);
// Goes back in the last minute, one step each time and also while its key is held. It stays paused there until a key of the game is pressed.
// The index is the one of rewind.h, where Rewind_count() is the moment before going back
void Main_rewind(void);
void Main_rewind_to(int index);
void Main_cancel_rewind(void); // Back to where it was
extern bool Main_rewinding;
extern bool Main_rewind_held;
extern int Main_rewind_index;
// The moments it can go to, the oldest one first. The one with this number is where it was
int Main_rewind_count(void);
float Main_rewind_seconds(int index); // How long before it is
const uint8_t* Main_get_rewind_screen(int index);
bool Main_rewind_records(void); // It's going back in the recording in progress
bool Main_rewind_plays(void);   // In the one that plays
// Reads an RZX recording in a job and plays it
void Main_play_rzx(const char* file_name);
// Starts an RZX recording, written to the file when it stops. While a recording plays, goes on recording from that point
// While a recording plays, it goes on from there. If it's paused, when a key is pressed. NULL: in the file of the one that is being reviewed
void Main_record_rzx(const char* file_name);
extern bool Main_rzx_waiting_key;
// Writes the recording, which stays open to review it, or closes it if it has nothing to write
void Main_stop_rzx(void);
void Main_undo_rzx_cut(void);
// Saves with another name the recording that could not be written
void Main_save_rzx(const char* file_name);
// Writes a small copy of the recording that plays, without bookmarks
void Main_finish_rzx(const char* file_name);
// Pauses the playback at a frame, back or forward. A recording in progress stops, to review it. It takes a while if that part hasn't been played: Main_rzx_seeking until then
void Main_seek_rzx(uint32_t frame);
void Main_go_to_rzx_bookmark(int index);
void Main_cancel_rzx_seek(void);
extern bool Main_rzx_seeking;
extern uint32_t Main_rzx_seek_target;
extern float Main_rzx_seek_progress; // From 0 to 1
bool Main_start(void);
void Main_stop(void);
void Main_set_paused(bool paused);

#endif
