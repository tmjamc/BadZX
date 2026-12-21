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
#include "tape_player.h"
#include "ui_main.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static void button_pause_resume_click(void)
{
    Main_set_paused(!Main_paused);
}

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

static void render(UI_Window* window)
{
    window->y = window->flags & UI_WINDOW_PINNED ? -10.0f : roundf(30.0f * UI_visibility_factor) - 40.0f;

    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->TOOL_BUTTON_MARGIN;
    float y = window->y + 14.0f;

    if (UI_button_render(window, &(UI_Button){UI_TEXT_ICON_FOLDER_OPEN, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, UI_action_open_media}, &x, &y))
    {
        UI_set_tooltip("Open media");
    }

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (UI_button_render(window, &(UI_Button){UI_TEXT_ICON_MEMORY, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, UI_action_save_media}, &x, &y))
    {
        UI_set_tooltip("Save snapshot");
    }

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (UI_button_render(window, &(UI_Button){Main_paused ? UI_TEXT_ICON_PLAY : UI_TEXT_ICON_PAUSE, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, button_pause_resume_click}, &x, &y))
    {
        UI_set_tooltip("Pause / Resume");
    }

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (UI_button_render(window, &(UI_Button){UI_TEXT_ICON_SELECT_MODEL_RESET, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, UI_action_select_model}, &x, &y))
    {
        UI_set_tooltip("Select model and reset");
    }

    x += 4.0f;
    UI_text_render("|", x, y - 2.0f, UI_theme_current->WINDOW_TITLE_BAR_BACKGROUND_COLOR);
    x += 4.0f;
    
    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (UI_button_render(window, &(UI_Button){UI_TEXT_ICON_TAPE, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, UI_action_tape_manager}, &x, &y))
    {
        UI_set_tooltip("Tape manager");
    }
    if (Tape_player_is_playing)
    {
        UI_text_render(UI_TEXT_ICON_HORIZONTAL_MARK, x - UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->TOOL_BUTTON_MARGIN, y + 23.0f, UI_THEME_COLOR_SPECTRUM_GREEN);
    }
   
    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (UI_button_render(window, &(UI_Button){UI_TEXT_ICON_FLOPPY, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, UI_action_disk_manager}, &x, &y))
    {
        UI_set_tooltip("Floppy disk manager");
    }
    if (WD_led || UPD_led)
    {
        UI_text_render(UI_TEXT_ICON_HORIZONTAL_MARK, x - UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->TOOL_BUTTON_MARGIN, y + 23.0f, UI_THEME_COLOR_SPECTRUM_GREEN);
    }

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (UI_button_render(window, &(UI_Button){UI_TEXT_ICON_SPEAKER, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, UI_action_sound_manager}, &x, &y))
    {
        UI_set_tooltip("Sound manager");
    }

    x += 4.0f;
    UI_text_render("|", x, y - 2.0f, UI_theme_current->WINDOW_TITLE_BAR_BACKGROUND_COLOR);
    x += 4.0f;

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (UI_button_render(window, &(UI_Button){Settings_current.display.full_screen ? UI_TEXT_ICON_WINDOWED : UI_TEXT_ICON_FULL_SCREEN, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, UI_action_toggle_full_screen}, &x, &y))
    {
        UI_set_tooltip("Toggle full screen");
    }

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (UI_button_render(window, &(UI_Button){Settings_current.windows.ui_detached ? UI_TEXT_ICON_UI_ATTACH : UI_TEXT_ICON_UI_DETACH, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, UI_action_toggle_detach_ui}, &x, &y))
    {
        UI_set_tooltip(Settings_current.windows.ui_detached ? "Attach UI" :"Detach UI");
    }

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (UI_button_render(window, &(UI_Button){Settings_current.display.gigascreen == SETTINGS_GIGASCREEN_OFF ? UI_TEXT_ICON_GIGA_OFF : (Settings_current.display.gigascreen == SETTINGS_GIGASCREEN_LOW ? UI_TEXT_ICON_GIGA_LOW : UI_TEXT_ICON_GIGA_HIGH), UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, UI_action_change_giga_screen}, &x, &y))
    {
        switch (Settings_current.display.gigascreen)
        {
            case SETTINGS_GIGASCREEN_OFF:
                UI_set_tooltip("GigaScreen: off");
                break;
            case SETTINGS_GIGASCREEN_LOW:
                UI_set_tooltip("GigaScreen: low");
                break;
            case SETTINGS_GIGASCREEN_HIGH:
                UI_set_tooltip("GigaScreen: high");
                break;
        }
    }
    if (Settings_current.display.gigascreen != SETTINGS_GIGASCREEN_OFF)
    {
        UI_text_render(UI_TEXT_ICON_HORIZONTAL_MARK, x - UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->TOOL_BUTTON_MARGIN, y + 23.0f, UI_THEME_COLOR_SPECTRUM_GREEN);
    }

    x += 4.0f;
    UI_text_render("|", x, y - 2.0f, UI_theme_current->WINDOW_TITLE_BAR_BACKGROUND_COLOR);
    x += 4.0f;

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (UI_button_render(window, &(UI_Button){UI_TEXT_ICON_DISPLAY, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, UI_action_display_settings}, &x, &y))
    {
        UI_set_tooltip("Display settings");
    }

    x += UI_theme_current->TOOL_BUTTON_MARGIN;   
    if (UI_button_render(window, &(UI_Button){UI_TEXT_ICON_JOYSTICK, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, UI_action_joystick_settings}, &x, &y))
    {
        UI_set_tooltip("Joystick settings");
    }

    x = window->x + window->width - (UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->TOOL_BUTTON_MARGIN) * 2.0f;
    if (UI_button_render(window, &(UI_Button){window->flags & UI_WINDOW_PINNED ? UI_TEXT_ICON_PIN_ON : UI_TEXT_ICON_PIN_OFF, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, button_pin_toggle}, &x, &y))
    {
        UI_set_tooltip(window->flags & UI_WINDOW_PINNED ? "Unpin" : "Pin");
    }

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (UI_button_render(window, &(UI_Button){UI_TEXT_ICON_CROSS, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, UI_TOOL_BUTTON, UI_action_quit}, &x, &y))
    {
        UI_set_tooltip("Exit emulator");
    }

    x -= (UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->TOOL_BUTTON_MARGIN) * 2.0f;
}

static void on_close(void)
{
    Settings_current.windows.top_menu_pinned = (UI_window_top_menu.flags & UI_WINDOW_PINNED) != 0;
}

UI_Window UI_window_top_menu =
{
    NULL, 0.0f, 0.0f, 440.0f, 42.0f,
    UI_WINDOW_STAY_ON_TOP | UI_WINDOW_NO_TITLE_BAR | UI_WINDOW_FIXED_POSITION | UI_WINDOW_FIXED_SIZE | UI_WINDOW_FIXED_CENTER_X,
    render, on_close
};

void UI_window_top_menu_open(void)
{
    UI_window_top_menu.flags |= (Settings_current.windows.top_menu_pinned ? UI_WINDOW_PINNED : 0);
    UI_window_open(&UI_window_top_menu);
}
