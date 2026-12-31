#ifndef UI_BUTTON_H
#define UI_BUTTON_H

#include <stdint.h>
#include <stdbool.h>
#include "ui_window.h"

#define UI_TOOL_BUTTON        0x0001
#define UI_BUTTON_TEXT_CENTER 0x0002
#define UI_BUTTON_TRANSPARENT 0x0004
#define UI_BUTTON_DISABLED    0x0008
#define UI_SMALL_BUTTON       0x0010
#define UI_BUTTON_INVISIBLE   0x0020
#define UI_BUTTON_NO_FOCUS    0x0040

typedef struct
{
    const char* text;
    float width;
    float height;
    uint16_t flags;
    void(*click)(void);
} UI_Button;

bool UI_button_render(const UI_Window* parent_window, UI_Button* button, float* x, float* y);
// Buttons from left to right, with the usual height and margin between them, and their texts centered
void UI_button_row_render(const UI_Window* parent_window, UI_Button* buttons, int count, float x, float y);
// The same at the bottom right corner of the window, for OK, Cancel...
void UI_button_row_render_right(const UI_Window* parent_window, UI_Button* buttons, int count);
bool UI_tool_button_render(const UI_Window* parent_window, UI_Button* button, const char* tooltip, float* x, float* y);

#endif
