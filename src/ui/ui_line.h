#ifndef UI_LINE_H
#define UI_LINE_H

void UI_line_init(void);
void UI_line_clean_up(void);
void UI_line_render(float x1, float y1, float x2, float y2, const float* color_rgba);

// Renders line_count lines of the same color in one draw call. Each line is 4 floats: x1, y1, x2, y2.
void UI_line_render_batch(const float* lines, int line_count, const float* color_rgba);

#endif
