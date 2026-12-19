#include "ui_scrollbar.h"

#include <math.h>
#include "ui_rect.h"
#include "ui_theme.h"
#include "ui_main.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

UI_Scrollbar* UI_dragging_scrollbar = NULL;
UI_Scrollbar* UI_hover_scrollbar = NULL;

static float dragging_thumb_position;
static int dragging_x;
static int dragging_y;

bool UI_scrollbar_update(UI_Scrollbar* scrollbar)
{
    if (scrollbar->client_size <= scrollbar->parent_size)
    {
        scrollbar->client_position = 0.0f;
        scrollbar->thumb_position = 0.0f;
        return false;
    }

    const float border = UI_theme_current->CONTROLS_BORDER_WIDTH * 2.0f + 2.0f;
    scrollbar->track_size = scrollbar->parent_size - border;
    scrollbar->thumb_size = roundf(scrollbar->parent_size * scrollbar->parent_size) / scrollbar->client_size - border;
    if (scrollbar->thumb_size < UI_theme_current->SCROLLBAR_MIN_THUMB_SIZE)
    {
        scrollbar->thumb_size = UI_theme_current->SCROLLBAR_MIN_THUMB_SIZE;
    }
    if (scrollbar->thumb_position + scrollbar->thumb_size > scrollbar->track_size)
    {
        scrollbar->thumb_position = scrollbar->track_size - scrollbar->thumb_size;
    }

    if (UI_dragging_scrollbar == scrollbar)
    {
        if (UI_mouse_button_pressed[0])
        {
            scrollbar->thumb_position = dragging_thumb_position + (scrollbar->orientation ? UI_mouse_y - dragging_y : UI_mouse_x - dragging_x);
        }
        else
        {
            UI_dragging_scrollbar = NULL;
        }
    }

    if (scrollbar->thumb_position < 0.0f)
    {
        scrollbar->thumb_position = 0.0f;
    }

    if (scrollbar->thumb_position + scrollbar->thumb_size > scrollbar->track_size)
    {
        scrollbar->thumb_position = scrollbar->track_size - scrollbar->thumb_size;
    }

    scrollbar->client_position = scrollbar->client_size > scrollbar-> parent_size ? ((scrollbar->client_size - scrollbar->parent_size) * scrollbar->thumb_position) / (scrollbar->track_size - scrollbar->thumb_size) : 0.0f;

    return true;
}

void UI_scrollbar_render(const UI_Window* parent_window, UI_Scrollbar* scrollbar)
{
    if (!UI_scrollbar_update(scrollbar))
    {
        return;
    }

    bool hover_thumb = false;

    if (scrollbar->orientation)
    {
        // Vertical
        if (parent_window == UI_window_under_mouse && UI_mouse_x >= scrollbar->x && UI_mouse_x <= scrollbar->x + UI_theme_current->SCROLLBAR_WIDTH && UI_mouse_y >= scrollbar->y && UI_mouse_y <= scrollbar->y + scrollbar->track_size)
        {
            UI_hover_scrollbar = scrollbar;
        }
        hover_thumb = (UI_dragging_scrollbar == scrollbar) || (UI_hover_scrollbar != NULL && UI_mouse_y > scrollbar->y + scrollbar->thumb_position && UI_mouse_y < scrollbar->y + scrollbar->thumb_position + scrollbar->thumb_size);
        UI_rect_render(scrollbar->x, scrollbar->y + scrollbar->thumb_position, UI_theme_current->SCROLLBAR_WIDTH, scrollbar->thumb_size, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, 0.0f, hover_thumb ? UI_theme_current->SCROLLBAR_HOVER_COLOR : UI_theme_current->SCROLLBAR_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);
    }
    else
    {
        // Horizontal
        if (parent_window == UI_window_under_mouse && UI_mouse_x >= scrollbar->x && UI_mouse_x <= scrollbar->x + scrollbar->track_size && UI_mouse_y >= scrollbar->y && UI_mouse_y <= scrollbar->y + UI_theme_current->SCROLLBAR_WIDTH)
        {
            UI_hover_scrollbar = scrollbar;
        }
        hover_thumb = (UI_dragging_scrollbar == scrollbar) || (UI_hover_scrollbar != NULL && UI_mouse_x > scrollbar->x + scrollbar->thumb_position && UI_mouse_x < scrollbar->x + scrollbar->thumb_position + scrollbar->thumb_size);
        UI_rect_render(scrollbar->x + scrollbar->thumb_position, scrollbar->y, scrollbar->thumb_size, UI_theme_current->SCROLLBAR_WIDTH, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, 0.0f, hover_thumb ? UI_theme_current->SCROLLBAR_HOVER_COLOR : UI_theme_current->SCROLLBAR_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);
    }

    if (UI_dragging_scrollbar == NULL)
    {
        if (hover_thumb && !scrollbar->clicked && UI_mouse_button_pressed[0])
        {
            UI_dragging_scrollbar = scrollbar;
            dragging_thumb_position = scrollbar->thumb_position;
            dragging_x = UI_mouse_x;
            dragging_y = UI_mouse_y;
        }
    }

    scrollbar->clicked = UI_mouse_button_pressed[0];
}

void UI_scrollbar_scroll(UI_Scrollbar* scrollbar, int16_t delta)
{
    scrollbar->thumb_position -= ((UI_theme_current->LIST_ROW_HEIGHT * delta / 120.0f) * scrollbar->track_size) / scrollbar->client_size;
}

void UI_scrollbar_clear_hover(void)
{
    UI_hover_scrollbar = NULL;
}
