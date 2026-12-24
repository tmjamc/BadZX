#include "ui_main.h"
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "main.h"
#include "keyboard.h"
#include "ui_actions.h"
#include "ui_rect.h"
#include "ui_text.h"
#include "ui_line.h"
#include "ui_theme.h"
#include "glad/wgl.h"
#include "ui_window_top_menu.h"
#include "ui_window_select_model.h"
#include "ui_window_optimal_refresh_rate.h"
#include "ui_window_error.h"
#include "ui_window_open_file.h"
#include "ui_window_tape_manager.h"
#include "ui_window_disk_manager.h"
#include "ui_window_sound_manager.h"
#include "ui_window_keyboard.h"
#include "ui_window_notification.h"
#include "ui_window_context_menu.h"
#include "win_app.h"
#include "ula.h"
#include "tape.h"
#include "tape_player.h"
#include "audio.h"
#include "ui_scrollbar.h"
#include "settings.h"
#include "display.h"
#include "jobs.h"
#include "game_controller.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define UI_HIDE_WINDOWS_DELAY_TICKS (3 * UI_ticks_per_second.QuadPart)
#define UI_TOOLTIP_DELAY_TICKS      (2 * UI_ticks_per_second.QuadPart)
#define FADE_TICKS                  2000000.0f
#define CLICK_REPEAT_INTERVAL       5
#define INPUT_QUEUE_SIZE            256
#define CLOSING_WINDOWS_MAX         8

typedef enum
{
    INPUT_KEY,
    INPUT_CHAR,
    INPUT_MOUSE_BUTTON,
    INPUT_MOUSE_DBL_CLICK,
    INPUT_MOUSE_POSITION,
    INPUT_MOUSE_WHEEL,
    INPUT_MOUSE_LEAVE,
    INPUT_MOUSE_ENTER,
    INPUT_FORGET_MOUSE_POSITION
} InputType;

typedef struct
{
    InputType type;
    uint8_t code;
    bool pressed;
    bool shift;
    bool ctrl;
    bool alt;
    int x;
    int y;
} InputEvent;

// Render order of the windows: regular ones, then those that stay on top, then the modal ones
typedef enum
{
    RENDER_PASS_REGULAR,
    RENDER_PASS_STAY_ON_TOP,
    RENDER_PASS_MODAL,
    RENDER_PASS_COUNT
} RenderPass;

bool UI_key_pressed[0x100];
bool UI_mouse_button_pressed[3];
int UI_mouse_x;
int UI_mouse_y;
bool UI_mouse_cursor_hidden = false;
bool UI_dbl_click = false;

int UI_modal_count = 0;
bool UI_initialized = false;
float UI_visibility_factor = 0.0f;
UI_Window* UI_window_under_mouse = NULL;
int UI_click_repeat_count = 0;
float UI_viewport_width = 0.0f;
float UI_viewport_height = 0.0f;

void(*UI_hover_action)(void) = NULL;
void(*UI_hover_wheel)(int16_t delta_x, int16_t delta_y) = NULL;
void* UI_hover_sender = NULL;
void(*UI_key_action)(uint8_t key) = NULL;
void* UI_key_sender = NULL;
const char* UI_tooltip = NULL;
UI_Edit* UI_active_editor = NULL;
LARGE_INTEGER UI_ticks_per_second;

static void(*tooltip_action)(void) = NULL;
static void(*last_tooltip_action)(void) = NULL;
static const char* last_tooltip = NULL;
static bool tooltip_shown = false;

static void(*hover_action_repeat)(void) = NULL;

static int window_count = 0;
static UI_Window** window_list = NULL;
static bool rendering_windows = false;
static bool paused_by_modal = false;

static SRWLOCK input_lock = SRWLOCK_INIT;
static InputEvent input_queue[INPUT_QUEUE_SIZE];
static int input_count = 0;

static LARGE_INTEGER last_tick;
static LONGLONG hide_windows_delay_ticks = 0;
static float visibility_factor_delta = 0.0f;

static int initial_dragging_x;
static int initial_dragging_y;
static int dragging_x;
static int dragging_y;
static bool mouse_hovering_resizing;
static UI_Window* dragging_window = NULL;
static UI_Window* resizing_window = NULL;
// Windows closed while rendering (a button can close its window and the one under it), closed after it
static UI_Window* closing_windows[CLOSING_WINDOWS_MAX];
static int closing_window_count = 0;
#ifdef NDEBUG
static bool show_debug = false;
#else
static bool show_debug = true;
#endif

