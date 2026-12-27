#include "ui_window_display_settings.h"

#include <stdbool.h>
#include <stdio.h>
#include <math.h>
#include "ui_theme.h"
#include "ui_button.h"
#include "ui_text.h"
#include "settings.h"
#include "display.h"
#include "app.h"
#include "ula.h"
#include "ui_main.h"
#include "ui_check.h"
#include "ui_list.h"
#include "ui_slider.h"
#include "ui_option.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SHADER_COUNT   6
#define UI_SCALE_COUNT 6

static bool scanlines;
static int gigascreen;
static int ui_scale_index;
static bool full_screen;
static bool check_refresh_rate;

static const Display_ShaderId shader_ids[SHADER_COUNT] = { DISPLAY_SHADER_ID_SHARP, DISPLAY_SHADER_ID_BILINEAR, DISPLAY_SHADER_ID_CRT_MONITOR_RGB, DISPLAY_SHADER_ID_CRT_MONITOR_S_VIDEO, DISPLAY_SHADER_ID_CRT_TV_COMPOSITE, DISPLAY_SHADER_ID_CRT_TV_RF };
static const char* const shader_options[SHADER_COUNT] = { "Sharp pixels", "Bilinear filter", "CRT Monitor (RGB)", "CRT Monitor (S-Video)", "CRT TV (Composite)", "CRT TV (RF)" };

static const int ui_scales[UI_SCALE_COUNT] = { SETTINGS_DEFAULT_DISPLAY_UI_SCALE, 100, 125, 150, 175, 200 };
static const char* const ui_scale_options[UI_SCALE_COUNT] = { "auto", "100 %", "125 %", "150 %", "175 %", "200 %" };

static UI_List shader_list =
{
    "Screen filter (shader)", 200.0f, 0.0f, UI_LIST_AUTO_HEIGHT | UI_LIST_SHOW_SELECTION, SHADER_COUNT, shader_options
};

static UI_Slider horizontal_border_slider = { 80.0f, 0.0f, 0.0f, (float)ULA_FRAME_BORDER, 0.0f };
static UI_Slider vertical_border_slider = { 80.0f, 0.0f, 0.0f, (float)ULA_FRAME_BORDER, 0.0f };
static UI_Slider jailbars_slider = { 80.0f, 0.0f, 0.0f, (float)SETTINGS_DISPLAY_NOISE_LEVELS, 0.0f };
static UI_Slider bus_noise_slider = { 80.0f, 0.0f, 0.0f, (float)SETTINGS_DISPLAY_NOISE_LEVELS, 0.0f };
static UI_Slider power_ripple_slider = { 80.0f, 0.0f, 0.0f, (float)SETTINGS_DISPLAY_NOISE_LEVELS, 0.0f };

static void set_shader_list_index(Display_ShaderId shader_id)
{
    for (int i = 0; i < SHADER_COUNT; i++)
    {
        if (shader_ids[i] == shader_id)
        {
            shader_list.selected_index = i;
            break;
        }
    }
}

static void set_ui_scale_index(int ui_scale)
{
    ui_scale_index = 0;
    for (int i = 0; i < UI_SCALE_COUNT; i++)
    {
        if (ui_scales[i] == ui_scale)
        {
            ui_scale_index = i;
            break;
        }
    }
}

static void button_defaults_click(void)
{
    set_shader_list_index(SETTINGS_DEFAULT_DISPLAY_SHADER_ID);
    scanlines = SETTINGS_DEFAULT_DISPLAY_SCANLINES;
    jailbars_slider.value = SETTINGS_DEFAULT_DISPLAY_JAILBARS;
    bus_noise_slider.value = SETTINGS_DEFAULT_DISPLAY_BUS_NOISE;
    power_ripple_slider.value = SETTINGS_DEFAULT_DISPLAY_POWER_RIPPLE;
    horizontal_border_slider.value = SETTINGS_DEFAULT_DISPLAY_HORIZONTAL_BORDER_SIZE;
    vertical_border_slider.value = SETTINGS_DEFAULT_DISPLAY_VERTICAL_BORDER_SIZE;
    gigascreen = SETTINGS_DEFAULT_DISPLAY_GIGASCREEN;
    set_ui_scale_index(SETTINGS_DEFAULT_DISPLAY_UI_SCALE);
    full_screen = SETTINGS_DEFAULT_DISPLAY_FULL_SCREEN;
    check_refresh_rate = SETTINGS_DEFAULT_DISPLAY_CHECK_REFRESH_RATE;
}

