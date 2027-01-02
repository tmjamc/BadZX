#include "ui_table.h"

#include <math.h>
#include <stdlib.h>
#include "ui_theme.h"
#include "ui_rect.h"
#include "ui_text.h"
#include "ui_main.h"
#include "ui_focus.h"
#include "glad/gl.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static void scroll_to_row(UI_Table* table, int row)
{
    table->vertical_scrollbar.parent_size = table->height - UI_theme_current->LIST_ROW_HEIGHT + 1.0f;
    table->vertical_scrollbar.client_size = table->row_count * UI_theme_current->LIST_ROW_HEIGHT + 2.0f;
    if (!UI_scrollbar_update(&table->vertical_scrollbar))
    {
        return;
    }

    float table_track_gap = table->vertical_scrollbar.client_size - table->vertical_scrollbar.parent_size;
    float scroll_track_gap = table->vertical_scrollbar.track_size - table->vertical_scrollbar.thumb_size;

    float top_y = row * UI_theme_current->LIST_ROW_HEIGHT;
    if (top_y < table->vertical_scrollbar.client_position)
    {
        table->vertical_scrollbar.thumb_position = (top_y * scroll_track_gap) / table_track_gap;
    }

    float bottom_y = top_y + UI_theme_current->LIST_ROW_HEIGHT;
    if (bottom_y > table->vertical_scrollbar.client_position + table->vertical_scrollbar.parent_size)
    {
        table->vertical_scrollbar.thumb_position = ((bottom_y - table->vertical_scrollbar.parent_size) * scroll_track_gap) / table_track_gap;
    }
}

static void table_click(void)
{
    UI_Table* table = (UI_Table*)UI_hover_sender;

    if (table->hover_index >= table->row_count)
    {
        return;
    }

    if (table->hover_index > -1)
    {
        UI_table_select_row(table, table->rows[table->hover_index].id);
    }

    table->row_clicked_count = 1 + UI_dbl_click;
}

static void table_key(uint8_t key)
{
    UI_Table* table = (UI_Table*)UI_hover_sender;

    if (table->loading)
    {
        return;
    }

    int selected_row = -1;
    for (int i = 0; i < table->row_count; i++)
    {
        if (table->rows[i].id == table->selected_row_id)
        {
            selected_row = i;
            break;
        }
    }

    // A page keeps one row of the previous one
    const int visible_rows = (int)((table->height - UI_theme_current->LIST_ROW_HEIGHT) / UI_theme_current->LIST_ROW_HEIGHT);
    const int row = UI_get_key_row(key, selected_row, table->row_count, visible_rows > 2 ? visible_rows - 1 : 1);
    if (row < 0)
    {
        return;
    }

    UI_table_go_to_row(table, row);
    if (table->keys_only_mark)
    {
        table->row_clicked_count = 0;
    }
}

static void table_press(void)
{
    UI_Table* table = (UI_Table*)UI_hover_sender;

    if (table->selected_row_id >= 0)
    {
        table->row_clicked_count = 1;
    }
}

static void table_wheel(int16_t delta_x, int16_t delta_y)
{
    (void)delta_x;

    UI_Table* table = (UI_Table*)UI_hover_sender;

    if (table != NULL && delta_y)
    {
        UI_scrollbar_scroll(&table->vertical_scrollbar, delta_y);
    }
}

