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

void WinApp_toggle_detach_ui(void);

#endif