static RenderPass get_render_pass(const UI_Window* window)
{
    if (window->flags & UI_WINDOW_MODAL)
    {
        return RENDER_PASS_MODAL;
    }

    return window->flags & UI_WINDOW_STAY_ON_TOP ? RENDER_PASS_STAY_ON_TOP : RENDER_PASS_REGULAR;
}

static void update_window_under_mouse(void)
{
    UI_window_under_mouse = NULL;
    mouse_hovering_resizing = false;

    for (int i = UI_modal_count ? window_count - 1 : 0; i < window_count; i++)
    {
        UI_Window* window = window_list[i];
        if (UI_mouse_x > window->x && UI_mouse_x < window->x + window->width && UI_mouse_y > window->y && UI_mouse_y < window->y + window->height)
        {
            UI_window_under_mouse = window;
        }
    }

    if (UI_window_under_mouse != NULL && ~UI_window_under_mouse->flags & UI_WINDOW_FIXED_SIZE && UI_mouse_x > UI_window_under_mouse->x + UI_window_under_mouse->width - 16.0f && UI_mouse_y > UI_window_under_mouse->y + UI_window_under_mouse->height - 16.0f)
    {
        mouse_hovering_resizing = true;
    }
}

static void bring_window_to_front(int window_index)
{
    const int latest_window_index = window_count - 1;
    if (window_index == latest_window_index)
    {
        return;
    }

    UI_Window* window = window_list[window_index];
    for (int i = window_index; i < latest_window_index; i++)
    {
        window_list[i] = window_list[i + 1];
    }
    window_list[latest_window_index] = window;
}

static void add_input(InputEvent event)
{
    AcquireSRWLockExclusive(&input_lock);

    if (event.type == INPUT_MOUSE_POSITION && input_count > 0 && input_queue[input_count - 1].type == INPUT_MOUSE_POSITION)
    {
        input_queue[input_count - 1] = event;
    }
    else if (input_count < INPUT_QUEUE_SIZE)
    {
        input_queue[input_count++] = event;
    }

    ReleaseSRWLockExclusive(&input_lock);
}

static void accept_modal_window(void)
{
    const UI_Window* window = window_list[window_count - 1];
    if (window->flags & UI_WINDOW_MODAL && window->on_accept != NULL)
    {
        window->on_accept();
    }
}

static void process_keyboard(uint8_t key, bool pressed, bool shift, bool ctrl, bool alt)
{
    (void)shift;
    (void)ctrl;
    (void)alt;

    if (pressed && key == VK_ESCAPE)
    {
        if (UI_modal_count)
        {
            UI_window_close(NULL, true);
        }
        // else
        // {
        //     Main_set_paused(!Main_paused);
        //     if (Main_paused)
        //     {
        //         UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, UI_TEXT_ICON_PAUSE " The emulation is paused.\n" UI_TEXT_DIM UI_TEXT_FONT_SMALL "Press ESC again or click in the spectrum screen to resume.\nYou can also click " UI_TEXT_ICON_PLAY UI_TEXT_FONT_SMALL " in the top bar menu.");
        //     }
        // }
        return;
    }

    if (pressed && key == VK_F11)
    {
        UI_action_toggle_full_screen();
        return;
    }

    if (pressed && key == VK_F12)
    {
        show_debug = !show_debug;
        return;
    }

    if (pressed && key == VK_F2)
    {
        UI_action_save_media();
        return;
    }

    if (pressed && key == VK_F3)
    {
        UI_action_open_media();
        return;
    }

    if (pressed && key == VK_F5)
    {
        UI_action_reset();
        return;
    }

    if (pressed && key == VK_F8)
    {
        UI_action_tape_manager();
        return;
    }

    if (pressed && key == VK_F9)
    {
        UI_action_select_model();
        return;
    }

    // Without a modal window the keys are for the Spectrum
    if (!pressed || !UI_modal_count)
    {
        return;
    }

    if (UI_key_action != NULL)
    {
        UI_key_action(key);
    }

    const UI_Window* window = window_list[window_count - 1];
    if (window->flags & UI_WINDOW_MODAL && window->on_key != NULL)
    {
        window->on_key(key);
    }
}

