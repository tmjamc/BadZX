#ifndef Z80_H
#define Z80_H

#include <stdint.h>
#include <stdbool.h>

typedef union
{
    struct
    {
        uint8_t l, h;
    } b;
    uint16_t w;
} Z80_RegisterPair;

typedef struct
{
    Z80_RegisterPair af, bc, de, hl;
    Z80_RegisterPair af_, bc_, de_, hl_;
    Z80_RegisterPair ix, iy, sp, pc;
    Z80_RegisterPair mem_ptr;
    uint8_t i;
    uint8_t r;
    uint8_t r7;
    uint8_t q;
    bool iff1;
    bool iff2;
    uint8_t im;
} Z80_Registers;

extern Z80_Registers Z80_registers;

void Z80_init(void);
void Z80_set_halted(bool halt);
void Z80_execute_instruction(void);
bool Z80_request_interrupt(void);

void Z80_xor_byte(uint8_t byte);
void Z80_cp_byte(uint8_t byte);
void Z80_inc_byte_register(uint8_t* byte_register);
void Z80_dec_byte_register(uint8_t* byte_register);

#endif