#include "ui_theme.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static const UI_Theme UI_THEME_DARK =
{
    .UI_BACKGROUND_COLOR                 = (float[]){0.20f, 0.22f, 0.28f, 1.00f},
    .WINDOW_BACKGROUND_COLOR             = (float[]){0.12f, 0.13f, 0.15f, 1.00f},
    .WINDOW_TITLE_BAR_BACKGROUND_COLOR   = (float[]){0.30f, 0.33f, 0.42f, 1.00f},
    .WINDOW_TITLE_BAR_TEXT_COLOR         = (float[]){0.90f, 0.93f, 0.95f, 1.00f},
    .WINDOW_TITLE_BAR_HEIGHT             = 29.0f,
    .WINDOW_BORDER_COLOR                 = (float[]){0.30f, 0.33f, 0.42f, 1.00f},
    .WINDOW_BORDER_WIDTH                 = 0.0f,
    .WINDOW_ROUND_CORNER_SIZE            = 10.0f,
    .WINDOW_CLIENT_PADDING               = 16.0f,
    .WINDOW_MIN_VISIBLE_PIXELS           = 32.0f,
    .CONTROLS_MARGIN                     = 8.0f,
    .CONTROLS_DIM_TEXT_COLOR             = (float[]){0.40f, 0.45f, 0.50f, 1.00f},
    .CONTROLS_TEXT_COLOR                 = (float[]){0.60f, 0.65f, 0.70f, 1.00f},
    .CONTROLS_HOVER_TEXT_COLOR           = (float[]){0.90f, 0.93f, 0.95f, 1.00f},
    .CONTROLS_BACKGROUND_COLOR           = (float[]){0.20f, 0.22f, 0.28f, 1.00f},
    .CONTROLS_HOVER_BACKGROUND_COLOR     = (float[]){0.28f, 0.32f, 0.42f, 1.00f},
    .CONTROLS_BORDER_COLOR               = (float[]){0.20f, 0.22f, 0.28f, 1.00f},
    .CONTROLS_BORDER_WIDTH               = 1.0f,
    .CONTROLS_ROUND_CORNER_SIZE          = 4.0f,
    .BUTTON_LEFT_PADDING                 = 6.0f,
    .BUTTON_TOP_PADDING                  = 2.0f,
    .BUTTON_HEIGHT                       = 28.0f,
    .TOOL_BUTTON_MARGIN                  = 4.0f,
    .TOOL_BUTTON_SIZE                    = 24.0f,
    .TOOL_BUTTON_LEFT_PADDING            = 4.0f,
    .TOOL_BUTTON_TOP_PADDING             = 0.0f,
    .TOOL_BUTTON_TEXT_COLOR              = (float[]){0.60f, 0.65f, 0.70f, 1.00f},
    .TOOL_BUTTON_HOVER_BACKGROUND_COLOR  = (float[]){0.20f, 0.22f, 0.28f, 1.00f},
    .TOOL_BUTTON_HOVER_TEXT_COLOR        = (float[]){0.90f, 0.93f, 0.95f, 1.00f},
    .LIST_BACKGROUND_COLOR               = (float[]){0.00f, 0.00f, 0.00f, 0.00f},
    .LIST_SELECTED_MARK_COLOR            = (float[]){0.30f, 0.76f, 1.00f, 1.00f},
    .LIST_SELECTED_MARK_LEFT_MARGIN      = 5.0f,
    .LIST_ROW_HEIGHT                     = 28.0f,
    .LIST_ROW_LEFT_PADDING               = 8.0f,
    .LIST_ROW_TOP_PADDING                = 2.0f,
    .LIST_ROW_HOVER_BACKGROUND_COLOR     = (float[]){0.28f, 0.32f, 0.42f, 0.15f},
    .LIST_ROW_HOVER_TEXT_COLOR           = (float[]){0.90f, 0.93f, 0.95f, 1.00f},
    .TOOLTIP_BORDER_COLOR                = (float[]){0.30f, 0.33f, 0.42f, 1.00f},
    .TOOLTIP_BORDER_WIDTH                = 0.0f,
    .TOOLTIP_ROUND_CORNER_SIZE           = 4.0f,
    .TOOLTIP_BACKGROUND_COLOR            = (float[]){0.30f, 0.33f, 0.42f, 1.00f},
    .TOOLTIP_TEXT_COLOR                  = (float[]){0.90f, 0.93f, 0.95f, 1.00f},
    .SCROLLBAR_WIDTH                     = 6.0f,
    .SCROLLBAR_MIN_THUMB_SIZE            = 16.0f,
    .SCROLLBAR_COLOR                     = (float[]){0.80f, 0.85f, 1.00f, 0.15f},
    .SCROLLBAR_HOVER_COLOR               = (float[]){0.80f, 0.85f, 1.00f, 0.20f},
    .SLIDER_TRACK_HEIGHT                 = 4.0f,
    .SLIDER_THUMB_WIDTH                  = 10.0f,
    .SLIDER_THUMB_HEIGHT                 = 18.0f,
    .TABLE_ROW_SELECTED_BACKGROUND_COLOR = (float[]){0.28f, 0.32f, 0.42f, 1.00f},
    .TABLE_ROW_SELECTED_TEXT_COLOR       = (float[]){0.90f, 0.93f, 0.95f, 1.00f},
    .PROGRESS_BAR_COLOR                  = (float[]){0.28f, 0.32f, 0.42f, 1.00f},
    .EDIT_CARET_COLOR                    = (float[]){0.90f, 0.93f, 0.95f, 1.00f},
    .EDIT_SELECTION_BACKGROUND_COLOR     = (float[]){0.28f, 0.32f, 0.42f, 1.00f},
    .FOCUS_BORDER_COLOR                  = (float[]){0.30f, 0.76f, 1.00f, 1.00f},
    .FOCUS_BORDER_WIDTH                  = 1.0f,
    .CHART_BACKGROUND_COLOR              = (float[]){0.14f, 0.15f, 0.20f, 1.00f},
    .CHART_LINE_COLOR                    = (float[]){0.30f, 0.76f, 1.00f, 1.00f}
};

const UI_Theme* UI_theme_current = &UI_THEME_DARK;

float UI_theme_alpha = 1.0f;

void UI_theme_set_alpha(float alpha)
{
    UI_theme_alpha = alpha;
}
