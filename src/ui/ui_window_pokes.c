#include "ui_window_pokes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pokes.h"
#include "rzx.h"
#include "ui_actions.h"
#include "ui_button.h"
#include "ui_edit.h"
#include "ui_focus.h"
#include "ui_main.h"
#include "ui_table.h"
#include "ui_text.h"
#include "ui_theme.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define TABLE_WIDTH   440.0f
#define TABLE_HEIGHT  254.0f // The titles and 8 trainers
#define WINDOW_WIDTH  472.0f
#define WINDOW_HEIGHT 383.0f
#define BUTTON_WIDTH  76.0f
#define VISIBLE_ROWS  8
#define LABEL_WIDTH   48.0f
#define EDIT_WIDTH    50.0f
#define VALUE_SIZE    4

typedef enum
{
    COLUMN_STATE,
    COLUMN_NAME,
    COLUMN_COUNT
} Column;

static UI_TableColumn columns[COLUMN_COUNT] =
{
    { "", 48.0f, 0 },
    { "Trainer", 0.0f, UI_TABLE_COLUMN_AUTO_WIDTH }
};

// The id of a row is the number of the trainer. The names are the ones of Pokes_trainers, not copies
static char* (*row_texts)[COLUMN_COUNT] = NULL;
static char (*row_values)[VALUE_SIZE] = NULL; // Of the trainers that ask for a value: the new one, or the one in the memory

// What OK will do, one for each trainer
static Pokes_Change* changes = NULL;

static UI_Table table =
{
    TABLE_WIDTH, TABLE_HEIGHT, 0, COLUMN_COUNT, columns,
    .default_focus = true
};

static char value_text[VALUE_SIZE];

static UI_Edit edit_value =
{
    value_text, EDIT_WIDTH, .caret_position = -1, .max_length = VALUE_SIZE - 1
};

static bool is_value_wrong = false; // OK was chosen with a text that isn't a value
static int shown_row = -1;          // The one of value_text

// Returns -1 if the text isn't a number from 0 to 255
static int read_value(void)
{
    if (value_text[0] == '\0' || strspn(value_text, "0123456789") != strlen(value_text))
    {
        return -1;
    }

    const int value = atoi(value_text);
    return value <= 255 ? value : -1;
}

// A change in the memory isn't in the recording, which would no longer be right from there
static bool is_blocked_by_rzx(void)
{
    return Rzx_playing || Rzx_recording;
}

static bool can_change(int trainer)
{
    return trainer >= 0 && Pokes_is_available(trainer) && !is_blocked_by_rzx();
}

static bool can_turn(int trainer)
{
    return can_change(trainer) && !Pokes_trainers[trainer].asks_value;
}

static bool can_write_value(int trainer)
{
    return can_change(trainer) && Pokes_trainers[trainer].asks_value;
}

static void turn_trainer(void)
{
    const int trainer = table.selected_row_id;
    if (can_turn(trainer))
    {
        changes[trainer].on = !changes[trainer].on;
    }
}

static void store_value(void)
{
    if (can_write_value(shown_row))
    {
        changes[shown_row].value = read_value();
    }
}

// The text is the value of the selected row
static void show_selected_value(void)
{
    if (shown_row == table.selected_row_id)
    {
        return;
    }

    store_value();
    shown_row = table.selected_row_id;

    value_text[0] = '\0';
    if (shown_row >= 0 && changes[shown_row].value != -1)
    {
        snprintf(value_text, sizeof(value_text), "%d", changes[shown_row].value);
    }

    is_value_wrong = false;
    edit_value.has_undo = false;
    edit_value.caret_position = -1;
    if (UI_active_editor == &edit_value)
    {
        UI_active_editor = NULL;
    }
}

static void on_char(uint32_t c)
{
    show_selected_value();

    if (c == ' ')
    {
        turn_trainer();
    }
    else if (c >= '0' && c <= '9' && can_write_value(table.selected_row_id))
    {
        UI_active_editor = &edit_value;
        UI_edit_select_all(&edit_value);
        UI_edit_char_event(&edit_value, c, true, false, false, false);
    }
}

// While writing a value the table doesn't have the keys, but they also change the row
static void on_key(uint8_t key)
{
    if (UI_active_editor != &edit_value)
    {
        return;
    }

    const int row = UI_get_key_row(key, table.selected_row_id, table.row_count, VISIBLE_ROWS - 1);
    if (row >= 0)
    {
        UI_focus_reset(&UI_window_pokes);
        UI_table_go_to_row(&table, row);
        table.row_clicked_count = 0;
        show_selected_value();
    }
}

static void button_ok_click(void)
{
    show_selected_value();
    store_value();

    if (can_write_value(shown_row) && value_text[0] != '\0' && read_value() == -1)
    {
        is_value_wrong = true;
        return;
    }

    if (!is_blocked_by_rzx())
    {
        Pokes_apply(changes);
    }
    UI_window_close(&UI_window_pokes, true);
}

static void button_cancel_click(void)
{
    UI_window_close(&UI_window_pokes, true);
}

