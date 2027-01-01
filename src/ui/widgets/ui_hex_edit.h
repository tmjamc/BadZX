#ifndef UI_HEX_EDIT_H
#define UI_HEX_EDIT_H

#include <stdint.h>
#include <stdbool.h>

// A value in hexadecimal that is edited in its place, with the fixed width font. Only one at a time: the function that writes it and its
// index say which one. It's written when it has all its digits, or with RETURN

#define UI_HEX_NO_VALUE -1

typedef void(*UI_HexWrite)(int index, uint16_t value);
typedef void(*UI_HexMove)(int index, int key); // An arrow, or PAGE UP or DOWN

void UI_hex_edit_start(UI_HexWrite write, int index, int digits, UI_HexMove move); // move can be NULL
void UI_hex_edit_stop(void);
bool UI_hex_edit_is_active(UI_HexWrite write, int index);
void UI_hex_edit_render(uint16_t value, float x, float y);

// Up to four digits, with $ or without it. Returns UI_HEX_NO_VALUE if it isn't a number
int UI_hex_read(const char* text);

#endif
