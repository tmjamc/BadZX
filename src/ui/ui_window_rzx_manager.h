#ifndef UI_WINDOW_RZX_MANAGER_H
#define UI_WINDOW_RZX_MANAGER_H

#include "ui_window.h"
#include "shortcuts.h"

extern UI_Window UI_window_rzx_manager;

void UI_window_rzx_manager_open(void);
void UI_window_rzx_manager_show(void); // Opens it if it's closed, or shows it again if it was hidden, unless there is a modal window
void UI_window_rzx_manager_run(Shortcuts_Action action); // The same as its button, also with the window closed
bool UI_window_rzx_manager_arrow_key(bool forward); // Moves one picture if it's open and the emulation is paused. Returns true if the key was used
void UI_window_rzx_manager_clean_up(void);

#endif
