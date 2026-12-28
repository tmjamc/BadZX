#ifndef UI_WINDOW_TAPE_MANAGER_H
#define UI_WINDOW_TAPE_MANAGER_H

#include <stdbool.h>
#include "ui_window.h"

extern UI_Window UI_window_tape_manager;

void UI_window_tape_manager_open(void);
void UI_window_tape_manager_clean_up(void);
void UI_window_tape_manager_open_file(const char* file_name);
// A new tape, or the one with the blocks just saved, at a block. Without auto load. Returns false if it can't be read
bool UI_window_tape_manager_insert_saved(const char* file_name, int block_index);
void UI_window_tape_manager_update_blocks(void); // After the setting to expand them changes
bool UI_window_tape_manager_is_converting(void);
bool UI_window_tape_manager_is_waiting(void);
void UI_window_tape_manager_get_block_status(int* index, int* count, const char** description);

#endif
