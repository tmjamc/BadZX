#include "ui_sound_options.h"

#include <stdio.h>
#include <math.h>
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_dropdown.h"
#include "ui_check.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define DROPDOWN_WIDTH       120.0f
#define AY_STEREO_MODE_COUNT 3
#define DAC_COUNT            3
#define SPEAKER_COUNT        2
#define VOLUME_VALUE_WIDTH   48.0f

static const char* const AY_STEREO_MODES[AY_STEREO_MODE_COUNT] = { "ACB", "ABC", "mono" }; // Settings_AyStereoMode
static const char* const DACS[DAC_COUNT] = { "off", "Covox", "SpecDrum" }; // Settings_Dac
static const char* const SPEAKERS[SPEAKER_COUNT] = { "off", "TV" }; // Settings_Speaker

static const char* get_ay_stereo_mode(int index)
{
    return AY_STEREO_MODES[index];
}

static const char* get_dac(int index)
{
    return DACS[index];
}

static const char* get_speaker(int index)
{
    return SPEAKERS[index];
}

// Renders a label and its dropdown
static void render_dropdown(const UI_Window* window, const char* label, const UI_Dropdown* dropdown, float x, float* y)
{
    UI_text_render(label, x, *y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += UI_SOUND_OPTIONS_LABEL_WIDTH;
    UI_dropdown_render(window, dropdown, &x, y);

    *y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
}

// Renders a label, a slider that fills the width and its value. The volume is in percent
static void render_volume(const UI_Window* window, const char* label, UI_VolumeSlider* volume_slider, int* volume, float x, float* y, float width)
{
    UI_Slider* slider = &volume_slider->slider;
    const float right_x = x + width;

    UI_text_render(label, x, *y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    // The volume can change without the slider, as when the settings are read. Otherwise the slider keeps its value, which the keys change between frames
    if (volume_slider->volume != *volume)
    {
        slider->value = (float)*volume;
    }

    x += UI_SOUND_OPTIONS_LABEL_WIDTH;
    slider->min_value = 0.0f;
    slider->max_value = 100.0f;
    slider->width = right_x - VOLUME_VALUE_WIDTH - x;
    slider->height = UI_theme_current->TOOL_BUTTON_SIZE;
    UI_slider_render(window, slider, &x, y);

    *volume = (int)roundf(slider->value);
    volume_slider->volume = *volume;

    char buffer[5];
    snprintf(buffer, sizeof(buffer), "%d%%", *volume);
    UI_text_render(buffer, right_x - UI_text_width(buffer), *y, UI_theme_current->CONTROLS_TEXT_COLOR);

    *y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
}

void UI_sound_options_render(const UI_Window* window, Settings_Sound* sound, UI_SoundSliders* sliders, void(*select_ay_stereo_mode)(int index), void(*turbosound_click)(void), void(*select_dac)(int index), void(*select_speaker)(int index), float x, float* y, float width)
{
    render_volume(window, "Beeper:", &sliders->beeper, &sound->beeper_volume, x, y, width);
    render_volume(window, "AY-3-8912:", &sliders->ay, &sound->ay_volume, x, y, width);
    sliders->dac.slider.flags = sound->dac == SETTINGS_DAC_OFF ? UI_SLIDER_DISABLED : 0;
    render_volume(window, "DAC:", &sliders->dac, &sound->dac_volume, x, y, width);
    render_volume(window, "Tape:", &sliders->tape, &sound->tape_volume, x, y, width);
    render_volume(window, "Disk drive:", &sliders->disk_drive, &sound->disk_drive_volume, x, y, width);

    const float turbosound_y = *y;
    render_dropdown(window, "AY stereo:", &(UI_Dropdown){ DROPDOWN_WIDTH, 0, AY_STEREO_MODE_COUNT, (int)sound->ay_stereo_mode, get_ay_stereo_mode, select_ay_stereo_mode }, x, y);

    // On the row of the AY stereo
    float check_x = x + UI_SOUND_OPTIONS_LABEL_WIDTH + DROPDOWN_WIDTH + UI_theme_current->CONTROLS_MARGIN;
    float check_y = turbosound_y + (UI_theme_current->BUTTON_HEIGHT - UI_theme_current->TOOL_BUTTON_SIZE) / 2.0f;
    const uint16_t turbosound_flags = Settings_current.devices.ay_3_8912 ? 0 : UI_CHECK_DISABLED;
    UI_check_render(window, &(UI_Check){ "TurboSound", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, turbosound_flags, sound->turbosound, turbosound_click }, &check_x, &check_y);

    render_dropdown(window, "DAC type:", &(UI_Dropdown){ DROPDOWN_WIDTH, 0, DAC_COUNT, (int)sound->dac, get_dac, select_dac }, x, y);
    render_dropdown(window, "Speaker:", &(UI_Dropdown){ DROPDOWN_WIDTH, 0, SPEAKER_COUNT, (int)sound->speaker, get_speaker, select_speaker }, x, y);
}