static void button_ok_click(void)
{
    if (Settings_current.display.shader_id != shader_ids[shader_list.selected_index])
    {
        Settings_current.display.shader_id = shader_ids[shader_list.selected_index];
        Display_set_shader(shader_ids[shader_list.selected_index]);
    }

    Settings_current.display.scanlines = scanlines;
    Settings_current.display.jailbars = (int)roundf(jailbars_slider.value);
    Settings_current.display.bus_noise = (int)roundf(bus_noise_slider.value);
    Settings_current.display.power_ripple = (int)roundf(power_ripple_slider.value);

    int horizontal_border_size = (int)roundf(horizontal_border_slider.value);
    int vertical_border_size = (int)roundf(vertical_border_slider.value);

    if (Settings_current.display.horizontal_border_size != horizontal_border_size || Settings_current.display.vertical_border_size != vertical_border_size)
    {
        Settings_current.display.horizontal_border_size = horizontal_border_size;
        Settings_current.display.vertical_border_size = vertical_border_size;
        Display_set_viewport(Display_viewport_width, Display_viewport_height);
    }

    Settings_current.display.gigascreen = gigascreen;

    if (Settings_current.display.ui_scale != ui_scales[ui_scale_index])
    {
        Settings_current.display.ui_scale = ui_scales[ui_scale_index];
        App_update_ui_scale();
    }

    if (Settings_current.display.full_screen != full_screen)
    {
        Settings_current.display.full_screen = full_screen;
        Display_set_full_screen(full_screen);
    }

    Settings_current.display.check_refresh_rate = check_refresh_rate;

    UI_window_close(&UI_window_display_settings, true);
}

static void button_cancel_click(void)
{
    UI_window_close(&UI_window_display_settings, true);
}

static void button_gigascreen_dec_click(void)
{
    if (--gigascreen < 0)
    {
        gigascreen = 2;
    }
}

static void button_gigascreen_inc_click(void)
{
    if (++gigascreen > 2)
    {
        gigascreen = 0;
    }
}

static void button_ui_scale_dec_click(void)
{
    ui_scale_index = (ui_scale_index + UI_SCALE_COUNT - 1) % UI_SCALE_COUNT;
}

static void button_ui_scale_inc_click(void)
{
    ui_scale_index = (ui_scale_index + 1) % UI_SCALE_COUNT;
}

static void check_scanlines_click(void)
{
    scanlines = !scanlines;
}

static void check_refresh_rate_click(void)
{
    check_refresh_rate = !check_refresh_rate;
}

static void check_full_screen_click(void)
{
    full_screen = !full_screen;
}

