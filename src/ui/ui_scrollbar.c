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

    if (UI_dragging_scrollbar == scrollbar && UI_mouse_button_pressed[0])
    {
        scrollbar->thumb_position = dragging_thumb_position + (scrollbar->orientation ? UI_mouse_y - dragging_y : UI_mouse_x - dragging_x);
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

    const bool vertical = scrollbar->orientation != 0;
    const float bar_width = UI_theme_current->SCROLLBAR_WIDTH;

    if (UI_is_mouse_over(parent_window, scrollbar->x, scrollbar->y, vertical ? bar_width : scrollbar->track_size, vertical ? scrollbar->track_size : bar_width))
    {
        UI_hover_scrollbar = scrollbar;
    }

    const float thumb_x = scrollbar->x + (vertical ? 0.0f : scrollbar->thumb_position);
    const float thumb_y = scrollbar->y + (vertical ? scrollbar->thumb_position : 0.0f);
    const float thumb_start = vertical ? thumb_y : thumb_x;
    const float mouse_position = (float)(vertical ? UI_mouse_y : UI_mouse_x);

    const bool hover_thumb = UI_dragging_scrollbar == scrollbar || (UI_hover_scrollbar == scrollbar && mouse_position > thumb_start && mouse_position < thumb_start + scrollbar->thumb_size);
    const float* color = hover_thumb ? UI_theme_current->SCROLLBAR_HOVER_COLOR : UI_theme_current->SCROLLBAR_COLOR;
    UI_rect_fill(thumb_x, thumb_y, vertical ? bar_width : scrollbar->thumb_size, vertical ? scrollbar->thumb_size : bar_width, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, color);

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

void UI_scrollbar_begin_frame(void)
{
    UI_hover_scrollbar = NULL;

    // Here, as the window of the scrollbar can be closed during the drag
    if (!UI_mouse_button_pressed[0])
    {
        UI_dragging_scrollbar = NULL;
    }
}
