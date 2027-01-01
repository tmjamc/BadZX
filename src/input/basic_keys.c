#include "basic_keys.h"

#include <stddef.h>
#include "keyboard.h"
#include "memory.h"
#include "models.h"
#include "z80.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// System variables of the BASIC
#define FLAGS_ADDRESS     23611
#define FLAGS_L_CURSOR    0x08
#define FLAGS_128K_BASIC  0x10
#define MODE_ADDRESS      23617
#define MODE_EXTENDED     1
#define LETTERS_MAX       16
#define ROM_IY            0x5c3a // While the ROM works, for its variables

const Basic_Keys Basic_keys[] =
{
    { "!", '1', BASIC_KEYS_SYMBOL }, { "\"", 'P', BASIC_KEYS_SYMBOL }, { "#", '3', BASIC_KEYS_SYMBOL },
    { "$", '4', BASIC_KEYS_SYMBOL }, { "%", '5', BASIC_KEYS_SYMBOL }, { "&", '6', BASIC_KEYS_SYMBOL }, { "'", '7', BASIC_KEYS_SYMBOL }, { "(", '8', BASIC_KEYS_SYMBOL },
    { ")", '9', BASIC_KEYS_SYMBOL }, { "*", 'B', BASIC_KEYS_SYMBOL }, { "+", 'K', BASIC_KEYS_SYMBOL }, { ",", 'N', BASIC_KEYS_SYMBOL }, { "-", 'J', BASIC_KEYS_SYMBOL },
    { ".", 'M', BASIC_KEYS_SYMBOL }, { "/", 'V', BASIC_KEYS_SYMBOL }, { ":", 'Z', BASIC_KEYS_SYMBOL }, { ";", 'O', BASIC_KEYS_SYMBOL }, { "<", 'R', BASIC_KEYS_SYMBOL },
    { "<=", 'Q', BASIC_KEYS_SYMBOL }, { "<>", 'W', BASIC_KEYS_SYMBOL }, { "=", 'L', BASIC_KEYS_SYMBOL }, { ">", 'T', BASIC_KEYS_SYMBOL },
    { ">=", 'E', BASIC_KEYS_SYMBOL }, { "?", 'C', BASIC_KEYS_SYMBOL }, { "@", '2', BASIC_KEYS_SYMBOL }, { "[", 'Y', BASIC_KEYS_EXTENDED_SYMBOL }, { "\\", 'D', BASIC_KEYS_EXTENDED_SYMBOL },
    { "]", 'U', BASIC_KEYS_EXTENDED_SYMBOL }, { "^", 'H', BASIC_KEYS_SYMBOL }, { "_", '0', BASIC_KEYS_SYMBOL }, { "{", 'F', BASIC_KEYS_EXTENDED_SYMBOL },
    { "|", 'S', BASIC_KEYS_EXTENDED_SYMBOL }, { "}", 'G', BASIC_KEYS_EXTENDED_SYMBOL }, { "~", 'A', BASIC_KEYS_EXTENDED_SYMBOL }, { "£", 'X', BASIC_KEYS_SYMBOL },
    { "©", 'P', BASIC_KEYS_EXTENDED_SYMBOL },

    { "ABS", 'G', BASIC_KEYS_EXTENDED }, { "ACS", 'W', BASIC_KEYS_EXTENDED_SYMBOL }, { "AND", 'Y', BASIC_KEYS_SYMBOL }, { "ASN", 'Q', BASIC_KEYS_EXTENDED_SYMBOL },
    { "AT", 'I', BASIC_KEYS_SYMBOL }, { "ATN", 'E', BASIC_KEYS_EXTENDED_SYMBOL }, { "ATTR", 'L', BASIC_KEYS_EXTENDED_SYMBOL },
    { "BEEP", 'Z', BASIC_KEYS_EXTENDED_SYMBOL }, { "BIN", 'B', BASIC_KEYS_EXTENDED }, { "BORDER", 'B', BASIC_KEYS_COMMAND },
    { "BRIGHT", 'B', BASIC_KEYS_EXTENDED_SYMBOL }, { "CAT", '9', BASIC_KEYS_EXTENDED_SYMBOL }, { "CHR$", 'U', BASIC_KEYS_EXTENDED },
    { "CIRCLE", 'H', BASIC_KEYS_EXTENDED_SYMBOL }, { "CLEAR", 'X', BASIC_KEYS_COMMAND }, { "CLOSE #", '5', BASIC_KEYS_EXTENDED_SYMBOL },
    { "CLS", 'V', BASIC_KEYS_COMMAND }, { "CODE", 'I', BASIC_KEYS_EXTENDED }, { "CONTINUE", 'C', BASIC_KEYS_COMMAND }, { "COPY", 'Z', BASIC_KEYS_COMMAND },
    { "COS", 'W', BASIC_KEYS_EXTENDED }, { "DATA", 'D', BASIC_KEYS_EXTENDED }, { "DEF FN", '1', BASIC_KEYS_EXTENDED_SYMBOL }, { "DIM", 'D', BASIC_KEYS_COMMAND },
    { "DRAW", 'W', BASIC_KEYS_COMMAND }, { "ERASE", '7', BASIC_KEYS_EXTENDED_SYMBOL }, { "EXP", 'X', BASIC_KEYS_EXTENDED }, { "FLASH", 'V', BASIC_KEYS_EXTENDED_SYMBOL },
    { "FN", '2', BASIC_KEYS_EXTENDED_SYMBOL }, { "FOR", 'F', BASIC_KEYS_COMMAND }, { "FORMAT", '0', BASIC_KEYS_EXTENDED_SYMBOL }, { "GO SUB", 'H', BASIC_KEYS_COMMAND },
    { "GO TO", 'G', BASIC_KEYS_COMMAND }, { "IF", 'U', BASIC_KEYS_COMMAND }, { "IN", 'I', BASIC_KEYS_EXTENDED_SYMBOL }, { "INK", 'X', BASIC_KEYS_EXTENDED_SYMBOL },
    { "INKEY$", 'N', BASIC_KEYS_EXTENDED }, { "INPUT", 'I', BASIC_KEYS_COMMAND }, { "INT", 'R', BASIC_KEYS_EXTENDED }, { "INVERSE", 'M', BASIC_KEYS_EXTENDED_SYMBOL },
    { "LEN", 'K', BASIC_KEYS_EXTENDED }, { "LET", 'L', BASIC_KEYS_COMMAND }, { "LINE", '3', BASIC_KEYS_EXTENDED_SYMBOL }, { "LIST", 'K', BASIC_KEYS_COMMAND },
    { "LLIST", 'V', BASIC_KEYS_EXTENDED }, { "LN", 'Z', BASIC_KEYS_EXTENDED }, { "LOAD", 'J', BASIC_KEYS_COMMAND }, { "LPRINT", 'C', BASIC_KEYS_EXTENDED },
    { "MERGE", 'T', BASIC_KEYS_EXTENDED_SYMBOL }, { "MOVE", '6', BASIC_KEYS_EXTENDED_SYMBOL }, { "NEW", 'A', BASIC_KEYS_COMMAND }, { "NEXT", 'N', BASIC_KEYS_COMMAND },
    { "NOT", 'S', BASIC_KEYS_SYMBOL }, { "OPEN #", '4', BASIC_KEYS_EXTENDED_SYMBOL }, { "OR", 'U', BASIC_KEYS_SYMBOL }, { "OUT", 'O', BASIC_KEYS_EXTENDED_SYMBOL },
    { "OVER", 'N', BASIC_KEYS_EXTENDED_SYMBOL }, { "PAPER", 'C', BASIC_KEYS_EXTENDED_SYMBOL }, { "PAUSE", 'M', BASIC_KEYS_COMMAND }, { "PEEK", 'O', BASIC_KEYS_EXTENDED },
    { "PI", 'M', BASIC_KEYS_EXTENDED }, { "PLOT", 'Q', BASIC_KEYS_COMMAND }, { "POINT", '8', BASIC_KEYS_EXTENDED_SYMBOL }, { "POKE", 'O', BASIC_KEYS_COMMAND },
    { "PRINT", 'P', BASIC_KEYS_COMMAND }, { "RANDOMIZE", 'T', BASIC_KEYS_COMMAND }, { "READ", 'A', BASIC_KEYS_EXTENDED }, { "REM", 'E', BASIC_KEYS_COMMAND },
    { "RESTORE", 'S', BASIC_KEYS_EXTENDED }, { "RETURN", 'Y', BASIC_KEYS_COMMAND }, { "RND", 'T', BASIC_KEYS_EXTENDED }, { "RUN", 'R', BASIC_KEYS_COMMAND },
    { "SAVE", 'S', BASIC_KEYS_COMMAND }, { "SCREEN$", 'K', BASIC_KEYS_EXTENDED_SYMBOL }, { "SGN", 'F', BASIC_KEYS_EXTENDED }, { "SIN", 'Q', BASIC_KEYS_EXTENDED },
    { "SQR", 'H', BASIC_KEYS_EXTENDED }, { "STEP", 'D', BASIC_KEYS_SYMBOL }, { "STOP", 'A', BASIC_KEYS_SYMBOL }, { "STR$", 'Y', BASIC_KEYS_EXTENDED },
    { "TAB", 'P', BASIC_KEYS_EXTENDED }, { "TAN", 'E', BASIC_KEYS_EXTENDED }, { "THEN", 'G', BASIC_KEYS_SYMBOL }, { "TO", 'F', BASIC_KEYS_SYMBOL },
    { "USR", 'L', BASIC_KEYS_EXTENDED }, { "VAL", 'J', BASIC_KEYS_EXTENDED }, { "VAL$", 'J', BASIC_KEYS_EXTENDED_SYMBOL }, { "VERIFY", 'R', BASIC_KEYS_EXTENDED_SYMBOL }
};