static const char* get_message(int trainer)
{
    if (is_blocked_by_rzx())
    {
        return "The pokes can't be changed while playing or recording an RZX.";
    }

    if (trainer < 0)
    {
        return "Open a .pok file to see its trainers.";
    }

    if (!Pokes_is_available(trainer))
    {
        return "This model has no RAM at the address of this trainer.";
    }

    if (is_value_wrong)
    {
        return "The value must be a number from 0 to 255.";
    }

    return Pokes_trainers[trainer].asks_value ? "Type a value from 0 to 255." : "Space or double click: turn it on or off.";
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    show_selected_value();
    store_value();

    for (int i = 0; i < table.row_count; i++)
    {
        table.rows[i].dimmed = !Pokes_is_available(i);

        if (!Pokes_trainers[i].asks_value)
        {
            row_texts[i][COLUMN_STATE] = changes[i].on ? UI_TEXT_ICON_CHECKMARK : "";
            continue;
        }

        const int value = changes[i].value != -1 ? changes[i].value : Pokes_get_value(i);
        row_texts[i][COLUMN_STATE] = row_values[i];
        if (value == -1)
        {
            row_values[i][0] = '\0';
        }
        else
        {
            snprintf(row_values[i], VALUE_SIZE, "%d", value);
        }
    }

    const float left_x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float x = left_x;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float table_y = y;

    UI_table_render(window, &table, &x, &y);
    if (table.row_clicked_count == 2)
    {
        turn_trainer();
    }
    table.row_clicked_count = 0;

    const int trainer = table.selected_row_id;
    const bool asks_value = trainer >= 0 && Pokes_trainers[trainer].asks_value;
    const bool is_on = trainer >= 0 && !asks_value && changes[trainer].on;

    UI_text_render(get_message(trainer), left_x, table_y + TABLE_HEIGHT + UI_theme_current->CONTROLS_MARGIN, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    if (asks_value)
    {
        x = left_x;
        UI_text_render("Value", x, y + UI_theme_current->BUTTON_TOP_PADDING, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        x += LABEL_WIDTH;
        edit_value.height = UI_theme_current->BUTTON_HEIGHT;
        edit_value.flags = can_write_value(trainer) ? 0 : UI_EDIT_DISABLED;
        UI_edit_render(window, &edit_value, &x, &y);
    }

    const uint16_t turn_flags = (uint16_t)(UI_BUTTON_TEXT_CENTER | (can_turn(trainer) ? 0 : UI_BUTTON_DISABLED));
    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN * 3.0f - BUTTON_WIDTH * 4.0f;
    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){ is_on ? "Turn off" : "Turn on", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, turn_flags, turn_trainer }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Open", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, UI_action_open_pokes }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "OK", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_ok_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Cancel", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_cancel_click }, &x, &y);
}

static void free_rows(void)
{
    free(table.rows);
    free(row_texts);
    free(row_values);
    free(changes);
    table.rows = NULL;
    table.row_count = 0;
    row_texts = NULL;
    row_values = NULL;
    changes = NULL;
}

// The new file has already replaced the trainers of the rows
static bool fill_table(void)
{
    free_rows();

    const size_t count = (size_t)max(Pokes_trainer_count, 1); // calloc can return NULL for nothing
    table.rows = calloc(count, sizeof(UI_TableRow));
    row_texts = calloc(count, sizeof(*row_texts));
    row_values = calloc(count, sizeof(*row_values));
    changes = calloc(count, sizeof(Pokes_Change));
    if (table.rows == NULL || row_texts == NULL || row_values == NULL || changes == NULL)
    {
        free_rows();
        return false;
    }

    table.row_count = Pokes_trainer_count;
    for (int i = 0; i < Pokes_trainer_count; i++)
    {
        row_texts[i][COLUMN_STATE] = "";
        row_texts[i][COLUMN_NAME] = Pokes_trainers[i].name;
        table.rows[i] = (UI_TableRow){ i, row_texts[i], false };
        changes[i] = (Pokes_Change){ Pokes_is_on(i), -1 };
    }

    table.selected_row_id = -1;
    if (table.row_count > 0)
    {
        UI_table_go_to_row(&table, 0);
    }
    table.row_clicked_count = 0;

    shown_row = -1;
    value_text[0] = '\0';
    show_selected_value();
    return true;
}

UI_Window UI_window_pokes =
{
    "Pokes", 0.0f, 0.0f, WINDOW_WIDTH, WINDOW_HEIGHT,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE | UI_WINDOW_LIST_ARROWS,
    render, free_rows,
    .on_accept = button_ok_click,
    .on_key = on_key,
    .on_char = on_char
};

void UI_window_pokes_open(void)
{
    const bool is_open = UI_window_find_index(&UI_window_pokes) != -1;
    if (!fill_table())
    {
        UI_window_close(&UI_window_pokes, true);
        return;
    }

    if (is_open)
    {
        UI_focus_reset(&UI_window_pokes);
        return;
    }

    UI_window_pokes.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    UI_window_open(&UI_window_pokes);
}
