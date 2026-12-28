#include "ui_settings_sound.h"

#include <stddef.h>
#include "ui_text.h"
#include "ui_sound_options.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define PAGE_WIDTH  360.0f
#define PAGE_HEIGHT 260.0f

static Settings_Sound sound;
static UI_SoundSliders sliders;

static void load(void)
{
    sound = Settings_current.sound;
}

static void set_defaults(void)
{
    sound.beeper_volume = SETTINGS_DEFAULT_SOUND_BEEPER_VOLUME;
    sound.ay_volume = SETTINGS_DEFAULT_SOUND_AY_VOLUME;
    sound.dac_volume = SETTINGS_DEFAULT_SOUND_DAC_VOLUME;
    sound.tape_volume = SETTINGS_DEFAULT_SOUND_TAPE_VOLUME;
    sound.disk_drive_volume = SETTINGS_DEFAULT_SOUND_DISK_DRIVE_VOLUME;
    sound.ay_stereo_mode = SETTINGS_DEFAULT_SOUND_AY_STEREO_MODE;
    sound.turbosound = SETTINGS_DEFAULT_SOUND_TURBOSOUND;
    sound.dac = SETTINGS_DEFAULT_SOUND_DAC;
    sound.speaker = SETTINGS_DEFAULT_SOUND_SPEAKER;
}

static void apply(void)
{
    Settings_current.sound = sound;
}

static void select_ay_stereo_mode(int index)
{
    sound.ay_stereo_mode = (Settings_AyStereoMode)index;
}

static void turbosound_click(void)
{
    sound.turbosound = !sound.turbosound;
}

static void select_dac(int index)
{
    sound.dac = (Settings_Dac)index;
}

static void select_speaker(int index)
{
    sound.speaker = (Settings_Speaker)index;
}

static void render(const UI_Window* window, float x, float y)
{
    UI_sound_options_render(window, &sound, &sliders, select_ay_stereo_mode, turbosound_click, select_dac, select_speaker, x, &y, PAGE_WIDTH);
}

UI_SettingsPage UI_settings_sound =
{
    UI_TEXT_ICON_SPEAKER " Sound", PAGE_WIDTH, PAGE_HEIGHT, load, NULL, render, NULL, set_defaults, apply
};
