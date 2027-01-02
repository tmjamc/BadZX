#include "ui_window_context_menu.h"

#include <stdio.h>
#include "compiler.h"
#include "platform.h"
#include "ui_actions.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "ui_button.h"
#include "ui_focus.h"
#include "ui_line.h"
#include "ui_rect.h"
#include "ui_text.h"
#include "settings.h"
#include "rzx.h"
#include "spectrum.h"
#include "divmmc.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define ITEMS_MAX     16
#define ITEM_GAP      2.0f
#define SHORTCUT_GAP  30.0f // At least, between a text and its shortcut
#define SUBMENU_MARK  "\u203a"
#define NO_ITEM       (-1)
#define SUBMENU_DELAY (PLATFORM_TICKS_PER_SECOND / 4) // With the mouse over another item, so it can cross them on its way to the submenu

#ifdef __APPLE__
#define SHORTCUT_FULL_SCREEN "Ctrl + Cmd + F" // Without another one in the settings
#define SHORTCUT_EXIT        "Cmd + Q"
#else
#define SHORTCUT_FULL_SCREEN ""
#define SHORTCUT_EXIT        "Alt + F4"
#endif

typedef struct
{
    const char* text; // NULL for the line between two groups
    void (*action)(void);
    char shortcut[SHORTCUTS_TEXT_SIZE];
    bool is_submenu; // The action opens it
} Item;

typedef struct
{
    Item items[ITEMS_MAX];
    int count;
} Menu;

typedef void (*FillMenu)(Menu* menu);

static FillMenu fill_submenu = NULL; // The items of the open one
static int submenu_item = NO_ITEM;   // Its item in the menu
static int focused_item = NO_ITEM;   // Of the menu, with the keys
static int hovered_item = NO_ITEM;
static int64_t hovered_tick;
static bool hover_pending = false; // The mouse hasn't been long enough over the item
static int last_mouse_x;
static int last_mouse_y;
static float viewport_width;
static float viewport_height;

static void open_managers(void);
static void open_tools(void);
static void open_view(void);
static void render(UI_Window* window);
static void on_key(uint8_t key);
static void render_submenu(UI_Window* window);
static void on_submenu_key(uint8_t key);
static void on_submenu_close(void);

UI_Window UI_window_context_menu =
{
    NULL, 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_NO_TITLE_BAR | UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE | UI_WINDOW_FIXED_POSITION | UI_WINDOW_CLOSE_MODAL_ON_CLICK | UI_WINDOW_ARROWS_MOVE_FOCUS,
    render,
    .on_key = on_key
};

static UI_Window submenu_window =
{
    NULL, 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_NO_TITLE_BAR | UI_WINDOW_MODAL | UI_WINDOW_POPUP | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE | UI_WINDOW_FIXED_POSITION | UI_WINDOW_CLOSE_MODAL_ON_CLICK | UI_WINDOW_ARROWS_MOVE_FOCUS,
    render_submenu,
    .on_close = on_submenu_close,
    .on_key = on_submenu_key,
    .menu = &UI_window_context_menu
};

#pragma region Items
static Item* add_item(Menu* menu, const char* text, void (*action)(void))
{
    Item* item = &menu->items[menu->count++];
    *item = (Item){ .text = text, .action = action };
    return item;
}

static void add_action(Menu* menu, const char* text, void (*action)(void), Shortcuts_Action shortcut)
{
    Item* item = add_item(menu, text, action);
    Shortcuts_get_text(Settings_current.shortcuts[shortcut], item->shortcut, sizeof(item->shortcut));
    if (shortcut == SHORTCUTS_ACTION_FULL_SCREEN && item->shortcut[0] == '\0')
    {
        snprintf(item->shortcut, sizeof(item->shortcut), "%s", SHORTCUT_FULL_SCREEN);
    }
}

static void add_separator(Menu* menu)
{
    add_item(menu, NULL, NULL);
}

