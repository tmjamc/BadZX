#include "ui_settings_quirks.h"

#include <stdbool.h>
#include <stddef.h>
#include <math.h>
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_slider.h"
#include "ui_settings_display.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static UI_Slider jailbars_slider = { 80.0f, 0.0f, 0.0f, (float)SETTINGS_DISPLAY_NOISE_LEVELS, 0.0f };
static UI_Slider bus_noise_slider = { 80.0f, 0.0f, 0.0f, (float)SETTINGS_DISPLAY_NOISE_LEVELS, 0.0f };
static UI_Slider power_ripple_slider = { 80.0f, 0.0f, 0.0f, (float)SETTINGS_DISPLAY_NOISE_LEVELS, 0.0f };

static void load(void)
{
    jailbars_slider.value = (float)Settings_current.display.jailbars;
    bus_noise_slider.value = (float)Settings_current.display.bus_noise;
    power_ripple_slider.value = (float)Settings_current.display.power_ripple;

    jailbars_slider.height = UI_theme_current->TOOL_BUTTON_SIZE;
    bus_noise_slider.height = UI_theme_current->TOOL_BUTTON_SIZE;
    power_ripple_slider.height = UI_theme_current->TOOL_BUTTON_SIZE;
}

static void set_defaults(void)
{
    jailbars_slider.value = SETTINGS_DEFAULT_DISPLAY_JAILBARS;
    bus_noise_slider.value = SETTINGS_DEFAULT_DISPLAY_BUS_NOISE;
    power_ripple_slider.value = SETTINGS_DEFAULT_DISPLAY_POWER_RIPPLE;
}

static void apply(void)
{
    Settings_current.display.jailbars = (int)roundf(jailbars_slider.value);
    Settings_current.display.bus_noise = (int)roundf(bus_noise_slider.value);
    Settings_current.display.power_ripple = (int)roundf(power_ripple_slider.value);
}

static void render(const UI_Window* window, float x, float y)
{
    // The sharp pixels show the frame as it is, without these effects
    const bool sharp = UI_settings_display_is_sharp();

    UI_window_settings_render_slider(window, "Jailbars:", &jailbars_slider, sharp, x, y);

    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_window_settings_render_slider(window, "Bus noise:", &bus_noise_slider, sharp, x, y);

    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_window_settings_render_slider(window, "Power ripple:", &power_ripple_slider, sharp, x, y);
}

UI_SettingsPage UI_settings_quirks =
{
    UI_TEXT_ICON_PULSE " Quirks", 264.0f, 92.0f, load, NULL, render, NULL, set_defaults, apply
};
