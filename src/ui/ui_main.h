#ifndef UI_MAIN_H
#define UI_MAIN_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <math.h>
#include "compiler.h"
#include "ui_window.h"
#include "ui_edit.h"
#include "keyboard.h"
#include "shortcuts.h"

extern bool UI_key_pressed[KEYBOARD_KEY_COUNT];
extern int UI_key_modifiers; // SHORTCUTS_SHIFT..., of the key of on_key
extern bool UI_mouse_button_pressed[3];
extern int UI_mouse_x;
extern int UI_mouse_y;
extern bool UI_mouse_cursor_hidden;
extern bool UI_dbl_click;
extern int UI_modal_count;
extern float UI_visibility_factor;
extern UI_Window* UI_window_under_mouse;
extern float UI_viewport_width;    // In the units of the UI, one pixel at 100 %
extern float UI_viewport_height;
extern float UI_scale;             // Pixels of each unit: 1 at 100 %, never less
extern int UI_framebuffer_width;   // In pixels
extern int UI_framebuffer_height;
extern void(*UI_hover_action)(void);
extern void(*UI_hover_wheel)(int16_t delta_x, int16_t delta_y);
extern void* UI_hover_sender;
extern const char* UI_tooltip;
extern UI_Edit* UI_active_editor;

extern bool UI_initialized;

void UI_init(void);
void UI_clean_up(void);
void UI_render(void);
void UI_process_input_character(uint32_t c, bool pressed);
void UI_process_input_keyboard(uint8_t key, bool pressed, bool repeat);
void UI_process_input_shortcut(uint8_t key); // As CONTROL + the key, without the Spectrum receiving it
void UI_process_input_full_screen(void); // From the menu of macOS
bool UI_is_shortcut_held(Shortcuts_Action action);
void UI_process_input_mouse_button(uint8_t button, bool pressed);
void UI_process_input_mouse_dbl_click(void);
void UI_process_input_mouse_position(int x, int y);
void UI_process_input_mouse_wheel(int16_t delta_x, int16_t delta_y);
// While the mouse is captured (App_capture_mouse), it's the one of the Spectrum
void UI_process_input_spectrum_mouse_move(int delta_x, int delta_y); // In pixels of the window
void UI_process_input_spectrum_mouse_button(uint8_t button, bool pressed);
void UI_process_input_spectrum_mouse_wheel(int16_t delta);
void UI_process_input_screen_click(uint8_t button); // In the main window, with the UI detached
void UI_process_input_mouse_leave(void);
void UI_process_input_mouse_enter(void);
void UI_process_input_paste(const char* text);
void UI_process_input_open_file(const char* path); // Dropped on a window or given in the command line. Also before UI_init
void UI_forget_mouse_position(void);
void UI_window_open(UI_Window* window);
void UI_window_close(UI_Window* window, bool force);
int UI_window_find_index(const UI_Window* window);
float UI_get_scale(float monitor_scale); // The one of the settings, or the one of the monitor
void UI_set_viewport(int width, int height, float monitor_scale); // In pixels
void UI_set_scissor(float x, float y, float width, float height);
bool UI_is_mouse_over(const UI_Window* window, float x, float y, float width, float height);
void UI_set_hover(void* sender, void(*action)(void));
void UI_set_hover_wheel(void* sender, void(*wheel)(int16_t delta_x, int16_t delta_y));
void UI_set_hover_action(void(*action)(void));
void UI_set_hover_right_action(void(*action)(void)); // Instead of opening the context menu
int UI_get_key_row(uint8_t key, int row, int row_count, int page_rows);
void UI_set_tooltip(const char* tooltip);
void UI_set_visibility_factor(float visibility_factor);
// Moves the factor of a fade, from 0 to 1 (delta 1) or back (delta -1), and sets delta to 0 at the end
void UI_update_fade(float* factor, float* delta, int64_t ticks, float fade_ticks);
void UI_editor_click(void);

// From units to the nearest whole pixel, so the edges are sharp. At 100 % the value doesn't change
static inline float UI_to_pixels(float value)
{
    return UI_scale == 1.0f ? value : roundf(value * UI_scale);
}

// The pixels of a length that starts at a position, without gaps to the next one
static inline float UI_length_to_pixels(float start, float length)
{
    return UI_scale == 1.0f ? length : UI_to_pixels(start + length) - UI_to_pixels(start);
}

#endif
