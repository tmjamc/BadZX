#include "ui_window_screenshot.h"

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "compiler.h"
#include "screenshot.h"
#include "settings.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_check.h"
#include "ui_button.h"
#include "ui_settings_display.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define TEXT_SIZE         64
#define MIN_CONTENT_WIDTH 328.0f
#define BUTTON_WIDTH      80.0f
#define CHECK_COUNT       4

static char shown_text[TEXT_SIZE];
static char raw_text[TEXT_SIZE];
static bool raw; // One of the two is always chosen: as shown, or raw
static bool include_border;
static bool disable_gigascreen;

static void update_raw_text(void)
{
    int width;
    int height;
    Screenshot_get_raw_size(include_border, &width, &height);
    snprintf(raw_text, TEXT_SIZE, "Raw: %d x %d", width, height);
}

static void shown_click(void)
{
    raw = false;
}

static void raw_click(void)
{
    raw = true;
}

static void include_border_click(void)
{
    include_border = !include_border;
    update_raw_text();
}

static void disable_gigascreen_click(void)
{
    disable_gigascreen = !disable_gigascreen;
}

static void button_ok_click(void)
{
    Settings_current.display.screenshot_raw = raw;
    Settings_current.display.screenshot_border = include_border;
    Settings_current.display.screenshot_disable_gigascreen = disable_gigascreen;
    Screenshot_save(raw, include_border, disable_gigascreen);

    UI_window_close(&UI_window_screenshot, true);
}

static void button_cancel_click(void)
{
    UI_window_close(&UI_window_screenshot, true);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    const float left_x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float x = left_x;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;
    UI_check_render(window, &(UI_Check){ shown_text, 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, !raw, shown_click }, &x, &y);

    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){ raw_text, 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, raw, raw_click }, &x, &y);

    // Only for the raw picture: the other one is as the display settings say
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    const uint16_t border_flags = raw ? 0 : UI_CHECK_DISABLED;
    UI_check_render(window, &(UI_Check){ "Include border", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, border_flags, include_border, include_border_click }, &x, &y);

    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    const uint16_t gigascreen_flags = raw && Screenshot_has_gigascreen ? 0 : UI_CHECK_DISABLED;
    UI_check_render(window, &(UI_Check){ "Disable GigaScreen", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, gigascreen_flags, disable_gigascreen, disable_gigascreen_click }, &x, &y);

    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - BUTTON_WIDTH * 2.0f;
    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){ "OK", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_ok_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Cancel", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_cancel_click }, &x, &y);
}

UI_Window UI_window_screenshot =
{
    "Take screenshot", 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render, Screenshot_discard,
    .on_accept = button_ok_click
};

void UI_window_screenshot_open(void)
{
    raw = Settings_current.display.screenshot_raw;
    include_border = Settings_current.display.screenshot_border;
    disable_gigascreen = Settings_current.display.screenshot_disable_gigascreen;
    snprintf(shown_text, TEXT_SIZE, "As shown: %d x %d, %s", Screenshot_shown_width, Screenshot_shown_height, UI_settings_display_get_shader_name(Settings_current.display.shader_id));
    update_raw_text();

    const float content_width = max(MIN_CONTENT_WIDTH, UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN + UI_text_width(shown_text));
    UI_window_screenshot.width = content_width + UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f;
    UI_window_screenshot.height = UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->TOOL_BUTTON_SIZE * CHECK_COUNT + UI_theme_current->CONTROLS_MARGIN * (CHECK_COUNT - 1) +
        UI_theme_current->BUTTON_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING * 3.0f;
    UI_window_screenshot.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    UI_window_open(&UI_window_screenshot);
}
