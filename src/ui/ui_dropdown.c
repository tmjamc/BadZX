#include "ui_dropdown.h"

#include <math.h>
#include "glad/gl.h"
#include "compiler.h"
#include "ui_main.h"
#include "ui_focus.h"
#include "ui_rect.h"
#include "ui_scrollbar.h"
#include "ui_text.h"
#include "ui_theme.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MAX_VISIBLE_ROWS 10
#define LIST_PADDING     4.0f // Around the rows
#define LIST_DISTANCE    2.0f // Between the box and its list

typedef struct
{
    UI_Dropdown dropdown;
    float x;
    float y;
} Box;

// The box under the mouse and the ones that can have the focus, copied because the ones of the windows are usually compound literals
static Box hover_box;
static Box focus_boxes[UI_FOCUS_CONTROLS_MAX];

// The list, only one at a time
static UI_Dropdown list;
static int visible_rows;
static int marked_row; // By the mouse or the keys
static int hover_row;
static int last_mouse_x;
static int last_mouse_y;
static float viewport_width;
static float viewport_height;
static UI_Scrollbar scrollbar;

static void render_list(UI_Window* window);
static void on_accept(void);
static void on_key(uint8_t key);

static UI_Window list_window =
{
    NULL, 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_NO_TITLE_BAR | UI_WINDOW_MODAL | UI_WINDOW_POPUP | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE | UI_WINDOW_FIXED_POSITION | UI_WINDOW_CLOSE_MODAL_ON_CLICK,
    render_list,
    .on_accept = on_accept,
    .on_key = on_key
};

static void select_row(int row)
{
    UI_window_close(&list_window, true);

    if (row != list.selected_index)
    {
        list.select(row);
    }
}

static void on_accept(void)
{
    select_row(marked_row);
}

static void row_click(void)
{
    select_row(hover_row);
}

static void scroll_to_position(float position)
{
    if (UI_scrollbar_update(&scrollbar))
    {
        scrollbar.thumb_position = position * (scrollbar.track_size - scrollbar.thumb_size) / (scrollbar.client_size - scrollbar.parent_size);
        UI_scrollbar_update(&scrollbar);
    }
}

// Scrolls only what is needed to see the whole row
static void go_to_row(int row)
{
    marked_row = row;

    const float row_y = (float)row * UI_theme_current->LIST_ROW_HEIGHT;
    const float last_position = row_y + UI_theme_current->LIST_ROW_HEIGHT - scrollbar.parent_size;
    if (row_y < scrollbar.client_position)
    {
        scroll_to_position(row_y);
    }
    else if (last_position > scrollbar.client_position)
    {
        scroll_to_position(last_position);
    }
}

static void on_key(uint8_t key)
{
    const int row = UI_get_key_row(key, marked_row, list.count, max(visible_rows - 1, 1));
    if (row >= 0)
    {
        go_to_row(row);
    }
}

static void list_wheel(int16_t delta_x, int16_t delta_y)
{
    (void)delta_x;

    UI_scrollbar_scroll(&scrollbar, delta_y);
}

static void render_list(UI_Window* window)
{
    // Its box is in another place now
    if (viewport_width != UI_viewport_width || viewport_height != UI_viewport_height)
    {
        UI_window_close(window, true);
        return;
    }

    if (!UI_window_render(window))
    {
        return;
    }

    UI_rect_render(window->x, window->y, window->width, window->height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, 0.0f, UI_theme_current->CONTROLS_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);

    const float x = window->x + LIST_PADDING;
    const float top_y = window->y + LIST_PADDING;
    const float width = window->width - LIST_PADDING * 2.0f - (visible_rows < list.count ? UI_theme_current->SCROLLBAR_WIDTH : 0.0f);
    const float height = (float)visible_rows * UI_theme_current->LIST_ROW_HEIGHT;

    UI_scrollbar_render(window, &scrollbar);

    if (UI_is_mouse_over(window, window->x, window->y, window->width, window->height))
    {
        UI_set_hover_wheel(NULL, list_wheel);
    }

    UI_set_scissor(x, top_y, width, height);

    const bool mouse_moved = UI_mouse_x != last_mouse_x || UI_mouse_y != last_mouse_y;
    last_mouse_x = UI_mouse_x;
    last_mouse_y = UI_mouse_y;

    hover_row = -1;
    if (UI_dragging_scrollbar == NULL && UI_hover_scrollbar == NULL && UI_is_mouse_over(window, x, top_y, width, height - 1.0f))
    {
        hover_row = min((int)(((float)UI_mouse_y - top_y + roundf(scrollbar.client_position)) / UI_theme_current->LIST_ROW_HEIGHT), list.count - 1);
        UI_set_hover(NULL, row_click);

        // A still mouse doesn't take the mark from the keys
        if (mouse_moved)
        {
            marked_row = hover_row;
        }
    }

    float y = top_y - roundf(scrollbar.client_position);
    const float text_x = x + UI_theme_current->LIST_SELECTED_MARK_LEFT_MARGIN + UI_theme_current->LIST_ROW_LEFT_PADDING;
    for (int i = 0; i < list.count; i++)
    {
        if (y > top_y - UI_theme_current->LIST_ROW_HEIGHT && y < top_y + height)
        {
            const bool marked = i == marked_row;
            if (marked)
            {
                UI_rect_fill(x, y, width, UI_theme_current->LIST_ROW_HEIGHT, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR);
            }

            if (i == list.selected_index)
            {
                UI_text_render(UI_TEXT_ICON_VERTICAL_MARK, x + UI_theme_current->LIST_SELECTED_MARK_LEFT_MARGIN, y + 2.0f, UI_theme_current->LIST_SELECTED_MARK_COLOR);
            }

            const float* text_color = marked ? UI_theme_current->TABLE_ROW_SELECTED_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR;
            UI_text_render_trim(list.get_option(i), text_x, y + UI_theme_current->LIST_ROW_TOP_PADDING, text_color, x + width - UI_theme_current->LIST_ROW_LEFT_PADDING - text_x);
        }

        y += UI_theme_current->LIST_ROW_HEIGHT;
    }

    glDisable(GL_SCISSOR_TEST);
}

