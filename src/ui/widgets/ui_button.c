#include "ui_button.h"

#include <math.h>
#include "ui_theme.h"
#include "ui_rect.h"
#include "ui_text.h"
#include "ui_main.h"
#include "ui_focus.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

bool UI_button_render(const UI_Window* parent_window, UI_Button* button, float* x, float* y)
{
    const bool tool_button = (button->flags & UI_TOOL_BUTTON) != 0;
    const bool transparent = (button->flags & UI_BUTTON_TRANSPARENT) != 0;
    const bool disabled = (button->flags & UI_BUTTON_DISABLED) != 0;
    const bool hover = !disabled && UI_is_mouse_over(parent_window, *x, *y, button->width, button->height);

    if (~button->flags & UI_BUTTON_INVISIBLE)
    {
        const float* background_color = tool_button || transparent ? UI_THEME_COLOR_TRANSPARENT : UI_theme_current->CONTROLS_BACKGROUND_COLOR;
        if (hover && !tool_button)
        {
            background_color = UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR;
        }
        else if (hover && !transparent)
        {
            background_color = UI_theme_current->TOOL_BUTTON_HOVER_BACKGROUND_COLOR;
        }

        UI_rect_fill(*x, *y, button->width, button->height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, background_color);
    }

    if (button->text != NULL)
    {
        const bool small_padding = tool_button || button->flags & UI_SMALL_BUTTON;
        float text_offset_x = small_padding ? UI_theme_current->TOOL_BUTTON_LEFT_PADDING : UI_theme_current->BUTTON_LEFT_PADDING;
        text_offset_x += button->flags & UI_BUTTON_TEXT_CENTER ? roundf((button->width - text_offset_x * 2.0f - (float)UI_text_width(button->text)) / 2.0f) : 0.0f;
        const float text_offset_y = small_padding ? UI_theme_current->TOOL_BUTTON_TOP_PADDING : UI_theme_current->BUTTON_TOP_PADDING;

        const float* text_color = tool_button ? UI_theme_current->TOOL_BUTTON_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR;
        if (disabled)
        {
            text_color = UI_theme_current->CONTROLS_DIM_TEXT_COLOR;
        }
        else if (hover)
        {
            text_color = tool_button ? UI_theme_current->TOOL_BUTTON_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_HOVER_TEXT_COLOR;
        }

        UI_text_render(button->text, *x + text_offset_x, *y + text_offset_y, text_color);
    }

    if (~button->flags & UI_BUTTON_NO_FOCUS)
    {
        UI_focus_add(parent_window, &(UI_FocusControl){ .enabled = !disabled && button->click != NULL, .return_presses = true, .sender = button, .press = button->click }, *x, *y, button->width, button->height);
    }

    *x += button->width;

    if (hover)
    {
        UI_set_hover(button, button->click);
    }

    return hover;
}

// A square button with an icon and a tooltip. The size of the button is set here
bool UI_tool_button_render(const UI_Window* parent_window, UI_Button* button, const char* tooltip, float* x, float* y)
{
    button->width = UI_theme_current->TOOL_BUTTON_SIZE;
    button->height = UI_theme_current->TOOL_BUTTON_SIZE;

    const bool hover = UI_button_render(parent_window, button, x, y);
    if (hover)
    {
        UI_set_tooltip(tooltip);
    }

    return hover;
}

void UI_button_row_render(const UI_Window* parent_window, UI_Button* buttons, int count, float x, float y)
{
    for (int i = 0; i < count; i++)
    {
        buttons[i].height = UI_theme_current->BUTTON_HEIGHT;
        buttons[i].flags |= UI_BUTTON_TEXT_CENTER;
        UI_button_render(parent_window, &buttons[i], &x, &y);
        x += UI_theme_current->CONTROLS_MARGIN;
    }
}

void UI_button_row_render_right(const UI_Window* parent_window, UI_Button* buttons, int count)
{
    float width = UI_theme_current->CONTROLS_MARGIN * (float)(count - 1);
    for (int i = 0; i < count; i++)
    {
        width += buttons[i].width;
    }

    const float x = parent_window->x + parent_window->width - UI_theme_current->WINDOW_CLIENT_PADDING - width;
    const float y = parent_window->y + parent_window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    UI_button_row_render(parent_window, buttons, count, x, y);
}
