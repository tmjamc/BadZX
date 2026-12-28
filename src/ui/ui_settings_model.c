#include "ui_settings_model.h"

#include <stdio.h>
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
#define TABLE_WIDTH         488.0f
#define TABLE_HEIGHT        310.0f // The titles and 10 models
#define TEXT_HEIGHT         32.0f  // With its margin
#define BUTTON_WIDTH        68.0f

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
static bool is_running_model_edited = false; // The machine keeps the model as it was until it starts again
static bool is_restart_wanted = false; // Also with the same model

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

static bool will_restart(void)
{
    return is_restart_wanted || is_running_model_edited || table.selected_row_id != Model_current_choice();
}

static void load(void)
{
    is_running_model_edited = false;
    is_restart_wanted = false;
    fill_table(Model_current_choice());
}

static void apply(void)
{
    if (!will_restart())
    {
        return;
    }

    chosen_model = table.selected_row_id;
    UI_action_ask_recording("Select model", UI_action_choice_recording_end_reason(chosen_model), change_model);
}

// The custom models are saved at once, not only when BadZX closes: they would be lost in a crash
static void on_model_saved(int custom_model)
{
    Settings_save();
    is_running_model_edited |= MODEL_COUNT + custom_model == Model_current_choice();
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
    is_running_model_edited &= row != Model_current_choice();
    Settings_delete_custom_model(row - MODEL_COUNT);
    Settings_save();
    fill_table(Model_current_choice()); // Another one would start with OK
}

static void button_delete_click(void)
{
    char message[MODEL_NAME_SIZE + 128];
    snprintf(message, sizeof(message), UI_TEXT_ICON_WARNING " Do you want to delete the model \"%s\"?\nIts ROM files aren't deleted.", Model_choice_name(table.selected_row_id));
    UI_window_confirm_show("Delete model", message, "Delete", "Cancel", delete_model);
}

static void render(const UI_Window* window, float x, float y)
{
    const float left_x = x;
    const float top_y = y;

    UI_table_render(window, &table, &x, &y);

    if (table.row_clicked_count == 2)
    {
        table.row_clicked_count = 0;
        is_restart_wanted = true;
        UI_window_settings_accept();
    }

    UI_text_render(will_restart() ? "OK starts this model. The program that is running will be lost." : "Double click a model to start it.",
        left_x, top_y + TABLE_HEIGHT + UI_theme_current->CONTROLS_MARGIN, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
}

static void render_buttons(const UI_Window* window, float x, float y)
{
    const uint16_t new_flags = (uint16_t)(UI_BUTTON_TEXT_CENTER | (Settings_current.hardware.custom_model_count < SETTINGS_CUSTOM_MODELS_MAX ? 0 : UI_BUTTON_DISABLED));
    const uint16_t custom_flags = (uint16_t)(UI_BUTTON_TEXT_CENTER | (Model_choice_is_custom(table.selected_row_id) ? 0 : UI_BUTTON_DISABLED));
    UI_button_render(window, &(UI_Button){ "New", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, new_flags, button_new_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Edit", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, custom_flags, button_edit_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Delete", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, custom_flags, button_delete_click }, &x, &y);
}

UI_SettingsPage UI_settings_model =
{
    UI_TEXT_ICON_SELECT_MODEL_RESET " Model", TABLE_WIDTH, TABLE_HEIGHT + TEXT_HEIGHT, load, NULL, render, render_buttons, NULL, apply
};
