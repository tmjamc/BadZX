#include "ui_collapsible.h"

#include <math.h>
#include "ui_rect.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_main.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SIGN_WIDTH 28.0f // The + or - is centered in this width, at the right of the title bar

static void toggle_click(void)
{
    UI_Collapsible* collapsible = (UI_Collapsible*)UI_hover_sender;

    collapsible->expanded = !collapsible->expanded;

    if (collapsible->expanded_changed != NULL)
    {
        collapsible->expanded_changed();
    }
}

// Returns true while the mouse is over the control
bool UI_collapsible_render(const UI_Window* parent_window, UI_Collapsible* collapsible, float* x, float* y)
{
    const float title_height = UI_theme_current->LIST_ROW_HEIGHT;
    const float padding = UI_theme_current->LIST_ROW_LEFT_PADDING;
    const float height = title_height + (collapsible->expanded ? collapsible->content_height + padding * 2.0f : 0.0f);

    const bool hover = UI_is_mouse_over(parent_window, *x, *y, collapsible->width, height);

    // The whole title bar expands and collapses it
    const bool title_hover = UI_is_mouse_over(parent_window, *x, *y, collapsible->width, title_height);
    const float* title_color = title_hover ? UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR : UI_theme_current->CONTROLS_BACKGROUND_COLOR;
    const float* text_color = title_hover ? UI_theme_current->CONTROLS_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR;
    const char* sign = collapsible->expanded ? "-" : "+";
    const float text_y = *y + UI_theme_current->LIST_ROW_TOP_PADDING;

    UI_rect_render(*x, *y, collapsible->width, height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, title_height, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_theme_current->LIST_BACKGROUND_COLOR, title_color, UI_theme_current->CONTROLS_BORDER_COLOR, false);
    UI_text_render(collapsible->title, *x + padding, text_y, text_color);
    UI_text_render(sign, *x + collapsible->width - SIGN_WIDTH + roundf((SIGN_WIDTH - UI_text_width(sign)) / 2.0f), text_y, text_color);

    if (title_hover)
    {
        UI_set_hover(collapsible, toggle_click);
    }

    if (collapsible->expanded && collapsible->render_content != NULL)
    {
        collapsible->render_content(parent_window, *x + padding, *y + title_height + padding, collapsible->width - padding * 2.0f);
    }

    *y += height;

    return hover;
}
