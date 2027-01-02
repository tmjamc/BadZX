#include "ui_main.h"

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "main.h"
#include "platform.h"
#include "code_page.h"
#include "keyboard.h"
#include "kempston_mouse.h"
#include "display.h"
#include "ui_actions.h"
#include "ui_rect.h"
#include "ui_text.h"
#include "ui_line.h"
#include "ui_focus.h"
#include "ui_theme.h"
#include "glad/gl.h"
#include "ui_window_top_menu.h"
#include "ui_window_optimal_refresh_rate.h"
#include "ui_window_error.h"
#include "ui_window_open_file.h"
#include "ui_window_tape_manager.h"
#include "ui_window_disk_manager.h"
#include "ui_window_sound_manager.h"
#include "ui_window_rzx_manager.h"
#include "ui_window_debugger.h"
#include "debugger.h"
#include "ui_window_memory_search.h"
#include "ui_window_card_manager.h"
#include "ui_window_printer.h"
#include "ui_window_keyboard.h"
#include "ui_window_basic_keys.h"
#include "ui_window_notification.h"
#include "paths.h"
#include "ui_window_rewind.h"
#include "ui_window_context_menu.h"
#include "app.h"
#include "ula.h"
#include "ui_scrollbar.h"
#include "settings.h"
#include "jobs.h"
#include "game_lookup.h"
#include "tape_wav.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define UI_HIDE_WINDOWS_DELAY_TICKS (3 * PLATFORM_TICKS_PER_SECOND)
#define UI_TOOLTIP_DELAY_TICKS      (2 * PLATFORM_TICKS_PER_SECOND)
#define FADE_TICKS                  2000000.0f
#define INPUT_QUEUE_SIZE            256
#define CLOSING_WINDOWS_MAX         8
#define MONITOR_SCALE_MAX           4.0f
#define MESSAGE_MOUSE_CAPTURED      UI_TEXT_ICON_JOYSTICK " Mouse captured." UI_TEXT_DETAIL "Press Esc to release it."
#define MESSAGE_MOUSE_CAPTURED_MIDDLE UI_TEXT_ICON_JOYSTICK " Mouse captured." UI_TEXT_DETAIL "Press Esc or the middle button to release it."
#define VIEWPORT_MIN_WIDTH          700.0f
#define VIEWPORT_MIN_HEIGHT         540.0f

typedef enum
{
    INPUT_KEY,
    INPUT_CHAR,
    INPUT_FULL_SCREEN,
    INPUT_MOUSE_BUTTON,
    INPUT_MOUSE_DBL_CLICK,
    INPUT_MOUSE_POSITION,
    INPUT_MOUSE_WHEEL,
    INPUT_MOUSE_LEAVE,
    INPUT_MOUSE_ENTER,
    INPUT_SPECTRUM_MOUSE_MOVE,
    INPUT_SPECTRUM_MOUSE_BUTTON,
    INPUT_SPECTRUM_MOUSE_WHEEL,
    INPUT_SCREEN_CLICK,
    INPUT_FORGET_MOUSE_POSITION,
    INPUT_PASTE,
    INPUT_OPEN_FILE
} InputType;

