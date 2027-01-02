#include "ui_hex_edit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "keyboard.h"
#include "ui_main.h"
#include "ui_edit.h"
#include "ui_rect.h"
#include "ui_text.h"
#include "ui_theme.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define DIGITS_MAX      4
#define CHARACTER_WIDTH 8.0f
#define ROW_HEIGHT      18.0f

#define HEX_DIGITS      "0123456789abcdefABCDEF"

static void on_accept(void);
static void on_change(void);
static bool on_key(uint8_t key);

static char typed[DIGITS_MAX + 1] = "";
static UI_Edit edit = { typed, .on_accept = on_accept, .on_change = on_change, .on_key = on_key };
static UI_HexWrite edit_write = NULL;
static UI_HexMove edit_move = NULL;
static int edit_index = 0;

// What writes it can go on with another one
static void on_accept(void)
{
    const int value = UI_hex_read(typed);
    UI_hex_edit_stop();
    if (value != UI_HEX_NO_VALUE)
    {
        edit_write(edit_index, (uint16_t)value);
    }
}

static void on_change(void)
{
    // Only digits are left, and always at the end
    size_t length = 0;
    for (const char* p = typed; *p != 0; p++)
    {
        if (strchr(HEX_DIGITS, *p) != NULL)
        {
            typed[length++] = *p;
        }
    }
    typed[length] = 0;
    edit.caret_position = (int)length;
    edit.caret_start = (int)length;

    if ((int)length == edit.max_length)
    {
        on_accept();
    }
}

static bool on_key(uint8_t key)
{
    switch (key)
    {
        case KEYBOARD_KEY_LEFT:
        case KEYBOARD_KEY_RIGHT:
        case KEYBOARD_KEY_UP:
        case KEYBOARD_KEY_DOWN:
        case KEYBOARD_KEY_PAGE_UP:
        case KEYBOARD_KEY_PAGE_DOWN:
            if (edit_move != NULL)
            {
                edit_move(edit_index, key);
            }
            return true;

        case KEYBOARD_KEY_HOME:
        case KEYBOARD_KEY_END:
            return true;

        default:
            return false;
    }
}

void UI_hex_edit_start(UI_HexWrite write, int index, int digits, UI_HexMove move)
{
    typed[0] = 0;
    edit.caret_position = 0;
    edit.caret_start = 0;
    edit.has_undo = false;
    edit.max_length = digits;
    edit_write = write;
    edit_move = move;
    edit_index = index;
    UI_active_editor = &edit;
}

void UI_hex_edit_stop(void)
{
    if (UI_active_editor == &edit)
    {
        UI_active_editor = NULL;
    }
}

bool UI_hex_edit_is_active(UI_HexWrite write, int index)
{
    return UI_active_editor == &edit && edit_write == write && edit_index == index;
}

void UI_hex_edit_render(uint16_t value, float x, float y)
{
    char text[DIGITS_MAX + 1];
    const int length = (int)strlen(typed);
    if (length == 0)
    {
        snprintf(text, sizeof(text), "%0*X", edit.max_length, value);
    }
    else
    {
        snprintf(text, sizeof(text), "%s____", typed);
        text[edit.max_length] = 0;
    }

    const float width = (float)edit.max_length * CHARACTER_WIDTH;
    UI_rect_fill(x - 1.0f, y, width + 2.0f, ROW_HEIGHT, 0.0f, UI_theme_current->EDIT_SELECTION_BACKGROUND_COLOR);
    UI_rect_fill(x - 1.0f, y + ROW_HEIGHT - 2.0f, width + 2.0f, 2.0f, 0.0f, UI_theme_current->LIST_SELECTED_MARK_COLOR);
    UI_text_render_mono(text, x, y, UI_theme_current->CONTROLS_HOVER_TEXT_COLOR);
}

int UI_hex_read(const char* text)
{
    const char* digits = text[0] == '$' ? text + 1 : text;
    const size_t length = strlen(digits);
    return length > 0 && length <= DIGITS_MAX && strspn(digits, HEX_DIGITS) == length ? (int)strtol(digits, NULL, 16) : UI_HEX_NO_VALUE;
}
