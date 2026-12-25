#include "ui_window_select_model.h"

#include "ui_main.h"
#include "ui_button.h"
#include "ui_theme.h"
#include "ui_list.h"
#include "ui_actions.h"
#include "models.h"
#include "main.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static const char* model_names[MODEL_COUNT];

static UI_List model_list =
{
    NULL, 248.0f, 0.0f, UI_LIST_AUTO_HEIGHT | UI_LIST_SHOW_SELECTION,
    MODEL_COUNT, model_names,
    .active = true
};

static void change_model(void)
{
    Model_set(Model_models[model_list.selected_index]->id);
    Main_reset();
}

static void button_ok_click(void)
{
    UI_window_close(&UI_window_select_model, true);

    const bool inves = Model_models[model_list.selected_index]->id == MODEL_INVES_SPECTRUM_PLUS_ID;
    UI_action_ask_recording("Select model", inves ? UI_RECORDING_ENDS_INVES : NULL, change_model);
}

static void button_cancel_click(void)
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

    UI_list_render(window, &model_list, &x, &y);

    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - 160.0f;
    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){ "Reset", 80.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_ok_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Cancel", 80.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_cancel_click }, &x, &y);
}

UI_Window UI_window_select_model =
{
    "Select model", 0.0f, 0.0f, 280.0f, 330.0f,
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

    for (int i = 0; i < model_list.count; i++)
    {
        model_names[i] = Model_models[i]->name;
        if (Model_models[i]->id == Model_current->id)
        {
            model_list.selected_index = i;
        }
    }

    UI_window_select_model.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;

    UI_window_open(&UI_window_select_model);
}
