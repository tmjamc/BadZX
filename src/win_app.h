#ifndef WIN_APP_H
#define WIN_APP_H

#include <stdbool.h>
#include <stddef.h>
#include "compiler.h"

typedef struct GLFWwindow GLFWwindow;

// With the frame of the window
#define MAIN_WINDOW_DEFAULT_WIDTH  1074
#define MAIN_WINDOW_DEFAULT_HEIGHT  856
#define MAIN_WINDOW_MIN_WIDTH       721
#define MAIN_WINDOW_MIN_HEIGHT      584

// Only for the main thread, except their OpenGL contexts, which the emulation thread uses
extern GLFWwindow* WinApp_main_window;
extern GLFWwindow* WinApp_ui_window;
extern bool WinApp_cursor_outside_client;

int WinApp_main(void);

// These can be called from any thread: the main thread does them later
void WinApp_close(void);
void WinApp_update_full_screen(void); // As in Settings_current
void WinApp_toggle_detach_ui(void);
void WinApp_copy_text(const char* text, size_t length); // To the clipboard
void WinApp_paste_text(void); // It arrives with UI_process_input_paste, if the clipboard has any text

// Shows a message box with an error. Always returns false, so a failed initialization can end with return WinApp_show_error(...).
// For errors after which the application can't go on: they end it. The others use UI_window_error_show.
bool WinApp_show_error(const char* message);

#endif