const int Basic_keys_count = sizeof(Basic_keys) / sizeof(Basic_keys[0]);

// Not in a program with its own interrupts, whose memory can have anything in the variables
static bool is_rom_running(void)
{
    return !Memory_beta_disk_rom_enabled && !Memory_device_paged && Z80_registers.im == 1 && Z80_registers.iy.w == ROM_IY;
}

// Its editor also calls the 48K ROM. The option 48 BASIC of its menu clears the flag
static bool is_128k_basic(void)
{
    return Model_current->paging_enabled && is_rom_running() && Memory_read(FLAGS_ADDRESS) & FLAGS_128K_BASIC;
}

static bool is_48k_basic(void)
{
    return is_rom_running() && !is_128k_basic() && Memory_active_rom_page == Model_current->rom_pages_count - 1;
}

// One character, of one or two bytes
static bool is_character(const char* text)
{
    return text[1] == '\0' || (uint8_t)text[0] >= 0x80;
}

// There the keys of some commands move the cursor or erase text
bool Basic_keys_uses_letters(const Basic_Keys* keys)
{
    return !is_character(keys->text) && is_128k_basic();
}

const char* Basic_keys_get_problem(const Basic_Keys* keys)
{
    if (keys->type == BASIC_KEYS_COMMAND && is_48k_basic() && Memory_read(FLAGS_ADDRESS) & FLAGS_L_CURSOR)
    {
        return "It can only be typed with the K cursor.";
    }

    return NULL;
}