static void process_mouse_button(uint8_t button, bool pressed)
{
    UI_mouse_button_pressed[button] = pressed;

    hide_windows_delay_ticks = UI_HIDE_WINDOWS_DELAY_TICKS;

    dragging_window = NULL;
    resizing_window = NULL;

    if (button == 1 && pressed)
    {
        UI_window_context_menu_open();
    }

    if (button != 0)
    {
        return;
    }

    UI_click_repeat_count = 0;
    hover_action_repeat = NULL;

    update_window_under_mouse();

    if (!pressed)
    {
        return;
    }

    UI_active_editor = NULL;

    if (UI_window_under_mouse == NULL)
    {
        if (UI_modal_count)
        {
            UI_window_close(NULL, false);

            if (!UI_modal_count && paused_by_modal && Main_paused)
            {
                Main_set_paused(false);
            }
        }

        return;
    }

    const int window_index = UI_window_find_index(UI_window_under_mouse);
    if (window_index >= 0)
    {
        bring_window_to_front(window_index);
    }

    if (UI_hover_action == NULL)
    {
        if (~UI_window_under_mouse->flags & UI_WINDOW_FIXED_POSITION && UI_mouse_y < UI_window_under_mouse->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT)
        {
            dragging_window = UI_window_under_mouse;
            dragging_x = UI_mouse_x;
            dragging_y = UI_mouse_y;
        }
        else if (mouse_hovering_resizing)
        {
            resizing_window = UI_window_under_mouse;
            initial_dragging_x = (int)UI_window_under_mouse->width;
            initial_dragging_y = (int)UI_window_under_mouse->height;
            dragging_x = UI_mouse_x;
            dragging_y = UI_mouse_y;
        }
    }
    else
    {
        UI_hover_action();
        if (UI_click_repeat_count)
        {
            hover_action_repeat = UI_hover_action;
        }
    }
}

static void process_mouse_position(int x, int y)
{
    if (UI_mouse_x == x && UI_mouse_y == y)
    {
        return;
    }

    UI_mouse_x = x;
    UI_mouse_y = y;

    hide_windows_delay_ticks = UI_HIDE_WINDOWS_DELAY_TICKS;

    if (dragging_window != NULL)
    {
        dragging_window->x += (x - dragging_x);
        dragging_window->y += (y - dragging_y);
        dragging_x = UI_mouse_x;
        dragging_y = UI_mouse_y;
        return;
    }

    if (resizing_window != NULL)
    {
        resizing_window->width = (float)(initial_dragging_x + x - dragging_x);
        if (resizing_window->max_width > 0.0f)
        {
            resizing_window->width = min(resizing_window->width, resizing_window->max_width);
        }
        if (resizing_window->min_width > 0.0f)
        {
            resizing_window->width = max(resizing_window->width, resizing_window->min_width);
        }

        resizing_window->height = (float)(initial_dragging_y + y - dragging_y);
        if (resizing_window->max_height > 0.0f)
        {
            resizing_window->height = min(resizing_window->height, resizing_window->max_height);
        }
        if (resizing_window->min_height > 0.0f)
        {
            resizing_window->height = max(resizing_window->height, resizing_window->min_height);
        }
        return;
    }

    update_window_under_mouse();
}

