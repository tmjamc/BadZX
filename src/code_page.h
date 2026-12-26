#ifndef CODE_PAGE_H
#define CODE_PAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CODE_PAGE_UTF8_MAX_LENGTH 4 // Bytes of a character

// The texts and the paths of BadZX are UTF-8. A byte that isn't valid UTF-8 is read as a character in cp1252

// Reads the first character of the text and returns its length in bytes. At the end of the text the character is 0
size_t Code_page_read_utf8(const char* text, uint32_t* character);

// Returns the bytes written, up to CODE_PAGE_UTF8_MAX_LENGTH, without a final zero
size_t Code_page_write_utf8(uint32_t character, char* text);

bool Code_page_is_utf8(const char* text);

// Cuts the text to the size of the buffer, without leaving part of a character
void Code_page_copy_utf8(char* buffer, size_t size, const char* text);

// The fonts of the UI only have the characters of cp1252. Another one becomes a similar one, as Windows converts them, or ?
char Code_page_unicode_to_cp1252(uint32_t character);

// Code_page_read_utf8 for the fonts
size_t Code_page_read_character(const char* text, uint8_t* character);

// Returns false if the text doesn't fit
bool Code_page_cp437_to_utf8(const char* text, char* buffer, size_t size);

// The caller frees the result. NULL without memory
char* Code_page_cp1252_to_utf8(const char* text);
wchar_t* Code_page_utf8_to_wide(const char* text);

// The same, also NULL if the text is NULL
char* Code_page_wide_to_utf8(const wchar_t* text);

#endif
