#ifndef UI_DROPDOWN_H
#define UI_DROPDOWN_H

#include <stdint.h>
#include <stdbool.h>
#include "ui_window.h"

#define UI_DROPDOWN_DISABLED   0x0001

// A box with the selected option, that opens a list with all of them
typedef struct
{
    float width;
    uint16_t flags;
    int count;
    int selected_index;
    const char*(*get_option)(int index);
    void(*select)(int index);
} UI_Dropdown;

// Advances x past the box. Returns true if the mouse is over it.
bool UI_dropdown_render(const UI_Window* parent_window, const UI_Dropdown* dropdown, float* x, float* y);

#endif
