#include "ui_settings_display.h"

#include <stdbool.h>
#include <math.h>
#include "ui_theme.h"
#include "ui_text.h"
#include "settings.h"
#include "display.h"
#include "app.h"
#include "ula.h"
#include "ui_main.h"
#include "ui_check.h"
#include "ui_list.h"
#include "ui_slider.h"
#include "ui_dropdown.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SHADER_COUNT     6
#define GIGASCREEN_COUNT 3
#define RUN_AHEAD_COUNT  (SETTINGS_DISPLAY_RUN_AHEAD_MAX + 1)
#define UI_SCALE_COUNT   6
#define DROPDOWN_WIDTH   102.0f
#define FILTERS_X        288.0f // Of the second column

static const Display_ShaderId shader_ids[SHADER_COUNT] = { DISPLAY_SHADER_ID_SHARP, DISPLAY_SHADER_ID_BILINEAR, DISPLAY_SHADER_ID_CRT_MONITOR_RGB, DISPLAY_SHADER_ID_CRT_MONITOR_S_VIDEO, DISPLAY_SHADER_ID_CRT_TV_COMPOSITE, DISPLAY_SHADER_ID_CRT_TV_RF };
static const char* const shader_options[SHADER_COUNT] = { "Sharp pixels", "Bilinear filter", "CRT Monitor (RGB)", "CRT Monitor (S-Video)", "CRT TV (Composite)", "CRT TV (RF)" };

static const char* const gigascreen_options[GIGASCREEN_COUNT] = { "off", "low", "high" }; // SETTINGS_GIGASCREEN_*

static const char* const run_ahead_options[RUN_AHEAD_COUNT] = { "off", "1 frame", "2 frames" };

static const int ui_scales[UI_SCALE_COUNT] = { SETTINGS_DEFAULT_DISPLAY_UI_SCALE, 100, 125, 150, 175, 200 };
static const char* const ui_scale_options[UI_SCALE_COUNT] = { "auto", "100 %", "125 %", "150 %", "175 %", "200 %" };

static bool scanlines;
static bool ulaplus;
static int gigascreen;
static int last_gigascreen; // The one of Settings_current, which its shortcut also changes while the window is open
static int run_ahead;
static int ui_scale_index;
static bool full_screen;
static bool last_full_screen; // As last_gigascreen
static bool check_refresh_rate;

static UI_List shader_list =
{
    "Screen filter (shader)", 200.0f, 0.0f, UI_LIST_AUTO_HEIGHT | UI_LIST_SHOW_SELECTION, SHADER_COUNT, shader_options
};

static UI_Slider horizontal_border_slider = { UI_WINDOW_SETTINGS_SLIDER_WIDTH, 0.0f, 0.0f, (float)ULA_FRAME_BORDER, 0.0f };
static UI_Slider vertical_border_slider = { UI_WINDOW_SETTINGS_SLIDER_WIDTH, 0.0f, 0.0f, (float)ULA_FRAME_BORDER, 0.0f };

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

static void set_defaults(void)
{
    set_shader_list_index(SETTINGS_DEFAULT_DISPLAY_SHADER_ID);
    scanlines = SETTINGS_DEFAULT_DISPLAY_SCANLINES;
    ulaplus = SETTINGS_DEFAULT_DISPLAY_ULAPLUS;
    horizontal_border_slider.value = SETTINGS_DEFAULT_DISPLAY_HORIZONTAL_BORDER_SIZE;
    vertical_border_slider.value = SETTINGS_DEFAULT_DISPLAY_VERTICAL_BORDER_SIZE;
    gigascreen = SETTINGS_DEFAULT_DISPLAY_GIGASCREEN;
    run_ahead = SETTINGS_DEFAULT_DISPLAY_RUN_AHEAD;
    set_ui_scale_index(SETTINGS_DEFAULT_DISPLAY_UI_SCALE);
    full_screen = SETTINGS_DEFAULT_DISPLAY_FULL_SCREEN;
    check_refresh_rate = SETTINGS_DEFAULT_DISPLAY_CHECK_REFRESH_RATE;
}

// Takes the changes made with the shortcuts while the window is open
static void follow_shortcuts(void)
{
    if ((int)Settings_current.display.gigascreen != last_gigascreen)
    {
        last_gigascreen = Settings_current.display.gigascreen;
        gigascreen = last_gigascreen;
    }

    if (Settings_current.display.full_screen != last_full_screen)
    {
        last_full_screen = Settings_current.display.full_screen;
        full_screen = last_full_screen;
    }
}

static void apply(void)
{
    if (Settings_current.display.shader_id != shader_ids[shader_list.selected_index])
    {
        Settings_current.display.shader_id = shader_ids[shader_list.selected_index];
        Display_set_shader(shader_ids[shader_list.selected_index]);
    }

    Settings_current.display.scanlines = scanlines;
    Settings_current.display.ulaplus = ulaplus;

    int horizontal_border_size = (int)roundf(horizontal_border_slider.value);
    int vertical_border_size = (int)roundf(vertical_border_slider.value);

    if (Settings_current.display.horizontal_border_size != horizontal_border_size || Settings_current.display.vertical_border_size != vertical_border_size)
    {
        Settings_current.display.horizontal_border_size = horizontal_border_size;
        Settings_current.display.vertical_border_size = vertical_border_size;
        Display_set_viewport(Display_viewport_width, Display_viewport_height);
    }

    follow_shortcuts();
    Settings_current.display.gigascreen = gigascreen;
    Settings_current.display.run_ahead = run_ahead;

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
}

