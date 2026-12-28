#ifndef UI_SOUND_OPTIONS_H
#define UI_SOUND_OPTIONS_H

#include "ui_window.h"
#include "ui_slider.h"
#include "settings.h"

#define UI_SOUND_OPTIONS_LABEL_WIDTH 90.0f

typedef struct
{
    UI_Slider slider;
    int volume; // The last one it showed, to notice when the other window changes it
} UI_VolumeSlider;

// Static, as the sliders are referenced between frames
typedef struct
{
    UI_VolumeSlider beeper;
    UI_VolumeSlider ay;
    UI_VolumeSlider dac;
    UI_VolumeSlider tape;
    UI_VolumeSlider disk_drive;
} UI_SoundSliders;

// The controls of the sound manager and of the sound page of the settings, one under another. The manager changes Settings_current, and the page
// its own copy until OK. The sliders change the volumes of sound, and the other controls call the functions. Leaves y after the last control and its margin
void UI_sound_options_render(const UI_Window* window, Settings_Sound* sound, UI_SoundSliders* sliders, void(*select_ay_stereo_mode)(int index), void(*turbosound_click)(void), void(*select_dac)(int index), void(*select_speaker)(int index), float x, float* y, float width);

#endif
