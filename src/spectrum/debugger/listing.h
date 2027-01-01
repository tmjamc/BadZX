#ifndef LISTING_H
#define LISTING_H

#include <stdint.h>
#include <stdbool.h>
#include "disassembler.h"
#include "rom_names.h"

// The lines of the code that the debugger shows, with the names and the data of the known ROMs

#define LISTING_TEXT_SIZE 40
#define LISTING_NO_PC     -1

typedef struct
{
    uint16_t address;
    int length;
    Rom_NamesKind kind;         // ROM_NAMES_CODE where nothing is known
    bool starts_block;          // A routine or data with a name: separated from what is before it
    const char* name;           // Of this address, or NULL
    uint8_t bytes[DISASSEMBLER_BYTES_MAX];
    int bytes_count;            // 0 in the texts and the repeated bytes, which have more than the ones that fit
    char text[LISTING_TEXT_SIZE];
    const char* target;         // The name of the address it jumps to or has, or NULL
    Rom_NamesKind target_kind;
} Listing_Line;

// The instruction at pc always starts a line, even inside data or another instruction
void Listing_get_line(uint16_t address, int pc, Listing_Line* line);
uint16_t Listing_get_next(uint16_t address, int pc);
uint16_t Listing_get_previous(uint16_t address, int pc);

// The start of the line that has the address, where it's known
uint16_t Listing_get_start(uint16_t address, int pc);

#endif
