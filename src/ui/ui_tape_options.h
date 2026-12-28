#ifndef UI_TAPE_OPTIONS_H
#define UI_TAPE_OPTIONS_H

#include <stdbool.h>
#include "ui_window.h"
#include "ui_list.h"

enum
{
    UI_TAPE_SPEED_NORMAL  = 0,
    UI_TAPE_SPEED_FAST    = 1,
    UI_TAPE_SPEED_FASTEST = 2,
    UI_TAPE_SPEED_COUNT
};

// The options of the tape manager and of the tape page of the settings. The manager changes them at once, and the page with OK
typedef struct
{
    int speed;
    bool auto_play;
    bool fast_loading_mute;
    bool expand_blocks;
} UI_TapeOptions;

UI_TapeOptions UI_tape_options_get_current(void);
void UI_tape_options_apply(const UI_TapeOptions* options);

// Auto play is always on at the fastest speed, so changing one can change the other
void UI_tape_options_set_speed(UI_TapeOptions* options, int speed);
void UI_tape_options_toggle_auto_play(UI_TapeOptions* options);

// The controls. Auto play and the speed are disabled while the tape plays
void UI_tape_options_render_auto_play(const UI_Window* window, const UI_TapeOptions* options, void(*click)(void), float* x, float* y);
void UI_tape_options_render_speed(const UI_Window* window, const UI_TapeOptions* options, UI_List* list, void(*click)(void), float* x, float* y); // The list only needs its width
void UI_tape_options_render_fast_loading_mute(const UI_Window* window, const UI_TapeOptions* options, void(*click)(void), float* x, float* y);
void UI_tape_options_render_expand_blocks(const UI_Window* window, const UI_TapeOptions* options, void(*click)(void), float* x, float* y);

#endif
