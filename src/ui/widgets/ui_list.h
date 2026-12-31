#ifndef UI_LIST_H
#define UI_LIST_H

#include <stdint.h>
#include <stdbool.h>
#include "ui_window.h"

#define UI_LIST_AUTO_HEIGHT    0x0001
#define UI_LIST_DISABLED       0x0002
#define UI_LIST_SHOW_SELECTION 0x0004
#define UI_LIST_KEYS_ONLY_MARK 0x0008 // The arrows only mark a row, and SPACE or RETURN click it

typedef struct
{
    const char* title;
    float width;
    float height;
    uint16_t flags;
    int count;
    const char* const* options;
    const char* const* tooltips; // One per option, or NULL
    int selected_index;
    void(*click)(void);
    int hover_index;
} UI_List;

bool UI_list_render(const UI_Window* parent_window, UI_List* list, float* x, float* y);

#endif
