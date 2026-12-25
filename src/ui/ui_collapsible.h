#ifndef UI_COLLAPSIBLE_H
#define UI_COLLAPSIBLE_H

#include <stdbool.h>
#include "ui_window.h"

typedef struct
{
    const char* title;
    float width;
    float content_height; // Height of the content, without the padding around it
    bool expanded;
    // Called while expanded, with the top left corner and the width of the content
    void(*render_content)(const UI_Window* parent_window, float x, float y, float width);
    void(*expanded_changed)(void);

} UI_Collapsible;

bool UI_collapsible_render(const UI_Window* parent_window, UI_Collapsible* collapsible, float* x, float* y);

#endif
