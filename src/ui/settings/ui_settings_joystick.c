#include "ui_settings_joystick.h"

#include <stdlib.h>
#include <string.h>
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_main.h"
#include "ui_list.h"
#include "ui_check.h"
#include "ui_dropdown.h"
#include "game_controller.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define ARROW_WIDTH    30.0f
#define AUTOFIRE_WIDTH 190.0f

static const char* AUTOFIRE_OPTIONS[SETTINGS_AUTOFIRE_COUNT] =
{
    "Off",
    "Slow (5 per second)",
    "Medium (8 per second)",
    "Fast (12 per second)"
};

static const char* controller_options[GAME_CONTROLLER_MAX_DEVICES + 1];
static bool is_changed = false; // By the user. Otherwise OK would forget a joystick whose controller isn't connected
static bool is_list_requested = false;
static Settings_Autofire autofire = SETTINGS_AUTOFIRE_OFF;
static bool has_mouse = false;
static bool has_middle_capture = false;

static void controller_list_click(void);
static void interface_list_click(void);

static UI_List controller_lists[JOYSTICK_COUNT] =
{
    { "Connected controllers", 200.0f, 0.0f, UI_LIST_SHOW_SELECTION, 0, controller_options, NULL, 0, controller_list_click },
    { "Connected controllers", 200.0f, 0.0f, UI_LIST_SHOW_SELECTION, 0, controller_options, NULL, 0, controller_list_click }
};

static UI_List interface_lists[JOYSTICK_COUNT] =
{
    { "Joystick 1", 140.0f, 0.0f, UI_LIST_SHOW_SELECTION, JOYSTICK_TYPE_COUNT, Joystick_interface_options, NULL, 0, interface_list_click },
    { "Joystick 2", 140.0f, 0.0f, UI_LIST_SHOW_SELECTION, JOYSTICK_TYPE_COUNT, Joystick_interface_options, NULL, 0, interface_list_click }
};

// If both joysticks have the same row selected, the one that wasn't clicked goes back to (None)
static void clear_other_list(UI_List* lists)
{
    if (lists[0].selected_index == lists[1].selected_index)
    {
        UI_List* other = UI_hover_sender == &lists[0] ? &lists[1] : &lists[0];
        other->selected_index = 0;
    }
}

static void controller_list_click(void)
{
    is_changed = true;
    clear_other_list(controller_lists);
}

static void interface_list_click(void)
{
    is_changed = true;

    // There are two Sinclair interfaces, one for each joystick
    if (interface_lists[0].selected_index != JOYSTICK_TYPE_SINCLAIR)
    {
        clear_other_list(interface_lists);
    }
}

static const char* get_autofire_option(int index)
{
    return AUTOFIRE_OPTIONS[index];
}

static void select_autofire(int index)
{
    autofire = (Settings_Autofire)index;
}

static void mouse_click(void)
{
    has_mouse = !has_mouse;
}

static void middle_capture_click(void)
{
    has_middle_capture = !has_middle_capture;
}

static void apply(void)
{
    Settings_current.devices.autofire = autofire;
    Settings_current.devices.kempston_mouse = has_mouse;
    Settings_current.devices.mouse_middle_button_capture = has_middle_capture;

    if (!is_changed)
    {
        return;
    }

    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        Settings_Joystick* joystick = &Settings_current.devices.joysticks[i];
        const int controller = controller_lists[i].selected_index;
        const int type = interface_lists[i].selected_index;

        if (controller == 0 || type == JOYSTICK_TYPE_NONE)
        {
            joystick->path[0] = '\0';
            joystick->type = JOYSTICK_TYPE_NONE;
        }
        else
        {
            strncpy(joystick->path, Game_controller_devices[controller - 1].path, SETTINGS_DEVICE_PATH_SIZE);
            joystick->type = type;
        }
    }

    Game_controller_update_devices(false);
}