// A slider with its text and its value. Disabled it shows 0 but keeps its value
static void render_slider(const UI_Window* window, const char* text, UI_Slider* slider, bool disabled, float x, float y)
{
    UI_text_render(text, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += 162.0f;
    slider->flags = (uint16_t)(disabled ? UI_SLIDER_DISABLED : 0);
    UI_slider_render(window, slider, &x, &y);

    char buffer[3];
    sprintf(buffer, "%d", disabled ? 0 : (int)roundf(slider->value));
    const float* text_color = disabled ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR;
    UI_text_render(buffer, x + 22.0f - UI_text_width(buffer), y, text_color);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    float left_x = x;
    float top_y = y;

    #pragma region Horizontal border size
    render_slider(window, "Horizontal border size:", &horizontal_border_slider, false, x, y);
    #pragma endregion

    #pragma region Vertical border size
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    render_slider(window, "Vertical border size:", &vertical_border_slider, false, x, y);
    #pragma endregion

    #pragma region Gigascreen
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_text_render("Gigascreen:", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += 162.0f;
    const char* text = gigascreen == SETTINGS_GIGASCREEN_OFF ? "off" : (gigascreen == SETTINGS_GIGASCREEN_LOW ? "low" : "high");
    UI_option_render(window, &(UI_Option){ text, 54.0f, 0, button_gigascreen_dec_click, button_gigascreen_inc_click }, &x, &y);
    #pragma endregion

    // The sharp pixels show the frame as it is, without jailbars or bus noise
    const bool sharp = shader_ids[shader_list.selected_index] == DISPLAY_SHADER_ID_SHARP;

    #pragma region Jailbars
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    render_slider(window, "Jailbars:", &jailbars_slider, sharp, x, y);
    #pragma endregion

    #pragma region Bus noise
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    render_slider(window, "Bus noise:", &bus_noise_slider, sharp, x, y);
    #pragma endregion

    #pragma region Power ripple
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    render_slider(window, "Power ripple:", &power_ripple_slider, sharp, x, y);
    #pragma endregion

    #pragma region UI scale
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_text_render("UI scale:", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += 162.0f;
    UI_option_render(window, &(UI_Option){ ui_scale_options[ui_scale_index], 54.0f, 0, button_ui_scale_dec_click, button_ui_scale_inc_click }, &x, &y);
    #pragma endregion

    #pragma region full screen
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN * 2.0f;
    UI_check_render(window, &(UI_Check){ "Full screen", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, full_screen, check_full_screen_click }, &x, &y);
    #pragma endregion

    #pragma region refresh rate
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){ "Check refresh rate at startup", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, check_refresh_rate, check_refresh_rate_click }, &x, &y);
    #pragma endregion

    #pragma region shaders
    left_x = window->x + 320.0f;
    x = left_x;
    y = top_y;
    UI_list_render(window, &shader_list, &x, &y);
    #pragma endregion

    #pragma region scanlines
    // Only the CRT shaders have them. Disabled it's shown unchecked but keeps its value
    const bool has_scanlines = !sharp && shader_ids[shader_list.selected_index] != DISPLAY_SHADER_ID_BILINEAR;
    x = left_x;
    y += UI_theme_current->CONTROLS_MARGIN * 2.0f;
    UI_check_render(window, &(UI_Check){ "Scanlines", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, (uint16_t)(has_scanlines ? 0 : UI_CHECK_DISABLED), has_scanlines && scanlines, check_scanlines_click }, &x, &y);
    #pragma endregion

    #pragma region buttons
    x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){ "Reset to defaults", 160.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_defaults_click }, &x, &y);

    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - 160.0f;
    UI_button_render(window, &(UI_Button){ "OK", 80.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_ok_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Cancel", 80.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_cancel_click }, &x, &y);
    #pragma endregion
}

UI_Window UI_window_display_settings =
{
    "Display settings", 0.0f, 0.0f, 536.0f, 390.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render,
    .on_accept = button_ok_click
};

void UI_window_display_settings_open(void)
{
    if (UI_modal_count)
    {
        return;
    }

    set_shader_list_index(Settings_current.display.shader_id);
    scanlines = Settings_current.display.scanlines;
    jailbars_slider.value = (float)Settings_current.display.jailbars;
    bus_noise_slider.value = (float)Settings_current.display.bus_noise;
    power_ripple_slider.value = (float)Settings_current.display.power_ripple;
    horizontal_border_slider.value = (float)Settings_current.display.horizontal_border_size;
    vertical_border_slider.value = (float)Settings_current.display.vertical_border_size;
    gigascreen = Settings_current.display.gigascreen;
    set_ui_scale_index(Settings_current.display.ui_scale);
    full_screen = Settings_current.display.full_screen;
    check_refresh_rate = Settings_current.display.check_refresh_rate;

    horizontal_border_slider.height = UI_theme_current->TOOL_BUTTON_SIZE;
    vertical_border_slider.height = UI_theme_current->TOOL_BUTTON_SIZE;
    jailbars_slider.height = UI_theme_current->TOOL_BUTTON_SIZE;
    bus_noise_slider.height = UI_theme_current->TOOL_BUTTON_SIZE;
    power_ripple_slider.height = UI_theme_current->TOOL_BUTTON_SIZE;

    UI_window_display_settings.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;

    UI_window_open(&UI_window_display_settings);
}
