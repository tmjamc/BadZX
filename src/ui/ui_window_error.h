#ifndef UI_WINDOW_ERROR_H
#define UI_WINDOW_ERROR_H

#include "ui_window.h"

extern UI_Window UI_window_error;

// Shows an error that doesn't stop the emulation. Once the UI is initialized it's a modal window (call it from the emulation
// thread), before that a message box. Errors that arrive while the window is open are added to it.
void UI_window_error_show(const char* message);

#endif