static void fill_menu(Menu* menu)
{
    menu->count = 0;

    add_action(menu, "Open media", UI_action_open_media, SHORTCUTS_ACTION_OPEN_MEDIA);
    add_action(menu, "Save snapshot", UI_action_save_media, SHORTCUTS_ACTION_SAVE_SNAPSHOT);
    add_action(menu, "Rewind", UI_action_rewind, SHORTCUTS_ACTION_REWIND);
    add_action(menu, "Reset", UI_action_reset, SHORTCUTS_ACTION_RESET);
    if (DivMMC_connected || Spectrum_has_magic_button())
    {
        add_action(menu, DivMMC_connected ? "NMI button" : "Magic button", UI_action_nmi, SHORTCUTS_ACTION_NMI);
    }
    if (Rzx_playing)
    {
        add_item(menu, Rzx_reviewing ? (Rzx_review_modified ? "Save the recording" : "Close the recording") : "Stop playback", UI_action_stop_rzx);
    }

    add_separator(menu);

    add_item(menu, "Managers", open_managers)->is_submenu = true;
    add_item(menu, "Tools", open_tools)->is_submenu = true;
    add_item(menu, "View", open_view)->is_submenu = true;

    add_separator(menu);

    add_action(menu, "Settings", UI_action_settings, SHORTCUTS_ACTION_SETTINGS);
    add_action(menu, "Help", UI_action_help, SHORTCUTS_ACTION_HELP);
    add_item(menu, "About BadZX", UI_action_about);
    snprintf(add_item(menu, "Exit emulator", UI_action_quit)->shortcut, SHORTCUTS_TEXT_SIZE, "%s", SHORTCUT_EXIT);
}

static void fill_managers(Menu* menu)
{
    menu->count = 0;

    add_action(menu, "Tape manager", UI_action_tape_manager, SHORTCUTS_ACTION_TAPE_MANAGER);
    add_action(menu, "Floppy disk manager", UI_action_disk_manager, SHORTCUTS_ACTION_DISK_MANAGER);
    if (Settings_current.devices.divmmc)
    {
        add_item(menu, "SD card manager", UI_action_card_manager);
    }
    add_action(menu, "Sound manager", UI_action_sound_manager, SHORTCUTS_ACTION_SOUND_MANAGER);
    add_action(menu, "RZX Recording manager", UI_action_rzx_manager, SHORTCUTS_ACTION_RZX_MANAGER);
}

static void fill_tools(Menu* menu)
{
    menu->count = 0;

    add_action(menu, "Keyboard", UI_action_keyboard, SHORTCUTS_ACTION_KEYBOARD);
    add_item(menu, "ZX Printer", UI_action_printer);
    add_action(menu, "Take screenshot", UI_action_screenshot, SHORTCUTS_ACTION_SCREENSHOT);
    add_action(menu, "Pokes", UI_action_pokes, SHORTCUTS_ACTION_POKES);
    add_item(menu, "Memory search", UI_action_memory_search);
    add_action(menu, "Debugger", UI_action_debugger, SHORTCUTS_ACTION_DEBUGGER);
}

static void fill_view(Menu* menu)
{
    menu->count = 0;

    const int gigascreen = Settings_current.display.gigascreen;
    add_action(menu, Settings_current.display.full_screen ? UI_TEXT_ICON_CHECKMARK " Full screen" : "      Full screen", UI_action_toggle_full_screen, SHORTCUTS_ACTION_FULL_SCREEN);
    add_action(menu, Settings_current.windows.ui_detached ? UI_TEXT_ICON_CHECKMARK " UI Detached" : "      UI Detached", UI_action_toggle_detach_ui, SHORTCUTS_ACTION_DETACH_UI);
    add_action(menu, gigascreen ? (gigascreen == 1 ? UI_TEXT_ICON_CHECKMARK " GigaScreen: low" : UI_TEXT_ICON_FLASH " GigaScreen: high") : UI_TEXT_ICON_CROSS " GigaScreen: off", UI_action_change_giga_screen, SHORTCUTS_ACTION_GIGASCREEN);
}
#pragma endregion

