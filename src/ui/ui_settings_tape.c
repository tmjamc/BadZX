#include "ui_settings_tape.h"

#include <stdbool.h>
#include <stddef.h>
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_tape_options.h"
#include "ui_window_tape_manager.h"
#include "settings.h"
#include "tape_player.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define PAGE_WIDTH  300.0f
#define PAGE_HEIGHT 240.0f

static UI_TapeOptions options;
static UI_List speed_list = { .width = PAGE_WIDTH };

static void load(void)
{
    options = UI_tape_options_get_current();
}

static void set_defaults(void)
{
    // As their controls, these can't change while the tape plays
    if (!Tape_player_is_playing)
    {
        options.auto_play = SETTINGS_DEFAULT_TAPE_AUTO_START_STOP;
        UI_tape_options_set_speed(&options, SETTINGS_DEFAULT_TAPE_INSTANT_LOADING ? UI_TAPE_SPEED_FASTEST : SETTINGS_DEFAULT_TAPE_FAST_LOADING ? UI_TAPE_SPEED_FAST : UI_TAPE_SPEED_NORMAL);
    }

    options.fast_loading_mute = SETTINGS_DEFAULT_TAPE_FAST_LOADING_MUTE;
    options.expand_blocks = SETTINGS_DEFAULT_TAPE_EXPAND_BLOCKS;
}

static void apply(void)
{
    const bool blocks_changed = options.expand_blocks != Settings_current.devices.tape_expand_blocks;

    UI_tape_options_apply(&options);

    if (blocks_changed)
    {
        UI_window_tape_manager_update_blocks();
    }
}

static void auto_play_click(void)
{
    UI_tape_options_toggle_auto_play(&options);
}

static void speed_list_click(void)
{
    UI_tape_options_set_speed(&options, speed_list.selected_index);
}

static void fast_loading_mute_click(void)
{
    options.fast_loading_mute = !options.fast_loading_mute;
}

static void expand_blocks_click(void)
{
    options.expand_blocks = !options.expand_blocks;
}

static void render(const UI_Window* window, float x, float y)
{
    const float left_x = x;

    UI_tape_options_render_auto_play(window, &options, auto_play_click, &x, &y);

    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_tape_options_render_speed(window, &options, &speed_list, speed_list_click, &x, &y);

    x = left_x;
    y += UI_theme_current->CONTROLS_MARGIN;
    UI_tape_options_render_fast_loading_mute(window, &options, fast_loading_mute_click, &x, &y);

    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_tape_options_render_expand_blocks(window, &options, expand_blocks_click, &x, &y);

    if (Tape_player_is_playing)
    {
        y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
        UI_text_render("Stop the tape to change Auto play or the speed.", left_x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    }
}

UI_SettingsPage UI_settings_tape =
{
    UI_TEXT_ICON_TAPE " Tape", PAGE_WIDTH, PAGE_HEIGHT, load, NULL, render, NULL, set_defaults, apply
};
