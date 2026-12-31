#include "ui_window_basic_keys.h"

#include <stdio.h>
#include <string.h>
#include "basic_keys.h"
#include "ui_main.h"
#include "ui_edit.h"
#include "ui_focus.h"
#include "ui_table.h"
#include "ui_text.h"
#include "ui_theme.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define ROWS_MAX      128
#define VISIBLE_ROWS  8
#define TABLE_WIDTH   440.0f
#define TABLE_HEIGHT  254.0f // The titles and VISIBLE_ROWS
#define WINDOW_WIDTH  472.0f
#define WINDOW_HEIGHT 383.0f
#define WINDOW_TOP    40.0f // The BASIC writes its lines at the bottom
#define FILTER_SIZE   32
#define KEYS_SIZE     48

typedef enum
{
    COLUMN_NAME,
    COLUMN_KEYS,
    COLUMN_COUNT
} Column;

static UI_TableColumn columns[COLUMN_COUNT] =
{
    { "Symbol or command", 160.0f, 0 },
    { "Spectrum keys", 0.0f, UI_TABLE_COLUMN_AUTO_WIDTH }
};

// The id of a row is its position. The names are the ones of Basic_keys, not copies
static char* row_texts[ROWS_MAX][COLUMN_COUNT];
static char row_keys[ROWS_MAX][KEYS_SIZE];
static UI_TableRow rows[ROWS_MAX];
static const Basic_Keys* row_basic_keys[ROWS_MAX];

static UI_Table table =
{
    TABLE_WIDTH, TABLE_HEIGHT, 0, COLUMN_COUNT, columns, 0, rows
};

static char filter[FILTER_SIZE];
static char table_filter[FILTER_SIZE]; // The one of the rows

static UI_Edit edit_filter =
{
    filter, .caret_position = -1, .max_length = FILTER_SIZE - 1
};

static bool is_position_set = false;

static char to_upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

static bool starts_with(const char* name, const char* text)
{
    // GOTO also finds GO TO
    while (true)
    {
        while (*text == ' ')
        {
            text++;
        }
        while (*name == ' ')
        {
            name++;
        }

        if (*text == '\0')
        {
            return true;
        }

        if (*name != to_upper(*text))
        {
            return false;
        }

        name++;
        text++;
    }
}

static bool contains(const char* name, const char* text)
{
    for (; *name != '\0'; name++)
    {
        if (starts_with(name, text))
        {
            return true;
        }
    }

    return false;
}

static void write_keys(const Basic_Keys* keys, char* buffer)
{
    if (Basic_keys_uses_letters(keys))
    {
        snprintf(buffer, KEYS_SIZE, "Its letters");
        return;
    }

    const char* format = "%c, with the K cursor";
    switch (keys->type)
    {
        case BASIC_KEYS_COMMAND:         break;
        case BASIC_KEYS_SYMBOL:          format = "SYMBOL SHIFT + %c"; break;
        case BASIC_KEYS_EXTENDED:        format = "Extended mode, %c"; break;
        case BASIC_KEYS_EXTENDED_SYMBOL: format = "Extended mode, SYMBOL SHIFT + %c"; break;
    }

    snprintf(buffer, KEYS_SIZE, format, keys->key);
}

static void add_rows(bool at_start)
{
    for (int i = 0; i < Basic_keys_count && table.row_count < ROWS_MAX; i++)
    {
        const bool starts = starts_with(Basic_keys[i].text, filter);
        if (starts != at_start || (!starts && !contains(Basic_keys[i].text, filter)))
        {
            continue;
        }

        const int row = table.row_count++;
        row_texts[row][COLUMN_NAME] = (char*)Basic_keys[i].text;
        row_texts[row][COLUMN_KEYS] = row_keys[row];
        rows[row] = (UI_TableRow){ row, row_texts[row], false };
        row_basic_keys[row] = &Basic_keys[i];
    }
}

// The names that start with the text go first
static void fill_table(void)
{
    memcpy(table_filter, filter, sizeof(filter));

    table.row_count = 0;
    add_rows(true);
    add_rows(false);

    table.selected_row_id = -1;
    if (table.row_count > 0)
    {
        UI_table_go_to_row(&table, 0);
    }
    table.row_clicked_count = 0;
}

// Also before using a key: several can arrive in the same frame
static void update_filter(void)
{
    if (strcmp(filter, table_filter) != 0)
    {
        fill_table();
    }
}

static bool type_selected(void)
{
    if (table.selected_row_id < 0 || Basic_keys_get_problem(row_basic_keys[table.selected_row_id]) != NULL)
    {
        return false;
    }

    Basic_keys_type(row_basic_keys[table.selected_row_id]);
    return true;
}

static void on_accept(void)
{
    update_filter();
    if (type_selected())
    {
        UI_window_close(&UI_window_basic_keys, true);
    }
}

static void on_key(uint8_t key)
{
    if (key == KEYBOARD_KEY_TAB)
    {
        UI_window_close(&UI_window_basic_keys, true);
        return;
    }

    update_filter();
    const int row = UI_get_key_row(key, table.selected_row_id, table.row_count, VISIBLE_ROWS - 1);
    if (row >= 0)
    {
        UI_table_go_to_row(&table, row);
        table.row_clicked_count = 0;
    }
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    // The text always has the keys, also after a click on the table, but not under another window
    if (UI_active_editor == NULL && UI_focus_next_number(window) > 0)
    {
        UI_active_editor = &edit_filter;
    }

    update_filter();
    for (int i = 0; i < table.row_count; i++)
    {
        // The BASIC and its cursor can change at any moment
        rows[i].dimmed = Basic_keys_get_problem(row_basic_keys[i]) != NULL;
        write_keys(row_basic_keys[i], row_keys[i]);
    }

    const float left_x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float x = left_x;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    edit_filter.width = TABLE_WIDTH;
    edit_filter.height = UI_theme_current->BUTTON_HEIGHT;
    UI_edit_render(window, &edit_filter, &x, &y);

    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    const float table_y = y;
    UI_table_render(window, &table, &x, &y);

    if (table.row_clicked_count == 2)
    {
        type_selected();
        UI_edit_select_all(&edit_filter);
    }
    table.row_clicked_count = 0;

    const char* problem = table.selected_row_id >= 0 ? Basic_keys_get_problem(row_basic_keys[table.selected_row_id]) : "Nothing has that name.";
    UI_text_render(problem != NULL ? problem : "Enter: type it and close. Double click: type it.", left_x, table_y + TABLE_HEIGHT + UI_theme_current->CONTROLS_MARGIN, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
}

UI_Window UI_window_basic_keys =
{
    "Symbols and commands", 0.0f, 0.0f, WINDOW_WIDTH, WINDOW_HEIGHT,
    UI_WINDOW_MODAL | UI_WINDOW_POPUP | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE | UI_WINDOW_LIST_KEYS,
    render,
    .on_accept = on_accept,
    .on_key = on_key
};

void UI_window_basic_keys_open(void)
{
    if (UI_modal_count)
    {
        return;
    }

    // Then it opens where the user left it
    if (!is_position_set)
    {
        is_position_set = true;
        UI_window_basic_keys.y = WINDOW_TOP;
        UI_window_basic_keys.flags |= UI_WINDOW_INITIAL_CENTER_X;
    }

    filter[0] = '\0';
    edit_filter.has_undo = false;
    fill_table();

    UI_window_open(&UI_window_basic_keys);

    UI_edit_select_all(&edit_filter);
    UI_active_editor = &edit_filter;
}