static void process_input(void)
{
    InputEvent events[INPUT_QUEUE_SIZE];

    AcquireSRWLockExclusive(&input_lock);
    const int count = input_count;
    memcpy(events, input_queue, sizeof(InputEvent) * count);
    input_count = 0;
    ReleaseSRWLockExclusive(&input_lock);

    for (int i = 0; i < count; i++)
    {
        const InputEvent* event = &events[i];
        switch (event->type)
        {
            case INPUT_CHAR:
                if (UI_active_editor != NULL)
                {
                    UI_edit_char_event(UI_active_editor, event->code, event->pressed, event->shift, event->ctrl, event->alt);
                }
                else if (UI_modal_count && event->pressed)
                {
                    const UI_Window* window = window_list[window_count - 1];
                    if (window->flags & UI_WINDOW_MODAL && window->on_char != NULL)
                    {
                        window->on_char((char)event->code);
                    }
                }
                break;

            case INPUT_KEY:
                if (UI_modal_count && event->pressed && event->code == VK_RETURN)
                {
                    accept_modal_window();
                }
                else if (UI_active_editor == NULL || event->code == VK_ESCAPE)
                {
                    process_keyboard(event->code, event->pressed, event->shift, event->ctrl, event->alt);
                }
                else
                {
                    UI_edit_key_event(UI_active_editor, event->code, event->pressed, event->shift, event->ctrl, event->alt);
                }
                break;

            case INPUT_MOUSE_BUTTON:
                process_mouse_button(event->code, event->pressed);
                break;

            case INPUT_MOUSE_DBL_CLICK:
                UI_dbl_click = true;
                process_mouse_button(0, true);
                UI_dbl_click = false;
                break;

            case INPUT_MOUSE_POSITION:
                process_mouse_position(event->x, event->y);
                break;

            case INPUT_MOUSE_WHEEL:
                if (UI_hover_wheel != NULL)
                {
                    UI_hover_wheel((int16_t)event->x, (int16_t)event->y);
                }
                break;

            case INPUT_MOUSE_LEAVE:
                UI_mouse_cursor_hidden = true;
                memset(UI_mouse_button_pressed, 0, sizeof(UI_mouse_button_pressed));
                break;

            case INPUT_MOUSE_ENTER:
                UI_mouse_cursor_hidden = false;
                break;

            case INPUT_FORGET_MOUSE_POSITION:
                UI_mouse_cursor_hidden = true;
                UI_mouse_x = INT16_MIN;
                UI_mouse_y = INT16_MIN;
                break;
        }
    }
}

static void update_tooltip(void)
{
    const bool same_control = UI_tooltip != NULL && last_tooltip != NULL && (tooltip_action != NULL ? tooltip_action == last_tooltip_action : UI_tooltip == last_tooltip);
    if (!same_control)
    {
        tooltip_shown = false;
    }

    if (UI_tooltip != NULL && hide_windows_delay_ticks < UI_TOOLTIP_DELAY_TICKS)
    {
        tooltip_shown = true;
    }

    last_tooltip = UI_tooltip;
    last_tooltip_action = tooltip_action;
}

void UI_init(void)
{
    Jobs_init();

    UI_rect_init();
    UI_text_init();
    UI_line_init();

    UI_window_top_menu_open();
    UI_window_notification_open();

    if (Settings_current.windows.tape_manager.open)
    {
        UI_window_tape_manager_open();
    }

    if (Settings_current.windows.disk_manager.open)
    {
        UI_window_disk_manager_open();
    }

    if (Settings_current.windows.sound_manager.open)
    {
        UI_window_sound_manager_open();
    }

    if (Settings_current.windows.keyboard.open)
    {
        UI_window_keyboard_open();
    }

    UI_window_optimal_refresh_rate_check();

    QueryPerformanceFrequency(&UI_ticks_per_second);
    QueryPerformanceCounter(&last_tick);

    UI_initialized = true;
}

void UI_clean_up(void)
{
    UI_initialized = false;

    Jobs_clean_up();

    UI_rect_clean_up();
    UI_text_clean_up();
    UI_line_clean_up();

    Settings_current.windows.tape_manager.open = UI_window_find_index(&UI_window_tape_manager) != -1;
    UI_window_close(&UI_window_tape_manager, true);
    
    Settings_current.windows.disk_manager.open = UI_window_find_index(&UI_window_disk_manager) != -1;
    UI_window_close(&UI_window_disk_manager, true);
    
    Settings_current.windows.sound_manager.open = UI_window_find_index(&UI_window_sound_manager) != -1;
    UI_window_close(&UI_window_sound_manager, true);

    Settings_current.windows.keyboard.open = UI_window_find_index(&UI_window_keyboard) != -1;
    UI_window_close(&UI_window_keyboard, true);

    UI_window_close(&UI_window_open_file, true);
    UI_window_close(&UI_window_top_menu, true);
    UI_window_close(&UI_window_notification, true);
    UI_window_close(&UI_window_error, true);

    UI_window_tape_manager_clean_up();
    UI_window_optimal_refresh_rate_clean_up();
    UI_window_open_file_clean_up();

    free(window_list);

    UI_window_optimal_refresh_rate_change_back();
}

