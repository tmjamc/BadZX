#include "ui_window_context_menu.h"

#include "ui_actions.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "ui_button.h"
#include "ui_line.h"
#include "ui_text.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define BUTTON_WIDTH      250.0f

static inline void render_shortcut(const char* shortcut, float x, float y)
{
    UI_text_render(shortcut, x + BUTTON_WIDTH - UI_text_length(shortcut) - UI_theme_current->BUTTON_LEFT_PADDING, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->CONTROLS_MARGIN;
    float y = window->y + UI_theme_current->CONTROLS_MARGIN;

    const float left_x = x;

    UI_button_render(window, &(UI_Button){"      Open media", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_open_media}, &x, &y);
    x = left_x;
    y += 2.0f;
    render_shortcut("F3", x, y);

    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){"      Save snapshot", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_save_media}, &x, &y);
    x = left_x;
    y += 2.0f;
    render_shortcut("F2", x, y);

    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){"      Reset", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_reset}, &x, &y);
    x = left_x;
    y += 2.0f;
    render_shortcut("F5", x, y);

    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){"      Select model", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_select_model}, &x, &y);
    x = left_x;
    y += 2.0f;
    render_shortcut("F9", x, y);

    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    UI_line_render(x, y, x + BUTTON_WIDTH, y, UI_theme_current->TOOL_BUTTON_HOVER_BACKGROUND_COLOR);
    y += 2.0f;
    
    x = left_x;
    y += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){"      Tape manager", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_tape_manager}, &x, &y);
    x = left_x;
    y += 2.0f;
    render_shortcut("F8", x, y);
    
    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){"      Floppy disk manager", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_disk_manager}, &x, &y);
    y += 2.0f;
    
    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){"      Sound manager", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_sound_manager}, &x, &y);
    y += 2.0f;
    
    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    UI_line_render(x, y, x + BUTTON_WIDTH, y, UI_theme_current->TOOL_BUTTON_HOVER_BACKGROUND_COLOR);
    y += 2.0f;

    x = left_x;
    y += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){Settings_current.display.full_screen ? UI_TEXT_ICON_CHECKMARK " Full screen" : "      Full screen", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_toggle_full_screen}, &x, &y);
    x = left_x;
    y += 2.0f;
    render_shortcut("F11", x, y);

    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){Settings_current.windows.ui_detached ? UI_TEXT_ICON_CHECKMARK " UI Detached" : "      UI Detached", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_toggle_detach_ui}, &x, &y);
    y += 2.0f;

    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){Settings_current.display.gigascreen ? (Settings_current.display.gigascreen == 1 ? UI_TEXT_ICON_CHECKMARK " GigaScreen: low" : UI_TEXT_ICON_FLASH " GigaScreen: high") : UI_TEXT_ICON_CROSS " GigaScreen: off", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_change_giga_screen}, &x, &y);
    y += 2.0f;
    
    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    UI_line_render(x, y, x + BUTTON_WIDTH, y, UI_theme_current->TOOL_BUTTON_HOVER_BACKGROUND_COLOR);
    y += 2.0f;
    
    x = left_x;
    y += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){"      Display settings", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_display_settings}, &x, &y);
    y += 2.0f;
    
    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){"      Joystick settings", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_joystick_settings}, &x, &y);
    y += 2.0f;
    
    x = left_x;
    y += UI_theme_current->BUTTON_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    UI_line_render(x, y, x + BUTTON_WIDTH, y, UI_theme_current->TOOL_BUTTON_HOVER_BACKGROUND_COLOR);
    y += 2.0f;
    
    x = left_x;
    y += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){"      Exit emulator", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, UI_action_quit}, &x, &y);
    x = left_x;
    y += 2.0f;
    render_shortcut("Alt + F4", x, y);    
}

UI_Window UI_window_context_menu =
{
    NULL, 0.0f, 0.0f, 0, 446.0f,
    UI_WINDOW_NO_TITLE_BAR | UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE | UI_WINDOW_CLOSE_MODAL_ON_CLICK,
    render
};

void UI_window_context_menu_open(void)
{
    if (UI_modal_count && UI_window_find_index(&UI_window_context_menu) == -1)
    {
        return;
    }

    UI_window_context_menu.x = (float)UI_mouse_x;
    UI_window_context_menu.y = (float)UI_mouse_y;
    UI_window_context_menu.width = BUTTON_WIDTH + UI_theme_current->CONTROLS_MARGIN * 2.0f;

    if (UI_window_context_menu.x + UI_window_context_menu.width >= UI_viewport_width)
    {
        UI_window_context_menu.x = UI_viewport_width - UI_window_context_menu.width;
    }

    if (UI_window_context_menu.y + UI_window_context_menu.height >= UI_viewport_height)
    {
        UI_window_context_menu.y = UI_viewport_height - UI_window_context_menu.height;
    }

    UI_window_open(&UI_window_context_menu);
}
