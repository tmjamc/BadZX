#include "ui_window_optimal_refresh_rate.h"

#include <stdbool.h>
#include <stdio.h>
#include "ui_theme.h"
#include "ui_main.h"
#include "ui_text.h"
#include "ui_check.h"
#include "ui_button.h"
#include "settings.h"
#include "win_app.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define CHECK_TEXT_SIZE 48

static UI_Check rate_checks[WINAPP_REFRESH_RATES_MAX];
static char rate_check_texts[WINAPP_REFRESH_RATES_MAX][CHECK_TEXT_SIZE];

static bool change_back = true;
static bool dont_show_again = false;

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

    for (int i = 0; i < WinApp_refresh_rate_count; i++)
    {
        if (rate_checks + i == UI_hover_sender)
        {
            continue;
        }

        rate_checks[i].checked = 0;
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
    for (int i = 0; i < WinApp_refresh_rate_count; i++)
    {
        if (rate_checks[i].checked)
        {
            WinApp_set_refresh_rate(WinApp_refresh_rates[i], change_back);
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
    window->height = 240.0f + WinApp_refresh_rate_count * (UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN);

    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    const float left_x = x;
    UI_text_render("Your monitor supports a refresh rate compatible with PAL (50 Hz).\nUsing it is recommended for a better experience, especially in demos\nand smooth-scrolling games.", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    y += UI_text_line_height() * 3.0f + UI_theme_current->WINDOW_CLIENT_PADDING;
    for (int i = 0; i < WinApp_refresh_rate_count; i++)
    {
        x = left_x;
        UI_check_render(window, &rate_checks[i], &x, &y);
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
    if (!Settings_current.display.check_refresh_rate || WinApp_refresh_rate_count == 0)
    {
        return;
    }

    for (int i = 0; i < WinApp_refresh_rate_count; i++)
    {
        snprintf(rate_check_texts[i], CHECK_TEXT_SIZE, "Change refresh rate to %d Hz", WinApp_refresh_rates[i]);
        rate_checks[i] = (UI_Check){ rate_check_texts[i], 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, i == WinApp_refresh_rate_count - 1, check_change_refresh_rate };
    }

    UI_window_optimal_refresh_rate.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;

    UI_window_open(&UI_window_optimal_refresh_rate);
}
