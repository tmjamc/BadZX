#ifndef UI_WINDOW_RZX_MANAGER_H
#define UI_WINDOW_RZX_MANAGER_H

#include "ui_window.h"

extern UI_Window UI_window_rzx_manager;

void UI_window_rzx_manager_open(void);
void UI_window_rzx_manager_show(void);
void UI_window_rzx_manager_clean_up(void); // Opens it if it's closed, unless there is a modal window

#endif
