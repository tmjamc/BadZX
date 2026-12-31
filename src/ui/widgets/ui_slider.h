#ifndef UI_SLIDER_H
#define UI_SLIDER_H

#include <stdbool.h>
#include <stdint.h>
#include "ui_window.h"

#define UI_SLIDER_DISABLED 0x0001    // Drawn without its thumb, and doesn't change its value

// The slider must be static (not a compound literal): it is referenced between frames while it's dragged.
typedef struct
{
    float width;
    float height;
    float min_value;
    float max_value;
    float value;
    uint16_t flags;
} UI_Slider;

bool UI_slider_render(const UI_Window* parent_window, UI_Slider* slider, float* x, float* y);

#endif
