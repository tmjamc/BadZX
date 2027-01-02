#ifndef APP_H
#define APP_H

#include <stdbool.h>
#include <stddef.h>
#include "compiler.h"

// With the frame of the window, at 100 %
#define MAIN_WINDOW_DEFAULT_WIDTH  1074
#define MAIN_WINDOW_DEFAULT_HEIGHT  856
#define MAIN_WINDOW_MIN_WIDTH       721
#define MAIN_WINDOW_MIN_HEIGHT      584

#define APP_REFRESH_RATES_MAX     16

typedef struct GLFWwindow GLFWwindow;

// Only for the main thread, except their OpenGL contexts, which the emulation thread uses
extern GLFWwindow* App_main_window;
extern GLFWwindow* App_ui_window;
extern bool App_cursor_outside_client;

// The scale of the monitor of each window (1 at 100 %), and the size of the client area of the detached UI. Written by the main thread
extern float App_main_window_scale;
extern float App_ui_window_scale;
extern int App_ui_window_width;
extern int App_ui_window_height;

// The ones of the primary monitor that suit the 50 frames per second of the emulation. None if it already has one of them. They don't
// change after the start
extern int App_refresh_rates[APP_REFRESH_RATES_MAX];
extern int App_refresh_rate_count;

int App_main(int argument_count, char** arguments);

// These can be called from any thread: the main thread does them later
void App_close(void); // Without asking
void App_set_ask_before_close(bool ask); // Whether closing the main window has to be asked by the emulation thread
bool App_take_close_question(void); // True once, when the user has closed the window and it has to be asked
void App_update_full_screen(void); // As in Settings_current
void App_toggle_detach_ui(void);
// The movements and the buttons are for the mouse of the Spectrum. It can end by itself, if the window loses the focus
void App_capture_mouse(bool capture);
bool App_is_mouse_captured(void);
void App_update_ui_scale(void); // As in Settings_current
void App_set_refresh_rate(int refresh_rate, bool change_back); // Back to the previous one at the end
void App_copy_text(const char* text, size_t length); // To the clipboard
void App_paste_text(void); // It arrives with UI_process_input_paste, if the clipboard has any text

// Shows a message box with an error. Always returns false, so a failed initialization can end with return App_show_error(...).
// For errors after which the application can't go on: they end it. The others use UI_window_error_show.
bool App_show_error(const char* message);

#endif
