#ifndef WIN_APP_H
#define WIN_APP_H

#include <stdint.h>
#include <stdbool.h>
#include <windows.h>

#define MAIN_WINDOW_DEFAULT_WIDTH  1074
#define MAIN_WINDOW_DEFAULT_HEIGHT  856
#define MAIN_WINDOW_MIN_WIDTH       721
#define MAIN_WINDOW_MIN_HEIGHT      584

extern HINSTANCE WinApp_instance;
extern HWND WinApp_main_window;
extern HWND WinApp_ui_window;
extern bool WinApp_cursor_outside_client;

int WinApp_main(HINSTANCE instance, HINSTANCE prev_instance, LPSTR cmd_line, int cmd_show);
void WinApp_toggle_detach_ui(void);

// Stores the normal position and size of the main window (not maximized nor full screen) in the settings.
void WinApp_save_main_window_rect(const RECT* rect);

// Shows a message box with an error. Always returns false, so a failed initialization can end with return WinApp_show_error(...).
// For errors after which the application can't go on: they end it. The others use UI_window_error_show.
bool WinApp_show_error(const char* message);

#endif