static const char* get_gigascreen_option(int index)
{
    return gigascreen_options[index];
}

static void select_gigascreen(int index)
{
    gigascreen = index;
}

static const char* get_run_ahead_option(int index)
{
    return run_ahead_options[index];
}

static void select_run_ahead(int index)
{
    run_ahead = index;
}

static const char* get_ui_scale_option(int index)
{
    return ui_scale_options[index];
}

static void select_ui_scale(int index)
{
    ui_scale_index = index;
}

static void check_full_screen_click(void)
{
    full_screen = !full_screen;
}

static void check_refresh_rate_click(void)
{
    check_refresh_rate = !check_refresh_rate;
}

static void check_scanlines_click(void)
{
    scanlines = !scanlines;
}

static void check_ulaplus_click(void)
{
    ulaplus = !ulaplus;
}

static void render(const UI_Window* window, float x, float y)
{
    follow_shortcuts();

    const float left_x = x;

    #pragma region Horizontal border size
    UI_window_settings_render_slider(window, "Horizontal border size:", &horizontal_border_slider, x, y);
    #pragma endregion

    #pragma region Vertical border size
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_window_settings_render_slider(window, "Vertical border size:", &vertical_border_slider, x, y);
    #pragma endregion

    #pragma region Gigascreen
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    const float columns_y = y; // Under the sliders, which take both columns
    UI_text_render("Gigascreen:", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += UI_WINDOW_SETTINGS_LABEL_WIDTH;
    UI_dropdown_render(window, &(UI_Dropdown){ DROPDOWN_WIDTH, 0, GIGASCREEN_COUNT, gigascreen, get_gigascreen_option, select_gigascreen }, &x, &y);
    #pragma endregion

    #pragma region Run-ahead
    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    UI_text_render("Run-ahead:", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += UI_WINDOW_SETTINGS_LABEL_WIDTH;
    if (UI_dropdown_render(window, &(UI_Dropdown){ DROPDOWN_WIDTH, 0, RUN_AHEAD_COUNT, run_ahead, get_run_ahead_option, select_run_ahead }, &x, &y))
    {
        UI_set_tooltip("Shows what you press 20 or 40 ms sooner, with more work for the processor");
    }
    #pragma endregion

    #pragma region UI scale
    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    UI_text_render("UI scale:", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += UI_WINDOW_SETTINGS_LABEL_WIDTH;
    UI_dropdown_render(window, &(UI_Dropdown){ DROPDOWN_WIDTH, 0, UI_SCALE_COUNT, ui_scale_index, get_ui_scale_option, select_ui_scale }, &x, &y);
    #pragma endregion

    #pragma region scanlines
    // Only the CRT shaders have them. Disabled it's shown unchecked but keeps its value
    const Display_ShaderId shader = shader_ids[shader_list.selected_index];
    const bool has_scanlines = shader != DISPLAY_SHADER_ID_SHARP && shader != DISPLAY_SHADER_ID_BILINEAR;
    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){ "Scanlines", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, (uint16_t)(has_scanlines ? 0 : UI_CHECK_DISABLED), has_scanlines && scanlines, check_scanlines_click }, &x, &y);
    #pragma endregion

    #pragma region ULAplus
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){ "Enable ULAplus", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, ulaplus, check_ulaplus_click }, &x, &y);
    #pragma endregion

    #pragma region Full screen
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){ "Full screen", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, full_screen, check_full_screen_click }, &x, &y);
    #pragma endregion

    #pragma region Check refresh rate
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){ "Check refresh rate at startup", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, check_refresh_rate, check_refresh_rate_click }, &x, &y);
    #pragma endregion

    #pragma region shaders
    x = left_x + FILTERS_X;
    y = columns_y;
    UI_list_render(window, &shader_list, &x, &y);
    #pragma endregion
}

static void load(void)
{
    set_shader_list_index(Settings_current.display.shader_id);
    scanlines = Settings_current.display.scanlines;
    ulaplus = Settings_current.display.ulaplus;
    horizontal_border_slider.value = (float)Settings_current.display.horizontal_border_size;
    vertical_border_slider.value = (float)Settings_current.display.vertical_border_size;
    gigascreen = last_gigascreen = Settings_current.display.gigascreen;
    run_ahead = Settings_current.display.run_ahead;
    set_ui_scale_index(Settings_current.display.ui_scale);
    full_screen = last_full_screen = Settings_current.display.full_screen;
    check_refresh_rate = Settings_current.display.check_refresh_rate;

    horizontal_border_slider.height = UI_theme_current->TOOL_BUTTON_SIZE;
    vertical_border_slider.height = UI_theme_current->TOOL_BUTTON_SIZE;
}

const char* UI_settings_display_get_shader_name(Display_ShaderId shader_id)
{
    for (int i = 0; i < SHADER_COUNT; i++)
    {
        if (shader_ids[i] == shader_id)
        {
            return shader_options[i];
        }
    }
    return "";
}

UI_SettingsPage UI_settings_display =
{
    UI_TEXT_ICON_DISPLAY " Display", 488.0f, 296.0f, load, NULL, render, NULL, set_defaults, apply
};
