#ifndef WIN_APP_H
#define WIN_APP_H

#include <stdbool.h>
#include <stddef.h>
#include "compiler.h"

typedef struct GLFWwindow GLFWwindow;

// With the frame of the window, at 100 %
#define MAIN_WINDOW_DEFAULT_WIDTH  1074
#define MAIN_WINDOW_DEFAULT_HEIGHT  856
#define MAIN_WINDOW_MIN_WIDTH       721
#define MAIN_WINDOW_MIN_HEIGHT      584

#define WINAPP_REFRESH_RATES_MAX     16

// Only for the main thread, except their OpenGL contexts, which the emulation thread uses
extern GLFWwindow* WinApp_main_window;
extern GLFWwindow* WinApp_ui_window;
extern bool WinApp_cursor_outside_client;

// The scale of the monitor of each window (1 at 100 %), and the size of the client area of the detached UI. Written by the main thread
extern float WinApp_main_window_scale;
extern float WinApp_ui_window_scale;
extern int WinApp_ui_window_width;
extern int WinApp_ui_window_height;

// The ones of the primary monitor that suit the 50 frames per second of the emulation. None if it already has one of them. They don't
// change after the start
extern int WinApp_refresh_rates[WINAPP_REFRESH_RATES_MAX];
extern int WinApp_refresh_rate_count;

int WinApp_main(int argument_count, char** arguments);

// These can be called from any thread: the main thread does them later
void WinApp_close(void);
void WinApp_update_full_screen(void); // As in Settings_current
void WinApp_toggle_detach_ui(void);
void WinApp_update_ui_scale(void); // As in Settings_current
void WinApp_set_refresh_rate(int refresh_rate, bool change_back); // Back to the previous one at the end
void WinApp_copy_text(const char* text, size_t length); // To the clipboard
void WinApp_paste_text(void); // It arrives with UI_process_input_paste, if the clipboard has any text

// Shows a message box with an error. Always returns false, so a failed initialization can end with return WinApp_show_error(...).
// For errors after which the application can't go on: they end it. The others use UI_window_error_show.
bool WinApp_show_error(const char* message);

#endif
