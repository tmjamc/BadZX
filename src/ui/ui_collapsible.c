#include "ui_collapsible.h"

#include "ui_rect.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_button.h"
#include "ui_main.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define BUTTON_MARGIN 2.0f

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

    const bool hover = parent_window == UI_window_under_mouse && UI_mouse_x >= *x && UI_mouse_x <= *x + collapsible->width && UI_mouse_y >= *y && UI_mouse_y <= *y + height;

    UI_rect_render(*x, *y, collapsible->width, height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, title_height, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_theme_current->LIST_BACKGROUND_COLOR, UI_theme_current->CONTROLS_BACKGROUND_COLOR, UI_theme_current->CONTROLS_BORDER_COLOR, false);
    UI_text_render(collapsible->title, *x + padding, *y + UI_theme_current->LIST_ROW_TOP_PADDING, UI_theme_current->CONTROLS_TEXT_COLOR);

    float button_x = *x + collapsible->width - UI_theme_current->TOOL_BUTTON_SIZE - BUTTON_MARGIN;
    float button_y = *y + (title_height - UI_theme_current->TOOL_BUTTON_SIZE) / 2.0f;
    if (UI_button_render(parent_window, &(UI_Button){ collapsible->expanded ? "-" : "+", UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON | UI_BUTTON_TRANSPARENT, toggle_click }, &button_x, &button_y))
    {
        // The button's sender is its compound literal, the action needs the control
        UI_set_hover(collapsible, toggle_click);
        UI_set_tooltip(collapsible->expanded ? "Collapse" : "Expand");
    }

    if (collapsible->expanded && collapsible->render_content != NULL)
    {
        collapsible->render_content(parent_window, *x + padding, *y + title_height + padding, collapsible->width - padding * 2.0f);
    }

    *y += height;

    return hover;
}