// Also a space, as the letters of a name can't touch the ones of the next
static int get_letters(const char* text, Keyboard_Stroke* strokes)
{
    int count = 0;
    char last = '\0';
    for (; *text != '\0' && count < LETTERS_MAX - 1; text++)
    {
        last = *text;
        Keyboard_Stroke stroke = { .key = (uint8_t)last };
        for (int i = 0; i < Basic_keys_count; i++)
        {
            if (Basic_keys[i].text[0] == last && Basic_keys[i].text[1] == '\0')
            {
                stroke = (Keyboard_Stroke){ .key = (uint8_t)Basic_keys[i].key, .symbol_shift = true };
            }
        }
        strokes[count++] = stroke;
    }

    if (last >= 'A' && last <= 'Z')
    {
        strokes[count++] = (Keyboard_Stroke){ .key = KEYBOARD_KEY_SPACE };
    }

    return count;
}

void Basic_keys_type(const Basic_Keys* keys)
{
    Keyboard_Stroke strokes[1 + LETTERS_MAX];
    int count = 0;
    const bool uses_letters = Basic_keys_uses_letters(keys);

    // The shift keys together enter the extended mode, and also leave it
    const bool needs_extended = !uses_letters && (keys->type == BASIC_KEYS_EXTENDED || keys->type == BASIC_KEYS_EXTENDED_SYMBOL);
    const bool is_extended = !Keyboard_is_typing() && is_rom_running() && Memory_read(MODE_ADDRESS) == MODE_EXTENDED;
    if (is_extended && !needs_extended && is_128k_basic())
    {
        strokes[count++] = (Keyboard_Stroke){ .key = 'A' }; // There they don't leave it, and this key does, without typing anything
    }
    else if (needs_extended != is_extended)
    {
        strokes[count++] = (Keyboard_Stroke){ .caps_shift = true, .symbol_shift = true };
    }

    if (uses_letters)
    {
        count += get_letters(keys->text, strokes + count);
    }
    else
    {
        strokes[count++] = (Keyboard_Stroke){ .key = (uint8_t)keys->key, .symbol_shift = keys->type == BASIC_KEYS_SYMBOL || keys->type == BASIC_KEYS_EXTENDED_SYMBOL };
    }

    Keyboard_type(strokes, count);
}
