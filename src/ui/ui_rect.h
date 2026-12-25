#ifndef UI_RECT_H
#define UI_RECT_H

#include <stdbool.h>

void UI_rect_init(void);
void UI_rect_clean_up(void);
void UI_rect_render(float x, float y, float width, float height, float corner_radius, float title_bar_height, float border_width, const float background_rgba[4], const float title_bar_background_rgba[4], const float border_rgba[4], bool drop_shadow);
void UI_rect_fill(float x, float y, float width, float height, float corner_radius, const float rgba[4]);
void UI_rect_darken_screen(float darken_amount);

#endif