static void open_list(void)
{
    const Box* box = (const Box*)UI_hover_sender;

    list = box->dropdown;
    viewport_width = UI_viewport_width;
    viewport_height = UI_viewport_height;
    last_mouse_x = UI_mouse_x;
    last_mouse_y = UI_mouse_y;

    const int fitting_rows = (int)((UI_viewport_height - LIST_PADDING * 2.0f) / UI_theme_current->LIST_ROW_HEIGHT);
    visible_rows = max(min(min(list.count, MAX_VISIBLE_ROWS), fitting_rows), 1);
    const bool has_scrollbar = visible_rows < list.count;

    float text_width = 0.0f;
    for (int i = 0; i < list.count; i++)
    {
        text_width = max(text_width, (float)UI_text_width(list.get_option(i)));
    }

    const float row_padding = UI_theme_current->LIST_SELECTED_MARK_LEFT_MARGIN + UI_theme_current->LIST_ROW_LEFT_PADDING * 2.0f + (has_scrollbar ? UI_theme_current->SCROLLBAR_WIDTH : 0.0f);
    list_window.width = min(max(list.width, ceilf(text_width) + row_padding + LIST_PADDING * 2.0f), UI_viewport_width);
    list_window.height = (float)visible_rows * UI_theme_current->LIST_ROW_HEIGHT + LIST_PADDING * 2.0f;

    // Under the box or, without room, over it
    list_window.x = max(min(box->x, UI_viewport_width - list_window.width), 0.0f);
    list_window.y = box->y + UI_theme_current->BUTTON_HEIGHT + LIST_DISTANCE;
    if (list_window.y + list_window.height > UI_viewport_height)
    {
        list_window.y = box->y - LIST_DISTANCE - list_window.height;
        if (list_window.y < 0.0f)
        {
            list_window.y = floorf(max(UI_viewport_height - list_window.height, 0.0f));
        }
    }

    scrollbar = (UI_Scrollbar){ 0 };
    scrollbar.orientation = 1;
    scrollbar.x = list_window.x + list_window.width - UI_theme_current->SCROLLBAR_WIDTH - 2.0f;
    scrollbar.y = list_window.y + LIST_PADDING + 2.0f;
    scrollbar.parent_size = (float)visible_rows * UI_theme_current->LIST_ROW_HEIGHT;
    scrollbar.client_size = (float)list.count * UI_theme_current->LIST_ROW_HEIGHT;
    scrollbar.clicked = true; // The click that opens the list isn't for it
    go_to_row(list.selected_index);

    UI_window_open(&list_window);
}

// Changes the option without opening the list
static void box_key_pressed(uint8_t key)
{
    UI_Dropdown* dropdown = &((Box*)UI_hover_sender)->dropdown;

    const int row = UI_get_key_row(key, dropdown->selected_index, dropdown->count, MAX_VISIBLE_ROWS - 1);
    if (row >= 0 && row != dropdown->selected_index)
    {
        dropdown->selected_index = row;
        dropdown->select(row);
    }
}

bool UI_dropdown_render(const UI_Window* parent_window, const UI_Dropdown* dropdown, float* x, float* y)
{
    const float height = UI_theme_current->BUTTON_HEIGHT;
    const bool disabled = (dropdown->flags & UI_DROPDOWN_DISABLED) != 0;
    const bool hover = !disabled && UI_is_mouse_over(parent_window, *x, *y, dropdown->width, height);
    const float* text_color = disabled ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : (hover ? UI_theme_current->CONTROLS_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR);

    UI_rect_fill(*x, *y, dropdown->width, height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, hover ? UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR : UI_theme_current->CONTROLS_BACKGROUND_COLOR);

    UI_text_render_trim(dropdown->get_option(dropdown->selected_index), *x + UI_theme_current->BUTTON_LEFT_PADDING, *y + UI_theme_current->BUTTON_TOP_PADDING, text_color, dropdown->width - height - UI_theme_current->BUTTON_LEFT_PADDING);

    UI_text_render(UI_TEXT_ICON_DOWN_ARROW, *x + dropdown->width - height + UI_theme_current->TOOL_BUTTON_LEFT_PADDING, *y + UI_theme_current->BUTTON_TOP_PADDING, text_color);

    const int number = UI_focus_next_number(parent_window);
    if (number > 0)
    {
        Box* box = &focus_boxes[number - 1];
        *box = (Box){ *dropdown, *x, *y };
        UI_focus_add(parent_window, &(UI_FocusControl){ .enabled = !disabled, .sender = box, .press = open_list, .key = box_key_pressed }, *x, *y, dropdown->width, height);
    }

    if (hover)
    {
        hover_box = (Box){ *dropdown, *x, *y };
        UI_set_hover(&hover_box, open_list);
    }

    *x += dropdown->width;

    return hover;
}