static void update_columns_and_scrollbars(UI_Table* table, float x, float y)
{
    table->horizontal_scrollbar.orientation = 0;
    table->horizontal_scrollbar.x = x + UI_theme_current->CONTROLS_BORDER_WIDTH + 1.0f;
    table->horizontal_scrollbar.y = y + table->height - UI_theme_current->SCROLLBAR_WIDTH - UI_theme_current->CONTROLS_BORDER_WIDTH - 1.0f;
    table->horizontal_scrollbar.parent_size = table->width - UI_theme_current->SCROLLBAR_WIDTH - 2.0f;
    table->horizontal_scrollbar.client_size = UI_theme_current->SCROLLBAR_WIDTH + 2.0f;
    for (int i = 0; i < table->column_count; i++)
    {
        if (table->columns[i].flags & UI_TABLE_COLUMN_AUTO_WIDTH)
        {
            float column_width = table->width - UI_theme_current->LIST_ROW_LEFT_PADDING * 2.0f - 2.0f;

            for (int j = 0; j < table->column_count; j++)
            {
                if (i == j)
                {
                    continue;
                }

                column_width -= table->columns[j].width;
            }

            table->columns[i].width = column_width;
        }

        table->horizontal_scrollbar.client_size += table->columns[i].width;
    }

    table->vertical_scrollbar.orientation = 1;
    table->vertical_scrollbar.x = x + table->width - UI_theme_current->CONTROLS_BORDER_WIDTH - UI_theme_current->SCROLLBAR_WIDTH - 1.0f;
    table->vertical_scrollbar.y = y + UI_theme_current->LIST_ROW_HEIGHT + 1.0f;
    table->vertical_scrollbar.parent_size = table->height - UI_theme_current->LIST_ROW_HEIGHT + 1.0f;
    table->vertical_scrollbar.client_size = table->row_count * UI_theme_current->LIST_ROW_HEIGHT + 2.0f;
}

