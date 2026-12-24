#ifndef UI_WINDOW_REPLACE_FILE_H
#define UI_WINDOW_REPLACE_FILE_H

#include "ui_window.h"

extern UI_Window UI_window_replace_file;

// Asks whether to replace an existing file, in a modal window over the others. on_replace receives a copy of the path, and is
// only called if the user chooses Replace (also with RETURN); Cancel and ESC just close the window.
void UI_window_replace_file_ask(const char* path, void(*on_replace)(const char* path));

#endif
