#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <stdint.h>
#include <stdbool.h>

// Codes of the keys, on every system. The letters and the digits are their ASCII character ('A', '0'), and the others have the values
// of the virtual keys of Windows, so app_input.c passes them as they are
typedef enum
{
    KEYBOARD_KEY_BACKSPACE = 0x08,
    KEYBOARD_KEY_TAB       = 0x09,
    KEYBOARD_KEY_RETURN    = 0x0d,
    KEYBOARD_KEY_SHIFT     = 0x10,
    KEYBOARD_KEY_CONTROL   = 0x11,
    KEYBOARD_KEY_ALT       = 0x12,
    KEYBOARD_KEY_CAPS_LOCK = 0x14,
    KEYBOARD_KEY_ESCAPE    = 0x1b,
    KEYBOARD_KEY_SPACE     = 0x20,
    KEYBOARD_KEY_PAGE_UP   = 0x21,
    KEYBOARD_KEY_PAGE_DOWN = 0x22,
    KEYBOARD_KEY_END       = 0x23,
    KEYBOARD_KEY_HOME      = 0x24,
    KEYBOARD_KEY_LEFT      = 0x25,
    KEYBOARD_KEY_UP        = 0x26,
    KEYBOARD_KEY_RIGHT     = 0x27,
    KEYBOARD_KEY_DOWN      = 0x28,
    KEYBOARD_KEY_INSERT    = 0x2d,
    KEYBOARD_KEY_DELETE    = 0x2e,
    KEYBOARD_KEY_F1        = 0x70,
    KEYBOARD_KEY_F2        = 0x71,
    KEYBOARD_KEY_F3        = 0x72,
    KEYBOARD_KEY_F4        = 0x73,
    KEYBOARD_KEY_F5        = 0x74,
    KEYBOARD_KEY_F6        = 0x75,
    KEYBOARD_KEY_F7        = 0x76,
    KEYBOARD_KEY_F8        = 0x77,
    KEYBOARD_KEY_F9        = 0x78,
    KEYBOARD_KEY_F10       = 0x79,
    KEYBOARD_KEY_F11       = 0x7a,
    KEYBOARD_KEY_F12       = 0x7b,

    KEYBOARD_KEY_COUNT     = 0x100
} Keyboard_Key;

typedef struct
{
    uint8_t key; // 0 for only the shift keys
    bool caps_shift;
    bool symbol_shift;
} Keyboard_Stroke;

// Keys pressed on the on-screen keyboard (KEYBOARD_KEY_SHIFT is CAPS SHIFT, KEYBOARD_KEY_CONTROL is SYMBOL SHIFT)
extern bool Keyboard_virtual_key_pressed[KEYBOARD_KEY_COUNT];
extern bool Keyboard_key_pressed; // Any key of the Spectrum in the last update

void Keyboard_update(void);

// Keys typed by BadZX, one after the other. Meanwhile, the Spectrum doesn't receive the PC keyboard, the joysticks nor the on-screen keyboard
void Keyboard_type(const Keyboard_Stroke* new_strokes, int count); // All of them, or none if they don't fit
bool Keyboard_is_typing(void);
void Keyboard_stop_typing(void); // The rest was for a machine that is replaced: a reset or a snapshot
void Keyboard_type_frame(void); // Before each emulated frame

#endif
