#ifndef UI_WINDOW_REWIND_H
#define UI_WINDOW_REWIND_H

#include "ui_window.h"

// The strip with the pictures of the last minute. Always open, and hidden unless the emulation has gone back (Main_rewinding)
extern UI_Window UI_window_rewind;

void UI_window_rewind_open(void);
float UI_window_rewind_height(void); // What it takes at the bottom, 0 while it's hidden
void UI_window_rewind_clean_up(void);

#endif
