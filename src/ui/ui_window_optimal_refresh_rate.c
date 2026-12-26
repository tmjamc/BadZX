#include "ui_window_optimal_refresh_rate.h"

#include <stdlib.h>
#include <stdbool.h>
#include "ui_theme.h"
#include "ui_main.h"
#include "ui_text.h"
#include "ui_check.h"
#include "ui_button.h"
#include "settings.h"
#include "str.h"
#include "win_app.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static DEVMODE current_mode;
static DEVMODE* optimal_modes = NULL;
static UI_Check* optimal_mode_checks = NULL;
static int optimal_modes_count = 0;

static bool change_back = true;
static bool dont_show_again = false;
static bool display_mode_changed = false;

static void check_change_refresh_rate(void)
{
    if (UI_hover_sender == NULL)
    {
        return;
    }

    UI_Check* check = (UI_Check*)UI_hover_sender;
    check->checked = 1 - check->checked;

    if (!check->checked)
    {
        return;
    }

    for (int i = 0; i < optimal_modes_count; i++)
    {
        if (optimal_mode_checks + i == UI_hover_sender)
        {
            continue;
        }

        optimal_mode_checks[i].checked = 0;
    }
}

static void check_change_back(void)
{
    change_back = !change_back;
}

static void check_dont_show_again(void)
{
    dont_show_again = !dont_show_again;
}

static void button_cancel_click(void)
{
    UI_window_close(&UI_window_optimal_refresh_rate, true);
}

static void button_ok_click(void)
{
    for (int i = 0; i < optimal_modes_count; i++)
    {
        if (optimal_mode_checks[i].checked)
        {
            ChangeDisplaySettingsA(&optimal_modes[i], CDS_UPDATEREGISTRY);
            display_mode_changed = true;
            WinApp_update_full_screen(); // It can follow the new rate
            break;
        }
    }

    if (dont_show_again)
    {
        Settings_current.display.check_refresh_rate = 0;
    }

    UI_window_close(&UI_window_optimal_refresh_rate, true);
}

static void render(UI_Window* window)
{
    window->height = 240.0f + optimal_modes_count * (UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN);

    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    const float left_x = x;
    UI_text_render("Your monitor supports a refresh rate compatible with PAL (50 Hz).\nUsing it is recommended for a better experience, especially in demos\nand smooth-scrolling games.", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    y += UI_text_line_height() * 3.0f + UI_theme_current->WINDOW_CLIENT_PADDING;
    for (int i = 0; i < optimal_modes_count; i++)
    {
        x = left_x;
        UI_check_render(window, &optimal_mode_checks[i], &x, &y);
        y += UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN;
    }

    x = left_x;
    UI_check_render(window, &(UI_Check){ "Change back to the previous refresh rate after exiting the emulator", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, change_back, check_change_back }, &x, &y);

    x = left_x;
    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->TOOL_BUTTON_SIZE;
    UI_check_render(window, &(UI_Check){ "Don't show again", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, dont_show_again, check_dont_show_again }, &x, &y);

    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - 200.0f;
    y -= 4.0f;
    UI_button_render(window, &(UI_Button){ "OK", 100.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_ok_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Cancel", 100.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_cancel_click }, &x, &y);
}

UI_Window UI_window_optimal_refresh_rate =
{
    "Change refresh rate", 0.0f, 0.0f, 500.0f, 0.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render,
    .on_accept = button_ok_click
};

void UI_window_optimal_refresh_rate_check(void)
{
    if (!Settings_current.display.check_refresh_rate)
    {
        return;
    }

    current_mode.dmSize = sizeof(DEVMODE);

    EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &current_mode);

    if (current_mode.dmDisplayFrequency % 50 == 0)
    {
        return;
    }

    optimal_modes_count = 0;
    optimal_modes = NULL;
    DEVMODE mode;
    mode.dmSize = sizeof(DEVMODE);
    for (int i = 0; EnumDisplaySettingsA(NULL, i, &mode); i++)
    {
        if (mode.dmPelsWidth == current_mode.dmPelsWidth && mode.dmPelsHeight == current_mode.dmPelsHeight && mode.dmDisplayFrequency % 50 == 0)
        {
            DEVMODE* modes = realloc(optimal_modes, sizeof(DEVMODE) * (optimal_modes_count + 1));
            if (modes == NULL)
            {
                break;
            }
            optimal_modes = modes;
            optimal_modes[optimal_modes_count] = mode;
            optimal_modes_count++;
        }
    }

    if (!optimal_modes_count)
    {
        return;
    }

    // Without memory the window isn't shown: the emulator works the same at any refresh rate
    optimal_mode_checks = calloc(optimal_modes_count, sizeof(UI_Check));
    if (optimal_mode_checks == NULL)
    {
        UI_window_optimal_refresh_rate_clean_up();
        return;
    }
    for (int i = 0; i < optimal_modes_count; i++)
    {
        optimal_mode_checks[i] = (UI_Check){ string_format("Change refresh rate to %d Hz", (int)(optimal_modes[i].dmDisplayFrequency)), 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, i == optimal_modes_count - 1, check_change_refresh_rate };
        if (optimal_mode_checks[i].text == NULL)
        {
            UI_window_optimal_refresh_rate_clean_up();
            return;
        }
    }

    UI_window_optimal_refresh_rate.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;

    UI_window_open(&UI_window_optimal_refresh_rate);
}

void UI_window_optimal_refresh_rate_change_back(void)
{
    if (display_mode_changed && change_back)
    {
        ChangeDisplaySettingsA(&current_mode, CDS_UPDATEREGISTRY);
    }
}

void UI_window_optimal_refresh_rate_clean_up(void)
{
    if (optimal_mode_checks != NULL)
    {
        for (int i = 0; i < optimal_modes_count; i++)
        {
            free((char*)optimal_mode_checks[i].text); // Made by string_format
        }
        free(optimal_mode_checks);
        optimal_mode_checks = NULL;
    }

    free(optimal_modes);
    optimal_modes = NULL;
    optimal_modes_count = 0;
}