static void render_titles(const UI_Table* table, float left_x, float* x, float y)
{
    for (int i = 0; i < table->column_count; i++)
    {
        if (*x > left_x - table->columns[i].width && *x < left_x + table->width - UI_theme_current->LIST_ROW_LEFT_PADDING)
        {
            UI_text_render(table->columns[i].title, *x + UI_theme_current->LIST_ROW_LEFT_PADDING, y + UI_theme_current->LIST_ROW_TOP_PADDING, UI_theme_current->CONTROLS_TEXT_COLOR);
        }
        if (*x > left_x && *x < left_x + table->width)
        {
            UI_text_render("|", *x - 2.0f, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        }
        *x += table->columns[i].width;
    }
}

static void render_row(const UI_Table* table, const UI_TableRow* row, bool selected, bool hover, float left_x, float* x, float y)
{
    const float* text_color = row->dimmed ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR;

    if (selected)
    {
        UI_rect_fill(left_x, y, table->width, UI_theme_current->LIST_ROW_HEIGHT, 0.0f, UI_theme_current->TABLE_ROW_SELECTED_BACKGROUND_COLOR);
        text_color = UI_theme_current->TABLE_ROW_SELECTED_TEXT_COLOR;
    }
    else if (hover)
    {
        UI_rect_fill(left_x, y, table->width, UI_theme_current->LIST_ROW_HEIGHT, 0.0f, UI_theme_current->LIST_ROW_HOVER_BACKGROUND_COLOR);
        text_color = UI_theme_current->LIST_ROW_HOVER_TEXT_COLOR;
    }

    *x = left_x - roundf(table->horizontal_scrollbar.client_position);
    for (int i = 0; i < table->column_count; i++)
    {
        if (*x > left_x - table->columns[i].width && *x < left_x + table->width - UI_theme_current->LIST_ROW_LEFT_PADDING)
        {
            const char* text = row->column_values[i];
            const float text_y = y + UI_theme_current->LIST_ROW_TOP_PADDING;

            if (table->columns[i].flags & UI_TABLE_COLUMN_ALIGN_RIGHT)
            {
                UI_text_render(text, *x + table->columns[i].width - UI_theme_current->LIST_ROW_LEFT_PADDING - UI_text_width(text), text_y, text_color);
            }
            else if (table->columns[i].flags & UI_TABLE_COLUMN_NO_TRIM)
            {
                UI_text_render(text, *x + UI_theme_current->LIST_ROW_LEFT_PADDING, text_y, text_color);
            }
            else
            {
                UI_text_render_trim(text, *x + UI_theme_current->LIST_ROW_LEFT_PADDING, text_y, text_color, table->columns[i].width - UI_theme_current->LIST_ROW_LEFT_PADDING * 2.0f);
            }
        }
        *x += table->columns[i].width;
    }
}

bool UI_table_render(const UI_Window* parent_window, UI_Table* table, float* x, float* y)
{
    const bool hover = UI_is_mouse_over(parent_window, *x, *y, table->width, table->height);
    if (hover)
    {
        UI_set_hover_wheel(table, table_wheel);
    }

    const float table_x = *x;
    const float table_y = *y;

    UI_rect_render(*x, *y, table->width, table->height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, UI_theme_current->LIST_ROW_HEIGHT, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_theme_current->LIST_BACKGROUND_COLOR, UI_theme_current->CONTROLS_BACKGROUND_COLOR, UI_theme_current->CONTROLS_BORDER_COLOR, false);

    update_columns_and_scrollbars(table, *x, *y);

    float left_x = *x;
    *x -= table->horizontal_scrollbar.client_position;

    UI_set_scissor(left_x + 1.0f, *y + 1.0f, table->width - 2.0f, table->height - 2.0f);

    render_titles(table, left_x, x, *y);

    table->hover_index = -1;
    const bool show_selection = !table->keys_only_mark || UI_focus_is_next_marked(parent_window);

    if (!table->loading)
    {
        UI_set_scissor(left_x + 1.0f, *y + UI_theme_current->LIST_ROW_HEIGHT, table->width - 2.0f, table->height - UI_theme_current->LIST_ROW_HEIGHT - 1.0f);

        float top_y = *y;

        *y -= roundf(table->vertical_scrollbar.client_position);

        for (int i = 0; i < table->row_count; i++)
        {
            *y += UI_theme_current->LIST_ROW_HEIGHT;
            if (*y < top_y || *y > top_y + table->height)
            {
                continue;
            }

            const bool selected = show_selection && table->rows[i].id == table->selected_row_id;
            const bool hover_row = hover && UI_dragging_scrollbar == NULL && UI_hover_scrollbar == NULL && UI_mouse_x < left_x + table->width - 2.0f * UI_theme_current->CONTROLS_BORDER_WIDTH && UI_mouse_y >= top_y + UI_theme_current->LIST_ROW_HEIGHT && UI_mouse_y >= *y && UI_mouse_y < *y + UI_theme_current->LIST_ROW_HEIGHT;
            if (hover_row)
            {
                table->hover_index = i;
            }

            render_row(table, &table->rows[i], selected, hover_row, left_x, x, *y);
        }
    }

    glDisable(GL_SCISSOR_TEST);

    UI_scrollbar_render(parent_window, &table->horizontal_scrollbar);
    UI_scrollbar_render(parent_window, &table->vertical_scrollbar);

    UI_focus_add(parent_window, &(UI_FocusControl){ .enabled = !table->keys_only_mark || table->row_count > 0, .is_default = table->default_focus, .return_presses = table->keys_only_mark, .sender = table, .press = table->keys_only_mark ? table_press : NULL, .key = table_key }, table_x, table_y, table->width, table->height);

    if (table->hover_index > -1 && (table->vertical_scrollbar.client_size < table->vertical_scrollbar.parent_size || UI_mouse_x < table->vertical_scrollbar.x) && (table->horizontal_scrollbar.client_size < table->horizontal_scrollbar.parent_size || UI_mouse_y < table->horizontal_scrollbar.y))
    {
        UI_set_hover_action(table_click);
    }

    return false;
}

void UI_table_clean_up(UI_Table* table)
{
    if (table->rows != NULL)
    {
        for (int i = 0; i < table->row_count; i++)
        {
            for (int j = 0; j < table->column_count; j++)
            {
                free(table->rows[i].column_values[j]);
            }
            free(table->rows[i].column_values);
        }
        free(table->rows);
    }

    table->rows = NULL;
    table->row_count = 0;
    table->selected_row_id = -1;
    table->selected_row_index = 0;

    table->vertical_scrollbar.thumb_position = 0;
    table->vertical_scrollbar.client_position = 0;
}

// Selects a row with the keyboard, which is the same as clicking it
void UI_table_go_to_row(UI_Table* table, int row)
{
    const int row_id = table->rows[row].id;
    if (row_id != table->selected_row_id)
    {
        UI_table_select_row(table, row_id);
        table->row_clicked_count = 1;
    }

    // The row can be selected but out of view
    scroll_to_row(table, row);
}

void UI_table_select_row(UI_Table* table, int row_id)
{
    if (row_id == table->selected_row_id)
    {
        return;
    }

    int i;
    for (i = 0; i < table->row_count; i++)
    {
        if (row_id < table->rows[i].id)
        {
            break;
        }
        table->selected_row_id = table->rows[i].id;
    }

    if (table->selected_row_index == i)
    {
        return;
    }

    table->selected_row_index = i;

    scroll_to_row(table, i > 0 ? i - 1 : 0);
}