void UI_render(void)
{
    Jobs_process_finished();
    process_input();

    LARGE_INTEGER current_tick;
    QueryPerformanceCounter(&current_tick);
    LONGLONG delta_ticks = current_tick.QuadPart - last_tick.QuadPart;
    last_tick = current_tick;

    UI_hover_sender = NULL;
    UI_hover_action = NULL;
    UI_hover_wheel = NULL;
    UI_key_sender = NULL;
    UI_key_action = NULL;
    UI_scrollbar_clear_hover();

    UI_tooltip = NULL;
    tooltip_action = NULL;

    if (WinApp_cursor_outside_client)
    {
        dragging_window = NULL;
        resizing_window = NULL;
    }

    rendering_windows = true;

    bool alpha_blend_enabled = false;

    // Only the windows open when the frame starts: one opened while rendering (a double click on a row of the open dialog) is drawn from
    // the next frame, so the darkening stays under the latest window in every frame
    const int render_count = window_count;

    for (int pass = 0; pass < RENDER_PASS_COUNT; pass++)
    {
        for (int i = 0; i < render_count; i++)
        {
            if (get_render_pass(window_list[i]) != pass)
            {
                continue;
            }

            if (!alpha_blend_enabled)
            {
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                alpha_blend_enabled = true;
            }

            // The navigation keys are only for the lists and tables of the latest window, not for those of the modal windows under it
            if (pass == RENDER_PASS_MODAL && i == render_count - 1)
            {
                UI_rect_darken_screen(0.3f);
                UI_key_sender = NULL;
                UI_key_action = NULL;
            }

            window_list[i]->render(window_list[i]);
        }
    }

    rendering_windows = false;

    const int closing_count = closing_window_count;
    closing_window_count = 0;
    for (int i = 0; i < closing_count; i++)
    {
        UI_window_close(closing_windows[i], true);
    }

    if (UI_click_repeat_count && !--UI_click_repeat_count && hover_action_repeat != NULL)
    {
        hover_action_repeat();
        UI_click_repeat_count = CLICK_REPEAT_INTERVAL;
    }
    
    if (hide_windows_delay_ticks > 0)
    {
        if (UI_visibility_factor < 1.0f)
        {
            visibility_factor_delta = 1.0f;
            UI_mouse_cursor_hidden = false;
        }

        hide_windows_delay_ticks -= delta_ticks;
    }
    else
    {
        if (!UI_modal_count && UI_window_under_mouse == NULL)
        {
            if (UI_visibility_factor > 0.0f)
            {
                visibility_factor_delta = -1.0f;
                UI_mouse_cursor_hidden = !Settings_current.windows.ui_detached;
            }
        }
    }

    if (visibility_factor_delta != 0.0f)
    {
        UI_visibility_factor += visibility_factor_delta * ((float)delta_ticks) / FADE_TICKS;
        if (UI_visibility_factor > 1.0f)
        {
            UI_visibility_factor = 1.0f;
            visibility_factor_delta = 0.0f;
        }
        if (UI_visibility_factor < 0.0f)
        {
            UI_visibility_factor = 0.0f;
            visibility_factor_delta = 0.0f;
        }
    }

    if (show_debug)
    {
        UI_theme_set_alpha(0.75f);
        UI_rect_render(10.0f, 10.0f, 240.0f, 16.0f + UI_text_line_height() * 2.0f, 4.0f, 0.0f, 1.0f, UI_THEME_COLOR_BLACK, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_ORANGE, false);
        char str_buffer[1024];
        snprintf(str_buffer, sizeof(str_buffer), "Frame time: %.1f ms\nFrame count %d", Main_frame_time, ULA_current_frame);
        // snprintf(str_buffer, sizeof(str_buffer), "Frame time: %.1f ms\nJoy 1: %c%c%c%c%c\nJoy 2: %c%c%c%c%c", Main_frame_time,
        //     Game_controller_joystick_data[0].fire ? 'F' : '-',
        //     Game_controller_joystick_data[0].left ? 'L' : '-',
        //     Game_controller_joystick_data[0].right ? 'R' : '-',
        //     Game_controller_joystick_data[0].up ? 'U' : '-',
        //     Game_controller_joystick_data[0].down ? 'D' : '-',
        //     Game_controller_joystick_data[1].fire ? 'F' : '-',
        //     Game_controller_joystick_data[1].left ? 'L' : '-',
        //     Game_controller_joystick_data[1].right ? 'R' : '-',
        //     Game_controller_joystick_data[1].up ? 'U' : '-',
        //     Game_controller_joystick_data[1].down ? 'D' : '-'
        // );
        UI_text_render(str_buffer, 20.0f, 16.0f, UI_THEME_COLOR_ORANGE);
        UI_theme_set_alpha(1.0f);
    }

    if (WinApp_cursor_outside_client)
    {
        UI_tooltip = NULL;
    }
    update_tooltip();

    if (!WinApp_cursor_outside_client)
    {
        const float mouse_x = (float)UI_mouse_x;
        const float mouse_y = (float)UI_mouse_y;

        if (!UI_mouse_cursor_hidden)
        {
            UI_text_render(UI_hover_action == UI_editor_click ? UI_TEXT_ICON_MOUSE_CURSOR_TEXT : (mouse_hovering_resizing ? UI_TEXT_ICON_MOUSE_CURSOR_RESIZE : UI_TEXT_ICON_MOUSE_CURSOR_POINTER), mouse_x, mouse_y, UI_THEME_COLOR_WHITE);
        }

        if (tooltip_shown)
        {
            UI_text_set_font(UI_TEXT_FONT_SMALL);
            char buffer[256];
            strcpy_s(buffer, 255, UI_tooltip);
            UI_rect_render(mouse_x + 7.0f, mouse_y + 20.0f, (float)UI_text_width(buffer) + 14.0f, (float)UI_text_height(buffer) + 2.0f * UI_theme_current->TOOL_BUTTON_MARGIN, UI_theme_current->TOOLTIP_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->TOOLTIP_BORDER_WIDTH, UI_theme_current->TOOLTIP_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->TOOLTIP_BORDER_COLOR, false);
            UI_text_render(buffer, mouse_x + 14.0f, mouse_y + 21.0f, UI_theme_current->TOOLTIP_TEXT_COLOR);
            UI_text_set_font(UI_TEXT_FONT_NORMAL);
        }
    }
    
    if (alpha_blend_enabled)
    {
        glDisable(GL_BLEND);
    }

    if (UI_modal_count && !Settings_current.windows.ui_detached)
    {
        if (!Main_paused)
        {
            paused_by_modal = true;
            Main_set_paused(true);
        }
    }
    else if (paused_by_modal)
    {
        paused_by_modal = false;
        Main_set_paused(false);
    }
}

