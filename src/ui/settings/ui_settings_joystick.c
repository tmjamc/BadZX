#include "ui_settings_joystick.h"

#include <stdlib.h>
#include <string.h>
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_main.h"
#include "ui_check.h"
#include "ui_dropdown.h"
#include "game_controller.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define LABEL_WIDTH      90.0f
#define CONTROLLER_WIDTH 238.0f // The autofire too
#define ARROW_WIDTH      22.0f
#define INTERFACE_WIDTH  130.0f

static const char* AUTOFIRE_OPTIONS[SETTINGS_AUTOFIRE_COUNT] =
{
    "Off",
    "Slow (5 per second)",
    "Medium (8 per second)",
    "Fast (12 per second)"
};

static const char* controller_options[GAME_CONTROLLER_MAX_DEVICES + 1];
static int controllers[JOYSTICK_COUNT]; // Of the options, 0 is none
static int interfaces[JOYSTICK_COUNT];  // JOYSTICK_TYPE_*
static bool is_changed = false; // By the user. Otherwise OK would forget a joystick whose controller isn't connected
static bool is_list_requested = false;
static Settings_Autofire autofire = SETTINGS_AUTOFIRE_OFF;
static bool has_mouse = false;
static bool has_middle_capture = false;

static const char* get_controller_option(int index)
{
    return controller_options[index];
}

static const char* get_interface_option(int index)
{
    return Joystick_interface_options[index];
}

// If the other joystick has the same one, it goes back to (None)
static void select_controller(int joystick, int index)
{
    // The controller may have been disconnected with the list open
    if (index > Game_controller_devices_count)
    {
        return;
    }

    is_changed = true;
    controllers[joystick] = index;
    if (controllers[1 - joystick] == index)
    {
        controllers[1 - joystick] = 0;
    }
}

static void select_interface(int joystick, int index)
{
    is_changed = true;
    interfaces[joystick] = index;

    // There are two Sinclair interfaces, one for each joystick
    if (index != JOYSTICK_TYPE_SINCLAIR && interfaces[1 - joystick] == index)
    {
        interfaces[1 - joystick] = JOYSTICK_TYPE_NONE;
    }
}

static void select_controller_1(int index)
{
    select_controller(0, index);
}

static void select_controller_2(int index)
{
    select_controller(1, index);
}

static void select_interface_1(int index)
{
    select_interface(0, index);
}

static void select_interface_2(int index)
{
    select_interface(1, index);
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
        const int controller = controllers[i];
        const int type = interfaces[i];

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

static void render_joystick(const UI_Window* window, int joystick, float x, float y)
{
    static const char* LABELS[JOYSTICK_COUNT] = { "Joystick 1:", "Joystick 2:" };
    static void (*const SELECT_CONTROLLER[JOYSTICK_COUNT])(int index) = { select_controller_1, select_controller_2 };
    static void (*const SELECT_INTERFACE[JOYSTICK_COUNT])(int index) = { select_interface_1, select_interface_2 };

    UI_text_render(LABELS[joystick], x, y + UI_theme_current->BUTTON_TOP_PADDING, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += LABEL_WIDTH;
    UI_dropdown_render(window, &(UI_Dropdown){ CONTROLLER_WIDTH, 0, Game_controller_devices_count + 1, controllers[joystick], get_controller_option, SELECT_CONTROLLER[joystick] }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_text_render(UI_TEXT_ICON_LARGE_RIGHT_ARROW, x, y + UI_theme_current->BUTTON_TOP_PADDING, UI_theme_current->CONTROLS_TEXT_COLOR);

    x += ARROW_WIDTH;
    if (UI_dropdown_render(window, &(UI_Dropdown){ INTERFACE_WIDTH, 0, JOYSTICK_TYPE_COUNT, interfaces[joystick], get_interface_option, SELECT_INTERFACE[joystick] }, &x, &y))
    {
        UI_set_tooltip("The joystick of the Spectrum that it emulates");
    }
}

static void render(const UI_Window* window, float x, float y)
{
    const float left_x = x;

    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        render_joystick(window, i, x, y);
        y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    }

    UI_text_render("Autofire:", x, y + UI_theme_current->BUTTON_TOP_PADDING, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    x += LABEL_WIDTH;
    if (UI_dropdown_render(window, &(UI_Dropdown){ CONTROLLER_WIDTH, 0, SETTINGS_AUTOFIRE_COUNT, autofire, get_autofire_option, select_autofire }, &x, &y))
    {
        UI_set_tooltip("Repeats the fire button of both joysticks while you hold it");
    }

    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    if (UI_check_render(window, &(UI_Check){ "Kempston mouse", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, has_mouse, mouse_click }, &x, &y))
    {
        UI_set_tooltip(has_middle_capture ? "Press the middle button on the screen to use it, and again or Esc to release it" : "Click the screen to use it, and press Esc to release it");
    }

    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){ "Capture it with the middle button", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, has_mouse ? 0 : UI_CHECK_DISABLED, has_middle_capture, middle_capture_click }, &x, &y);
}

static void load(void)
{
    is_changed = false;
    is_list_requested = false;
    autofire = Settings_current.devices.autofire;
    has_mouse = Settings_current.devices.kempston_mouse;
    has_middle_capture = Settings_current.devices.mouse_middle_button_capture;

    controller_options[0] = "(None)";
    for (int i = 0; i < Game_controller_devices_count; i++)
    {
        controller_options[i + 1] = Game_controller_devices[i].description;
    }

    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        const Settings_Joystick* joystick = &Settings_current.devices.joysticks[i];
        controllers[i] = 0;
        interfaces[i] = JOYSTICK_TYPE_NONE;

        for (int j = 0; j < Game_controller_devices_count; j++)
        {
            if (strncmp(joystick->path, Game_controller_devices[j].path, SETTINGS_DEVICE_PATH_SIZE) == 0)
            {
                controllers[i] = j + 1;
                interfaces[i] = joystick->type;
            }
        }
    }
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
    UI_TEXT_ICON_JOYSTICK " Joysticks", 488.0f, 164.0f, load, show, render, NULL, NULL, apply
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
}
