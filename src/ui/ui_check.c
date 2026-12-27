#include "ui_check.h"

#include "ui_main.h"
#include "ui_focus.h"
#include "ui_theme.h"
#include "ui_rect.h"
#include "ui_text.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define FOCUS_MARGIN      2.0f
#define FOCUS_TEXT_MARGIN 6.0f // After the text

bool UI_check_render(const UI_Window* parent_window, UI_Check* check, float* x, float* y)
{
    if (check->width == 0.0f)
    {
        check->width = check->height + 8.0f + UI_text_width(check->text);
    }

    const bool disabled = (check->flags & UI_CHECK_DISABLED) != 0;
    const bool hover = !disabled && UI_is_mouse_over(parent_window, *x, *y, check->width, check->height);

    const float* background_color = hover ? UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR : UI_theme_current->CONTROLS_BACKGROUND_COLOR;
    const float* text_color = hover ? UI_theme_current->CONTROLS_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR;
    if (disabled)
    {
        text_color = UI_theme_current->CONTROLS_DIM_TEXT_COLOR;
    }

    UI_rect_fill(*x, *y, check->height, check->height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, background_color);

    if (check->checked)
    {
        UI_text_render(UI_TEXT_ICON_CHECKMARK, *x + UI_theme_current->TOOL_BUTTON_LEFT_PADDING, *y + UI_theme_current->TOOL_BUTTON_TOP_PADDING, text_color);
    }

    UI_focus_add(parent_window, &(UI_FocusControl){ .enabled = !disabled && check->click != NULL, .sender = check, .press = check->click }, *x - FOCUS_MARGIN, *y - FOCUS_MARGIN,
        FOCUS_MARGIN + check->width + FOCUS_TEXT_MARGIN, check->height + FOCUS_MARGIN * 2.0f);

    *x += check->height + 8.0f;
    UI_text_render(check->text, *x, *y, text_color);

    if (hover && check->click != NULL)
    {
        UI_set_hover(check, check->click);
    }

    return hover;
}