void UI_process_input_character(uint8_t c, bool pressed)
{
    add_input((InputEvent){ .type = INPUT_CHAR, .code = c, .pressed = pressed, .shift = UI_key_pressed[VK_SHIFT], .ctrl = UI_key_pressed[VK_CONTROL], .alt = UI_key_pressed[VK_MENU] });
}

void UI_process_input_keyboard(uint8_t key, bool pressed, bool repeat)
{
    // RETURN accepts the modal windows, so the Spectrum must not see it when they close, and holding it must not accept twice
    const bool return_pressed = key == VK_RETURN && pressed;
    if (return_pressed && repeat)
    {
        return;
    }

    add_input((InputEvent){ .type = INPUT_KEY, .code = key, .pressed = pressed, .shift = UI_key_pressed[VK_SHIFT], .ctrl = UI_key_pressed[VK_CONTROL], .alt = UI_key_pressed[VK_MENU] });

    if (return_pressed && UI_modal_count)
    {
        return;
    }

    UI_key_pressed[key] = pressed;

    if (repeat && pressed)
    {
        return;
    }

    Keyboard_update();
}

void UI_process_input_mouse_button(uint8_t button, bool pressed)
{
    add_input((InputEvent){ .type = INPUT_MOUSE_BUTTON, .code = button, .pressed = pressed });
}

void UI_process_input_mouse_dbl_click(void)
{
    add_input((InputEvent){ .type = INPUT_MOUSE_DBL_CLICK });
}

void UI_process_input_mouse_position(int x, int y)
{
    add_input((InputEvent){ .type = INPUT_MOUSE_POSITION, .x = x, .y = y });
}

void UI_process_input_mouse_wheel(int16_t delta_x, int16_t delta_y)
{
    add_input((InputEvent){ .type = INPUT_MOUSE_WHEEL, .x = delta_x, .y = delta_y });
}

void UI_process_input_mouse_leave(void)
{
    memset(UI_key_pressed, 0, sizeof(UI_key_pressed));
    Keyboard_update();

    add_input((InputEvent){ .type = INPUT_MOUSE_LEAVE });
}

void UI_process_input_mouse_enter(void)
{
    add_input((InputEvent){ .type = INPUT_MOUSE_ENTER });
}

void UI_forget_mouse_position(void)
{
    add_input((InputEvent){ .type = INPUT_FORGET_MOUSE_POSITION });
}

