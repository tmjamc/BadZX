#include "ui_list.h"

#include <math.h>
#include "ui_rect.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_main.h"
#include "ui_focus.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static void click(void)
{
    UI_List* list = (UI_List*)UI_hover_sender;

    list->selected_index = list->hover_index;

    if (list->click != NULL)
    {
        list->click();
    }
}

static void key_pressed(uint8_t key)
{
    UI_List* list = (UI_List*)UI_hover_sender;

    // All the rows are always visible
    const int row = UI_get_key_row(key, list->selected_index, list->count, list->count);
    if (row < 0 || row == list->selected_index)
    {
        return;
    }

    list->selected_index = row;

    if (list->click != NULL && ~list->flags & UI_LIST_KEYS_ONLY_MARK)
    {
        list->click();
    }
}

static void press(void)
{
    UI_List* list = (UI_List*)UI_hover_sender;

    if (list->selected_index >= 0 && list->selected_index < list->count && list->click != NULL)
    {
        list->click();
    }
}

bool UI_list_render(const UI_Window* parent_window, UI_List* list, float* x, float* y)
{
    const float title_height = (list->title == NULL || list->title[0] == 0) ? 0.0f : UI_theme_current->LIST_ROW_HEIGHT;
    if (list->flags & UI_LIST_AUTO_HEIGHT)
    {
        list->height = UI_theme_current->LIST_ROW_HEIGHT * list->count + title_height;
    }

    const bool disabled = (list->flags & UI_LIST_DISABLED) != 0;
    const bool show_selection = (list->flags & UI_LIST_SHOW_SELECTION) != 0;
    const float text_margin = show_selection ? UI_theme_current->LIST_SELECTED_MARK_LEFT_MARGIN : 0.0f;
    const float* text_color = disabled ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR;
    const float* mark_color = disabled ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : UI_theme_current->LIST_SELECTED_MARK_COLOR;

    if (title_height == 0.0f)
    {
        UI_rect_render(*x, *y, list->width, list->height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_theme_current->LIST_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);
    }
    else
    {
        UI_rect_render(*x, *y, list->width, list->height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, UI_theme_current->LIST_ROW_HEIGHT, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_theme_current->LIST_BACKGROUND_COLOR, UI_theme_current->CONTROLS_BACKGROUND_COLOR, UI_theme_current->CONTROLS_BORDER_COLOR, false);
        UI_text_render(list->title, *x + UI_theme_current->LIST_ROW_LEFT_PADDING + text_margin, *y + UI_theme_current->LIST_ROW_TOP_PADDING, text_color);
    }

    const float top_y = *y;
    *y += title_height;

    list->hover_index = -1;
    if (!disabled && UI_is_mouse_over(parent_window, *x, *y, list->width, list->height - title_height))
    {
        // The list can be taller than its rows
        const int row = (int)floorf((UI_mouse_y - *y) / UI_theme_current->LIST_ROW_HEIGHT);
        if (row < list->count)
        {
            list->hover_index = row;
        }
    }

    const float left_x = *x;
    const bool keys_only_mark = (list->flags & UI_LIST_KEYS_ONLY_MARK) != 0;
    const int marked_row = keys_only_mark && UI_focus_is_next_marked(parent_window) ? list->selected_index : -1;

    for (int i = 0; i < list->count; i++)
    {
        *x = left_x + text_margin;

        if (marked_row == i)
        {
            UI_rect_fill(left_x, *y, list->width, UI_theme_current->LIST_ROW_HEIGHT, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, UI_theme_current->TABLE_ROW_SELECTED_BACKGROUND_COLOR);
        }
        else if (list->hover_index == i)
        {
            UI_rect_fill(left_x, *y, list->width, UI_theme_current->LIST_ROW_HEIGHT, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, UI_theme_current->LIST_ROW_HOVER_BACKGROUND_COLOR);
        }

        if (show_selection && list->selected_index == i)
        {
            UI_text_render(UI_TEXT_ICON_VERTICAL_MARK, left_x + UI_theme_current->LIST_SELECTED_MARK_LEFT_MARGIN, *y + 2.0f, mark_color);
        }

        const float* row_text_color = marked_row == i ? UI_theme_current->TABLE_ROW_SELECTED_TEXT_COLOR : (list->hover_index == i ? UI_theme_current->LIST_ROW_HOVER_TEXT_COLOR : text_color);
        UI_text_render(list->options[i], *x + UI_theme_current->LIST_ROW_LEFT_PADDING, *y + UI_theme_current->LIST_ROW_TOP_PADDING, row_text_color);

        *y += UI_theme_current->LIST_ROW_HEIGHT;
    }

    UI_focus_add(parent_window, &(UI_FocusControl){ .enabled = !disabled && (!keys_only_mark || list->count > 0), .return_presses = keys_only_mark, .sender = list, .press = keys_only_mark ? press : NULL, .key = key_pressed }, left_x, top_y, list->width, list->height);

    if (list->hover_index > -1)
    {
        UI_set_hover(list, click);

        if (list->tooltips != NULL && list->tooltips[list->hover_index] != NULL)
        {
            UI_set_tooltip(list->tooltips[list->hover_index]);
        }
    }

    return false;
}
