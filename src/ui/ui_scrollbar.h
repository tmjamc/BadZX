#ifndef UI_SCROLLBAR_H
#define UI_SCROLLBAR_H

#include <stdint.h>
#include <stdbool.h>
#include "ui_window.h"

typedef struct
{
    float x;
    float y;
    uint8_t orientation;
    float thumb_size;
    float thumb_position;
    float track_size;
    float client_size;
    float client_position;
    float parent_size;
    bool clicked;
} UI_Scrollbar;

extern UI_Scrollbar* UI_dragging_scrollbar;
extern UI_Scrollbar* UI_hover_scrollbar;

bool UI_scrollbar_update(UI_Scrollbar* scrollbar);
void UI_scrollbar_render(const UI_Window* parent_window, UI_Scrollbar* scrollbar);
void UI_scrollbar_scroll(UI_Scrollbar* scrollbar, int16_t delta);
void UI_scrollbar_clear_hover(void);

#endif
