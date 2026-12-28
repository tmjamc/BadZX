#include "ui_settings_window.h"

#include <stdbool.h>
#include <stddef.h>
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_check.h"
#include "ui_dropdown.h"
#include "settings.h"
#include "display.h"
#include "app.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define UI_SCALE_COUNT 6
#define DROPDOWN_WIDTH 102.0f

static int ui_scale_index;
static bool full_screen;
static bool last_full_screen; // The one of Settings_current, which its shortcut also changes while the window is open
static bool check_refresh_rate;

static const int ui_scales[UI_SCALE_COUNT] = { SETTINGS_DEFAULT_DISPLAY_UI_SCALE, 100, 125, 150, 175, 200 };
static const char* const ui_scale_options[UI_SCALE_COUNT] = { "auto", "100 %", "125 %", "150 %", "175 %", "200 %" };

static void set_ui_scale_index(int ui_scale)
{
    ui_scale_index = 0;
    for (int i = 0; i < UI_SCALE_COUNT; i++)
    {
        if (ui_scales[i] == ui_scale)
        {
            ui_scale_index = i;
            break;
        }
    }
}

static void follow_full_screen(void)
{
    if (Settings_current.display.full_screen != last_full_screen)
    {
        last_full_screen = Settings_current.display.full_screen;
        full_screen = last_full_screen;
    }
}

static void load(void)
{
    set_ui_scale_index(Settings_current.display.ui_scale);
    full_screen = last_full_screen = Settings_current.display.full_screen;
    check_refresh_rate = Settings_current.display.check_refresh_rate;
}

static void set_defaults(void)
{
    set_ui_scale_index(SETTINGS_DEFAULT_DISPLAY_UI_SCALE);
    full_screen = SETTINGS_DEFAULT_DISPLAY_FULL_SCREEN;
    check_refresh_rate = SETTINGS_DEFAULT_DISPLAY_CHECK_REFRESH_RATE;
}

static void apply(void)
{
    if (Settings_current.display.ui_scale != ui_scales[ui_scale_index])
    {
        Settings_current.display.ui_scale = ui_scales[ui_scale_index];
        App_update_ui_scale();
    }

    follow_full_screen();
    if (Settings_current.display.full_screen != full_screen)
    {
        Settings_current.display.full_screen = full_screen;
        Display_set_full_screen(full_screen);
    }

    Settings_current.display.check_refresh_rate = check_refresh_rate;
}

static const char* get_ui_scale_option(int index)
{
    return ui_scale_options[index];
}

static void select_ui_scale(int index)
{
    ui_scale_index = index;
}

static void check_full_screen_click(void)
{
    full_screen = !full_screen;
}

static void check_refresh_rate_click(void)
{
    check_refresh_rate = !check_refresh_rate;
}

static void render(const UI_Window* window, float x, float y)
{
    follow_full_screen();

    const float left_x = x;

    UI_text_render("UI scale:", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    x += 162.0f;
    UI_dropdown_render(window, &(UI_Dropdown){ DROPDOWN_WIDTH, 0, UI_SCALE_COUNT, ui_scale_index, get_ui_scale_option, select_ui_scale }, &x, &y);

    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){ "Full screen", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, full_screen, check_full_screen_click }, &x, &y);

    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){ "Check refresh rate at startup", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, check_refresh_rate, check_refresh_rate_click }, &x, &y);
}

UI_SettingsPage UI_settings_window =
{
    UI_TEXT_ICON_WINDOWED " Window", 264.0f, 92.0f, load, NULL, render, NULL, set_defaults, apply
};
