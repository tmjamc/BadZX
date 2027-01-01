#ifndef DISASSEMBLER_H
#define DISASSEMBLER_H

#include <stdint.h>
#include "z80.h"

// The instructions of the Z80 as text, and what they read and write. It only uses what it's given, so it works with any memory page

#define DISASSEMBLER_BYTES_MAX    4
#define DISASSEMBLER_TEXT_SIZE    24
#define DISASSEMBLER_ACCESSES_MAX 4

typedef enum
{
    DISASSEMBLER_ACCESS_READ  = 0,
    DISASSEMBLER_ACCESS_WRITE = 1,
    DISASSEMBLER_ACCESS_IN    = 2,
    DISASSEMBLER_ACCESS_OUT   = 3
} Disassembler_AccessType;

typedef struct
{
    Disassembler_AccessType type;
    uint16_t address; // Or the port
} Disassembler_Access;

// Writes the instruction as text and returns its length. The address is the one of its first byte, for the relative jumps.
// A DD or FD prefix without effect is an instruction on its own, as in the CPU, and what isn't an instruction is a DEFB
int Disassembler_get_text(const uint8_t bytes[DISASSEMBLER_BYTES_MAX], uint16_t address, char text[DISASSEMBLER_TEXT_SIZE]);

// The address that a jump, a call or a restart goes to, or -1. Not JP (HL) nor the returns, which depend on the registers
int Disassembler_get_jump(const uint8_t bytes[DISASSEMBLER_BYTES_MAX], uint16_t address);

// What the instruction is going to read and write with these registers, in order. The bytes of the instruction itself don't count, and a
// block instruction is one repetition, as in the CPU. Returns how many there are
int Disassembler_get_accesses(const uint8_t bytes[DISASSEMBLER_BYTES_MAX], const Z80_Registers* registers, Disassembler_Access accesses[DISASSEMBLER_ACCESSES_MAX]);

#endif
