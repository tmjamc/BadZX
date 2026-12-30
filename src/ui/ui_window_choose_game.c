#include "ui_window_choose_game.h"

#include <stdio.h>
#include <string.h>
#include "game_lookup.h"
#include "game_names.h"
#include "paths.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_edit.h"
#include "ui_table.h"
#include "ui_button.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define WINDOW_WIDTH    620.0f
#define WINDOW_HEIGHT   460.0f
#define BUTTON_WIDTH    100.0f
#define TITLE_WIDTH     270.0f
#define PUBLISHER_WIDTH 180.0f
#define YEAR_WIDTH      50.0f
#define ID_WIDTH        60.0f
#define NUMBER_SIZE     16
#define TEXT_MAX_LENGTH (GAME_NAMES_SIZE - 1)

enum
{
    COLUMN_TITLE,
    COLUMN_PUBLISHER,
    COLUMN_YEAR,
    COLUMN_ID,
    COLUMN_COUNT
};

static char text[UI_EDIT_MAX_LENGTH + 1];
static char searched_text[UI_EDIT_MAX_LENGTH + 1];
static UI_Edit edit = { text, .caret_position = -1, .max_length = TEXT_MAX_LENGTH };

static UI_TableColumn columns[COLUMN_COUNT] =
{
    { "Title", TITLE_WIDTH, 0 },
    { "Publisher", PUBLISHER_WIDTH, 0 },
    { "Year", YEAR_WIDTH, UI_TABLE_COLUMN_ALIGN_RIGHT },
    { "ID", ID_WIDTH, UI_TABLE_COLUMN_ALIGN_RIGHT }
};

// The rows are fixed: the texts are the ones of the search
static char years[GAME_LOOKUP_SEARCH_MAX][NUMBER_SIZE];
static char ids[GAME_LOOKUP_SEARCH_MAX][NUMBER_SIZE];
static char* row_texts[GAME_LOOKUP_SEARCH_MAX][COLUMN_COUNT];
static UI_TableRow rows[GAME_LOOKUP_SEARCH_MAX];
static UI_Table table = { .column_count = COLUMN_COUNT, .columns = columns, .rows = rows, .selected_row_id = -1 };
static int table_version;

static UI_Window window_choose_game;

static void search(void)
{
    strcpy(searched_text, text);
    Game_lookup_search(text);
    UI_edit_select_all(&edit); // What is typed next replaces it
}

static void update_table(void)
{
    const Game_Search* found = Game_lookup_update_search();
    table.loading = found->state == GAME_LOOKUP_SEARCHING;
    if (found->version == table_version)
    {
        return;
    }

    table_version = found->version;
    table.row_count = found->count;
    for (int i = 0; i < found->count; i++)
    {
        const Game_Info* game = &found->games[i];
        years[i][0] = '\0';
        if (game->year > 0)
        {
            snprintf(years[i], NUMBER_SIZE, "%d", game->year);
        }
        snprintf(ids[i], NUMBER_SIZE, "%d", game->id);
        row_texts[i][COLUMN_TITLE] = (char*)game->title;
        row_texts[i][COLUMN_PUBLISHER] = (char*)game->publisher;
        row_texts[i][COLUMN_YEAR] = years[i];
        row_texts[i][COLUMN_ID] = ids[i];
        rows[i] = (UI_TableRow){ i, row_texts[i], false };
    }

    table.selected_row_id = -1;
    if (table.row_count > 0)
    {
        UI_table_go_to_row(&table, 0);
    }
    table.row_clicked_count = 0;
}

static void button_choose_click(void)
{
    const Game_Search* found = Game_lookup_update_search();
    if (found->version == table_version && table.selected_row_id >= 0 && table.selected_row_id < found->count)
    {
        Game_lookup_choose(&found->games[table.selected_row_id]);
        UI_window_close(&window_choose_game, true);
    }
}

static void button_none_click(void)
{
    Game_lookup_choose(NULL);
    UI_window_close(&window_choose_game, true);
}

static void button_cancel_click(void)
{
    UI_window_close(&window_choose_game, true);
}

// RETURN looks for a text that has changed, and otherwise it chooses the marked game
static void on_accept(void)
{
    if (strcmp(text, searched_text) != 0)
    {
        search();
    }
    else
    {
        button_choose_click();
    }
}

