#include "keyboard.h"

#include <stdint.h>
#include "ula.h"
#include "ui_main.h"
#include "joystick.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define KEYBOARD_ROWS 8

typedef struct
{
    uint8_t key;
    uint8_t row;
    uint8_t bit;
} KeyMapping;

static const KeyMapping KEY_MAPPINGS[] =
{
    { KEYBOARD_KEY_SHIFT, 0, 0 }, { KEYBOARD_KEY_BACKSPACE, 0, 0 },
    { KEYBOARD_KEY_LEFT, 0, 0 }, { KEYBOARD_KEY_RIGHT, 0, 0 }, { KEYBOARD_KEY_UP, 0, 0 }, { KEYBOARD_KEY_DOWN, 0, 0 }, { KEYBOARD_KEY_CAPS_LOCK, 0, 0 },
    { 'Z', 0, 1 }, { 'X', 0, 2 }, { 'C', 0, 3 }, { 'V', 0, 4 },
    { 'A', 1, 0 }, { 'S', 1, 1 }, { 'D', 1, 2 }, { 'F', 1, 3 }, { 'G', 1, 4 },
    { 'Q', 2, 0 }, { 'W', 2, 1 }, { 'E', 2, 2 }, { 'R', 2, 3 }, { 'T', 2, 4 },
    { '1', 3, 0 }, { '2', 3, 1 }, { KEYBOARD_KEY_CAPS_LOCK, 3, 1 }, { '3', 3, 2 }, { '4', 3, 3 }, { '5', 3, 4 }, { KEYBOARD_KEY_LEFT, 3, 4 },
    { '0', 4, 0 }, { KEYBOARD_KEY_BACKSPACE, 4, 0 }, { '9', 4, 1 }, { '8', 4, 2 }, { KEYBOARD_KEY_RIGHT, 4, 2 },
    { '7', 4, 3 }, { KEYBOARD_KEY_UP, 4, 3 }, { '6', 4, 4 }, { KEYBOARD_KEY_DOWN, 4, 4 },
    { 'P', 5, 0 }, { 'O', 5, 1 }, { 'I', 5, 2 }, { 'U', 5, 3 }, { 'Y', 5, 4 },
    { KEYBOARD_KEY_RETURN, 6, 0 }, { 'L', 6, 1 }, { 'K', 6, 2 }, { 'J', 6, 3 }, { 'H', 6, 4 },
    { KEYBOARD_KEY_SPACE, 7, 0 }, { KEYBOARD_KEY_CONTROL, 7, 1 }, { 'M', 7, 2 }, { 'N', 7, 3 }, { 'B', 7, 4 },
};

bool Keyboard_virtual_key_pressed[KEYBOARD_KEY_COUNT];

void Keyboard_update(void)
{
    uint8_t rows[KEYBOARD_ROWS] = { 0 };
    const bool blocked = UI_modal_count > 0; // The keys are for the modal window, not for the Spectrum

    for (size_t i = 0; i < sizeof(KEY_MAPPINGS) / sizeof(KEY_MAPPINGS[0]); i++)
    {
        const uint8_t key = KEY_MAPPINGS[i].key;

        if ((UI_key_pressed[key] && !blocked) || Joystick_key_pressed[key] || Keyboard_virtual_key_pressed[key])
        {
            rows[KEY_MAPPINGS[i].row] |= (uint8_t)(1 << KEY_MAPPINGS[i].bit);
        }
    }

    ULA_set_keyboard_rows(rows);
}
