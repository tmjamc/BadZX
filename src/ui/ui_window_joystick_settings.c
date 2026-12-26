#include "ui_window_joystick_settings.h"

#include <stdlib.h>
#include <string.h>
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_main.h"
#include "ui_list.h"
#include "ui_button.h"
#include "game_controller.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static const char* controller_options[GAME_CONTROLLER_MAX_DEVICES + 1];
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
    clear_other_list(controller_lists);
}

static void interface_list_click(void)
{
    // There are two Sinclair interfaces, one for each joystick
    if (interface_lists[0].selected_index != JOYSTICK_TYPE_SINCLAIR)
    {
        clear_other_list(interface_lists);
    }
}

static void button_ok_click(void)
{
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

    UI_window_close(&UI_window_joystick_settings, true);
    Game_controller_update_devices(false, false);
}

static void button_cancel_click(void)
{
    UI_window_close(&UI_window_joystick_settings, true);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    const float left_x = x;

    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        const float top_y = y;

        x = left_x;
        UI_list_render(window, &controller_lists[i], &x, &y);

        x += controller_lists[i].width + UI_theme_current->CONTROLS_MARGIN;
        y = top_y;
        UI_text_render(UI_TEXT_ICON_LARGE_RIGHT_ARROW, x, y + 2.0f, UI_theme_current->CONTROLS_TEXT_COLOR);

        x += 30.0f;
        UI_list_render(window, &interface_lists[i], &x, &y);

        y += UI_theme_current->WINDOW_CLIENT_PADDING;
    }

    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - 160.0f;
    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){ "OK", 80.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_ok_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Cancel", 80.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_cancel_click }, &x, &y);
}

UI_Window UI_window_joystick_settings =
{
    "Joystick settings", 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render,
    .on_accept = button_ok_click
};

void UI_window_joystick_settings_refresh(void)
{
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

    UI_window_joystick_settings.width = width + 236.0f;
    UI_window_joystick_settings.height = height * 2.0f + 136.0f;
}

void UI_window_joystick_settings_open(void)
{
    if (UI_modal_count)
    {
        return;
    }

    UI_window_joystick_settings.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    Game_controller_update_devices(false, true);
}
