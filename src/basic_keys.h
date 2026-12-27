#ifndef BASIC_KEYS_H
#define BASIC_KEYS_H

#include <stdint.h>
#include <stdbool.h>

// How the Spectrum types a symbol or a command
typedef enum
{
    BASIC_KEYS_COMMAND,        // The key alone, with the K cursor
    BASIC_KEYS_SYMBOL,         // SYMBOL SHIFT + the key
    BASIC_KEYS_EXTENDED,       // In the extended mode, the key alone
    BASIC_KEYS_EXTENDED_SYMBOL // In the extended mode, SYMBOL SHIFT + the key
} Basic_KeysType;

typedef struct
{
    const char* text; // UTF-8
    char key;
    Basic_KeysType type;
} Basic_Keys;

extern const Basic_Keys Basic_keys[]; // The symbols, and then the commands by name
extern const int Basic_keys_count;

bool Basic_keys_uses_letters(const Basic_Keys* keys); // A command in the 128K BASIC, which is typed letter by letter
const char* Basic_keys_get_problem(const Basic_Keys* keys); // Why it can't be typed now, or NULL
void Basic_keys_type(const Basic_Keys* keys);

#endif
