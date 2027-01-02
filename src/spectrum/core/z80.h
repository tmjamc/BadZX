#ifndef Z80_H
#define Z80_H

#include <stdint.h>
#include <stdbool.h>

#define Z80_OPCODE_HALT 0x76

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

// What the CPU has besides its registers
typedef struct
{
    bool halted;
    bool iff2_read;
    bool interrupt_just_enabled;
    bool retry_opcode;
    uint8_t opcode; // The one already fetched, only with retry_opcode
    bool ended_in_fetch;
} Z80_InternalState;

extern Z80_Registers Z80_registers;
extern uint32_t Z80_fetch_count; // Opcode fetches (R increments, the interrupt acknowledge excluded), counted for RZX playback

void Z80_init(void);
void Z80_set_halted(bool halt);
void Z80_execute_instruction(void);
void Z80_execute_instruction_at_frame_end(void); // The same, for Z80_ended_in_fetch: it would be slower to do it always
bool Z80_request_interrupt(void);
bool Z80_request_nmi(void); // Returns false if it has to wait, in the middle of an instruction
// RZX playback: an interrupt that the recording places right after an EI
bool Z80_request_interrupt_after_ei(void);
bool Z80_is_interrupt_delayed_by_ei(void);
// Right after an EI or between two prefixes: a state that a snapshot can't hold
bool Z80_has_pending_state(void);
// The last machine cycle was an opcode fetch of 4 T-states, also the ones of a HALT. Only after Z80_execute_instruction_at_frame_end
bool Z80_ended_in_fetch(void);
Z80_InternalState Z80_get_internal_state(void);
void Z80_set_internal_state(const Z80_InternalState* state);

void Z80_xor_byte(uint8_t byte);
void Z80_cp_byte(uint8_t byte);
void Z80_inc_byte_register(uint8_t* byte_register);

#endif
