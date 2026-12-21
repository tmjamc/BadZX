#ifndef UI_SLIDER_H
#define UI_SLIDER_H

#include <stdbool.h>
#include "ui_window.h"

typedef struct
{
    float x;
    float y;
    float width;
    float height;
    float thumb_width;
    float thumb_position;
    float value;
    float min_value;
    float max_value;
    bool clicked;
} UI_Slider;

extern UI_Slider* UI_dragging_slider;
extern UI_Slider* UI_hover_slider;

bool UI_slider_update(UI_Slider* slider);
void UI_slider_render(const UI_Window* parent_window, UI_Slider* slider);
void UI_slider_clear_hover(void);

#endif