#pragma region Size and drawing
static float get_item_height(const Item* item)
{
    return item->text != NULL ? UI_theme_current->BUTTON_HEIGHT + ITEM_GAP : UI_theme_current->CONTROLS_MARGIN * 2.0f + ITEM_GAP;
}

// From the top of the window to an item or, with the count of items, to the end of the last one
static float get_item_offset(const Menu* menu, int index)
{
    float offset = UI_theme_current->CONTROLS_MARGIN;
    for (int i = 0; i < index; i++)
    {
        offset += get_item_height(&menu->items[i]);
    }
    return offset;
}

static float get_menu_height(const Menu* menu)
{
    return get_item_offset(menu, menu->count) + UI_theme_current->CONTROLS_MARGIN;
}

// Sets the size of a window for its items, and moves it to be inside the screen
static void place_window(UI_Window* window, const Menu* menu, float x, float y)
{
    float width = 0.0f;
    for (int i = 0; i < menu->count; i++)
    {
        const Item* item = &menu->items[i];
        if (item->text != NULL)
        {
            const float shortcut_width = UI_text_width(item->is_submenu ? SUBMENU_MARK : item->shortcut);
            width = max(width, UI_text_width(item->text) + (shortcut_width > 0.0f ? SHORTCUT_GAP + shortcut_width : 0.0f));
        }
    }

    window->width = width + (UI_theme_current->BUTTON_LEFT_PADDING + UI_theme_current->CONTROLS_MARGIN) * 2.0f;
    window->height = get_menu_height(menu);
    window->x = max(min(x, UI_viewport_width - window->width), 0.0f);
    window->y = max(min(y, UI_viewport_height - window->height), 0.0f);
}

