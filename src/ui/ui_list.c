#include "ui_list.h"

#include <math.h>
#include "ui_rect.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_main.h"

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
    UI_List* list = (UI_List*)UI_key_sender;

    // All the rows are always visible
    const int row = UI_get_key_row(key, list->selected_index, list->count, list->count);
    if (row < 0 || row == list->selected_index)
    {
        return;
    }

    list->selected_index = row;

    if (list->click != NULL)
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
        // list->flags &= ~UI_LIST_AUTO_HEIGHT;
    }

    if (title_height == 0.0f)
    {
        UI_rect_render(*x, *y, list->width, list->height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_theme_current->LIST_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);
    }
    else
    {
        UI_rect_render(*x, *y, list->width, list->height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, UI_theme_current->LIST_ROW_HEIGHT, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_theme_current->LIST_BACKGROUND_COLOR, UI_theme_current->CONTROLS_BACKGROUND_COLOR, UI_theme_current->CONTROLS_BORDER_COLOR, false);
        UI_text_render(list->title, *x + UI_theme_current->LIST_ROW_LEFT_PADDING + (~list->flags & UI_LIST_SHOW_SELECTION ? 0 : UI_theme_current->LIST_SELECTED_MARK_LEFT_MARGIN), *y + UI_theme_current->LIST_ROW_TOP_PADDING, list->flags & UI_LIST_DISABLED ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR);
    }

    *y += title_height;

    list->hover_index = -1;
    if (parent_window == UI_window_under_mouse && (~list->flags & UI_LIST_DISABLED) && UI_mouse_x >= *x && UI_mouse_x <= *x + list->width && UI_mouse_y >= *y && UI_mouse_y <= *y + list->height - title_height)
    {
        // The list can be taller than its rows
        const int row = (int)floorf((UI_mouse_y - *y) / UI_theme_current->LIST_ROW_HEIGHT);
        if (row < list->count)
        {
            list->hover_index = row;
        }
    }

    if (list->active && ~list->flags & UI_LIST_DISABLED)
    {
        UI_set_key_action(list, key_pressed);
    }

    const float left_x = *x;

    for (int i = 0; i < list->count; i++)
    {
        *x = left_x + (~list->flags & UI_LIST_SHOW_SELECTION ? 0 : UI_theme_current->LIST_SELECTED_MARK_LEFT_MARGIN);

        if (list->hover_index == i)
        {
            UI_rect_render(left_x, *y, list->width, UI_theme_current->LIST_ROW_HEIGHT, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, 0.0f, UI_theme_current->LIST_ROW_HOVER_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);
        }

        if (list->flags & UI_LIST_SHOW_SELECTION && list->selected_index == i)
        {
            UI_text_render(UI_TEXT_ICON_VERTICAL_MARK, left_x + UI_theme_current->LIST_SELECTED_MARK_LEFT_MARGIN, *y + 2.0f, list->flags & UI_LIST_DISABLED ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : UI_theme_current->LIST_SELECTED_MARK_COLOR);
        }

        UI_text_render(list->options[i], *x + UI_theme_current->LIST_ROW_LEFT_PADDING, *y + UI_theme_current->LIST_ROW_TOP_PADDING, list->hover_index == i ? UI_theme_current->LIST_ROW_HOVER_TEXT_COLOR : (list->flags & UI_LIST_DISABLED ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR));

        *y += UI_theme_current->LIST_ROW_HEIGHT;
    }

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
