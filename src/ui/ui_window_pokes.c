#include "ui_window_pokes.h"

#include <stdlib.h>
#include <string.h>
#include "pokes.h"
#include "rzx.h"
#include "ui_actions.h"
#include "ui_button.h"
#include "ui_edit.h"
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
#define BUTTON_WIDTH  80.0f
#define LABEL_WIDTH   48.0f
#define EDIT_WIDTH    50.0f
#define VALUE_SIZE    4

typedef enum
{
    COLUMN_ON,
    COLUMN_NAME,
    COLUMN_COUNT
} Column;

static UI_TableColumn columns[COLUMN_COUNT] =
{
    { "On", 36.0f, 0 },
    { "Trainer", 0.0f, UI_TABLE_COLUMN_AUTO_WIDTH }
};

// The id of a row is the number of the trainer. The names are the ones of Pokes_trainers, not copies
static char* (*row_texts)[COLUMN_COUNT] = NULL;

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

static const char* problem = NULL; // Of the last change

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

static void change_trainer(void)
{
    const int trainer = table.selected_row_id;
    if (trainer < 0 || is_blocked_by_rzx())
    {
        return;
    }

    problem = NULL;

    if (Pokes_is_on(trainer))
    {
        if (!Pokes_turn_off(trainer))
        {
            problem = "It can't be turned off: the previous values aren't known.";
        }
        return;
    }

    int value = 0;
    if (Pokes_trainers[trainer].asks_value)
    {
        value = read_value();
        if (value == -1)
        {
            problem = "The value must be a number from 0 to 255.";
            return;
        }
    }

    if (!Pokes_turn_on(trainer, (uint8_t)value))
    {
        problem = "It can't be turned on: this model has no RAM there.";
    }
}

static void on_char(uint32_t c)
{
    if (c == ' ')
    {
        change_trainer();
    }
}

static void button_open_click(void)
{
    UI_window_close(&UI_window_pokes, true);
    UI_action_open_pokes();
}

static void button_close_click(void)
{
    UI_window_close(&UI_window_pokes, true);
}

static const char* get_message(bool asks_value)
{
    if (is_blocked_by_rzx())
    {
        return "The pokes can't be changed while playing or recording an RZX.";
    }

    if (problem != NULL)
    {
        return problem;
    }

    return asks_value ? "Write the value for this trainer, from 0 to 255." : "Double click or Enter: turn it on or off.";
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    for (int i = 0; i < table.row_count; i++)
    {
        row_texts[i][COLUMN_ON] = Pokes_is_on(i) ? UI_TEXT_ICON_CHECKMARK : "";
    }

    const float left_x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float x = left_x;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float table_y = y;

    const int previous_row = table.selected_row_id;
    UI_table_render(window, &table, &x, &y);
    if (table.selected_row_id != previous_row)
    {
        problem = NULL;
    }

    if (table.row_clicked_count == 2)
    {
        change_trainer();
    }
    table.row_clicked_count = 0;

    const int trainer = table.selected_row_id;
    const bool is_on = trainer >= 0 && Pokes_is_on(trainer);
    const bool asks_value = trainer >= 0 && Pokes_trainers[trainer].asks_value && !is_on;

    UI_text_render(get_message(asks_value), left_x, table_y + TABLE_HEIGHT + UI_theme_current->CONTROLS_MARGIN, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    if (asks_value)
    {
        x = left_x;
        UI_text_render("Value", x, y + UI_theme_current->BUTTON_TOP_PADDING, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        x += LABEL_WIDTH;
        edit_value.height = UI_theme_current->BUTTON_HEIGHT;
        UI_edit_render(window, &edit_value, &x, &y);
    }
    else if (UI_active_editor == &edit_value)
    {
        UI_active_editor = NULL;
    }

    const uint16_t change_flags = (uint16_t)(UI_BUTTON_TEXT_CENTER | (trainer < 0 || is_blocked_by_rzx() ? UI_BUTTON_DISABLED : 0));
    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN * 2.0f - BUTTON_WIDTH * 3.0f;
    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){ is_on ? "Turn off" : "Turn on", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, change_flags, change_trainer }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Open", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_open_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Close", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_close_click }, &x, &y);
}

static void on_close(void)
{
    free(table.rows);
    free(row_texts);
    table.rows = NULL;
    table.row_count = 0;
    row_texts = NULL;
}

UI_Window UI_window_pokes =
{
    "Pokes", 0.0f, 0.0f, WINDOW_WIDTH, WINDOW_HEIGHT,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render, on_close,
    .on_accept = change_trainer,
    .on_char = on_char
};

void UI_window_pokes_open(void)
{
    if (UI_window_find_index(&UI_window_pokes) != -1)
    {
        return;
    }

    table.rows = calloc(Pokes_trainer_count, sizeof(UI_TableRow));
    row_texts = calloc(Pokes_trainer_count, sizeof(*row_texts));
    if (table.rows == NULL || row_texts == NULL)
    {
        on_close();
        return;
    }

    table.row_count = Pokes_trainer_count;
    for (int i = 0; i < Pokes_trainer_count; i++)
    {
        row_texts[i][COLUMN_ON] = "";
        row_texts[i][COLUMN_NAME] = Pokes_trainers[i].name;
        table.rows[i] = (UI_TableRow){ i, row_texts[i], false };
    }

    table.selected_row_id = -1;
    UI_table_go_to_row(&table, 0);
    table.row_clicked_count = 0;

    problem = NULL;
    value_text[0] = '\0';
    edit_value.has_undo = false;
    edit_value.caret_position = -1;

    UI_window_pokes.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    UI_window_open(&UI_window_pokes);
}