void UI_window_open(UI_Window* window)
{
    if (~window->flags & UI_WINDOW_MODAL)
    {
        hide_windows_delay_ticks = UI_HIDE_WINDOWS_DELAY_TICKS;
    }

    const int16_t window_index = (int16_t)(UI_window_find_index(window));

    if (window_index >= 0)
    {
        bring_window_to_front(window_index);
    }
    else
    {
        window_count++;

        if (window_list == NULL)
        {
            window_list = malloc(window_count * sizeof(UI_Window*));
        }
        else
        {
            window_list = realloc(window_list, window_count * sizeof(UI_Window*));
        }

        window_list[window_count - 1] = window;

        if (window->flags & UI_WINDOW_MODAL)
        {
            UI_modal_count++;

            // A text being edited in the window under it no longer receives the keys
            UI_active_editor = NULL;
        }
    }
}

void UI_window_close(UI_Window* window, bool force)
{
    if (rendering_windows)
    {
        if (closing_window_count < CLOSING_WINDOWS_MAX)
        {
            closing_windows[closing_window_count++] = window;
        }
        return;
    }

    const int latest_window_index = window_count - 1;
    
    const int window_index = window == NULL && UI_modal_count ? latest_window_index : UI_window_find_index(window);

    if (window_index < 0)
    {
        return;
    }

    const bool window_was_null = window == NULL;
    if (window_was_null)
    {
        window = window_list[latest_window_index];
    }

    if (!window_was_null || (window->flags & UI_WINDOW_MODAL && (force || window->flags & UI_WINDOW_CLOSE_MODAL_ON_CLICK)))
    {
        if (window->on_close != NULL)
        {
            window->on_close();
        }

        if (window_index != latest_window_index)
        {
            for (int i = window_index; i < latest_window_index; i++)
            {
                window_list[i] = window_list[i + 1];
            }
        }

        window_count--;

        window_list = realloc(window_list, window_count * sizeof(UI_Window*));

        if (window->flags & UI_WINDOW_MODAL)
        {
            UI_modal_count--;

            UI_active_editor = NULL;

            // The keys used in the window can still be pressed, and they are not for the Spectrum
            memset(UI_key_pressed, 0, sizeof(UI_key_pressed));
        }
    }
}

int UI_window_find_index(const UI_Window* window)
{
    int window_index = -1;

    for (int i = 0; i < window_count; i++)
    {
        if (window_list[i] == window)
        {
            window_index = i;
            break;
        }
    }

    return window_index;
}

void UI_set_viewport(int width, int height)
{
    UI_viewport_width = (float)width;
    UI_viewport_height = (float)height;
}

void UI_set_hover(void* sender, void(*action)(void))
{
    UI_hover_sender = sender;
    UI_hover_action = action;
}

void UI_set_hover_wheel(void* sender, void(*wheel)(int16_t delta_x, int16_t delta_y))
{
    UI_hover_sender = sender;
    UI_hover_wheel = wheel;
}

void UI_set_hover_action(void(*action)(void))
{
    UI_hover_action = action;
}

void UI_set_key_action(void* sender, void(*action)(uint8_t key))
{
    UI_key_sender = sender;
    UI_key_action = action;
}

// Row to select when a key is pressed, or -1 if it's not a navigation key
int UI_get_key_row(uint8_t key, int row, int row_count, int page_rows)
{
    switch (key)
    {
        case VK_UP:
            row--;
            break;

        case VK_DOWN:
            row++;
            break;

        case VK_PRIOR:
            row -= page_rows;
            break;

        case VK_NEXT:
            row += page_rows;
            break;

        case VK_HOME:
            row = 0;
            break;

        case VK_END:
            row = row_count - 1;
            break;

        default:
            return -1;
    }

    // With no rows the result is -1
    return min(max(row, 0), row_count - 1);
}

void UI_set_tooltip(const char* tooltip)
{
    UI_tooltip = tooltip;
    tooltip_action = UI_hover_action;
}

void UI_start_click_repeat(void)
{
    UI_click_repeat_count = UI_CLICK_REPEAT_FRAMES;
}

void UI_set_visibility_factor(float visibility_factor)
{
    UI_visibility_factor = visibility_factor;
}

void UI_editor_click(void)
{
    UI_active_editor = (UI_Edit*)UI_hover_sender;
    UI_active_editor->clicked_x = (float)UI_mouse_x;
}
