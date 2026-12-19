#include "ui_window_display_settings.h"

#include <stdbool.h>
#include <stdio.h>
#include "ui_theme.h"
#include "ui_button.h"
#include "ui_text.h"
#include "settings.h"
#include "display.h"
#include "ui_main.h"
#include "ui_check.h"
#include "ui_list.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SHADER_COUNT 6

static bool jailbars;
static int horizontal_border_size;
static int vertical_border_size;
static int vertical_border_size;
static int gigascreen;
static bool full_screen;
static bool check_refresh_rate;

static const int shader_ids[SHADER_COUNT] = { DISPLAY_SHADER_ID_SHARP, DISPLAY_SHADER_ID_BILINEAR, DISPLAY_SHADER_ID_CRT_MONITOR_RGB, DISPLAY_SHADER_ID_CRT_MONITOR_S_VIDEO, DISPLAY_SHADER_ID_CRT_TV_COMPOSITE, DISPLAY_SHADER_ID_CRT_TV_RF };
static const char* const shader_options[SHADER_COUNT] = { "Sharp pixels", "Bilinear filter", "CRT Monitor (RGB)", "CRT Monitor (S-Video)", "CRT TV (Composite)", "CRT TV (RF)" };

static UI_List shader_list =
{
    "Screen filter (shader)", 200.0f, 0.0f, UI_LIST_AUTO_HEIGHT | UI_LIST_SHOW_SELECTION, SHADER_COUNT, shader_options
};

static void check_jailbars_click(void)
{
    jailbars = !jailbars;
}

static void set_shader_list_index(int shader_id)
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

static void button_defaults_click(void)
{
    set_shader_list_index(SETTINGS_DEFAULT_DISPLAY_SHADER_ID);
    jailbars = SETTINGS_DEFAULT_DISPLAY_JAILBARS;
    horizontal_border_size = SETTINGS_DEFAULT_DISPLAY_HORIZONTAL_BORDER_SIZE;
    vertical_border_size = SETTINGS_DEFAULT_DISPLAY_VERTICAL_BORDER_SIZE;
    gigascreen = SETTINGS_DEFAULT_DISPLAY_GIGASCREEN;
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

    Settings_current.display.jailbars = jailbars;

    if (Settings_current.display.horizontal_border_size != horizontal_border_size || Settings_current.display.vertical_border_size != vertical_border_size)
    {
        Settings_current.display.horizontal_border_size = horizontal_border_size;
        Settings_current.display.vertical_border_size = vertical_border_size;
        Display_set_viewport(Display_viewport_width, Display_viewport_height);
    }

    Settings_current.display.gigascreen = gigascreen;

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

static void button_horizontal_border_dec_click(void)
{
    if (--horizontal_border_size > 48)
    {
        horizontal_border_size = 0;
    }
    UI_start_click_repeat();
}

static void button_horizontal_border_inc_click(void)
{
    if (++horizontal_border_size > 48)
    {
        horizontal_border_size = 48;
    }
    UI_start_click_repeat();
}

static void button_vertical_border_dec_click(void)
{
    if (--vertical_border_size > 48)
    {
        vertical_border_size = 0;
    }
    UI_start_click_repeat();
}

static void button_vertical_border_inc_click(void)
{
    if (++vertical_border_size > 48)
    {
        vertical_border_size = 48;
    }
    UI_start_click_repeat();
}

static void button_gigascreen_dec_click(void)
{
    if (--gigascreen > 2)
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

static void check_refresh_rate_click(void)
{
    check_refresh_rate = !check_refresh_rate;
}

static void check_full_screen_click(void)
{
    full_screen = !full_screen;
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    #pragma region Horizontal border size
    float left_x = x;
    float top_y = y;
    UI_text_render("Horizontal border size:", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += 162.0f;
    UI_button_render(window, &(UI_Button){UI_TEXT_ICON_LEFT_ARROW, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, 0, button_horizontal_border_dec_click}, &x, &y);

    char buffer[3];
    sprintf(buffer, "%d", horizontal_border_size);
    UI_text_render(buffer, x + 41.0f - UI_text_length(buffer), y, UI_theme_current->CONTROLS_TEXT_COLOR);

    x += 54.0f;
    UI_button_render(window, &(UI_Button){UI_TEXT_ICON_RIGHT_ARROW, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, 0, button_horizontal_border_inc_click}, &x, &y);
    #pragma endregion

    #pragma region Vertical border size
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_text_render("Vertical border size:", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += 162.0f;
    UI_button_render(window, &(UI_Button){UI_TEXT_ICON_LEFT_ARROW, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, 0, button_vertical_border_dec_click}, &x, &y);

    sprintf(buffer, "%d", vertical_border_size);
    UI_text_render(buffer, x + 41.0f - UI_text_length(buffer), y, UI_theme_current->CONTROLS_TEXT_COLOR);

    x += 54.0f;
    UI_button_render(window, &(UI_Button){UI_TEXT_ICON_RIGHT_ARROW, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, 0, button_vertical_border_inc_click}, &x, &y);
    #pragma endregion

    #pragma region Gigascreen
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_text_render("Gigascreen:", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += 162.0f;
    UI_button_render(window, &(UI_Button){UI_TEXT_ICON_LEFT_ARROW, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, 0, button_gigascreen_dec_click}, &x, &y);

    char* text = gigascreen == SETTINGS_GIGASCREEN_OFF ? "off" : (gigascreen == SETTINGS_GIGASCREEN_LOW ? "low" : "high");
    UI_text_render(text, x + 41.0f - UI_text_length(text), y, UI_theme_current->CONTROLS_TEXT_COLOR);

    x += 54.0f;
    UI_button_render(window, &(UI_Button){UI_TEXT_ICON_RIGHT_ARROW, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, 0, button_gigascreen_inc_click}, &x, &y);
    #pragma endregion

    #pragma region full screen
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN * 2.0f;
    UI_check_render(window, &(UI_Check){"Full screen", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, full_screen, check_full_screen_click}, &x, &y);
    #pragma endregion

    #pragma region Jailbars
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){"Simulate 'jailbars'", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, jailbars, check_jailbars_click}, &x, &y);
    #pragma endregion

    #pragma region refresh rate
    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){"Check refresh rate at startup", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, check_refresh_rate, check_refresh_rate_click}, &x, &y);
    #pragma endregion

    #pragma region shaders
    left_x = window->x + 320.0f;
    x = left_x;
    y = top_y;
    UI_list_render(window, &shader_list, &x, &y);
    #pragma endregion

    #pragma region buttons
    x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){"Reset to defaults", 160.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_defaults_click}, &x, &y);

    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - 160.0f;
    UI_button_render(window, &(UI_Button){"OK", 80.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_ok_click}, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){"Cancel", 80.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_cancel_click}, &x, &y);
    #pragma endregion
}

UI_Window UI_window_display_settings =
{
    "Display settings", 0.0f, 0.0f, 536.0f, 326.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render
};

void UI_window_display_settings_open(void)
{
    if (UI_modal_count)
    {
        return;
    }

    set_shader_list_index(Settings_current.display.shader_id);
    jailbars = Settings_current.display.jailbars;
    horizontal_border_size = Settings_current.display.horizontal_border_size;
    vertical_border_size = Settings_current.display.vertical_border_size;
    gigascreen = Settings_current.display.gigascreen;
    full_screen = Settings_current.display.full_screen;
    check_refresh_rate = Settings_current.display.check_refresh_rate;

    UI_window_display_settings.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;

    UI_window_open(&UI_window_display_settings);
}
