#ifndef UI_RECT_H
#define UI_RECT_H

#include <stdbool.h>

#define UI_PROGRESS_BAR_HEIGHT 6.0f

void UI_rect_init(void);
void UI_rect_clean_up(void);
void UI_rect_render(float x, float y, float width, float height, float corner_radius, float title_bar_height, float border_width, const float background_rgba[4], const float title_bar_background_rgba[4], const float border_rgba[4], bool drop_shadow);
void UI_rect_fill(float x, float y, float width, float height, float corner_radius, const float rgba[4]);
void UI_rect_render_box(float x, float y, float width, float height);
// A progress bar, filled from the left. progress goes from 0 to 1
void UI_rect_render_progress(float x, float y, float width, float progress);
void UI_rect_darken_screen(float darken_amount);

#endif
