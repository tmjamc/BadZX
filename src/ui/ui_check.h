#ifndef UI_CHECK_H
#define UI_CHECK_H

#include <stdint.h>
#include <stdbool.h>
#include "ui_window.h"

#define UI_CHECK_ALIGN_RIGHT 0x0001
#define UI_CHECK_DISABLED    0x0002

typedef struct
{
    char* text;
    float width;
    float height;
    uint16_t flags;
    bool checked;
    void(*click)(void);
} UI_Check;

bool UI_check_render(const UI_Window* parent_window, UI_Check* check, float* x, float* y);

#endif
