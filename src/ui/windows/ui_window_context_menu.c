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
#include "spectrum.h"
#include "divmmc.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MIN_BUTTON_WIDTH         250.0f
#define ITEM_WIDTH               200.0f // Of the longest item, with its space before the shortcut
#define ITEM_COUNT               21     // Without the one that stops a playback nor the ones of the DivMMC
#define SEPARATOR_COUNT          4
#define ITEM_GAP                 2.0f
#define COMPACT_ITEM_HEIGHT      21.0f
#define COMPACT_SEPARATOR_MARGIN 4.0f

#ifdef __APPLE__
#define SHORTCUT_FULL_SCREEN "Ctrl + Cmd + F" // Without another one in the settings
#define SHORTCUT_EXIT        "Cmd + Q"
#else
#define SHORTCUT_FULL_SCREEN ""
#define SHORTCUT_EXIT        "Alt + F4"
#endif

static float button_width = MIN_BUTTON_WIDTH;
static bool compact = false; // The items closer together, as they don't fit in the smallest windows

static inline void render_shortcut(const char* shortcut, float x, float y)
{
    UI_text_render(shortcut, x + button_width - UI_text_width(shortcut) - UI_theme_current->BUTTON_LEFT_PADDING, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
}

static float get_item_height(void)
{
    return compact ? COMPACT_ITEM_HEIGHT : UI_theme_current->BUTTON_HEIGHT + ITEM_GAP;
}

static float get_separator_margin(void)
{
    return compact ? COMPACT_SEPARATOR_MARGIN : UI_theme_current->CONTROLS_MARGIN;
}

static float get_menu_height(void)
{
    const int item_count = ITEM_COUNT + (Rzx_playing ? 1 : 0) + (DivMMC_connected || Spectrum_has_magic_button() ? 1 : 0) + (Settings_current.devices.divmmc ? 1 : 0);
    return get_item_height() * (float)item_count + (get_separator_margin() * 2.0f + ITEM_GAP) * SEPARATOR_COUNT + UI_theme_current->CONTROLS_MARGIN * 2.0f;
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
    const float height = compact ? COMPACT_ITEM_HEIGHT : UI_theme_current->BUTTON_HEIGHT;
    float button_x = x;
    UI_button_render(window, &(UI_Button){ text, button_width, height, UI_BUTTON_TRANSPARENT, action }, &button_x, y);

    if (shortcut != NULL)
    {
        render_shortcut(shortcut, x, *y + UI_theme_current->BUTTON_TOP_PADDING);
    }

    *y += get_item_height();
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
    *y += get_separator_margin();
    UI_line_render(x, *y, x + button_width, *y, UI_theme_current->TOOL_BUTTON_HOVER_BACKGROUND_COLOR);
    *y += ITEM_GAP;
    *y += get_separator_margin();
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
    render_action(window, "      Rewind", UI_action_rewind, SHORTCUTS_ACTION_REWIND, left_x, &y);
    render_action(window, "      Take screenshot", UI_action_screenshot, SHORTCUTS_ACTION_SCREENSHOT, left_x, &y);
    render_action(window, "      Reset", UI_action_reset, SHORTCUTS_ACTION_RESET, left_x, &y);
    if (DivMMC_connected)
    {
        render_action(window, "      NMI button", UI_action_nmi, SHORTCUTS_ACTION_NMI, left_x, &y);
    }
    else if (Spectrum_has_magic_button())
    {
        render_action(window, "      Magic button", UI_action_nmi, SHORTCUTS_ACTION_NMI, left_x, &y);
    }
    render_action(window, "      Pokes", UI_action_pokes, SHORTCUTS_ACTION_POKES, left_x, &y);

    // Only while a recording plays (the menu is taller then)
    if (Rzx_playing)
    {
        render_item(window, Rzx_reviewing ? (Rzx_review_modified ? "      Save the recording" : "      Close the recording") : "      Stop playback", UI_action_stop_rzx, NULL, left_x, &y);
    }

    render_separator(left_x, &y);

    render_action(window, "      Tape manager", UI_action_tape_manager, SHORTCUTS_ACTION_TAPE_MANAGER, left_x, &y);
    render_action(window, "      Floppy disk manager", UI_action_disk_manager, SHORTCUTS_ACTION_DISK_MANAGER, left_x, &y);
    if (Settings_current.devices.divmmc)
    {
        render_item(window, "      SD card manager", UI_action_card_manager, NULL, left_x, &y);
    }
    render_action(window, "      Sound manager", UI_action_sound_manager, SHORTCUTS_ACTION_SOUND_MANAGER, left_x, &y);
    render_action(window, "      RZX Recording manager", UI_action_rzx_manager, SHORTCUTS_ACTION_RZX_MANAGER, left_x, &y);
    render_item(window, "      ZX Printer", UI_action_printer, NULL, left_x, &y);
    render_action(window, "      Keyboard", UI_action_keyboard, SHORTCUTS_ACTION_KEYBOARD, left_x, &y);
    render_action(window, "      Debugger", UI_action_debugger, SHORTCUTS_ACTION_DEBUGGER, left_x, &y);
    render_item(window, "      Memory search", UI_action_memory_search, NULL, left_x, &y);

    render_separator(left_x, &y);

    render_action(window, Settings_current.display.full_screen ? UI_TEXT_ICON_CHECKMARK " Full screen" : "      Full screen", UI_action_toggle_full_screen, SHORTCUTS_ACTION_FULL_SCREEN, left_x, &y);
    render_action(window, Settings_current.windows.ui_detached ? UI_TEXT_ICON_CHECKMARK " UI Detached" : "      UI Detached", UI_action_toggle_detach_ui, SHORTCUTS_ACTION_DETACH_UI, left_x, &y);
    render_action(window, Settings_current.display.gigascreen ? (Settings_current.display.gigascreen == 1 ? UI_TEXT_ICON_CHECKMARK " GigaScreen: low" : UI_TEXT_ICON_FLASH " GigaScreen: high") : UI_TEXT_ICON_CROSS " GigaScreen: off", UI_action_change_giga_screen, SHORTCUTS_ACTION_GIGASCREEN, left_x, &y);

    render_separator(left_x, &y);

    render_action(window, "      Settings", UI_action_settings, SHORTCUTS_ACTION_SETTINGS, left_x, &y);

    render_separator(left_x, &y);

    render_action(window, "      Help", UI_action_help, SHORTCUTS_ACTION_HELP, left_x, &y);
    render_item(window, "      About BadZX", UI_action_about, NULL, left_x, &y);
    render_item(window, "      Exit emulator", UI_action_quit, SHORTCUT_EXIT, left_x, &y);

    // The items change with the RZX playback, also while the menu is open
    window->height = y + UI_theme_current->CONTROLS_MARGIN - window->y;
}

UI_Window UI_window_context_menu =
{
    NULL, 0.0f, 0.0f, 0.0f, 0.0f,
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
    compact = false;
    compact = get_menu_height() > UI_viewport_height;
    UI_window_context_menu.height = get_menu_height();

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
