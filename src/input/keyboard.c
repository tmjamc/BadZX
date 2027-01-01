#include "keyboard.h"

#include <stdint.h>
#include <string.h>
#include "ula.h"
#include "memory.h"
#include "ui_main.h"
#include "joystick.h"
#include "key_matrix.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define STROKES_MAX       64
#define HOLD_FRAMES       3
#define RELEASE_FRAMES    2
#define SAME_KEY_FRAMES   6  // Released: the ROM needs 5 without the key to accept it again
#define READ_FRAMES_MAX   25 // The most to wait until the BASIC reads the key. Other programs don't use its variable

#define FLAGS_ADDRESS     23611
#define FLAGS_NEW_KEY     0x20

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
bool Keyboard_key_pressed = false;

static Keyboard_Stroke strokes[STROKES_MAX];
static int stroke_count = 0;
static int stroke_frames = 0; // Of the first one

static void press(uint8_t* rows, uint8_t key)
{
    for (size_t i = 0; i < sizeof(KEY_MAPPINGS) / sizeof(KEY_MAPPINGS[0]); i++)
    {
        if (KEY_MAPPINGS[i].key == key)
        {
            rows[KEY_MAPPINGS[i].row] |= (uint8_t)(1 << KEY_MAPPINGS[i].bit);
        }
    }
}

static void press_stroke(uint8_t* rows, const Keyboard_Stroke* stroke)
{
    if (stroke->key != 0)
    {
        press(rows, stroke->key);
    }
    if (stroke->caps_shift)
    {
        press(rows, KEYBOARD_KEY_SHIFT);
    }
    if (stroke->symbol_shift)
    {
        press(rows, KEYBOARD_KEY_CONTROL);
    }
}

void Keyboard_update(void)
{
    uint8_t rows[KEY_MATRIX_ROWS] = { 0 };
    uint8_t joystick_rows[KEY_MATRIX_ROWS] = { 0 };
    const bool blocked = UI_modal_count > 0 || UI_active_editor != NULL; // The keys are for the modal window or the text, not for the Spectrum

    if (stroke_count > 0)
    {
        if (stroke_frames <= HOLD_FRAMES)
        {
            press_stroke(rows, &strokes[0]);
        }
        ULA_set_keyboard_rows(rows);
        return;
    }

    for (size_t i = 0; i < sizeof(KEY_MAPPINGS) / sizeof(KEY_MAPPINGS[0]); i++)
    {
        const uint8_t key = KEY_MAPPINGS[i].key;
        const uint8_t bit = (uint8_t)(1 << KEY_MAPPINGS[i].bit);

        if ((UI_key_pressed[key] && !blocked) || Keyboard_virtual_key_pressed[key])
        {
            rows[KEY_MAPPINGS[i].row] |= bit;
        }
        if (Joystick_key_pressed[key])
        {
            joystick_rows[KEY_MAPPINGS[i].row] |= bit;
        }
    }

    // The interface of a joystick answers to the port by itself, so its keys aren't in the matrix
    Key_matrix_add_ghosts(rows);

    Keyboard_key_pressed = false;
    for (int i = 0; i < KEY_MATRIX_ROWS; i++)
    {
        rows[i] |= joystick_rows[i];
        Keyboard_key_pressed |= rows[i] != 0;
    }

    ULA_set_keyboard_rows(rows);
}

void Keyboard_type(const Keyboard_Stroke* new_strokes, int count)
{
    if (stroke_count + count <= STROKES_MAX)
    {
        memcpy(strokes + stroke_count, new_strokes, count * sizeof(Keyboard_Stroke));
        stroke_count += count;
    }
}

bool Keyboard_is_typing(void)
{
    return stroke_count > 0;
}

void Keyboard_stop_typing(void)
{
    if (stroke_count > 0)
    {
        stroke_count = 0;
        stroke_frames = 0;
        Keyboard_update(); // Releases the current one
    }
}

void Keyboard_type_frame(void)
{
    if (stroke_count == 0)
    {
        return;
    }

    stroke_frames++;

    // After the last one too, as the next key can be the same
    const bool different_key = stroke_count > 1 && strokes[1].key != strokes[0].key;
    const int release_frames = different_key ? RELEASE_FRAMES : SAME_KEY_FRAMES;
    const bool unread = Memory_read(FLAGS_ADDRESS) & FLAGS_NEW_KEY && stroke_frames <= HOLD_FRAMES + READ_FRAMES_MAX;
    if (stroke_frames > HOLD_FRAMES + release_frames && !unread)
    {
        stroke_count--;
        memmove(strokes, strokes + 1, stroke_count * sizeof(Keyboard_Stroke));
        stroke_frames = stroke_count > 0 ? 1 : 0;
    }

    Keyboard_update();
}
