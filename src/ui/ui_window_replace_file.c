#include "ui_window_replace_file.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_button.h"
#include "paths.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MESSAGE_SIZE      (MAX_PATH + 128)
#define MESSAGE_LINES     2
#define MIN_WIDTH         360.0f
#define VIEWPORT_MARGIN   20.0f
#define BUTTON_WIDTH      100.0f

static char message[MESSAGE_SIZE];
static char file_path[MAX_PATH + 1];
static void(*replace_callback)(const char* path);

static void button_replace_click(void)
{
    UI_window_close(&UI_window_replace_file, true);

    if (replace_callback != NULL)
    {
        replace_callback(file_path);
    }
}

static void button_cancel_click(void)
{
    UI_window_close(&UI_window_replace_file, true);
}

// The window fits the text, up to the size of the viewport
static void update_size(void)
{
    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;
    const float width = UI_text_width(message) + padding * 2.0f;
    const float max_width = UI_viewport_width - VIEWPORT_MARGIN * 2.0f;

    UI_window_replace_file.width = width < MIN_WIDTH ? MIN_WIDTH : (width > max_width ? max_width : width);
    UI_window_replace_file.height = UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + padding + UI_text_line_height() * MESSAGE_LINES +
        padding + UI_theme_current->BUTTON_HEIGHT + padding;
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;
    float x = window->x + padding;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + padding;

    UI_text_render(message, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);

    x = window->x + window->width - padding - BUTTON_WIDTH * 2.0f - UI_theme_current->CONTROLS_MARGIN;
    y = window->y + window->height - padding - UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){ "Replace", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_replace_click }, &x, &y);
    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Cancel", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_cancel_click }, &x, &y);
}

UI_Window UI_window_replace_file =
{
    "Replace file", 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render,
    .on_accept = button_replace_click
};

void UI_window_replace_file_ask(const char* path, void(*on_replace)(const char* path))
{
    if (path == NULL || strlen(path) >= sizeof(file_path))
    {
        return;
    }

    strcpy(file_path, path);
    replace_callback = on_replace;

    snprintf(message, sizeof(message), UI_TEXT_ICON_WARNING " %s already exists.\nDo you want to replace it?", Paths_get_file_name(file_path));
    update_size();

    UI_window_replace_file.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    UI_window_open(&UI_window_replace_file);
}
