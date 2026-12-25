#include "ui_window_joystick_settings.h"

#include <stdlib.h>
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

static const char* controlers_options[GAME_CONTROLLER_MAX_DEVICES + 1];
static void controlers_1_list_click(void);
static void controlers_2_list_click(void);
static void joystick_1_list_click(void);
static void joystick_2_list_click(void);

static UI_List controlers_1_list =
{
    "Connected controllers", 200.0f, 0.0f, UI_LIST_SHOW_SELECTION, 0, controlers_options, NULL, 0, controlers_1_list_click
};

static UI_List controlers_2_list =
{
    "Connected controllers", 200.0f, 0.0f, UI_LIST_SHOW_SELECTION, 0, controlers_options, NULL, 0, controlers_2_list_click
};

static UI_List joystick_1_list =
{
    "Joystick 1", 140.0f, 0.0f, UI_LIST_SHOW_SELECTION, JOYSTICK_TYPE_COUNT, Joystick_interface_options, NULL, 0, joystick_1_list_click
};

static UI_List joystick_2_list =
{
    "Joystick 2", 140.0f, 0.0f, UI_LIST_SHOW_SELECTION, JOYSTICK_TYPE_COUNT, Joystick_interface_options, NULL, 0, joystick_2_list_click
};

static void controlers_1_list_click(void)
{
    if (controlers_1_list.selected_index == controlers_2_list.selected_index && controlers_1_list.selected_index != 0)
    {
        controlers_2_list.selected_index = 0;
    }
}

static void controlers_2_list_click(void)
{
    if (controlers_1_list.selected_index == controlers_2_list.selected_index && controlers_1_list.selected_index != 0)
    {
        controlers_1_list.selected_index = 0;
    }
}

static void joystick_1_list_click(void)
{
    if (joystick_1_list.selected_index == joystick_2_list.selected_index && joystick_1_list.selected_index != JOYSTICK_TYPE_NONE && joystick_2_list.selected_index != JOYSTICK_TYPE_NONE && joystick_1_list.selected_index != JOYSTICK_TYPE_SINCLAIR && joystick_2_list.selected_index != JOYSTICK_TYPE_SINCLAIR)
    {
        joystick_2_list.selected_index = JOYSTICK_TYPE_NONE;
    }
}

static void joystick_2_list_click(void)
{
    if (joystick_1_list.selected_index == joystick_2_list.selected_index && joystick_1_list.selected_index != JOYSTICK_TYPE_NONE && joystick_2_list.selected_index != JOYSTICK_TYPE_NONE && joystick_1_list.selected_index != JOYSTICK_TYPE_SINCLAIR && joystick_2_list.selected_index != JOYSTICK_TYPE_SINCLAIR)
    {
        joystick_1_list.selected_index = JOYSTICK_TYPE_NONE;
    }
}

static void button_ok_click(void)
{
    if (controlers_1_list.selected_index == 0 || joystick_1_list.selected_index == 0)
    {
        Settings_current.devices.joysticks[0].path[0] = '\0';
        Settings_current.devices.joysticks[0].type = 0;
    }
    else
    {
        strncpy(Settings_current.devices.joysticks[0].path, Game_controller_devices[controlers_1_list.selected_index - 1].path, SETTINGS_DEVICE_PATH_SIZE);
        Settings_current.devices.joysticks[0].type = joystick_1_list.selected_index;
    }

    if (controlers_2_list.selected_index == 0 || joystick_2_list.selected_index == 0)
    {
        Settings_current.devices.joysticks[1].path[0] = '\0';
        Settings_current.devices.joysticks[1].type = 0;
    }
    else
    {
        strncpy(Settings_current.devices.joysticks[1].path, Game_controller_devices[controlers_2_list.selected_index - 1].path, SETTINGS_DEVICE_PATH_SIZE);
        Settings_current.devices.joysticks[1].type = joystick_2_list.selected_index;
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

    float left_x = x;
    float top_y = y;

    UI_list_render(window, &controlers_1_list, &x, &y);

    x += controlers_1_list.width + UI_theme_current->CONTROLS_MARGIN;
    y = top_y;
    UI_text_render(UI_TEXT_ICON_LARGE_RIGHT_ARROW, x, y + 2.0f, UI_theme_current->CONTROLS_TEXT_COLOR);

    x += 30.0f;
    y = top_y;
    UI_list_render(window, &joystick_1_list, &x, &y);

    top_y = y + UI_theme_current->WINDOW_CLIENT_PADDING;

    x = left_x;
    y = top_y;
    UI_list_render(window, &controlers_2_list, &x, &y);

    x += controlers_2_list.width + UI_theme_current->CONTROLS_MARGIN;
    y = top_y;
    UI_text_render(UI_TEXT_ICON_LARGE_RIGHT_ARROW, x, y + 2.0f, UI_theme_current->CONTROLS_TEXT_COLOR);

    x += 30.0f;
    y = top_y;
    UI_list_render(window, &joystick_2_list, &x, &y);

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
    controlers_1_list.count = Game_controller_devices_count + 1;
    controlers_2_list.count = controlers_1_list.count;
    controlers_options[0] = "(None)";
    for (int i = 0; i < Game_controller_devices_count; i++)
    {
        const float option_width = UI_text_width(Game_controller_devices[i].description);
        if (option_width > width)
        {
            width = option_width;
        }
        controlers_options[i + 1] = Game_controller_devices[i].description;
    }
    controlers_1_list.width = width + (UI_theme_current->LIST_ROW_LEFT_PADDING + UI_theme_current->LIST_SELECTED_MARK_LEFT_MARGIN) * 2.0f;
    controlers_2_list.width = controlers_1_list.width;

    float height = max(UI_theme_current->LIST_ROW_HEIGHT * (float)(controlers_1_list.count + 1), UI_theme_current->LIST_ROW_HEIGHT * (float)(joystick_1_list.count + 1));
    controlers_1_list.height = height;
    controlers_2_list.height = height;
    joystick_1_list.height = height;
    joystick_2_list.height = height;

    controlers_1_list.selected_index = 0;
    controlers_2_list.selected_index = 0;
    joystick_1_list.selected_index = 0;
    joystick_2_list.selected_index = 0;

    for (int i = 1; i < controlers_1_list.count; i++)
    {
        if (strncmp(Settings_current.devices.joysticks[0].path, Game_controller_devices[i - 1].path, SETTINGS_DEVICE_PATH_SIZE) == 0)
        {
            controlers_1_list.selected_index = i;
            joystick_1_list.selected_index = Settings_current.devices.joysticks[0].type;
        }
        if (strncmp(Settings_current.devices.joysticks[1].path, Game_controller_devices[i - 1].path, SETTINGS_DEVICE_PATH_SIZE) == 0)
        {
            controlers_2_list.selected_index = i;
            joystick_2_list.selected_index = Settings_current.devices.joysticks[1].type;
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