static void render(const UI_Window* window, float x, float y)
{
    const float left_x = x;
    const float right_x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING;

    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        const float top_y = y;
        const float interface_x = right_x - interface_lists[i].width;
        const float arrow_x = interface_x - ARROW_WIDTH;

        // It takes the rest of the page, so the other list ends where the buttons do. The width set by load is the least it needs
        controller_lists[i].width = arrow_x - UI_theme_current->CONTROLS_MARGIN - left_x;

        x = left_x;
        UI_list_render(window, &controller_lists[i], &x, &y);

        UI_text_render(UI_TEXT_ICON_LARGE_RIGHT_ARROW, arrow_x, top_y + 2.0f, UI_theme_current->CONTROLS_TEXT_COLOR);

        x = interface_x;
        y = top_y;
        UI_list_render(window, &interface_lists[i], &x, &y);

        y += UI_theme_current->WINDOW_CLIENT_PADDING;
    }

    x = left_x;
    UI_text_render("Autofire", x, y + UI_theme_current->BUTTON_TOP_PADDING, UI_theme_current->CONTROLS_TEXT_COLOR);
    x += UI_text_width("Autofire") + UI_theme_current->WINDOW_CLIENT_PADDING;
    if (UI_dropdown_render(window, &(UI_Dropdown){ AUTOFIRE_WIDTH, 0, SETTINGS_AUTOFIRE_COUNT, autofire, get_autofire_option, select_autofire }, &x, &y))
    {
        UI_set_tooltip("Repeats the fire button of both joysticks while you hold it");
    }
    y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    x = left_x;
    if (UI_check_render(window, &(UI_Check){ "Kempston mouse", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, has_mouse, mouse_click }, &x, &y))
    {
        UI_set_tooltip(has_middle_capture ? "Press the middle button on the screen to use it, and again or Esc to release it" : "Click the screen to use it, and press Esc to release it");
    }

    x += UI_text_width("Kempston mouse") + UI_theme_current->WINDOW_CLIENT_PADDING;
    UI_check_render(window, &(UI_Check){ "Capture it with the middle button", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, has_mouse ? 0 : UI_CHECK_DISABLED, has_middle_capture, middle_capture_click }, &x, &y);
}

static void load(void)
{
    is_changed = false;
    is_list_requested = false;
    autofire = Settings_current.devices.autofire;
    has_mouse = Settings_current.devices.kempston_mouse;
    has_middle_capture = Settings_current.devices.mouse_middle_button_capture;

    float width = 200.0f;
    controller_options[0] = "(None)";
    for (int i = 0; i < Game_controller_devices_count; i++)
    {
        const float option_width = UI_text_width(Game_controller_devices[i].description);
        if (option_width > width)
        {
            width = option_width;
        }
        controller_options[i + 1] = Game_controller_devices[i].description;
    }

    const int controller_count = Game_controller_devices_count + 1;
    const float height = UI_theme_current->LIST_ROW_HEIGHT * (float)(max(controller_count, JOYSTICK_TYPE_COUNT) + 1);

    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        const Settings_Joystick* joystick = &Settings_current.devices.joysticks[i];
        UI_List* controllers = &controller_lists[i];
        UI_List* interfaces = &interface_lists[i];

        controllers->count = controller_count;
        controllers->width = width + (UI_theme_current->LIST_ROW_LEFT_PADDING + UI_theme_current->LIST_SELECTED_MARK_LEFT_MARGIN) * 2.0f;
        controllers->height = height;
        controllers->selected_index = 0;
        interfaces->height = height;
        interfaces->selected_index = JOYSTICK_TYPE_NONE;

        for (int j = 0; j < Game_controller_devices_count; j++)
        {
            if (strncmp(joystick->path, Game_controller_devices[j].path, SETTINGS_DEVICE_PATH_SIZE) == 0)
            {
                controllers->selected_index = j + 1;
                interfaces->selected_index = joystick->type;
            }
        }
    }

    UI_settings_joystick.width = controller_lists[0].width + UI_theme_current->CONTROLS_MARGIN + ARROW_WIDTH + interface_lists[0].width;
    UI_settings_joystick.height = (height + UI_theme_current->WINDOW_CLIENT_PADDING) * 2.0f + UI_theme_current->BUTTON_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING + UI_theme_current->TOOL_BUTTON_SIZE;
}

// The controllers can have changed since the last list. The page shows that one until the new one is ready
static void show(void)
{
    if (!is_list_requested)
    {
        is_list_requested = true;
        Game_controller_update_devices(false);
    }
}

UI_SettingsPage UI_settings_joystick =
{
    UI_TEXT_ICON_JOYSTICK " Joysticks", 0.0f, 0.0f, load, show, render, NULL, NULL, apply
};

void UI_settings_joystick_refresh(void)
{
    if (UI_window_find_index(&UI_window_settings) == -1)
    {
        return;
    }

    const bool was_requested = is_list_requested;
    const Settings_Autofire previous_autofire = autofire;
    const bool had_mouse = has_mouse;
    const bool had_middle_capture = has_middle_capture;
    load();
    is_list_requested = was_requested;
    autofire = previous_autofire;
    has_mouse = had_mouse;
    has_middle_capture = had_middle_capture;
    UI_window_settings_update_size();
}
