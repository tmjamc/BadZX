#include "ui_option.h"

#include <math.h>
#include "compiler.h"
#include "ui_button.h"
#include "ui_text.h"
#include "ui_theme.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

bool UI_option_render(const UI_Window* parent_window, UI_Option* option, float* x, float* y)
{
    const float size = UI_theme_current->TOOL_BUTTON_SIZE;
    const bool disabled = (option->flags & UI_OPTION_DISABLED) != 0;
    const uint16_t button_flags = disabled ? UI_BUTTON_DISABLED : 0;
    const float* text_color = disabled ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR;

    bool hover = UI_button_render(parent_window, &(UI_Button){ UI_TEXT_ICON_LEFT_ARROW, size, size, button_flags, option->dec }, x, y);

    // Centered, or cut if it's too long
    const float text_x = *x + max(roundf((option->text_width - UI_text_width(option->text)) / 2.0f), 0.0f);
    UI_text_render_trim(option->text, text_x, *y, text_color, option->text_width);
    *x += option->text_width;

    hover |= UI_button_render(parent_window, &(UI_Button){ UI_TEXT_ICON_RIGHT_ARROW, size, size, button_flags, option->inc }, x, y);

    return hover;
}