typedef struct
{
    InputType type;
    uint8_t code;
    uint32_t character; // Unicode
    bool pressed;
    bool repeat;
    bool shift;
    bool ctrl;
    bool alt;
    bool modal; // A modal window was open when it was pressed
    Shortcuts_Action shortcut;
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

bool UI_key_pressed[KEYBOARD_KEY_COUNT];
int UI_key_modifiers = 0;
bool UI_mouse_button_pressed[3];
int UI_mouse_x;
int UI_mouse_y;
bool UI_mouse_cursor_hidden = false;
bool UI_dbl_click = false;

int UI_modal_count = 0;
bool UI_initialized = false;
float UI_visibility_factor = 0.0f;
UI_Window* UI_window_under_mouse = NULL;
float UI_viewport_width = 0.0f;
float UI_viewport_height = 0.0f;
float UI_scale = 1.0f;
int UI_framebuffer_width = 0;
int UI_framebuffer_height = 0;

void(*UI_hover_action)(void) = NULL;
void(*UI_hover_wheel)(int16_t delta_x, int16_t delta_y) = NULL;
void* UI_hover_sender = NULL;
const char* UI_tooltip = NULL;
UI_Edit* UI_active_editor = NULL;

static void(*hover_right_action)(void) = NULL;
static void(*tooltip_action)(void) = NULL;
static void(*last_tooltip_action)(void) = NULL;
static const char* last_tooltip = NULL;
static bool tooltip_shown = false;

static int window_count = 0;
static UI_Window** window_list = NULL;
static bool rendering_windows = false;
static bool paused_by_modal = false;

static Platform_Lock input_lock = PLATFORM_LOCK_INIT;
static InputEvent input_queue[INPUT_QUEUE_SIZE];
static int input_count = 0;
static int key_shortcuts[KEYBOARD_KEY_COUNT]; // The action of each held key plus one, or 0. The Spectrum doesn't receive them
static bool space_for_modal = false; // SPACE was pressed with a modal window, and isn't for the Spectrum until it's released
static bool space_used = false; // SPACE pressed a control, so its character isn't for the text of the window that it opens
static char pasted_text[UI_EDIT_MAX_LENGTH + 1]; // Also of input_lock
static char file_to_open[PATHS_SIZE];            // The same

static int64_t last_tick;
static int64_t hide_windows_delay_ticks = 0;
static float visibility_factor_delta = 0.0f;

static int mouse_pixel_x;
static int mouse_pixel_y;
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

#pragma region Windows and their order
static RenderPass get_render_pass(const UI_Window* window)
{
    if (window->flags & UI_WINDOW_MODAL)
    {
        return RENDER_PASS_MODAL;
    }

    return window->flags & UI_WINDOW_STAY_ON_TOP ? RENDER_PASS_STAY_ON_TOP : RENDER_PASS_REGULAR;
}

// The index of the latest modal window that isn't a popup, or -1
static int find_latest_dialog(void)
{
    int index = window_count - 1;
    while (index >= 0 && (~window_list[index]->flags & UI_WINDOW_MODAL || window_list[index]->flags & UI_WINDOW_POPUP))
    {
        index--;
    }

    return index;
}

// The one drawn over the others: the latest of the last pass that has any
static void update_window_under_mouse(void)
{
    UI_window_under_mouse = NULL;
    mouse_hovering_resizing = false;

    int first_window = 0;
    if (UI_modal_count)
    {
        first_window = window_list[window_count - 1]->menu != NULL ? window_count - 2 : window_count - 1;
    }

    for (int i = first_window; i < window_count; i++)
    {
        UI_Window* window = window_list[i];
        if (UI_mouse_x > window->x && UI_mouse_x < window->x + window->width && UI_mouse_y > window->y && UI_mouse_y < window->y + window->height &&
            (UI_window_under_mouse == NULL || get_render_pass(window) >= get_render_pass(UI_window_under_mouse)))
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
#pragma endregion

#pragma region Keyboard
static void add_input(InputEvent event)
{
    Platform_lock(&input_lock);

    if (event.type == INPUT_MOUSE_POSITION && input_count > 0 && input_queue[input_count - 1].type == INPUT_MOUSE_POSITION)
    {
        input_queue[input_count - 1] = event;
    }
    else if (event.type == INPUT_SPECTRUM_MOUSE_MOVE && input_count > 0 && input_queue[input_count - 1].type == INPUT_SPECTRUM_MOUSE_MOVE)
    {
        input_queue[input_count - 1].x += event.x;
        input_queue[input_count - 1].y += event.y;
    }
    else if (input_count < INPUT_QUEUE_SIZE)
    {
        input_queue[input_count++] = event;
    }

    Platform_unlock(&input_lock);
}

// The button with the focus or, without it, the action of the window
static void accept_modal_window(void)
{
    const UI_Window* window = window_list[window_count - 1];
    if (window->flags & UI_WINDOW_MODAL && !UI_focus_return(window) && window->on_accept != NULL)
    {
        window->on_accept();
    }
}

static void process_keyboard(uint8_t key, bool pressed, bool repeat, bool shift, bool ctrl, bool alt)
{
    if (pressed && key == KEYBOARD_KEY_ESCAPE)
    {
        if (UI_modal_count)
        {
            UI_window_close(NULL, true);
        }
        else if (UI_active_editor != NULL)
        {
            UI_active_editor = NULL;
        }
        else if (Main_rewinding)
        {
            Main_cancel_rewind();
        }
        else if (!repeat && !ctrl && !alt && Shortcuts_get_effective(SHORTCUTS_ACTION_PAUSE, Settings_current.shortcuts[SHORTCUTS_ACTION_PAUSE]) == KEYBOARD_KEY_ESCAPE)
        {
            UI_action_pause_resume();
        }
        return;
    }

    if (pressed && Main_rewinding && !UI_modal_count && (key == KEYBOARD_KEY_LEFT || key == KEYBOARD_KEY_RIGHT))
    {
        Main_rewind_to(Main_rewind_index + (key == KEYBOARD_KEY_LEFT ? -1 : 1));
        return;
    }

    if (pressed && !UI_modal_count && (key == KEYBOARD_KEY_LEFT || key == KEYBOARD_KEY_RIGHT) && UI_window_rzx_manager_arrow_key(key == KEYBOARD_KEY_RIGHT))
    {
        return;
    }

    if (pressed && key == KEYBOARD_KEY_F11)
    {
        show_debug = !show_debug;
        return;
    }

    // Without a modal window the keys are for the Spectrum
    if (!pressed || !UI_modal_count)
    {
        return;
    }

    UI_Window* window = window_list[window_count - 1];
    if (~window->flags & UI_WINDOW_MODAL || (key == KEYBOARD_KEY_TAB && (ctrl || alt)))
    {
        return;
    }

    if (UI_focus_key(window, key, repeat, shift))
    {
        space_used = key == KEYBOARD_KEY_SPACE;
        return;
    }

    if (window->on_key != NULL)
    {
        window->on_key(key);
    }
}

// The modal windows and the texts use some keys, but not the function keys nor the ones with Alt
static bool is_shortcut_allowed(const InputEvent* event)
{
    if ((!UI_modal_count && UI_active_editor == NULL) || event->shortcut == SHORTCUTS_ACTION_FULL_SCREEN)
    {
        return true;
    }

    const bool is_free_key = (event->code >= KEYBOARD_KEY_F1 && event->code <= KEYBOARD_KEY_F12) || event->code == KEYBOARD_KEY_INSERT || event->alt;
    const bool closes_window = event->shortcut == SHORTCUTS_ACTION_BASIC_KEYS && window_list[window_count - 1] == &UI_window_basic_keys;
    return is_free_key && (!UI_modal_count || UI_active_editor == NULL || closes_window);
}

// Returns true if the key was used
static bool process_shortcut(const InputEvent* event)
{
    if (event->shortcut == SHORTCUTS_ACTION_NONE || !event->pressed || !is_shortcut_allowed(event))
    {
        return false;
    }

    // Holding the keys must not open the manual many times, but the debugger goes on stepping
    if (!event->repeat || event->shortcut == SHORTCUTS_ACTION_DEBUGGER_STEP_INTO || event->shortcut == SHORTCUTS_ACTION_DEBUGGER_STEP_OVER ||
        event->shortcut == SHORTCUTS_ACTION_DEBUGGER_STEP_BACK)
    {
        UI_action_run(event->shortcut);
    }
    return true;
}

// The keys of a list with a text box that filters it. Returns true if the key was used
static bool process_list_key(const InputEvent* event)
{
    if (!UI_modal_count || !event->pressed)
    {
        return false;
    }

    const UI_Window* window = window_list[window_count - 1];
    const bool is_tab = event->code == KEYBOARD_KEY_TAB && !event->ctrl && !event->alt;
    const bool has_keys = window->flags & UI_WINDOW_LIST_KEYS || (window->flags & UI_WINDOW_LIST_ARROWS && !is_tab && UI_active_editor != NULL);
    if (!has_keys || (!is_tab && event->code != KEYBOARD_KEY_UP && event->code != KEYBOARD_KEY_DOWN && event->code != KEYBOARD_KEY_PAGE_UP && event->code != KEYBOARD_KEY_PAGE_DOWN))
    {
        return false;
    }

    if (!is_tab || !event->repeat)
    {
        window->on_key(event->code);
    }
    return true;
}
#pragma endregion

#pragma region Mouse
// The detached UI isn't over the screen. A notification has nothing to click, so it's as the screen under it
static bool is_mouse_over_screen(void)
{
    return !Settings_current.windows.ui_detached && (UI_window_under_mouse == NULL || UI_window_under_mouse == &UI_window_notification);
}

// A click on the screen gives the mouse to the Spectrum until Esc is pressed. Whether its program reads the mouse isn't looked at: some stop
// reading it for a while, as when they wait for a key
static void capture_mouse(uint8_t button)
{
    const bool with_middle_button = Settings_current.devices.mouse_middle_button_capture;
    if (button != (with_middle_button ? KEMPSTON_MOUSE_BUTTON_MIDDLE : KEMPSTON_MOUSE_BUTTON_LEFT))
    {
        return;
    }

    if (!Settings_current.devices.kempston_mouse || UI_modal_count || Main_paused || Main_rewinding)
    {
        return;
    }

    App_capture_mouse(true);
    memset(UI_mouse_button_pressed, 0, sizeof(UI_mouse_button_pressed));
    hide_windows_delay_ticks = 0;
    UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, with_middle_button ? MESSAGE_MOUSE_CAPTURED_MIDDLE : MESSAGE_MOUSE_CAPTURED);
}

static void process_spectrum_mouse_button(uint8_t button, bool pressed)
{
    if (button != KEMPSTON_MOUSE_BUTTON_MIDDLE || !Settings_current.devices.mouse_middle_button_capture)
    {
        Kempston_mouse_set_button((Kempston_MouseButton)button, pressed);
    }
    else if (pressed)
    {
        App_capture_mouse(false);
    }
}

static void update_mouse_capture(void)
{
    if (!App_is_mouse_captured())
    {
        Kempston_mouse_release_buttons();
    }
    else if (!Settings_current.devices.kempston_mouse || Main_paused || Main_rewinding)
    {
        App_capture_mouse(false);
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
        if (hover_right_action != NULL)
        {
            hover_right_action();
        }
        else
        {
            UI_window_context_menu_open();
        }
    }

    update_window_under_mouse();

    if (button != 0)
    {
        if (pressed && is_mouse_over_screen())
        {
            capture_mouse(button);
        }
        return;
    }

    if (!pressed)
    {
        return;
    }

    UI_active_editor = NULL;

    if (UI_modal_count)
    {
        UI_focus_reset(window_list[window_count - 1]);
    }

    if (UI_window_under_mouse == NULL || UI_window_under_mouse == &UI_window_notification)
    {
        if (UI_modal_count)
        {
            UI_Window* menu = window_list[window_count - 1]->menu;
            UI_window_close(NULL, false);
            if (menu != NULL)
            {
                UI_window_close(menu, true);
            }

            if (!UI_modal_count && paused_by_modal && Main_paused)
            {
                Main_set_paused(false);
            }
        }
        else if (is_mouse_over_screen())
        {
            capture_mouse(button);
        }

        return;
    }

    const int window_index = UI_window_find_index(UI_window_under_mouse);
    if (window_index >= 0 && ~UI_window_under_mouse->flags & UI_WINDOW_MODAL) // A submenu stays over its menu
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
    }
}

// In pixels
static void process_mouse_position(int x, int y)
{
    if (mouse_pixel_x == x && mouse_pixel_y == y)
    {
        return;
    }

    mouse_pixel_x = x;
    mouse_pixel_y = y;
    UI_mouse_x = (int)((float)x / UI_scale);
    UI_mouse_y = (int)((float)y / UI_scale);

    hide_windows_delay_ticks = UI_HIDE_WINDOWS_DELAY_TICKS;

    if (dragging_window != NULL)
    {
        dragging_window->x += (UI_mouse_x - dragging_x);
        dragging_window->y += (UI_mouse_y - dragging_y);
        dragging_x = UI_mouse_x;
        dragging_y = UI_mouse_y;
        return;
    }

    if (resizing_window != NULL)
    {
        resizing_window->width = (float)(initial_dragging_x + UI_mouse_x - dragging_x);
        if (resizing_window->max_width > 0.0f)
        {
            resizing_window->width = min(resizing_window->width, resizing_window->max_width);
        }
        if (resizing_window->min_width > 0.0f)
        {
            resizing_window->width = max(resizing_window->width, resizing_window->min_width);
        }

        resizing_window->height = (float)(initial_dragging_y + UI_mouse_y - dragging_y);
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
#pragma endregion

#pragma region Queue of the input
static int get_modifiers(bool shift, bool ctrl, bool alt)
{
    return (shift ? SHORTCUTS_SHIFT : 0) | (ctrl ? SHORTCUTS_CONTROL : 0) | (alt ? SHORTCUTS_ALT : 0);
}

static void notify_change(const UI_Edit* edit)
{
    if (edit->on_change != NULL)
    {
        edit->on_change();
    }
}

static void process_character(const InputEvent* event)
{
    if (space_used && event->character == ' ')
    {
        return;
    }

    if (UI_active_editor != NULL)
    {
        UI_edit_char_event(UI_active_editor, event->character, event->pressed, event->shift, event->ctrl, event->alt);
        notify_change(UI_active_editor);
    }
    else if (UI_modal_count && event->pressed)
    {
        const UI_Window* window = window_list[window_count - 1];
        if (window->flags & UI_WINDOW_MODAL && window->on_char != NULL)
        {
            window->on_char(event->character);
        }
    }
}

static void process_key(const InputEvent* event)
{
    if (!event->repeat)
    {
        space_used = false;
    }

    if (event->pressed && event->code == KEYBOARD_KEY_ESCAPE && App_is_mouse_captured())
    {
        App_capture_mouse(false);
        return;
    }

    if (UI_modal_count && window_list[window_count - 1]->flags & UI_WINDOW_ALL_KEYS && event->code != KEYBOARD_KEY_ESCAPE)
    {
        if (event->pressed && !event->repeat)
        {
            UI_key_modifiers = get_modifiers(event->shift, event->ctrl, event->alt);
            window_list[window_count - 1]->on_key(event->code);
        }
    }
    else if (process_shortcut(event))
    {
        return;
    }
    else if (UI_modal_count && event->pressed && event->code == KEYBOARD_KEY_RETURN)
    {
        accept_modal_window();
    }
    else if (!UI_modal_count && UI_active_editor != NULL && event->code == KEYBOARD_KEY_RETURN)
    {
        if (event->pressed && UI_active_editor->on_accept != NULL)
        {
            UI_active_editor->on_accept();
        }
    }
    else if (process_list_key(event))
    {
        return;
    }
    else if (UI_active_editor == NULL || event->code == KEYBOARD_KEY_ESCAPE || event->code == KEYBOARD_KEY_TAB)
    {
        process_keyboard(event->code, event->pressed, event->repeat, event->shift, event->ctrl, event->alt);
    }
    else if (!event->pressed || UI_active_editor->on_key == NULL || !UI_active_editor->on_key(event->code))
    {
        UI_edit_key_event(UI_active_editor, event->code, event->pressed, event->shift, event->ctrl, event->alt);
    }
}

static void open_file(void)
{
    char path[PATHS_SIZE];

    Platform_lock(&input_lock);
    memcpy(path, file_to_open, sizeof(path));
    Platform_unlock(&input_lock);

    UI_action_open_file(path);
}

static void process_input(void)
{
    InputEvent events[INPUT_QUEUE_SIZE];
    char text[sizeof(pasted_text)];

    Platform_lock(&input_lock);
    const int count = input_count;
    memcpy(events, input_queue, sizeof(InputEvent) * count);
    memcpy(text, pasted_text, sizeof(text));
    input_count = 0;
    Platform_unlock(&input_lock);

    for (int i = 0; i < count; i++)
    {
        const InputEvent* event = &events[i];

        // The Spectrum had this key, and it can have opened the window: the ENTER that starts a SAVE must not answer its question
        if ((event->type == INPUT_KEY || event->type == INPUT_CHAR) && event->pressed && !event->modal && UI_modal_count)
        {
            continue;
        }

        switch (event->type)
        {
            case INPUT_CHAR:
                process_character(event);
                break;

            case INPUT_KEY:
                process_key(event);
                break;

            case INPUT_FULL_SCREEN:
                UI_action_toggle_full_screen();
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

            case INPUT_SPECTRUM_MOUSE_MOVE:
                Kempston_mouse_move((float)event->x / Display_get_pixel_size(), (float)event->y / Display_get_pixel_size());
                break;

            case INPUT_SPECTRUM_MOUSE_BUTTON:
                process_spectrum_mouse_button(event->code, event->pressed);
                break;

            case INPUT_SPECTRUM_MOUSE_WHEEL:
                Kempston_mouse_turn_wheel(event->y);
                break;

            case INPUT_SCREEN_CLICK:
                capture_mouse(event->code);
                break;

            case INPUT_FORGET_MOUSE_POSITION:
                UI_mouse_cursor_hidden = true;
                UI_mouse_x = INT16_MIN;
                UI_mouse_y = INT16_MIN;
                mouse_pixel_x = INT16_MIN;
                mouse_pixel_y = INT16_MIN;
                break;

            case INPUT_PASTE:
                if (UI_active_editor != NULL)
                {
                    UI_edit_paste_event(UI_active_editor, text);
                    notify_change(UI_active_editor);
                }
                break;

            case INPUT_OPEN_FILE:
                open_file();
                break;
        }
    }
}
#pragma endregion

#pragma region Drawing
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

// Draws the windows of each pass, then closes the ones that asked for it. Returns true if the alpha blending was left on
static bool render_windows(void)
{
    rendering_windows = true;
    UI_focus_begin(NULL);

    bool alpha_blend_enabled = false;

    // Only the windows open when the frame starts: one opened while rendering (a double click on a row of the open dialog) is drawn from
    // the next frame, so the darkening stays under the latest window in every frame
    const int render_count = window_count;
    const int darkened_index = find_latest_dialog();

    for (RenderPass pass = 0; pass < RENDER_PASS_COUNT; pass++)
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

            if (i == darkened_index)
            {
                UI_rect_darken_screen(0.3f);
            }

            // The keys are only for the controls of the latest window, not for those of the modal windows under it
            if (pass == RENDER_PASS_MODAL && i == render_count - 1)
            {
                UI_focus_begin(window_list[i]);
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

    return alpha_blend_enabled;
}

// Fades the UI in while there is something to show, and out when the mouse has been still for a while
static void update_visibility(int64_t delta_ticks)
{
    if (hide_windows_delay_ticks > 0 || UI_window_debugger_is_stopped() || Debugger_has_order() || UI_active_editor != NULL)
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

    UI_update_fade(&UI_visibility_factor, &visibility_factor_delta, delta_ticks, FADE_TICKS);
}

// The frame time and the frame count
static void render_debug_box(void)
{
    UI_theme_set_alpha(0.75f);
    UI_rect_render(10.0f, 10.0f, 240.0f, 16.0f + UI_text_line_height() * 2.0f, 4.0f, 0.0f, 1.0f, UI_THEME_COLOR_BLACK, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_ORANGE, false);
    char str_buffer[1024];
    snprintf(str_buffer, sizeof(str_buffer), "Frame time: %.1f ms\nFrame count %d", Main_frame_time, ULA_current_frame);
    UI_text_render(str_buffer, 20.0f, 16.0f, UI_THEME_COLOR_ORANGE);
    UI_theme_set_alpha(1.0f);
}

// With its tooltip
static void render_mouse_cursor(void)
{
    const float mouse_x = (float)mouse_pixel_x / UI_scale;
    const float mouse_y = (float)mouse_pixel_y / UI_scale;

    if (!UI_mouse_cursor_hidden)
    {
        UI_text_render(UI_hover_action == UI_editor_click ? UI_TEXT_ICON_MOUSE_CURSOR_TEXT : (mouse_hovering_resizing ? UI_TEXT_ICON_MOUSE_CURSOR_RESIZE : UI_TEXT_ICON_MOUSE_CURSOR_POINTER), mouse_x, mouse_y, UI_THEME_COLOR_WHITE);
    }

    if (tooltip_shown)
    {
        UI_text_set_font(UI_TEXT_FONT_SMALL);
        char buffer[256];
        snprintf(buffer, sizeof(buffer), "%s", UI_tooltip);
        UI_rect_render(mouse_x + 7.0f, mouse_y + 20.0f, (float)UI_text_width(buffer) + 14.0f, (float)UI_text_height(buffer) + 2.0f * UI_theme_current->TOOL_BUTTON_MARGIN, UI_theme_current->TOOLTIP_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->TOOLTIP_BORDER_WIDTH, UI_theme_current->TOOLTIP_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->TOOLTIP_BORDER_COLOR, false);
        UI_text_render(buffer, mouse_x + 14.0f, mouse_y + 21.0f, UI_theme_current->TOOLTIP_TEXT_COLOR);
        UI_text_set_font(UI_TEXT_FONT_NORMAL);
    }
}

// The emulation is paused while a modal window is open over it
static void update_modal_pause(void)
{
    if (find_latest_dialog() >= 0 && !Settings_current.windows.ui_detached)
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
#pragma endregion

#pragma region Start, end and frame
void UI_init(void)
{
    Jobs_init();

    UI_rect_init();
    UI_text_init();
    UI_line_init();

    UI_window_top_menu_open();
    UI_window_rewind_open();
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

    if (Settings_current.windows.rzx_manager.open)
    {
        UI_window_rzx_manager_open();
    }

    if (Settings_current.windows.keyboard.open)
    {
        UI_window_keyboard_open();
    }

    if (Settings_current.windows.debugger.open)
    {
        UI_window_debugger_open();
    }

    if (Settings_current.windows.card_manager.open)
    {
        UI_window_card_manager_open();
    }

    if (Settings_current.windows.printer.open)
    {
        UI_window_printer_open();
    }

    if (Settings_current.windows.memory_search.open)
    {
        UI_window_memory_search_open();
    }

    UI_window_optimal_refresh_rate_check();

    last_tick = Platform_get_ticks();

    UI_initialized = true;
}

void UI_clean_up(void)
{
    UI_initialized = false;

    Tape_wav_cancel();
    Jobs_clean_up();
    Game_lookup_clean_up();

    UI_rect_clean_up();
    UI_text_clean_up();
    UI_line_clean_up();

    Settings_current.windows.tape_manager.open = UI_window_find_index(&UI_window_tape_manager) != -1;
    UI_window_close(&UI_window_tape_manager, true);

    Settings_current.windows.disk_manager.open = UI_window_find_index(&UI_window_disk_manager) != -1;
    UI_window_close(&UI_window_disk_manager, true);

    Settings_current.windows.sound_manager.open = UI_window_find_index(&UI_window_sound_manager) != -1;
    UI_window_close(&UI_window_sound_manager, true);

    Settings_current.windows.rzx_manager.open = UI_window_find_index(&UI_window_rzx_manager) != -1;
    UI_window_close(&UI_window_rzx_manager, true);

    Settings_current.windows.keyboard.open = UI_window_find_index(&UI_window_keyboard) != -1;
    UI_window_close(&UI_window_keyboard, true);

    Settings_current.windows.debugger.open = UI_window_find_index(&UI_window_debugger) != -1;
    UI_window_close(&UI_window_debugger, true);

    Settings_current.windows.card_manager.open = UI_window_find_index(&UI_window_card_manager) != -1;
    UI_window_close(&UI_window_card_manager, true);

    Settings_current.windows.printer.open = UI_window_find_index(&UI_window_printer) != -1;
    UI_window_close(&UI_window_printer, true);

    Settings_current.windows.memory_search.open = UI_window_find_index(&UI_window_memory_search) != -1;
    UI_window_close(&UI_window_memory_search, true);

    UI_window_close(&UI_window_open_file, true);
    UI_window_close(&UI_window_top_menu, true);
    UI_window_close(&UI_window_notification, true);
    UI_window_close(&UI_window_rewind, true);
    UI_window_close(&UI_window_error, true);

    UI_window_tape_manager_clean_up();
    UI_window_rzx_manager_clean_up();
    UI_window_printer_clean_up();
    UI_window_rewind_clean_up();
    UI_window_open_file_clean_up();

    free(window_list);
}

void UI_render(void)
{
    Jobs_process_finished();
    process_input();
    update_mouse_capture();

    const int64_t current_tick = Platform_get_ticks();
    const int64_t delta_ticks = current_tick - last_tick;
    last_tick = current_tick;

    UI_hover_sender = NULL;
    UI_hover_action = NULL;
    hover_right_action = NULL;
    UI_hover_wheel = NULL;
    UI_scrollbar_begin_frame();

    UI_tooltip = NULL;
    tooltip_action = NULL;

    if (App_cursor_outside_client)
    {
        dragging_window = NULL;
        resizing_window = NULL;
    }

    // Also if the mouse is still: a window can open, close or change its size under it, and the next click needs its hover
    if (dragging_window == NULL && resizing_window == NULL)
    {
        update_window_under_mouse();
    }

    const bool alpha_blend_enabled = render_windows();
    update_visibility(delta_ticks);

    if (show_debug)
    {
        render_debug_box();
    }

    if (App_cursor_outside_client)
    {
        UI_tooltip = NULL;
    }
    update_tooltip();

    if (!App_cursor_outside_client)
    {
        render_mouse_cursor();
    }

    if (alpha_blend_enabled)
    {
        glDisable(GL_BLEND);
    }

    update_modal_pause();
}
#pragma endregion

#pragma region Input from the app
void UI_process_input_character(uint32_t c, bool pressed)
{
    add_input((InputEvent){ .type = INPUT_CHAR, .character = c, .pressed = pressed, .modal = UI_modal_count > 0, .shift = UI_key_pressed[KEYBOARD_KEY_SHIFT], .ctrl = UI_key_pressed[KEYBOARD_KEY_CONTROL], .alt = UI_key_pressed[KEYBOARD_KEY_ALT] });
}

void UI_process_input_keyboard(uint8_t key, bool pressed, bool repeat)
{
    // RETURN accepts the modal windows, so the Spectrum must not see it when they close, and holding it must not accept twice
    const bool return_pressed = key == KEYBOARD_KEY_RETURN && pressed;
    if (return_pressed && repeat)
    {
        return;
    }

    // Until it's released, also if its modifiers are released before
    if (!pressed)
    {
        key_shortcuts[key] = 0;
    }
    else if (!repeat)
    {
        key_shortcuts[key] = Shortcuts_find(key | get_modifiers(UI_key_pressed[KEYBOARD_KEY_SHIFT], UI_key_pressed[KEYBOARD_KEY_CONTROL], UI_key_pressed[KEYBOARD_KEY_ALT]), UI_window_debugger_has_keys()) + 1;
    }
    const Shortcuts_Action shortcut = (Shortcuts_Action)(key_shortcuts[key] - 1);

    add_input((InputEvent){ .type = INPUT_KEY, .code = key, .pressed = pressed, .repeat = repeat, .shortcut = shortcut, .modal = UI_modal_count > 0, .shift = UI_key_pressed[KEYBOARD_KEY_SHIFT], .ctrl = UI_key_pressed[KEYBOARD_KEY_CONTROL], .alt = UI_key_pressed[KEYBOARD_KEY_ALT] });

    if (shortcut != SHORTCUTS_ACTION_NONE || (return_pressed && UI_modal_count))
    {
        return;
    }

    if (key == KEYBOARD_KEY_SPACE)
    {
        if (pressed && !repeat)
        {
            space_for_modal = UI_modal_count > 0;
        }

        if (space_for_modal)
        {
            return;
        }
    }

    // They move in the strip
    if (pressed && Main_rewinding && !UI_modal_count && (key == KEYBOARD_KEY_LEFT || key == KEYBOARD_KEY_RIGHT))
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

bool UI_is_shortcut_held(Shortcuts_Action action)
{
    for (int i = 0; i < KEYBOARD_KEY_COUNT; i++)
    {
        if (key_shortcuts[i] == action + 1)
        {
            return true;
        }
    }

    return false;
}

void UI_process_input_shortcut(uint8_t key)
{
    add_input((InputEvent){ .type = INPUT_KEY, .code = key, .pressed = true, .shortcut = SHORTCUTS_ACTION_NONE, .modal = UI_modal_count > 0, .shift = UI_key_pressed[KEYBOARD_KEY_SHIFT], .ctrl = true, .alt = UI_key_pressed[KEYBOARD_KEY_ALT] });
}

void UI_process_input_full_screen(void)
{
    add_input((InputEvent){ .type = INPUT_FULL_SCREEN });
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

void UI_process_input_spectrum_mouse_move(int delta_x, int delta_y)
{
    add_input((InputEvent){ .type = INPUT_SPECTRUM_MOUSE_MOVE, .x = delta_x, .y = delta_y });
}

void UI_process_input_spectrum_mouse_button(uint8_t button, bool pressed)
{
    add_input((InputEvent){ .type = INPUT_SPECTRUM_MOUSE_BUTTON, .code = button, .pressed = pressed });
}

void UI_process_input_spectrum_mouse_wheel(int16_t delta)
{
    add_input((InputEvent){ .type = INPUT_SPECTRUM_MOUSE_WHEEL, .y = delta });
}

void UI_process_input_screen_click(uint8_t button)
{
    add_input((InputEvent){ .type = INPUT_SCREEN_CLICK, .code = button });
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

// Only the first line, without the characters that can't be drawn
void UI_process_input_paste(const char* text)
{
    Platform_lock(&input_lock);
    size_t length = 0;
    while (*text != '\0' && *text != '\r' && *text != '\n' && length + CODE_PAGE_UTF8_MAX_LENGTH <= UI_EDIT_MAX_LENGTH)
    {
        uint32_t character;
        text += Code_page_read_utf8(text, &character);
        if (UI_text_is_valid_char(character))
        {
            length += Code_page_write_utf8(character, pasted_text + length);
        }
    }
    pasted_text[length] = '\0';
    Platform_unlock(&input_lock);

    add_input((InputEvent){ .type = INPUT_PASTE });
}

void UI_process_input_open_file(const char* path)
{
    Platform_lock(&input_lock);
    snprintf(file_to_open, sizeof(file_to_open), "%s", path);
    Platform_unlock(&input_lock);

    add_input((InputEvent){ .type = INPUT_OPEN_FILE });
}

void UI_forget_mouse_position(void)
{
    add_input((InputEvent){ .type = INPUT_FORGET_MOUSE_POSITION });
}
#pragma endregion

#pragma region Opening and closing windows
void UI_window_open(UI_Window* window)
{
    // The new window needs the pointer
    if (App_is_mouse_captured())
    {
        App_capture_mouse(false);
    }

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
        UI_focus_reset(window);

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
#pragma endregion

#pragma region Scale, tooltips and fades
float UI_get_scale(float monitor_scale)
{
    if (Settings_current.display.ui_scale >= SETTINGS_DISPLAY_UI_SCALE_MIN)
    {
        return (float)Settings_current.display.ui_scale / 100.0f;
    }

    return min(max(monitor_scale, 1.0f), MONITOR_SCALE_MAX);
}

void UI_set_viewport(int width, int height, float monitor_scale)
{
    UI_scale = UI_get_scale(monitor_scale);

    // The windows must fit, or the user could not reach the display settings to change it back. The detached UI can be made larger
    if (!Settings_current.windows.ui_detached)
    {
        UI_scale = max(min(UI_scale, min((float)width / VIEWPORT_MIN_WIDTH, (float)height / VIEWPORT_MIN_HEIGHT)), 1.0f);
    }

    UI_framebuffer_width = width;
    UI_framebuffer_height = height;
    UI_viewport_width = (float)width / UI_scale;
    UI_viewport_height = (float)height / UI_scale;
}

// Only this rectangle is drawn, until glDisable(GL_SCISSOR_TEST)
void UI_set_scissor(float x, float y, float width, float height)
{
    const float pixel_height = UI_length_to_pixels(y, height);

    glEnable(GL_SCISSOR_TEST);
    glScissor((int)UI_to_pixels(x), (int)((float)UI_framebuffer_height - UI_to_pixels(y) - pixel_height), (int)UI_length_to_pixels(x, width), (int)pixel_height);
}

// True if the mouse is over this rectangle of the window, and no other window covers it there
bool UI_is_mouse_over(const UI_Window* window, float x, float y, float width, float height)
{
    return window == UI_window_under_mouse && UI_mouse_x >= x && UI_mouse_x <= x + width && UI_mouse_y >= y && UI_mouse_y <= y + height;
}

void UI_set_hover(void* sender, void(*action)(void))
{
    UI_hover_sender = sender;
    UI_hover_action = action;
}

void UI_set_hover_wheel(void* sender, void(*wheel)(int16_t delta_x, int16_t delta_y))
{
    // Without one, what is under the mouse inside that area keeps its own for its click
    if (sender != NULL)
    {
        UI_hover_sender = sender;
    }
    UI_hover_wheel = wheel;
}

void UI_set_hover_action(void(*action)(void))
{
    UI_hover_action = action;
}

void UI_set_hover_right_action(void(*action)(void))
{
    hover_right_action = action;
}

// Row to select when a key is pressed, or -1 if it's not a navigation key
int UI_get_key_row(uint8_t key, int row, int row_count, int page_rows)
{
    switch (key)
    {
        case KEYBOARD_KEY_UP:
            row--;
            break;

        case KEYBOARD_KEY_DOWN:
            row++;
            break;

        case KEYBOARD_KEY_PAGE_UP:
            row -= page_rows;
            break;

        case KEYBOARD_KEY_PAGE_DOWN:
            row += page_rows;
            break;

        case KEYBOARD_KEY_HOME:
            row = 0;
            break;

        case KEYBOARD_KEY_END:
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

void UI_update_fade(float* factor, float* delta, int64_t ticks, float fade_ticks)
{
    if (*delta == 0.0f)
    {
        return;
    }

    *factor += *delta * (float)ticks / fade_ticks;
    if (*factor > 1.0f)
    {
        *factor = 1.0f;
        *delta = 0.0f;
    }
    if (*factor < 0.0f)
    {
        *factor = 0.0f;
        *delta = 0.0f;
    }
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
#pragma endregion
