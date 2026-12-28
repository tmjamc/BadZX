#include "ui_settings_shortcuts.h"

#include <stdio.h>
#include <string.h>
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_table.h"
#include "ui_button.h"
#include "shortcuts.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define TABLE_WIDTH        488.0f
#define TABLE_HEIGHT       310.0f // The titles and 10 actions
#define TEXT_HEIGHT        32.0f  // With its margin
#define BUTTON_WIDTH       76.0f
#define MESSAGE_SIZE       128

#define KEY_WINDOW_WIDTH   440.0f
#define KEY_WINDOW_HEIGHT  169.0f
#define CANCEL_WIDTH       80.0f

typedef enum
{
    COLUMN_ACTION,
    COLUMN_SHORTCUT,
    COLUMN_COUNT
} Column;

static UI_TableColumn columns[COLUMN_COUNT] =
{
    { "Action", 0.0f, UI_TABLE_COLUMN_AUTO_WIDTH },
    { "Shortcut", 200.0f, 0 }
};

static int shortcuts[SHORTCUTS_ACTION_COUNT]; // The ones of the settings change with OK
static char shortcut_texts[SHORTCUTS_ACTION_COUNT][SHORTCUTS_TEXT_SIZE];
static char* row_texts[SHORTCUTS_ACTION_COUNT][COLUMN_COUNT];
static UI_TableRow rows[SHORTCUTS_ACTION_COUNT];

static UI_Table table =
{
    TABLE_WIDTH, TABLE_HEIGHT, 0, COLUMN_COUNT, columns, SHORTCUTS_ACTION_COUNT, rows,
    .default_focus = true
};

static char message[MESSAGE_SIZE];
static int message_row = -1; // It's shown while this row is selected
static bool is_key_wrong = false;

static UI_Window key_window;

static void set_shortcut(int action, int shortcut)
{
    shortcuts[action] = shortcut;
    Shortcuts_get_text(shortcut, shortcut_texts[action], SHORTCUTS_TEXT_SIZE);
}

#pragma region Window that waits for the keys
static void key_window_cancel_click(void)
{
    UI_window_close(&key_window, true);
}

static void key_window_on_key(uint8_t key)
{
    if (key == KEYBOARD_KEY_SHIFT || key == KEYBOARD_KEY_CONTROL || key == KEYBOARD_KEY_ALT)
    {
        return;
    }

    const int shortcut = key | UI_key_modifiers;
    is_key_wrong = !Shortcuts_is_valid(shortcut);
    if (is_key_wrong)
    {
        return;
    }

    const int action = table.selected_row_id;
    message_row = -1;
    for (int i = 0; i < SHORTCUTS_ACTION_COUNT; i++)
    {
        if (i != action && shortcuts[i] == shortcut)
        {
            snprintf(message, sizeof(message), "%s was the shortcut of \"%s\", which has none now.", shortcut_texts[i], Shortcuts_get_name(i));
            message_row = action;
            set_shortcut(i, 0);
        }
    }

    set_shortcut(action, shortcut);
    UI_window_close(&key_window, true);
}

static void key_window_render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    char text[MESSAGE_SIZE];
    snprintf(text, sizeof(text), "Press the new shortcut of \"%s\".", Shortcuts_get_name(table.selected_row_id));
    UI_text_render(text, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);

    y += UI_theme_current->LIST_ROW_HEIGHT;
    UI_text_render(is_key_wrong ? UI_TEXT_ICON_WARNING " Not allowed. The keys of the Spectrum need Alt." : "Esc: cancel.", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - CANCEL_WIDTH;
    y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){ "Cancel", CANCEL_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, key_window_cancel_click }, &x, &y);
}

static UI_Window key_window =
{
    "Change shortcut", 0.0f, 0.0f, KEY_WINDOW_WIDTH, KEY_WINDOW_HEIGHT,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE | UI_WINDOW_ALL_KEYS,
    key_window_render,
    .on_key = key_window_on_key
};
#pragma endregion

static void load(void)
{
    for (int i = 0; i < SHORTCUTS_ACTION_COUNT; i++)
    {
        set_shortcut(i, Settings_current.shortcuts[i]);
        row_texts[i][COLUMN_ACTION] = (char*)Shortcuts_get_name(i);
        row_texts[i][COLUMN_SHORTCUT] = shortcut_texts[i];
        rows[i] = (UI_TableRow){ i, row_texts[i], false };
    }

    message_row = -1;
    table.selected_row_id = -1;
    UI_table_go_to_row(&table, 0);
    table.row_clicked_count = 0;
}

static void apply(void)
{
    memcpy(Settings_current.shortcuts, shortcuts, sizeof(shortcuts));
}

static void button_change_click(void)
{
    is_key_wrong = false;
    key_window.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    UI_window_open(&key_window);
}

static void button_remove_click(void)
{
    set_shortcut(table.selected_row_id, 0);
    message_row = -1;
}

static void button_defaults_click(void)
{
    for (int i = 0; i < SHORTCUTS_ACTION_COUNT; i++)
    {
        set_shortcut(i, Shortcuts_get_default(i));
    }
    message_row = -1;
}

static void render(const UI_Window* window, float x, float y)
{
    const float left_x = x;
    const float top_y = y;

    UI_table_render(window, &table, &x, &y);

    if (table.row_clicked_count == 2)
    {
        button_change_click();
    }
    table.row_clicked_count = 0;

    UI_text_render(message_row >= 0 && message_row == table.selected_row_id ? message : "Double click an action to change its shortcut.",
        left_x, top_y + TABLE_HEIGHT + UI_theme_current->CONTROLS_MARGIN, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
}

static void render_buttons(const UI_Window* window, float x, float y)
{
    const uint16_t remove_flags = (uint16_t)(UI_BUTTON_TEXT_CENTER | (shortcuts[table.selected_row_id] != 0 ? 0 : UI_BUTTON_DISABLED));
    UI_button_render(window, &(UI_Button){ "Change", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_change_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Remove", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, remove_flags, button_remove_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Defaults", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_defaults_click }, &x, &y);
}

UI_SettingsPage UI_settings_shortcuts =
{
    UI_TEXT_ICON_KEYBOARD " Shortcuts", TABLE_WIDTH, TABLE_HEIGHT + TEXT_HEIGHT, load, NULL, render, render_buttons, NULL, apply
};