// Also while the text is edited
static void on_key(uint8_t key)
{
    const int visible_rows = (int)(table.height / UI_theme_current->LIST_ROW_HEIGHT) - 1;
    const int row = UI_get_key_row(key, table.selected_row_id, table.row_count, visible_rows > 2 ? visible_rows - 1 : 1);
    if (row >= 0 && !table.loading)
    {
        UI_table_go_to_row(&table, row);
        table.row_clicked_count = 0;
    }
}

static const char* get_message(const Game_Search* found)
{
    switch (found->state)
    {
        case GAME_LOOKUP_NONE:      return "Type the name of the game, or its ID.";
        case GAME_LOOKUP_NOT_FOUND: return "ZXInfo has no game with that name or ID.";
        case GAME_LOOKUP_NO_ANSWER: return "ZXInfo can't be reached now.";
        default:                    return NULL;
    }
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    update_table();
    const Game_Search* found = Game_lookup_update_search();

    const float margin = UI_theme_current->CONTROLS_MARGIN;
    const float button_height = UI_theme_current->BUTTON_HEIGHT;
    const float left_x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float width = window->width - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f;
    const float buttons_y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - button_height;
    const float* dim_color = UI_theme_current->CONTROLS_DIM_TEXT_COLOR;

    float x = left_x;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;
    UI_text_render_trim(Paths_get_file_name(Game_lookup_get_path()), x, y, UI_theme_current->CONTROLS_TEXT_COLOR, width);

    y += UI_text_line_height() + margin;
    edit.width = width - button_height - UI_theme_current->TOOL_BUTTON_MARGIN;
    edit.height = button_height;
    UI_edit_render(window, &edit, &x, &y);

    // As a tool button, but as high as the text
    x = left_x + width - button_height;
    if (UI_button_render(window, &(UI_Button){ UI_TEXT_ICON_SEARCH, button_height, button_height, 0, search }, &x, &y))
    {
        UI_set_tooltip("Search");
    }

    x = left_x;
    y += button_height;
    UI_text_render(UI_TEXT_FONT_SMALL "A name, or an ID of ZXDB: the number at the end of the address of the game in zxinfo.dk", x, y, dim_color);

    y += UI_text_line_height() + margin;
    table.width = width;
    table.height = buttons_y - margin - y;
    UI_table_render(window, &table, &x, &y);

    const char* message = get_message(found);
    if (message != NULL)
    {
        UI_text_render(message, left_x + UI_theme_current->LIST_ROW_LEFT_PADDING, y + UI_theme_current->LIST_ROW_HEIGHT + UI_theme_current->LIST_ROW_TOP_PADDING, dim_color);
    }

    const bool double_click = table.row_clicked_count == 2;
    table.row_clicked_count = 0;

    x = left_x;
    y = buttons_y;
    UI_button_render(window, &(UI_Button){ "None of these", BUTTON_WIDTH + 20.0f, button_height, UI_BUTTON_TEXT_CENTER, button_none_click }, &x, &y);

    x = left_x + width - BUTTON_WIDTH * 2.0f - margin;
    const uint16_t choose_flags = (uint16_t)(UI_BUTTON_TEXT_CENTER | (table.selected_row_id >= 0 ? 0 : UI_BUTTON_DISABLED));
    UI_button_render(window, &(UI_Button){ "Choose", BUTTON_WIDTH, button_height, choose_flags, button_choose_click }, &x, &y);

    x = left_x + width - BUTTON_WIDTH;
    UI_button_render(window, &(UI_Button){ "Cancel", BUTTON_WIDTH, button_height, UI_BUTTON_TEXT_CENTER, button_cancel_click }, &x, &y);

    if (double_click)
    {
        button_choose_click();
    }
}

static UI_Window window_choose_game =
{
    "Choose the game", 0.0f, 0.0f, WINDOW_WIDTH, WINDOW_HEIGHT,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE | UI_WINDOW_LIST_ARROWS,
    render,
    .on_accept = on_accept,
    .on_key = on_key
};

void UI_window_choose_game_open(void)
{
    Game_names_get_title(Game_lookup_get_path(), text);
    edit.has_undo = false;
    search();

    window_choose_game.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    UI_window_open(&window_choose_game);

    UI_active_editor = &edit;
}
