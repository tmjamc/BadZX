#include "ui_window_edit_model.h"

#include <stdio.h>
#include <string.h>
#include "paths.h"
#include "settings.h"
#include "ui_main.h"
#include "ui_actions.h"
#include "ui_button.h"
#include "ui_check.h"
#include "ui_edit.h"
#include "ui_option.h"
#include "ui_text.h"
#include "ui_theme.h"
#include "ui_window_open_file.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define WINDOW_WIDTH    440.0f
#define LABEL_WIDTH     76.0f
#define BASE_WIDTH      160.0f
#define BUTTON_WIDTH    80.0f

static Settings_CustomModel model; // A copy, so Cancel loses the changes
static int model_index;
static int base_choice; // In Model_models
static int selected_page;
static void(*saved_callback)(int);

static UI_Edit edit_name =
{
    model.name, .caret_position = -1, .max_length = MODEL_NAME_SIZE - 1
};

static int get_page_count(void)
{
    return Model_models[base_choice]->rom_pages_count;
}

// The +2A and the +3 can't have the Beta Disk (see Model_set_custom)
static bool can_have_beta_disk(void)
{
    return !Model_models[base_choice]->has_port_1ffd;
}

static bool has_name(void)
{
    return model.name[strspn(model.name, " ")] != '\0';
}

static float get_row_height(void)
{
    return UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
}

static void update_height(void)
{
    UI_window_edit_model.height = UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f + UI_theme_current->BUTTON_HEIGHT * 2.0f +
        UI_theme_current->CONTROLS_MARGIN * 2.0f + get_row_height() * (float)(3 + get_page_count());
}

static void change_base(int choice)
{
    base_choice = choice;

    // The ROM files stay, also the ones of the pages that this base doesn't have, until the model is saved
    const Model_Info* base = Model_models[base_choice];
    model.base_id = base->id;
    model.ay_3_8912 = base->ay_3_8912;
    model.beta_disk = base->beta_disk;
    update_height();
}

static void base_dec_click(void)
{
    change_base((base_choice + MODEL_COUNT - 1) % MODEL_COUNT);
}

static void base_inc_click(void)
{
    change_base((base_choice + 1) % MODEL_COUNT);
}

static void ay_click(void)
{
    model.ay_3_8912 = !model.ay_3_8912;
}

static void beta_disk_click(void)
{
    model.beta_disk = !model.beta_disk;
}

static void on_select_rom(const char* file_name)
{
    bool all_pages;
    const Model_RomResult result = Model_check_rom_file(file_name, get_page_count(), &all_pages);
    if (result != MODEL_ROM_OK)
    {
        UI_window_open_file_keep_open();
        UI_action_show_rom_file_error("The ROM can't be used.", result, file_name);
        return;
    }

    for (int i = 0; i < get_page_count(); i++)
    {
        if (all_pages || i == selected_page)
        {
            snprintf(model.rom_paths[i], sizeof(model.rom_paths[i]), "%s", file_name);
        }
    }
}

static void open_rom(int page)
{
    selected_page = page;
    UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, UI_FILE_FILTER_ROM, on_select_rom);
}

static void open_rom_0_click(void)
{
    open_rom(0);
}

static void open_rom_1_click(void)
{
    open_rom(1);
}

static void open_rom_2_click(void)
{
    open_rom(2);
}

static void open_rom_3_click(void)
{
    open_rom(3);
}

static void original_rom_0_click(void)
{
    model.rom_paths[0][0] = '\0';
}

static void original_rom_1_click(void)
{
    model.rom_paths[1][0] = '\0';
}

static void original_rom_2_click(void)
{
    model.rom_paths[2][0] = '\0';
}

static void original_rom_3_click(void)
{
    model.rom_paths[3][0] = '\0';
}

static void(*const open_rom_clicks[MODEL_ROM_PAGES_MAX])(void) = { open_rom_0_click, open_rom_1_click, open_rom_2_click, open_rom_3_click };
static void(*const original_rom_clicks[MODEL_ROM_PAGES_MAX])(void) = { original_rom_0_click, original_rom_1_click, original_rom_2_click, original_rom_3_click };

// The base can have changed after choosing the files. One that can't be read is accepted: its disk may not be connected now
static bool check_rom_sizes(void)
{
    for (int i = 0; i < get_page_count(); i++)
    {
        bool all_pages;
        if (model.rom_paths[i][0] != '\0' && Model_check_rom_file(model.rom_paths[i], get_page_count(), &all_pages) == MODEL_ROM_ERR_SIZE)
        {
            UI_action_show_rom_file_error("The model can't be saved.", MODEL_ROM_ERR_SIZE, model.rom_paths[i]);
            return false;
        }
    }

    return true;
}

