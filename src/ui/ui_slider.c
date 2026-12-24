#include "ui_slider.h"

#include <math.h>
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_rect.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static UI_Slider* dragging_slider = NULL;
static bool drag_started = false;
static int last_mouse_x;
static float dragging_offset_x;

static void slider_click(void)
{
    dragging_slider = (UI_Slider*)UI_hover_sender;
    drag_started = true;
    last_mouse_x = UI_mouse_x;
}

static float clamp_value(const UI_Slider* slider, float value)
{
    return fminf(fmaxf(value, slider->min_value), slider->max_value);
}

static float get_thumb_position(const UI_Slider* slider)
{
    const float range = slider->max_value - slider->min_value;
    return range > 0.0f ? (slider->value - slider->min_value) * (slider->width - UI_theme_current->SLIDER_THUMB_WIDTH) / range : 0.0f;
}

static void set_value_from_mouse(UI_Slider* slider, float x, int mouse_x)
{
    const float track_size = slider->width - UI_theme_current->SLIDER_THUMB_WIDTH;
    if (track_size > 0.0f)
    {
        slider->value = clamp_value(slider, slider->min_value + ((float)mouse_x - dragging_offset_x - x) * (slider->max_value - slider->min_value) / track_size);
    }
}

static void update_dragging(UI_Slider* slider, float x)
{
    if (dragging_slider != slider)
    {
        return;
    }

    // The click is handled even if the button is already released, so a quick tap isn't lost.
    if (drag_started)
    {
        drag_started = false;

        // Clicking on the thumb keeps it in place, clicking on the track centers the thumb on the mouse.
        dragging_offset_x = (float)last_mouse_x - x - get_thumb_position(slider);
        if (dragging_offset_x < 0.0f || dragging_offset_x > UI_theme_current->SLIDER_THUMB_WIDTH)
        {
            dragging_offset_x = UI_theme_current->SLIDER_THUMB_WIDTH / 2.0f;
            set_value_from_mouse(slider, x, last_mouse_x);
        }
    }

    if (!UI_mouse_button_pressed[0])
    {
        dragging_slider = NULL;
        return;
    }

    if (UI_mouse_x != last_mouse_x)
    {
        set_value_from_mouse(slider, x, UI_mouse_x);
        last_mouse_x = UI_mouse_x;
    }
}

bool UI_slider_render(const UI_Window* parent_window, UI_Slider* slider, float* x, float* y)
{
    if (slider->flags & UI_SLIDER_DISABLED)
    {
        if (dragging_slider == slider)
        {
            dragging_slider = NULL;
        }

        UI_rect_render(*x, *y + roundf((slider->height - UI_theme_current->SLIDER_TRACK_HEIGHT) / 2.0f), slider->width, UI_theme_current->SLIDER_TRACK_HEIGHT, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, 0.0f, UI_theme_current->CONTROLS_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);
        *x += slider->width;
        return false;
    }

    slider->value = clamp_value(slider, slider->value);
    update_dragging(slider, *x);

    const bool hover = parent_window == UI_window_under_mouse && UI_mouse_x >= *x && UI_mouse_x <= *x + slider->width && UI_mouse_y >= *y && UI_mouse_y <= *y + slider->height;

    const float thumb_x = *x + roundf(get_thumb_position(slider));
    const float thumb_y = *y + roundf((slider->height - UI_theme_current->SLIDER_THUMB_HEIGHT) / 2.0f);
    const bool hover_thumb = hover && UI_mouse_x >= thumb_x && UI_mouse_x <= thumb_x + UI_theme_current->SLIDER_THUMB_WIDTH && UI_mouse_y >= thumb_y && UI_mouse_y <= thumb_y + UI_theme_current->SLIDER_THUMB_HEIGHT;

    UI_rect_render(*x, *y + roundf((slider->height - UI_theme_current->SLIDER_TRACK_HEIGHT) / 2.0f), slider->width, UI_theme_current->SLIDER_TRACK_HEIGHT, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, 0.0f, UI_theme_current->CONTROLS_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);
    UI_rect_render(thumb_x, thumb_y, UI_theme_current->SLIDER_THUMB_WIDTH, UI_theme_current->SLIDER_THUMB_HEIGHT, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, 0.0f, (hover_thumb || dragging_slider == slider) ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);

    *x += slider->width;

    if (hover)
    {
        UI_set_hover(slider, slider_click);
    }

    return hover;
}
