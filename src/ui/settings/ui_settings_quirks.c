#include "ui_settings_quirks.h"

#include <stdbool.h>
#include <stddef.h>
#include <math.h>
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_slider.h"
#include "ui_check.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static UI_Slider jailbars_slider = { UI_WINDOW_SETTINGS_SLIDER_WIDTH, 0.0f, 0.0f, (float)SETTINGS_DISPLAY_NOISE_LEVELS, 0.0f };
static UI_Slider bus_noise_slider = { UI_WINDOW_SETTINGS_SLIDER_WIDTH, 0.0f, 0.0f, (float)SETTINGS_DISPLAY_NOISE_LEVELS, 0.0f };
static UI_Slider power_ripple_slider = { UI_WINDOW_SETTINGS_SLIDER_WIDTH, 0.0f, 0.0f, (float)SETTINGS_DISPLAY_NOISE_LEVELS, 0.0f };

static Settings_Quirks quirks;

static void load(void)
{
    quirks = Settings_current.quirks;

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

    quirks.floating_bus = SETTINGS_DEFAULT_QUIRKS_FLOATING_BUS;
    quirks.snow = SETTINGS_DEFAULT_QUIRKS_SNOW;
    quirks.flash_bug = SETTINGS_DEFAULT_QUIRKS_FLASH_BUG;
    quirks.inves_border_snow = SETTINGS_DEFAULT_QUIRKS_INVES_BORDER_SNOW;
    quirks.ghost_keys = SETTINGS_DEFAULT_QUIRKS_GHOST_KEYS;
    quirks.narrow_ink = SETTINGS_DEFAULT_QUIRKS_NARROW_INK;
    quirks.ear_fade = SETTINGS_DEFAULT_QUIRKS_EAR_FADE;
    quirks.late_timings = SETTINGS_DEFAULT_QUIRKS_LATE_TIMINGS;
}

static void apply(void)
{
    Settings_current.display.jailbars = (int)roundf(jailbars_slider.value);
    Settings_current.display.bus_noise = (int)roundf(bus_noise_slider.value);
    Settings_current.display.power_ripple = (int)roundf(power_ripple_slider.value);

    Settings_current.quirks = quirks;
}

static void floating_bus_click(void)
{
    quirks.floating_bus = !quirks.floating_bus;
}

static void snow_click(void)
{
    quirks.snow = !quirks.snow;
}

static void flash_bug_click(void)
{
    quirks.flash_bug = !quirks.flash_bug;
}

static void narrow_ink_click(void)
{
    quirks.narrow_ink = !quirks.narrow_ink;
}

static void inves_border_snow_click(void)
{
    quirks.inves_border_snow = !quirks.inves_border_snow;
}

static void ghost_keys_click(void)
{
    quirks.ghost_keys = !quirks.ghost_keys;
}

static void ear_fade_click(void)
{
    quirks.ear_fade = !quirks.ear_fade;
}

static void late_timings_click(void)
{
    quirks.late_timings = !quirks.late_timings;
}

static void render_check(const UI_Window* window, const char* text, bool checked, void(*click)(void), float x, float* y)
{
    *y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){ text, 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, checked, click }, &x, y);
}

static void render(const UI_Window* window, float x, float y)
{
    UI_window_settings_render_slider(window, "Jailbars:", &jailbars_slider, x, y);

    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_window_settings_render_slider(window, "Bus noise:", &bus_noise_slider, x, y);

    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_window_settings_render_slider(window, "Power ripple:", &power_ripple_slider, x, y);

    render_check(window, "Floating-bus", quirks.floating_bus, floating_bus_click, x, &y);
    render_check(window, "ULA snow effect", quirks.snow, snow_click, x, &y);
    render_check(window, "ULA Flash bug", quirks.flash_bug, flash_bug_click, x, &y);
    render_check(window, "ULA narrower ink pixels", quirks.narrow_ink, narrow_ink_click, x, &y);
    render_check(window, "Inves Spectrum+ border snow", quirks.inves_border_snow, inves_border_snow_click, x, &y);
    render_check(window, "Keyboard ghost keys", quirks.ghost_keys, ghost_keys_click, x, &y);
    render_check(window, "Speaker fade in the EAR input", quirks.ear_fade, ear_fade_click, x, &y);
    render_check(window, "Late timings", quirks.late_timings, late_timings_click, x, &y);
}

UI_SettingsPage UI_settings_quirks =
{
    UI_TEXT_ICON_PULSE " Quirks", 488.0f, 344.0f, load, NULL, render, NULL, set_defaults, apply
};