static void button_save_click(void)
{
    if (!has_name() || !check_rom_sizes())
    {
        return;
    }

    // Without the spaces around the name
    const size_t start = strspn(model.name, " ");
    size_t length = strlen(model.name + start);
    memmove(model.name, model.name + start, length + 1);
    while (model.name[length - 1] == ' ')
    {
        model.name[--length] = '\0';
    }

    for (int i = get_page_count(); i < MODEL_ROM_PAGES_MAX; i++)
    {
        model.rom_paths[i][0] = '\0';
    }
    model.beta_disk = model.beta_disk && can_have_beta_disk();

    Settings_Hardware* hardware = &Settings_current.hardware;
    if (model_index == SETTINGS_NO_CUSTOM_MODEL)
    {
        model_index = hardware->custom_model_count++;
    }
    hardware->custom_models[model_index] = model;

    UI_window_close(&UI_window_edit_model, true);
    saved_callback(model_index);
}

static void button_cancel_click(void)
{
    UI_window_close(&UI_window_edit_model, true);
}

static void render_rom(const UI_Window* window, int page, float left_x, float y)
{
    const bool original = model.rom_paths[page][0] == '\0';
    const float size = UI_theme_current->TOOL_BUTTON_SIZE;
    const float buttons_x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - size * 2.0f - UI_theme_current->TOOL_BUTTON_MARGIN;

    char label[16];
    snprintf(label, sizeof(label), get_page_count() > 1 ? "ROM %d" : "ROM", page);
    UI_text_render(label, left_x, y, UI_theme_current->CONTROLS_TEXT_COLOR);

    float x = left_x + LABEL_WIDTH;
    UI_text_render_trim(original ? "Original" : Paths_get_file_name(model.rom_paths[page]), x, y,
        original ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR, buttons_x - UI_theme_current->CONTROLS_MARGIN - x);

    x = buttons_x;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_FOLDER_OPEN, .flags = UI_SMALL_BUTTON, .click = open_rom_clicks[page] }, "Open a ROM file", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_CROSS, .flags = (uint16_t)(UI_SMALL_BUTTON | (original ? UI_BUTTON_DISABLED : 0)), .click = original_rom_clicks[page] },
        "Use the original ROM", &x, &y);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    const float left_x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float x = left_x;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    UI_text_render("Name", x, y + UI_theme_current->BUTTON_TOP_PADDING, UI_theme_current->CONTROLS_TEXT_COLOR);
    x += LABEL_WIDTH;
    edit_name.width = window->width - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f - LABEL_WIDTH;
    edit_name.height = UI_theme_current->BUTTON_HEIGHT;
    UI_edit_render(window, &edit_name, &x, &y);

    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    UI_text_render("Based on", x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
    x += LABEL_WIDTH;
    UI_option_render(window, &(UI_Option){ Model_models[base_choice]->name, BASE_WIDTH, 0, base_dec_click, base_inc_click }, &x, &y);

    x = left_x + LABEL_WIDTH;
    y += get_row_height();
    UI_check_render(window, &(UI_Check){ "AY-3-8912 sound chip", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, model.ay_3_8912, ay_click }, &x, &y);

    x = left_x + LABEL_WIDTH;
    y += get_row_height();
    const uint16_t beta_disk_flags = can_have_beta_disk() ? 0 : UI_CHECK_DISABLED;
    UI_check_render(window, &(UI_Check){ "Beta Disk interface", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, beta_disk_flags, model.beta_disk && can_have_beta_disk(), beta_disk_click }, &x, &y);

    y += get_row_height();
    for (int i = 0; i < get_page_count(); i++)
    {
        render_rom(window, i, left_x, y);
        y += get_row_height();
    }

    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - BUTTON_WIDTH * 2.0f;
    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    const uint16_t save_flags = (uint16_t)(UI_BUTTON_TEXT_CENTER | (has_name() ? 0 : UI_BUTTON_DISABLED));
    UI_button_render(window, &(UI_Button){ "Save", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, save_flags, button_save_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Cancel", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_cancel_click }, &x, &y);
}

UI_Window UI_window_edit_model =
{
    NULL, 0.0f, 0.0f, WINDOW_WIDTH, 0.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render,
    .on_accept = button_save_click
};

void UI_window_edit_model_open(int custom_model, Model_Id new_base_id, void(*on_saved)(int custom_model))
{
    const bool is_new = custom_model == SETTINGS_NO_CUSTOM_MODEL;

    model_index = custom_model;
    saved_callback = on_saved;
    model = is_new ? (Settings_CustomModel){ .name = SETTINGS_DEFAULT_CUSTOM_MODEL_NAME, .base_id = new_base_id } : Settings_current.hardware.custom_models[custom_model];

    base_choice = 0;
    while (base_choice < MODEL_COUNT - 1 && Model_models[base_choice]->id != model.base_id)
    {
        base_choice++;
    }

    if (is_new)
    {
        change_base(base_choice); // Its AY and Beta Disk
    }
    update_height();

    UI_window_edit_model.title = is_new ? "New model" : "Edit model";
    UI_window_edit_model.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    UI_window_open(&UI_window_edit_model);

    // The name of a new model can be typed at once, over the default one. The caret and the undo are of the previous model
    edit_name.caret_position = -1;
    edit_name.has_undo = false;
    UI_active_editor = is_new ? &edit_name : NULL;
}
