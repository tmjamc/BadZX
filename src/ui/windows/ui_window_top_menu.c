#include "ui_window_top_menu.h"

#include <math.h>
#include "ui_actions.h"
#include "ui_window.h"
#include "ui_text.h"
#include "ui_theme.h"
#include "ui_button.h"
#include "main.h"
#include "wd_1793.h"
#include "u_pd_765_a.h"
#include "sd_card.h"
#include "tape_player.h"
#include "ui_main.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define WIDTH 452.0f // Without the button of the SD card

static void button_pin_toggle(void)
{
    if (UI_window_top_menu.flags & UI_WINDOW_PINNED)
    {
        UI_window_top_menu.flags &= ~UI_WINDOW_PINNED;
    }
    else
    {
        UI_window_top_menu.flags |= UI_WINDOW_PINNED;
    }
}

// Draws a tool button after its margin, with its tooltip, and the green mark under it when it's active.
static void render_tool_button(UI_Window* window, const char* icon, void (*action)(void), const char* tooltip, bool mark, float* x, float y)
{
    *x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = icon, .flags = UI_TOOL_BUTTON, .click = action }, tooltip, x, &y);

    if (mark)
    {
        UI_text_render(UI_TEXT_ICON_HORIZONTAL_MARK, *x - UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->TOOL_BUTTON_MARGIN, y + 23.0f, UI_THEME_COLOR_SPECTRUM_GREEN);
    }
}

// Draws the line between two groups of buttons
static void render_divider(float* x, float y)
{
    *x += 4.0f;
    UI_text_render("|", *x, y - 2.0f, UI_theme_current->WINDOW_TITLE_BAR_BACKGROUND_COLOR);
    *x += 4.0f;
}

static void render(UI_Window* window)
{
    window->width = WIDTH + (Settings_current.devices.divmmc ? UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->TOOL_BUTTON_MARGIN : 0.0f);
    window->y = window->flags & UI_WINDOW_PINNED ? -10.0f : roundf(30.0f * UI_visibility_factor) - 40.0f;

    if (!UI_window_render(window))
    {
        return;
    }

    // Each button adds its margin before it
    float x = window->x;
    const float y = window->y + 14.0f;

    const Settings_Gigascreen gigascreen = Settings_current.display.gigascreen;
    const bool detached = Settings_current.windows.ui_detached;

    render_tool_button(window, UI_TEXT_ICON_FOLDER_OPEN, UI_action_open_media, "Open media", false, &x, y);
    render_tool_button(window, UI_TEXT_ICON_MEMORY, UI_action_save_media, "Save snapshot", false, &x, y);
    render_tool_button(window, Main_paused ? UI_TEXT_ICON_PLAY : UI_TEXT_ICON_PAUSE, UI_action_pause_resume, "Pause / Resume", false, &x, y);
    render_tool_button(window, UI_TEXT_ICON_SELECT_MODEL_RESET, UI_action_select_model, "Select model", false, &x, y);

    render_divider(&x, y);

    render_tool_button(window, UI_TEXT_ICON_TAPE, UI_action_tape_manager, "Tape manager", Tape_player_is_playing, &x, y);
    render_tool_button(window, UI_TEXT_ICON_FLOPPY, UI_action_disk_manager, "Floppy disk manager", WD_led || UPD_led, &x, y);
    if (Settings_current.devices.divmmc)
    {
        render_tool_button(window, UI_TEXT_ICON_HARD_DISK, UI_action_card_manager, "SD card manager", SD_card_is_active(), &x, y);
    }
    render_tool_button(window, UI_TEXT_ICON_SPEAKER, UI_action_sound_manager, "Sound manager", false, &x, y);
    render_tool_button(window, UI_TEXT_ICON_KEYBOARD, UI_action_keyboard, "Keyboard", false, &x, y);

    render_divider(&x, y);

    render_tool_button(window, Settings_current.display.full_screen ? UI_TEXT_ICON_WINDOWED : UI_TEXT_ICON_FULL_SCREEN, UI_action_toggle_full_screen, "Toggle full screen", false, &x, y);
    render_tool_button(window, detached ? UI_TEXT_ICON_UI_ATTACH : UI_TEXT_ICON_UI_DETACH, UI_action_toggle_detach_ui, detached ? "Attach UI" : "Detach UI", false, &x, y);
    render_tool_button(window,
        gigascreen == SETTINGS_GIGASCREEN_OFF ? UI_TEXT_ICON_GIGA_OFF : (gigascreen == SETTINGS_GIGASCREEN_LOW ? UI_TEXT_ICON_GIGA_LOW : UI_TEXT_ICON_GIGA_HIGH),
        UI_action_change_giga_screen,
        gigascreen == SETTINGS_GIGASCREEN_OFF ? "GigaScreen: off" : (gigascreen == SETTINGS_GIGASCREEN_LOW ? "GigaScreen: low" : "GigaScreen: high"),
        gigascreen != SETTINGS_GIGASCREEN_OFF, &x, y);

    render_divider(&x, y);

    render_tool_button(window, UI_TEXT_ICON_SETTINGS, UI_action_settings, "Settings", false, &x, y);

    // The pin and exit buttons on the right
    x = window->x + window->width - (UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->TOOL_BUTTON_MARGIN) * 2.0f - UI_theme_current->TOOL_BUTTON_MARGIN;
    render_tool_button(window, window->flags & UI_WINDOW_PINNED ? UI_TEXT_ICON_PIN_ON : UI_TEXT_ICON_PIN_OFF, button_pin_toggle, window->flags & UI_WINDOW_PINNED ? "Unpin" : "Pin", false, &x, y);
    render_tool_button(window, UI_TEXT_ICON_CROSS, UI_action_quit, "Exit emulator", false, &x, y);
}

static void on_close(void)
{
    Settings_current.windows.top_menu_pinned = (UI_window_top_menu.flags & UI_WINDOW_PINNED) != 0;
}

UI_Window UI_window_top_menu =
{
    NULL, 0.0f, 0.0f, WIDTH, 42.0f,
    UI_WINDOW_STAY_ON_TOP | UI_WINDOW_NO_TITLE_BAR | UI_WINDOW_FIXED_POSITION | UI_WINDOW_FIXED_SIZE | UI_WINDOW_FIXED_CENTER_X,
    render, on_close
};

void UI_window_top_menu_open(void)
{
    UI_window_top_menu.flags |= (Settings_current.windows.top_menu_pinned ? UI_WINDOW_PINNED : 0);
    UI_window_open(&UI_window_top_menu);
}
