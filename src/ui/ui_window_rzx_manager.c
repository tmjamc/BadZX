#include "ui_window_rzx_manager.h"

#include <stdio.h>
#include "settings.h"
#include "main.h"
#include "models.h"
#include "rzx.h"
#include "ui_actions.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_button.h"
#include "ui_window_open_file.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define WINDOW_HEIGHT     141.0f // Fits the contents: only the width can be changed
#define FRAMES_PER_SECOND 50

static void on_close(void)
{
    UI_window_save_layout(&UI_window_rzx_manager, &Settings_current.windows.rzx_manager);
}

static void button_open_click(void)
{
    UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, UI_FILE_FILTER_RZX, Main_play_rzx);
}

static void render_state(float x, float y)
{
    char state[64] = "Stopped";

    if (Rzx_playing)
    {
        const uint32_t played = Rzx_frames_played / FRAMES_PER_SECOND;
        const uint32_t total = Rzx_frames_total / FRAMES_PER_SECOND;
        snprintf(state, sizeof(state), "Playing %u:%02u / %u:%02u", played / 60, played % 60, total / 60, total % 60);
    }
    else if (Rzx_recording)
    {
        const uint32_t recorded = Rzx_frames_recorded / FRAMES_PER_SECOND;
        snprintf(state, sizeof(state), "Recording %u:%02u", recorded / 60, recorded % 60);
    }
    else if (Rzx_record_unsaved)
    {
        snprintf(state, sizeof(state), UI_TEXT_ICON_WARNING " Recording not saved");
    }

    UI_text_render(state, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    UI_text_render_trim(Main_rzx_name[0] ? Main_rzx_name : "(No recording)", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR, window->width - 2.0f * UI_theme_current->WINDOW_CLIENT_PADDING);
    y += UI_text_line_height();

    render_state(x, y);
    y += UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN;

    const bool active = Rzx_playing || Rzx_recording;
    const bool can_record = Model_current->id != MODEL_INVES_SPECTRUM_PLUS_ID;

    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_FOLDER_OPEN, .flags = (uint16_t)(UI_SMALL_BUTTON | (Rzx_recording ? UI_BUTTON_DISABLED : 0)), .click = button_open_click }, "Play a recording", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (!can_record && UI_is_mouse_over(window, x, y, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE))
    {
        UI_set_tooltip("The Inves Spectrum+ can't be recorded");
    }
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_RECORD, .flags = (uint16_t)(UI_SMALL_BUTTON | (active || !can_record ? UI_BUTTON_DISABLED : 0)), .click = UI_action_record_rzx }, "Record", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_STOP, .flags = (uint16_t)(UI_SMALL_BUTTON | (active ? 0 : UI_BUTTON_DISABLED)), .click = UI_action_stop_rzx }, Rzx_recording ? "Stop and save the recording" : "Stop", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = Main_paused ? UI_TEXT_ICON_PLAY : UI_TEXT_ICON_PAUSE, .flags = UI_SMALL_BUTTON, .click = UI_action_pause_resume }, "Pause / Resume", &x, &y);

    // Only while the last recording could not be written
    if (Rzx_record_unsaved)
    {
        x += UI_theme_current->TOOL_BUTTON_MARGIN;
        UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_MEMORY, .flags = UI_SMALL_BUTTON, .click = UI_action_save_rzx }, "Save the recording", &x, &y);
    }
}

UI_Window UI_window_rzx_manager =
{
    "RZX Recording manager", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    360.0f, WINDOW_HEIGHT, 800.0f, WINDOW_HEIGHT
};

void UI_window_rzx_manager_open(void)
{
    if (!UI_window_restore_layout(&UI_window_rzx_manager, &Settings_current.windows.rzx_manager))
    {
        UI_window_rzx_manager.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    }

    UI_window_open(&UI_window_rzx_manager);
}
