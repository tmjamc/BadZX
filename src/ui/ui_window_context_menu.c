#include "ui_window_context_menu.h"

#include <stdio.h>
#include "ui_actions.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "ui_button.h"
#include "ui_line.h"
#include "ui_text.h"
#include "settings.h"
#include "rzx.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MIN_BUTTON_WIDTH  250.0f
#define ITEM_WIDTH        200.0f // Of the longest item, with its space before the shortcut
#define MENU_HEIGHT       566.0f // Without the item that stops a playback; render sets the height of the items drawn

#ifdef __APPLE__
#define SHORTCUT_FULL_SCREEN "Ctrl + Cmd + F" // Without another one in the settings
#define SHORTCUT_EXIT        "Cmd + Q"
#else
#define SHORTCUT_FULL_SCREEN ""
#define SHORTCUT_EXIT        "Alt + F4"
#endif

static float button_width = MIN_BUTTON_WIDTH;

static inline void render_shortcut(const char* shortcut, float x, float y)
{
    UI_text_render(shortcut, x + button_width - UI_text_width(shortcut) - UI_theme_current->BUTTON_LEFT_PADDING, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
}

static void get_shortcut_text(Shortcuts_Action action, char* text)
{
    Shortcuts_get_text(Settings_current.shortcuts[action], text, SHORTCUTS_TEXT_SIZE);
    if (action == SHORTCUTS_ACTION_FULL_SCREEN && text[0] == '\0')
    {
        snprintf(text, SHORTCUTS_TEXT_SIZE, "%s", SHORTCUT_FULL_SCREEN);
    }
}

// Draws a menu item at y, with its shortcut (NULL for none), and moves y to the next item.
static void render_item(UI_Window* window, const char* text, void (*action)(void), const char* shortcut, float x, float* y)
{
    float button_x = x;
    UI_button_render(window, &(UI_Button){ text, button_width, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, action }, &button_x, y);
    *y += 2.0f;

    if (shortcut != NULL)
    {
        render_shortcut(shortcut, x, *y);
    }

    *y += UI_theme_current->BUTTON_HEIGHT;
}

static void render_action(UI_Window* window, const char* text, void (*action)(void), Shortcuts_Action shortcut, float x, float* y)
{
    char shortcut_text[SHORTCUTS_TEXT_SIZE];
    get_shortcut_text(shortcut, shortcut_text);
    render_item(window, text, action, shortcut_text, x, y);
}

// Draws the line between two groups of items, and moves y to the next item.
static void render_separator(float x, float* y)
{
    *y += UI_theme_current->CONTROLS_MARGIN;
    UI_line_render(x, *y, x + button_width, *y, UI_theme_current->TOOL_BUTTON_HOVER_BACKGROUND_COLOR);
    *y += 2.0f;
    *y += UI_theme_current->CONTROLS_MARGIN;
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    const float left_x = window->x + UI_theme_current->CONTROLS_MARGIN;
    float y = window->y + UI_theme_current->CONTROLS_MARGIN;

    render_action(window, "      Open media", UI_action_open_media, SHORTCUTS_ACTION_OPEN_MEDIA, left_x, &y);
    render_action(window, "      Save snapshot", UI_action_save_media, SHORTCUTS_ACTION_SAVE_SNAPSHOT, left_x, &y);
    render_action(window, "      Reset", UI_action_reset, SHORTCUTS_ACTION_RESET, left_x, &y);
    render_action(window, "      Select model", UI_action_select_model, SHORTCUTS_ACTION_SELECT_MODEL, left_x, &y);
    render_action(window, "      Pokes", UI_action_pokes, SHORTCUTS_ACTION_POKES, left_x, &y);

    // Only while a recording plays (the menu is taller then)
    if (Rzx_playing)
    {
        render_item(window, "      Stop playback", UI_action_stop_rzx, NULL, left_x, &y);
    }

    render_separator(left_x, &y);

    render_action(window, "      Tape manager", UI_action_tape_manager, SHORTCUTS_ACTION_TAPE_MANAGER, left_x, &y);
    render_action(window, "      Floppy disk manager", UI_action_disk_manager, SHORTCUTS_ACTION_DISK_MANAGER, left_x, &y);
    render_action(window, "      Sound manager", UI_action_sound_manager, SHORTCUTS_ACTION_SOUND_MANAGER, left_x, &y);
    render_action(window, "      RZX Recording manager", UI_action_rzx_manager, SHORTCUTS_ACTION_RZX_MANAGER, left_x, &y);
    render_action(window, "      Keyboard", UI_action_keyboard, SHORTCUTS_ACTION_KEYBOARD, left_x, &y);

    render_separator(left_x, &y);

    render_action(window, Settings_current.display.full_screen ? UI_TEXT_ICON_CHECKMARK " Full screen" : "      Full screen", UI_action_toggle_full_screen, SHORTCUTS_ACTION_FULL_SCREEN, left_x, &y);
    render_action(window, Settings_current.windows.ui_detached ? UI_TEXT_ICON_CHECKMARK " UI Detached" : "      UI Detached", UI_action_toggle_detach_ui, SHORTCUTS_ACTION_DETACH_UI, left_x, &y);
    render_action(window, Settings_current.display.gigascreen ? (Settings_current.display.gigascreen == 1 ? UI_TEXT_ICON_CHECKMARK " GigaScreen: low" : UI_TEXT_ICON_FLASH " GigaScreen: high") : UI_TEXT_ICON_CROSS " GigaScreen: off", UI_action_change_giga_screen, SHORTCUTS_ACTION_GIGASCREEN, left_x, &y);

    render_separator(left_x, &y);

    render_action(window, "      Settings", UI_action_settings, SHORTCUTS_ACTION_SETTINGS, left_x, &y);

    render_separator(left_x, &y);

    render_action(window, "      Help", UI_action_help, SHORTCUTS_ACTION_HELP, left_x, &y);
    render_item(window, "      Exit emulator", UI_action_quit, SHORTCUT_EXIT, left_x, &y);

    // The items change with the RZX playback, also while the menu is open
    window->height = y + UI_theme_current->CONTROLS_MARGIN - window->y;
}

UI_Window UI_window_context_menu =
{
    NULL, 0.0f, 0.0f, 0, MENU_HEIGHT,
    UI_WINDOW_NO_TITLE_BAR | UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE | UI_WINDOW_CLOSE_MODAL_ON_CLICK | UI_WINDOW_ARROWS_MOVE_FOCUS,
    render
};

void UI_window_context_menu_open(void)
{
    if (UI_modal_count && UI_window_find_index(&UI_window_context_menu) == -1)
    {
        return;
    }

    button_width = MIN_BUTTON_WIDTH;
    for (int i = 0; i < SHORTCUTS_ACTION_COUNT; i++)
    {
        char text[SHORTCUTS_TEXT_SIZE];
        get_shortcut_text(i, text);
        button_width = max(button_width, ITEM_WIDTH + UI_text_width(text) + UI_theme_current->BUTTON_LEFT_PADDING);
    }

    UI_window_context_menu.x = (float)UI_mouse_x;
    UI_window_context_menu.y = (float)UI_mouse_y;
    UI_window_context_menu.width = button_width + UI_theme_current->CONTROLS_MARGIN * 2.0f;
    UI_window_context_menu.height = MENU_HEIGHT + (Rzx_playing ? UI_theme_current->BUTTON_HEIGHT + 2.0f : 0.0f);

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