// Returns the item under the mouse. The one of the open submenu is highlighted
static int render_items(const UI_Window* window, const Menu* menu, int highlighted_item)
{
    const float left_x = window->x + UI_theme_current->CONTROLS_MARGIN;
    const float width = window->width - UI_theme_current->CONTROLS_MARGIN * 2.0f;
    float y = window->y + UI_theme_current->CONTROLS_MARGIN;
    int item_under_mouse = NO_ITEM;

    for (int i = 0; i < menu->count; i++)
    {
        const Item* item = &menu->items[i];
        if (item->text == NULL)
        {
            const float line_y = y + UI_theme_current->CONTROLS_MARGIN;
            UI_line_render(left_x, line_y, left_x + width, line_y, UI_theme_current->TOOL_BUTTON_HOVER_BACKGROUND_COLOR);
        }
        else
        {
            if (i == highlighted_item)
            {
                UI_rect_fill(left_x, y, width, UI_theme_current->BUTTON_HEIGHT, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR);
            }

            if (window == &UI_window_context_menu && UI_focus_is_next_marked(window))
            {
                focused_item = i;
            }

            float x = left_x;
            if (UI_button_render(window, &(UI_Button){ item->text, width, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TRANSPARENT, item->action }, &x, &y))
            {
                item_under_mouse = i;
            }

            const char* shortcut = item->is_submenu ? SUBMENU_MARK : item->shortcut;
            UI_text_render(shortcut, left_x + width - UI_text_width(shortcut) - UI_theme_current->BUTTON_LEFT_PADDING, y + UI_theme_current->BUTTON_TOP_PADDING, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        }

        y += get_item_height(item);
    }

    return item_under_mouse;
}
#pragma endregion

#pragma region Submenus
static bool is_submenu_open(void)
{
    return UI_window_find_index(&submenu_window) != -1;
}

static void on_submenu_close(void)
{
    submenu_item = NO_ITEM;
}

// Next to its item in the menu. With the keys, its first item has the focus
static void open_submenu(void (*action)(void), FillMenu fill)
{
    Menu menu;
    fill_menu(&menu);
    for (int i = 0; i < menu.count; i++)
    {
        if (menu.items[i].action == action)
        {
            submenu_item = i;
        }
    }

    const bool with_keys = focused_item == submenu_item && UI_window_context_menu.focus_visible;
    const float y = UI_window_context_menu.y + get_item_offset(&menu, submenu_item) - UI_theme_current->CONTROLS_MARGIN;

    fill_submenu = fill;
    Menu submenu;
    fill_submenu(&submenu);
    place_window(&submenu_window, &submenu, UI_window_context_menu.x + UI_window_context_menu.width, y);
    if (UI_window_context_menu.x + UI_window_context_menu.width + submenu_window.width > UI_viewport_width)
    {
        submenu_window.x = max(UI_window_context_menu.x - submenu_window.width, 0.0f);
    }

    UI_window_open(&submenu_window);
    submenu_window.focus = with_keys ? 1 : 0;
    submenu_window.focus_visible = with_keys;
    hover_pending = false;
}

static void open_managers(void)
{
    open_submenu(open_managers, fill_managers);
}

static void open_tools(void)
{
    open_submenu(open_tools, fill_tools);
}

static void open_view(void)
{
    open_submenu(open_view, fill_view);
}

// The mouse over an item opens its submenu, or closes the one of another. A still mouse doesn't change what the keys do
static void update_hover(const Menu* menu, int item)
{
    const bool mouse_moved = UI_mouse_x != last_mouse_x || UI_mouse_y != last_mouse_y;
    last_mouse_x = UI_mouse_x;
    last_mouse_y = UI_mouse_y;

    if (mouse_moved && item != hovered_item)
    {
        hovered_item = item;
        hovered_tick = Platform_get_ticks();
        hover_pending = item != NO_ITEM;
    }

    if (!hover_pending || Platform_get_ticks() - hovered_tick < SUBMENU_DELAY)
    {
        return;
    }

    hover_pending = false;
    if (hovered_item == submenu_item)
    {
        return;
    }

    if (menu->items[hovered_item].is_submenu)
    {
        UI_focus_reset(&UI_window_context_menu);
        menu->items[hovered_item].action();
    }
    else if (is_submenu_open())
    {
        UI_window_close(&submenu_window, true);
    }
}
#pragma endregion

#pragma region Windows
static void render(UI_Window* window)
{
    // It can be out of the screen now
    if (viewport_width != UI_viewport_width || viewport_height != UI_viewport_height)
    {
        UI_window_context_menu_close();
        return;
    }

    // The items change with the RZX playback, also while the menu is open
    Menu menu;
    fill_menu(&menu);
    window->height = get_menu_height(&menu);

    focused_item = NO_ITEM;
    if (UI_window_render(window))
    {
        update_hover(&menu, render_items(window, &menu, submenu_item));
    }
}

static void on_key(uint8_t key)
{
    if (key != KEYBOARD_KEY_RIGHT || focused_item == NO_ITEM)
    {
        return;
    }

    Menu menu;
    fill_menu(&menu);
    if (menu.items[focused_item].is_submenu)
    {
        menu.items[focused_item].action();
    }
}

static void render_submenu(UI_Window* window)
{
    if (UI_window_render(window))
    {
        Menu menu;
        fill_submenu(&menu);
        render_items(window, &menu, NO_ITEM);
    }
}

static void on_submenu_key(uint8_t key)
{
    if (key == KEYBOARD_KEY_LEFT)
    {
        UI_window_close(&submenu_window, true);
    }
}

void UI_window_context_menu_open(void)
{
    if (UI_modal_count && UI_window_find_index(&UI_window_context_menu) == -1)
    {
        return;
    }

    UI_window_close(&submenu_window, true);

    Menu menu;
    fill_menu(&menu);
    place_window(&UI_window_context_menu, &menu, (float)UI_mouse_x, (float)UI_mouse_y);

    viewport_width = UI_viewport_width;
    viewport_height = UI_viewport_height;
    last_mouse_x = UI_mouse_x;
    last_mouse_y = UI_mouse_y;
    hovered_item = NO_ITEM;
    hover_pending = false;

    UI_window_open(&UI_window_context_menu);
}

void UI_window_context_menu_close(void)
{
    UI_window_close(&submenu_window, true);
    UI_window_close(&UI_window_context_menu, true);
}
#pragma endregion
