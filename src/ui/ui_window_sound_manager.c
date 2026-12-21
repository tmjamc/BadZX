#include "ui_window_sound_manager.h"

#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include "settings.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_list.h"
#include "ui_text.h"
#include "ui_slider.h"
#include "ui_button.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define LABEL_WIDTH        90.0f
#define VOLUME_VALUE_WIDTH 48.0f

static UI_Slider beeper_slider = { 0.0f, 0.0f, 0.0f, 100.0f, 0.0f };
static UI_Slider ay_slider = { 0.0f, 0.0f, 0.0f, 100.0f, 0.0f };
static UI_Slider tape_slider = { 0.0f, 0.0f, 0.0f, 100.0f, 0.0f };

static void on_close(void)
{
    Settings_current.windows.sound_manager_pinned = (UI_window_sound_manager.flags & UI_WINDOW_PINNED) != 0;
    Settings_current.windows.sound_manager_left = (int)UI_window_sound_manager.x;
    Settings_current.windows.sound_manager_top = (int)UI_window_sound_manager.y;
    Settings_current.windows.sound_manager_width = (int)UI_window_sound_manager.width;
}

static void button_ay_stereo_mode_dec_click(void)
{
    if (Settings_current.sound.ay_stereo_mode == SETTINGS_AY_STEREO_MODE_ACB)
    {
        Settings_current.sound.ay_stereo_mode = SETTINGS_AY_STEREO_MODE_MONO;
    }
    else
    {
        Settings_current.sound.ay_stereo_mode--;
    }
}

static void button_ay_stereo_mode_inc_click(void)
{
    if (Settings_current.sound.ay_stereo_mode == SETTINGS_AY_STEREO_MODE_MONO)
    {
        Settings_current.sound.ay_stereo_mode = SETTINGS_AY_STEREO_MODE_ACB;
    }
    else
    {
        Settings_current.sound.ay_stereo_mode++;
    }
}

// Renders a label, a slider that fills the window width and its value. Returns the volume in percent.
static int render_volume(const UI_Window* window, const char* label, UI_Slider* slider, float x, float* y)
{
    const float right_x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING;

    UI_text_render(label, x, *y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += LABEL_WIDTH;
    slider->width = right_x - VOLUME_VALUE_WIDTH - x;
    slider->height = UI_theme_current->TOOL_BUTTON_SIZE;
    UI_slider_render(window, slider, &x, y);

    const int volume = (int)roundf(slider->value);

    char buffer[5];
    snprintf(buffer, sizeof(buffer), "%d%%", volume);
    UI_text_render(buffer, right_x - UI_text_length(buffer), *y, UI_theme_current->CONTROLS_TEXT_COLOR);

    *y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;

    return volume;
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    #pragma region volumes
    Settings_current.sound.beeper_volume = render_volume(window, "Beeper:", &beeper_slider, x, &y);
    Settings_current.sound.ay_volume = render_volume(window, "AY-3-8912:", &ay_slider, x, &y);
    Settings_current.sound.tape_volume = render_volume(window, "Tape:", &tape_slider, x, &y);
    #pragma endregion

    #pragma region ay stereo mode
    UI_text_render("AY stereo:", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += LABEL_WIDTH;
    UI_button_render(window, &(UI_Button){UI_TEXT_ICON_LEFT_ARROW, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, 0, button_ay_stereo_mode_dec_click}, &x, &y);

    const Settings_AyStereoMode mode = Settings_current.sound.ay_stereo_mode;
    const char* text = mode == SETTINGS_AY_STEREO_MODE_ACB ? "ACB" : (mode == SETTINGS_AY_STEREO_MODE_ABC ? "ABC" : "mono");
    UI_text_render(text, x + roundf((54.0f - UI_text_length(text)) / 2.0f), y, UI_theme_current->CONTROLS_TEXT_COLOR);

    x += 54.0f;
    UI_button_render(window, &(UI_Button){UI_TEXT_ICON_RIGHT_ARROW, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, 0, button_ay_stereo_mode_inc_click}, &x, &y);
    #pragma endregion

    #pragma region waves
    #pragma endregion
}

UI_Window UI_window_sound_manager =
{
    "Sound manager", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    360.0f, 600.0f, 0.0f, 600.0f
};

void UI_window_sound_manager_open(void)
{
    UI_window_sound_manager.flags |= (Settings_current.windows.sound_manager_pinned ? UI_WINDOW_PINNED : 0);
    UI_window_sound_manager.x = (float)Settings_current.windows.sound_manager_left;
    UI_window_sound_manager.y = (float)Settings_current.windows.sound_manager_top;
    UI_window_sound_manager.width = max(UI_window_sound_manager.min_width, (float)Settings_current.windows.sound_manager_width);
    UI_window_sound_manager.height = UI_window_sound_manager.min_height;

    if (UI_window_sound_manager.x == 0.0f && UI_window_sound_manager.y == 0.0f)
    {
        UI_window_sound_manager.x = UI_viewport_width - UI_window_sound_manager.width - 10.0f;
        UI_window_sound_manager.y = 10.0f;
    }

    if (UI_window_sound_manager.width == 0.0f)
    {
        UI_window_sound_manager.width = 400.0f;
    }

    beeper_slider.value = (float)Settings_current.sound.beeper_volume;
    ay_slider.value = (float)Settings_current.sound.ay_volume;
    tape_slider.value = (float)Settings_current.sound.tape_volume;

    UI_window_open(&UI_window_sound_manager);
}