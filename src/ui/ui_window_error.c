#include "ui_window_error.h"

#include <stdio.h>
#include <string.h>
#include "glad/gl.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_button.h"
#include "str.h"
#include "app.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MESSAGE_SIZE      4096
#define MIN_WIDTH         360.0f
#define VIEWPORT_MARGIN   20.0f
#define OK_BUTTON_WIDTH   100.0f

static char message[MESSAGE_SIZE];

static void button_ok_click(void)
{
    message[0] = '\0';
    UI_window_close(&UI_window_error, true);
}

// The window fits the text, up to the size of the viewport
static void update_size(void)
{
    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;
    const float width = UI_text_width(message) + padding * 2.0f;
    const float max_width = UI_viewport_width - VIEWPORT_MARGIN * 2.0f;

    UI_window_error.width = width < MIN_WIDTH ? MIN_WIDTH : (width > max_width ? max_width : width);
    UI_window_error.height = UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + padding + UI_text_line_height() * (float)(1 + string_count_char_occurrences(message, '\n')) +
        padding + UI_theme_current->BUTTON_HEIGHT + padding;
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    // A line, as the folder of a file, can be wider than the viewport
    UI_set_scissor(x, y, window->width - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f, window->height - UI_theme_current->WINDOW_TITLE_BAR_HEIGHT - UI_theme_current->WINDOW_CLIENT_PADDING);
    UI_text_render(message, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
    glDisable(GL_SCISSOR_TEST);

    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - OK_BUTTON_WIDTH;
    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){ "OK", OK_BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_ok_click }, &x, &y);
}

UI_Window UI_window_error =
{
    "Error", 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render,
    .on_accept = button_ok_click
};

void UI_window_error_show(const char* text)
{
    if (!UI_initialized)
    {
        App_show_error(text);
        return;
    }

    if (UI_window_find_index(&UI_window_error) == -1)
    {
        snprintf(message, sizeof(message), UI_TEXT_ICON_WARNING " %s", text);
        update_size();
        UI_window_error.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
        UI_window_open(&UI_window_error);
        return;
    }

    const size_t length = strlen(message);
    snprintf(message + length, sizeof(message) - length, "\n\n" UI_TEXT_ICON_WARNING " %s", text);
    update_size();
}
