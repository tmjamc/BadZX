#ifndef UI_WINDOW_TAPE_MANAGER_H
#define UI_WINDOW_TAPE_MANAGER_H

#include <stdbool.h>
#include "ui_window.h"

extern UI_Window UI_window_tape_manager;

void UI_window_tape_manager_open(void);
void UI_window_tape_manager_clean_up(void);
void UI_window_tape_manager_open_file(const char* file_name);
bool UI_window_tape_manager_is_converting(void);
bool UI_window_tape_manager_is_waiting(void);
void UI_window_tape_manager_get_block_status(int* index, int* count, const char** description);

#endif
