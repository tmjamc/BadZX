#ifndef CODE_PAGE_H
#define CODE_PAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Conversions to cp1252, the code page of the texts and the file names, with the tables of Windows. A character that cp1252 doesn't
// have becomes a similar one, or ?

char Code_page_unicode_to_cp1252(uint32_t character);

// Reads the first character of a UTF-8 text, converted to cp1252, and returns its length in bytes. A byte that isn't valid UTF-8 is
// read as a character in cp1252, as in the texts of the tapes. At the end of the text the character is 0
size_t Code_page_read_character(const char* text, uint8_t* character);

// Both return false if the text doesn't fit
bool Code_page_utf8_to_cp1252(const char* text, char* buffer, size_t size);
bool Code_page_cp437_to_cp1252(const char* text, char* buffer, size_t size);

// The caller frees the result. NULL without memory
char* Code_page_cp1252_to_utf8(const char* text, size_t length);

// The same, also NULL if the text is NULL
char* Code_page_wide_to_cp1252(const wchar_t* text);

#endif
