#include "ui_window.h"

#include <math.h>
#include "ui_rect.h"
#include "ui_text.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "ui_button.h"
#include "str.h"
#include "compiler.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MESSAGE_MIN_WIDTH         360.0f
#define MESSAGE_VIEWPORT_MARGIN   20.0f

static void close_icon_click(void)
{
    UI_window_close(UI_window_under_mouse, true);
}

static void pin_icon_click(void)
{
    if (UI_window_under_mouse->flags & UI_WINDOW_PINNED)
    {
        UI_window_under_mouse->flags &= ~UI_WINDOW_PINNED;
    }
    else
    {
        UI_window_under_mouse->flags |= UI_WINDOW_PINNED;
    }
}

bool UI_window_render(UI_Window* window)
{
    if (~window->flags & UI_WINDOW_PINNED && UI_visibility_factor == 0.0f)
    {
        return false;
    }

    if (UI_mouse_x >= window->x && UI_mouse_x <= window->x + window->width && UI_mouse_y >= window->y && UI_mouse_y <= window->y + window->height)
    {
        UI_set_hover(NULL, NULL);
    }

    if (window->flags & UI_WINDOW_FIXED_CENTER_X || window->flags & UI_WINDOW_INITIAL_CENTER_X)
    {
        window->x = roundf((UI_viewport_width - window->width) / 2.0f);
        window->flags &= ~UI_WINDOW_INITIAL_CENTER_X;
    }

    if (window->flags & UI_WINDOW_FIXED_CENTER_Y || window->flags & UI_WINDOW_INITIAL_CENTER_Y)
    {
        window->y = roundf((UI_viewport_height - window->height) / 2.0f);
        window->flags &= ~UI_WINDOW_INITIAL_CENTER_Y;
    }

    if (~window->flags & UI_WINDOW_FIXED_POSITION)
    {
        if (window->x + UI_theme_current->WINDOW_MIN_VISIBLE_PIXELS > UI_viewport_width)
        {
            window->x = UI_viewport_width - UI_theme_current->WINDOW_MIN_VISIBLE_PIXELS;
        }

        if (window->x + window->width < UI_theme_current->WINDOW_MIN_VISIBLE_PIXELS)
        {
            window->x = UI_theme_current->WINDOW_MIN_VISIBLE_PIXELS - window->width;
        }

        if (window->y + UI_theme_current->WINDOW_MIN_VISIBLE_PIXELS > UI_viewport_height)
        {
            window->y = UI_viewport_height - UI_theme_current->WINDOW_MIN_VISIBLE_PIXELS;
        }

        if (window->y < -1.0f)
        {
            window->y = -1.0f;
        }
    }

    UI_theme_set_alpha(window->flags & UI_WINDOW_PINNED ? 1.0f : UI_visibility_factor);

    UI_rect_render(window->x, window->y, window->width, window->height, UI_theme_current->WINDOW_ROUND_CORNER_SIZE, (window->flags & UI_WINDOW_NO_TITLE_BAR) ? 0.0f : UI_theme_current->WINDOW_TITLE_BAR_HEIGHT, UI_theme_current->WINDOW_BORDER_WIDTH, UI_theme_current->WINDOW_BACKGROUND_COLOR, UI_theme_current->WINDOW_TITLE_BAR_BACKGROUND_COLOR, UI_theme_current->WINDOW_BORDER_COLOR, true);

    if (~window->flags & UI_WINDOW_NO_TITLE_BAR)
    {
        float x = window->x + window->width - 27.0f;
        float y = window->y + 3.0f;

        UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_CROSS, .flags = UI_TOOL_BUTTON | UI_BUTTON_TRANSPARENT | UI_BUTTON_NO_FOCUS, .click = close_icon_click }, "Close", &x, &y);

        if (~window->flags & UI_WINDOW_MODAL)
        {
            x -= UI_theme_current->TOOL_BUTTON_SIZE * 2.0f + 1.0f;
            UI_tool_button_render(window, &(UI_Button){ .text = window->flags & UI_WINDOW_PINNED ? UI_TEXT_ICON_PIN_ON : UI_TEXT_ICON_PIN_OFF, .flags = UI_TOOL_BUTTON | UI_BUTTON_TRANSPARENT, .click = pin_icon_click }, window->flags & UI_WINDOW_PINNED ? "Unpin" : "Pin", &x, &y);
        }

        UI_text_render(UI_TEXT_ICON_RAINBOW, x - 117.0f, window->y - 1.0f, UI_THEME_COLOR_SPECTRUM_RED);
        UI_text_render(UI_TEXT_ICON_RAINBOW, x - 98.0f, window->y - 1.0f, UI_THEME_COLOR_SPECTRUM_YELLOW);
        UI_text_render(UI_TEXT_ICON_RAINBOW, x - 79.0f, window->y - 1.0f, UI_THEME_COLOR_SPECTRUM_GREEN);
        UI_text_render(UI_TEXT_ICON_RAINBOW, x - 60.0f, window->y - 1.0f, UI_THEME_COLOR_SPECTRUM_CYAN);
    }

    if (window->title != NULL)
    {
        UI_text_render(window->title, window->x + 6.0f, window->y + 2.0f, UI_theme_current->WINDOW_TITLE_BAR_TEXT_COLOR);
    }

    if (~window->flags & UI_WINDOW_FIXED_SIZE)
    {
        UI_text_render(UI_TEXT_ICON_RESIZE_CORNER, window->x + window->width - 14.0f, window->y + window->height - 14.0f, UI_theme_current->WINDOW_BORDER_COLOR);
    }

    return true;
}

bool UI_window_restore_layout(UI_Window* window, const Settings_WindowLayout* layout)
{
    if (layout->pinned)
    {
        window->flags |= UI_WINDOW_PINNED;
    }
    window->x = (float)layout->left;
    window->y = (float)layout->top;
    window->width = max(window->min_width, (float)layout->width);
    window->height = max(window->min_height, (float)layout->height);
    if (window->max_height > 0.0f)
    {
        window->height = min(window->max_height, window->height);
    }

    return layout->left != 0 || layout->top != 0 || layout->width != 0 || layout->height != 0;
}

void UI_window_save_layout(const UI_Window* window, Settings_WindowLayout* layout)
{
    layout->pinned = (window->flags & UI_WINDOW_PINNED) != 0;
    layout->left = (int)window->x;
    layout->top = (int)window->y;
    layout->width = (int)window->width;
    layout->height = (int)window->height;
}

void UI_window_fit_message(UI_Window* window, const char* message, float buttons_width)
{
    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;
    const float line_count = (float)(1 + string_count_char_occurrences(message, '\n'));
    const float text_width = UI_text_width(message);
    const float width = max(text_width, buttons_width) + padding * 2.0f;

    window->width = max(min(width, UI_viewport_width - MESSAGE_VIEWPORT_MARGIN * 2.0f), MESSAGE_MIN_WIDTH);
    window->height = UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + padding + UI_text_line_height() * line_count + padding + UI_theme_current->BUTTON_HEIGHT + padding;
}
