#include "ui_button.h"

#include <math.h>
#include "ui_theme.h"
#include "ui_rect.h"
#include "ui_text.h"
#include "ui_main.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

bool UI_button_render(const UI_Window* parent_window, UI_Button* button, float* x, float* y)
{
    const bool hover = parent_window == UI_window_under_mouse && (~button->flags & UI_BUTTON_DISABLED) && UI_mouse_x >= *x && UI_mouse_x <= *x + button->width && UI_mouse_y >= *y && UI_mouse_y <= *y + button->height;

    if (~button->flags & UI_BUTTON_INVISIBLE)
    {
        UI_rect_render(*x, *y, button->width, button->height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, 0.0f, (hover && (~button->flags & UI_BUTTON_DISABLED)) ? (button->flags & UI_TOOL_BUTTON ? (button->flags & UI_BUTTON_TRANSPARENT ? UI_THEME_COLOR_TRANSPARENT : UI_theme_current->TOOL_BUTTON_HOVER_BACKGROUND_COLOR) : UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR) : ((button->flags & (UI_TOOL_BUTTON | UI_BUTTON_TRANSPARENT) ? UI_THEME_COLOR_TRANSPARENT : UI_theme_current->CONTROLS_BACKGROUND_COLOR)), UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);
    }

    if (button->text != NULL)
    {
        float text_offset_x = (button->flags & UI_TOOL_BUTTON || button->flags & UI_SMALL_BUTTON) ? UI_theme_current->TOOL_BUTTON_LEFT_PADDING : UI_theme_current->BUTTON_LEFT_PADDING;
        text_offset_x += button->flags & UI_BUTTON_TEXT_CENTER ? roundf((button->width - text_offset_x * 2.0f - (float)UI_text_width(button->text)) / 2.0f) : 0.0f;
        UI_text_render(button->text, *x + text_offset_x, *y + ((button->flags & UI_TOOL_BUTTON || button->flags & UI_SMALL_BUTTON) ? UI_theme_current->TOOL_BUTTON_TOP_PADDING : UI_theme_current->BUTTON_TOP_PADDING), button->flags & UI_BUTTON_DISABLED ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : (hover ? (button->flags & UI_TOOL_BUTTON ? UI_theme_current->TOOL_BUTTON_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_HOVER_TEXT_COLOR) : (button->flags & UI_TOOL_BUTTON ? UI_theme_current->TOOL_BUTTON_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR)));
    }

    *x += button->width;

    if (hover && ~button->flags & UI_BUTTON_DISABLED)
    {
        UI_set_hover(button, button->click);
    }

    return hover;
}
