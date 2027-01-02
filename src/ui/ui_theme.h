#ifndef UI_THEME_H
#define UI_THEME_H

#define UI_THEME_COLOR_SPECTRUM_RED           (float[]){0.81f, 0.00f, 0.00f, 1.00f}
#define UI_THEME_COLOR_SPECTRUM_YELLOW        (float[]){0.81f, 0.81f, 0.08f, 1.00f}
#define UI_THEME_COLOR_SPECTRUM_GREEN         (float[]){0.00f, 0.81f, 0.08f, 1.00f}
#define UI_THEME_COLOR_SPECTRUM_CYAN          (float[]){0.00f, 0.81f, 0.81f, 1.00f}
#define UI_THEME_COLOR_WHITE                  (float[]){1.00f, 1.00f, 1.00f, 1.00f}
#define UI_THEME_COLOR_BLACK                  (float[]){0.00f, 0.00f, 0.00f, 1.00f}
#define UI_THEME_COLOR_ORANGE                 (float[]){0.90f, 0.70f, 0.00f, 1.00f}
#define UI_THEME_COLOR_DARK_ORANGE            (float[]){1.00f, 0.55f, 0.10f, 1.00f}
#define UI_THEME_COLOR_TRANSPARENT            (float[]){0.00f, 0.00f, 0.00f, 0.00f}

typedef struct
{
    const float* UI_BACKGROUND_COLOR;
    const float* WINDOW_BACKGROUND_COLOR;
    const float* WINDOW_TITLE_BAR_BACKGROUND_COLOR;
    const float* WINDOW_TITLE_BAR_TEXT_COLOR;
    const float  WINDOW_TITLE_BAR_HEIGHT;
    const float* WINDOW_BORDER_COLOR;
    const float  WINDOW_BORDER_WIDTH;
    const float  WINDOW_ROUND_CORNER_SIZE;
    const float  WINDOW_CLIENT_PADDING;
    const float  WINDOW_MIN_VISIBLE_PIXELS;
    const float  CONTROLS_MARGIN;
    const float* CONTROLS_DIM_TEXT_COLOR;
    const float* CONTROLS_TEXT_COLOR;
    const float* CONTROLS_HOVER_TEXT_COLOR;
    const float* CONTROLS_BACKGROUND_COLOR;
    const float* CONTROLS_HOVER_BACKGROUND_COLOR;
    const float* CONTROLS_BORDER_COLOR;
    const float  CONTROLS_BORDER_WIDTH;
    const float  CONTROLS_ROUND_CORNER_SIZE;
    const float  BUTTON_LEFT_PADDING;
    const float  BUTTON_TOP_PADDING;
    const float  BUTTON_HEIGHT;
    const float  TOOL_BUTTON_MARGIN;
    const float  TOOL_BUTTON_LEFT_PADDING;
    const float  TOOL_BUTTON_TOP_PADDING;
    const float  TOOL_BUTTON_SIZE;
    const float* TOOL_BUTTON_TEXT_COLOR;
    const float* TOOL_BUTTON_HOVER_BACKGROUND_COLOR;
    const float* TOOL_BUTTON_HOVER_TEXT_COLOR;
    const float* LIST_BACKGROUND_COLOR;
    const float* LIST_SELECTED_MARK_COLOR;
    const float  LIST_SELECTED_MARK_LEFT_MARGIN;
    const float  LIST_ROW_HEIGHT;
    const float  LIST_ROW_LEFT_PADDING;
    const float  LIST_ROW_TOP_PADDING;
    const float* LIST_ROW_HOVER_BACKGROUND_COLOR;
    const float* LIST_ROW_HOVER_TEXT_COLOR;
    const float* TOOLTIP_BORDER_COLOR;
    const float  TOOLTIP_BORDER_WIDTH;
    const float  TOOLTIP_ROUND_CORNER_SIZE;
    const float* TOOLTIP_BACKGROUND_COLOR;
    const float* TOOLTIP_TEXT_COLOR;
    const float  SCROLLBAR_WIDTH;
    const float  SCROLLBAR_MIN_THUMB_SIZE;
    const float* SCROLLBAR_COLOR;
    const float* SCROLLBAR_HOVER_COLOR;
    const float  SLIDER_TRACK_HEIGHT;
    const float  SLIDER_THUMB_WIDTH;
    const float  SLIDER_THUMB_HEIGHT;
    const float* TABLE_ROW_SELECTED_BACKGROUND_COLOR;
    const float* TABLE_ROW_SELECTED_TEXT_COLOR;
    const float* PROGRESS_BAR_COLOR;
    const float* EDIT_CARET_COLOR;
    const float* EDIT_SELECTION_BACKGROUND_COLOR;
    const float* FOCUS_BORDER_COLOR;
    const float  FOCUS_BORDER_WIDTH;
    const float* CHART_BACKGROUND_COLOR;
    const float* CHART_LINE_COLOR;
} UI_Theme;

extern const UI_Theme* UI_theme_current;
extern float UI_theme_alpha;

void UI_theme_set_alpha(float alpha);

#endif
