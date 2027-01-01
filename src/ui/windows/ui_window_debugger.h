#ifndef UI_WINDOW_DEBUGGER_H
#define UI_WINDOW_DEBUGGER_H

#include <stdbool.h>
#include "ui_window.h"
#include "shortcuts.h"

extern UI_Window UI_window_debugger;

void UI_window_debugger_open(void);
void UI_window_debugger_show(void); // Over the other windows, and also if they were hidden
void UI_window_debugger_run(Shortcuts_Action action); // The same as its button
bool UI_window_debugger_is_open(void);
bool UI_window_debugger_is_stopped(void); // It's open and the emulation is paused
bool UI_window_debugger_has_stopped_frame(void); // Paused by the debugger, which can be in the middle of a frame
bool UI_window_debugger_has_keys(void);   // The keys of the steps are for it. From any thread

#endif
