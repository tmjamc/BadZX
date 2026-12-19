#include "ui_check.h"

#include "ui_main.h"
#include "ui_theme.h"
#include "ui_rect.h"
#include "ui_text.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

bool UI_check_render(const UI_Window* parent_window, UI_Check* check, float* x, float* y)
{
    if (check->width == 0.0f)
    {
        check->width = check->height + 8.0f + UI_text_length(check->text);
    }

    const bool hover = parent_window == UI_window_under_mouse && (~check->flags & UI_CHECK_DISABLED) && UI_mouse_x >= *x && UI_mouse_x <= *x + check->width && UI_mouse_y >= *y && UI_mouse_y <= *y + check->height;

    UI_rect_render(*x, *y, check->height, check->height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, 0.0f, (check->flags & UI_CHECK_DISABLED) ? UI_theme_current->CONTROLS_BACKGROUND_COLOR : (hover ? UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR : UI_theme_current->CONTROLS_BACKGROUND_COLOR), UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);

    if (check->checked)
    {
        UI_text_render(UI_TEXT_ICON_CHECKMARK, *x + UI_theme_current->TOOL_BUTTON_LEFT_PADDING, *y + UI_theme_current->TOOL_BUTTON_TOP_PADDING, (check->flags & UI_CHECK_DISABLED) ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : (hover ? UI_theme_current->CONTROLS_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR));
    }

    *x += check->height + 8.0f;
    UI_text_render(check->text, *x, *y, (check->flags & UI_CHECK_DISABLED) ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : (hover ? UI_theme_current->CONTROLS_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR));

    if (hover && check->click != NULL)
    {
        UI_set_hover(check, check->click);
    }

    return hover;
}
