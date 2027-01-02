#ifndef ROM_NAMES_H
#define ROM_NAMES_H

#include <stdint.h>
#include <stdbool.h>

// The names of the routines and data of the original ROMs, and which parts aren't code. TR-DOS, the monitor of the Scorpion and the ROMs of a
// custom model have none

typedef enum
{
    ROM_NAMES_ROUTINE = 0,
    ROM_NAMES_LABEL   = 1, // A point inside a routine
    ROM_NAMES_CODE    = 2, // Without a name, after some data
    ROM_NAMES_BYTES   = 3,
    ROM_NAMES_WORDS   = 4,
    ROM_NAMES_TEXT    = 5
} Rom_NamesKind;

typedef struct
{
    Rom_NamesKind kind;
    const char* name; // NULL if it has none
    uint16_t start;
    uint16_t end;     // The start of the next one
} Rom_NamesPlace;

// What there is at an address of the ROM that is paged now. Returns false if nothing is known about it
bool Rom_names_find(uint16_t address, Rom_NamesPlace* place);

#endif
