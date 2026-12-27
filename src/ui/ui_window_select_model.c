#include "ui_window_select_model.h"

#include <stdio.h>
#include "compiler.h"
#include "ui_main.h"
#include "ui_button.h"
#include "ui_theme.h"
#include "ui_table.h"
#include "ui_text.h"
#include "ui_actions.h"
#include "ui_window_confirm.h"
#include "ui_window_edit_model.h"
#include "models.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define ROWS_MAX            (MODEL_COUNT + SETTINGS_CUSTOM_MODELS_MAX)
#define TABLE_WIDTH         408.0f
#define TABLE_HEIGHT        310.0f // The titles and 10 models
#define EDIT_BUTTON_WIDTH   68.0f
#define BUTTON_WIDTH        80.0f

typedef enum
{
    COLUMN_NAME,
    COLUMN_BASE,
    COLUMN_COUNT
} Column;

static UI_TableColumn columns[COLUMN_COUNT] =
{
    { "Model", 0.0f, UI_TABLE_COLUMN_AUTO_WIDTH },
    { "Based on", 140.0f, 0 }
};

// The id of a row is the choice (see Model_choice_count). The texts are the ones of the models, not copies
static char* row_texts[ROWS_MAX][COLUMN_COUNT];
static UI_TableRow rows[ROWS_MAX];

static UI_Table table =
{
    TABLE_WIDTH, TABLE_HEIGHT, 0, COLUMN_COUNT, columns, 0, rows,
    .default_focus = true
};

static int chosen_model; // Kept while it asks about the recording in progress

static void fill_table(int selected_row)
{
    table.row_count = Model_choice_count();
    for (int i = 0; i < table.row_count; i++)
    {
        row_texts[i][COLUMN_NAME] = (char*)Model_choice_name(i);
        row_texts[i][COLUMN_BASE] = Model_choice_is_custom(i) ? (char*)Model_get_info(Model_choice_id(i))->name : "";
        rows[i] = (UI_TableRow){ i, row_texts[i], false };
    }

    table.selected_row_id = -1;
    UI_table_go_to_row(&table, selected_row);
    table.row_clicked_count = 0;
}

static void change_model(void)
{
    UI_action_change_model(chosen_model);
}

static void button_ok_click(void)
{
    UI_window_close(&UI_window_select_model, true);

    chosen_model = table.selected_row_id;
    UI_action_ask_recording("Select model", UI_action_choice_recording_end_reason(chosen_model), change_model);
}

// The custom models are saved at once, not only when BadZX closes: they would be lost in a crash
static void on_model_saved(int custom_model)
{
    Settings_save();
    fill_table(MODEL_COUNT + custom_model);
}

static void button_new_click(void)
{
    UI_window_edit_model_open(SETTINGS_NO_CUSTOM_MODEL, Model_choice_id(table.selected_row_id), on_model_saved);
}

static void button_edit_click(void)
{
    UI_window_edit_model_open(table.selected_row_id - MODEL_COUNT, 0, on_model_saved);
}

static void delete_model(void)
{
    const int row = table.selected_row_id;
    Settings_delete_custom_model(row - MODEL_COUNT);
    Settings_save();
    fill_table(min(row, Model_choice_count() - 1));
}

static void button_delete_click(void)
{
    char message[MODEL_NAME_SIZE + 128];
    snprintf(message, sizeof(message), UI_TEXT_ICON_WARNING " Do you want to delete the model \"%s\"?\nIts ROM files aren't deleted.", Model_choice_name(table.selected_row_id));
    UI_window_confirm_show("Delete model", message, "Delete", "Cancel", delete_model);
}

static void button_close_click(void)
{
    UI_window_close(&UI_window_select_model, true);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    UI_table_render(window, &table, &x, &y);

    if (table.row_clicked_count == 2)
    {
        table.row_clicked_count = 0;
        button_ok_click();
    }

    const uint16_t new_flags = (uint16_t)(UI_BUTTON_TEXT_CENTER | (Settings_current.hardware.custom_model_count < SETTINGS_CUSTOM_MODELS_MAX ? 0 : UI_BUTTON_DISABLED));
    const uint16_t custom_flags = (uint16_t)(UI_BUTTON_TEXT_CENTER | (Model_choice_is_custom(table.selected_row_id) ? 0 : UI_BUTTON_DISABLED));
    x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){ "New", EDIT_BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, new_flags, button_new_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Edit", EDIT_BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, custom_flags, button_edit_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Delete", EDIT_BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, custom_flags, button_delete_click }, &x, &y);

    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - BUTTON_WIDTH * 2.0f;
    UI_button_render(window, &(UI_Button){ "Reset", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_ok_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Close", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_close_click }, &x, &y);
}

UI_Window UI_window_select_model =
{
    "Select model", 0.0f, 0.0f, 440.0f, 415.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render,
    .on_accept = button_ok_click
};

void UI_window_select_model_open(void)
{
    if (UI_modal_count)
    {
        return;
    }

    fill_table(Model_current_choice());

    UI_window_select_model.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;

    UI_window_open(&UI_window_select_model);
}
