#ifndef UI_LINE_H
#define UI_LINE_H

void UI_line_init(void);
void UI_line_clean_up(void);
void UI_line_render(float x1, float y1, float x2, float y2, const float* color_rgba);

#endif
