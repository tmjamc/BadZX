#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <stdbool.h>

// Keys pressed on the on-screen keyboard, by virtual key code (VK_SHIFT is CAPS SHIFT, VK_CONTROL is SYMBOL SHIFT)
extern bool Keyboard_virtual_key_pressed[0x100];

void Keyboard_update(void);

#endif
