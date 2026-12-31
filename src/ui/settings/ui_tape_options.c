#include "ui_tape_options.h"

#include <stdint.h>
#include "ui_theme.h"
#include "ui_main.h"
#include "ui_check.h"
#include "settings.h"
#include "tape_player.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static const char* const speed_options[UI_TAPE_SPEED_COUNT] = { "Normal" , "Fast", "Fastest" };
static const char* const speed_tooltips[UI_TAPE_SPEED_COUNT] =
{
    "The tape loads at its real speed.",
    "The emulation runs as fast as it can while the tape loads.",
    "Same as fast, plus the blocks read by the ROM load instantly.\nUseful for some demos."
};

UI_TapeOptions UI_tape_options_get_current(void)
{
    const int fast_speed = Settings_current.devices.tape_fast_loading ? UI_TAPE_SPEED_FAST : UI_TAPE_SPEED_NORMAL;

    return (UI_TapeOptions)
    {
        .speed = Settings_current.devices.tape_instant_loading ? UI_TAPE_SPEED_FASTEST : fast_speed,
        .auto_play = Settings_current.devices.tape_auto_start_stop,
        .fast_loading_mute = Settings_current.devices.tape_fast_loading_mute,
        .expand_blocks = Settings_current.devices.tape_expand_blocks
    };
}

void UI_tape_options_apply(const UI_TapeOptions* options)
{
    Settings_current.devices.tape_instant_loading = options->speed == UI_TAPE_SPEED_FASTEST;
    Settings_current.devices.tape_fast_loading = options->speed >= UI_TAPE_SPEED_FAST;
    Settings_current.devices.tape_auto_start_stop = options->auto_play;
    Settings_current.devices.tape_fast_loading_mute = options->fast_loading_mute;
    Settings_current.devices.tape_expand_blocks = options->expand_blocks;
}

void UI_tape_options_set_speed(UI_TapeOptions* options, int speed)
{
    options->speed = speed;
    if (speed == UI_TAPE_SPEED_FASTEST)
    {
        options->auto_play = true;
    }
}

void UI_tape_options_toggle_auto_play(UI_TapeOptions* options)
{
    if (options->auto_play && options->speed == UI_TAPE_SPEED_FASTEST)
    {
        options->speed = UI_TAPE_SPEED_FAST;
    }
    options->auto_play = !options->auto_play;
}

void UI_tape_options_render_auto_play(const UI_Window* window, const UI_TapeOptions* options, void(*click)(void), float* x, float* y)
{
    const uint16_t flags = (Tape_player_is_playing || options->speed == UI_TAPE_SPEED_FASTEST) ? UI_CHECK_DISABLED : 0;
    UI_check_render(window, &(UI_Check){ "Auto play", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, flags, options->auto_play, click }, x, y);
}

void UI_tape_options_render_speed(const UI_Window* window, const UI_TapeOptions* options, UI_List* list, void(*click)(void), float* x, float* y)
{
    list->title = "Loading speed";
    list->flags = (uint16_t)(UI_LIST_AUTO_HEIGHT | UI_LIST_SHOW_SELECTION | (Tape_player_is_playing ? UI_LIST_DISABLED : 0));
    list->count = UI_TAPE_SPEED_COUNT;
    list->options = speed_options;
    list->tooltips = speed_tooltips;
    list->selected_index = options->speed;
    list->click = click;
    UI_list_render(window, list, x, y);
}

void UI_tape_options_render_fast_loading_mute(const UI_Window* window, const UI_TapeOptions* options, void(*click)(void), float* x, float* y)
{
    const uint16_t flags = options->speed == UI_TAPE_SPEED_NORMAL ? UI_CHECK_DISABLED : 0;
    if (UI_check_render(window, &(UI_Check){ "Mute while loading fast", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, flags, options->fast_loading_mute, click }, x, y))
    {
        UI_set_tooltip("Without the sound the tape loads faster");
    }
}

void UI_tape_options_render_expand_blocks(const UI_Window* window, const UI_TapeOptions* options, void(*click)(void), float* x, float* y)
{
    UI_check_render(window, &(UI_Check){ "Expand blocks", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, options->expand_blocks, click }, x, y);
}
