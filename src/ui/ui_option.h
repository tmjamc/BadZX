#ifndef UI_OPTION_H
#define UI_OPTION_H

#include <stdint.h>
#include <stdbool.h>
#include "ui_window.h"

#define UI_OPTION_DISABLED 0x0001

// A value between a left and a right arrow, which call dec and inc. The text is centered in text_width.
typedef struct
{
    const char* text;
    float text_width;
    uint16_t flags;
    void(*dec)(void);
    void(*inc)(void);
} UI_Option;

// Advances x past the right arrow. Returns true if the mouse is over one of the arrows.
bool UI_option_render(const UI_Window* parent_window, UI_Option* option, float* x, float* y);

#endif
