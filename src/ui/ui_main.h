#ifndef UI_MAIN_H
#define UI_MAIN_H

#include <stdint.h>
#include <stdbool.h>
#include <windows.h>
#include "compiler.h"
#include "ui_window.h"
#include "ui_edit.h"
#include "keyboard.h"

extern bool UI_key_pressed[KEYBOARD_KEY_COUNT];
extern bool UI_mouse_button_pressed[3];
extern int UI_mouse_x;
extern int UI_mouse_y;
extern bool UI_mouse_cursor_hidden;
extern bool UI_dbl_click;
extern int UI_modal_count;
extern float UI_visibility_factor;
extern UI_Window* UI_window_under_mouse;
extern float UI_viewport_width;
extern float UI_viewport_height;
extern void(*UI_hover_action)(void);
extern void(*UI_hover_wheel)(int16_t delta_x, int16_t delta_y);
extern void* UI_hover_sender;
extern void(*UI_key_action)(uint8_t key);
extern void* UI_key_sender;
extern const char* UI_tooltip;
extern UI_Edit* UI_active_editor;

extern bool UI_initialized;

void UI_init(void);
void UI_clean_up(void);
void UI_render(void);
void UI_process_input_character(uint8_t c, bool pressed);
void UI_process_input_keyboard(uint8_t key, bool pressed, bool repeat);
void UI_process_input_mouse_button(uint8_t button, bool pressed);
void UI_process_input_mouse_dbl_click(void);
void UI_process_input_mouse_position(int x, int y);
void UI_process_input_mouse_wheel(int16_t delta_x, int16_t delta_y);
void UI_process_input_mouse_leave(void);
void UI_process_input_mouse_enter(void);
void UI_process_input_paste(const char* text);
void UI_forget_mouse_position(void);
void UI_window_open(UI_Window* window);
void UI_window_close(UI_Window* window, bool force);
int UI_window_find_index(const UI_Window* window);
void UI_set_viewport(int width, int height);
bool UI_is_mouse_over(const UI_Window* window, float x, float y, float width, float height);
void UI_set_hover(void* sender, void(*action)(void));
void UI_set_hover_wheel(void* sender, void(*wheel)(int16_t delta_x, int16_t delta_y));
void UI_set_hover_action(void(*action)(void));
void UI_set_key_action(void* sender, void(*action)(uint8_t key));
int UI_get_key_row(uint8_t key, int row, int row_count, int page_rows);
void UI_set_tooltip(const char* tooltip);
void UI_set_visibility_factor(float visibility_factor);
void UI_editor_click(void);

#endif
