#include "tape_ear_tracker.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "memory.h"
#include "z80.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// Finds out if a program checks the EAR bit after reading port 0xfe, as the loaders do. The tape player uses it for Auto play: several
// checks close together are a loader (Tape_player_detect_loader).
//
// The same read also returns five keys, so a program that reads the keyboard has the EAR bit in the register too. What tells them apart is
// what is checked: a loader gets rid of the keys first. Instead of looking for the code of known loaders, the bits are followed:
//
// - With a tape inserted, each IN that reads the ULA calls Tape_ear_tracker_start. The next step finds the register with the value (read_port).
// - Before each of the next instructions, Tape_ear_tracker_step looks at its opcode, without running it, and updates the sources. For each
//   register, and for the flags, they are two masks: the bits that depend on the EAR bit (ear) and the ones that depend on the keys (keys).
//   A bit can be in both. A load copies the masks, a rotation moves them, a constant clears them, and a sum spreads them to the higher bits.
// - It's a check if the result of an AND, the bit tested by a BIT, the counter of a DJNZ, or the flag of a conditional jump, call or return
//   depends on the EAR bit and not on the keys. The step returns true then, and the tracker stops.
// - It also stops after MAX_INSTRUCTIONS, and another read of the ULA starts it again from zero.
//
// For example, after IN A,(0xfe) the masks of A are 0x40 (ear) and 0x1f (keys):
//
//   RRA         ear 0x20, keys 0x0f, and the carry depends on a key
//   XOR C       The same, if C doesn't come from the port
//   AND 0x20    ear 0x20, keys 0: a check. With AND 0x1f the keys would stay, and it wouldn't be one
//
// The masks say what a bit may depend on, not its value. The real values of the registers are only used to know which bits an AND or an OR
// lets through. The memory isn't followed: what is written to it and read back, also with PUSH and POP, counts as independent of the port.
// And some checks are missed, as a CP n with the keys still in A, even when the value of n makes them irrelevant.

#define EAR_BIT          0x40
#define KEY_BITS         0x1f
#define MAX_INSTRUCTIONS 64     // After the IN. A loader checks the bit at once

#define FLAG_C           0x01
#define FLAG_P           0x04
#define FLAG_Z           0x40
#define FLAG_S           0x80
#define FLAGS_SZP        (FLAG_S | FLAG_Z | FLAG_P)
#define FLAGS_ALL        (FLAGS_SZP | FLAG_C)

#define PREFIX_IX        0xdd
#define PREFIX_IY        0xfd

// The bits of a register, or the flags, that depend on the EAR bit and on the keys that were read with it
typedef Tape_EarSource Source;

// In the order of the opcodes. The flags take the place of (HL)
typedef enum
{
    REGISTER_B,
    REGISTER_C,
    REGISTER_D,
    REGISTER_E,
    REGISTER_H,
    REGISTER_L,
    REGISTER_F,
    REGISTER_A,
    REGISTER_IXH,
    REGISTER_IXL,
    REGISTER_IYH,
    REGISTER_IYL,
    REGISTER_COUNT
} Register;

#define OPERAND_MEMORY   6

typedef enum
{
    ALU_ADD,
    ALU_ADC,
    ALU_SUB,
    ALU_SBC,
    ALU_AND,
    ALU_XOR,
    ALU_OR,
    ALU_CP
} AluOperation;

bool Tape_ear_tracker_active = false;

static const Source NO_SOURCE = { 0, 0 };
static const uint8_t CONDITION_FLAGS[4] = { FLAG_Z, FLAG_C, FLAG_P, FLAG_S };

static_assert(REGISTER_COUNT == TAPE_EAR_TRACKER_REGISTERS, "The state has one of each");

static Source sources[REGISTER_COUNT];
static Source shadow_sources[REGISTER_COUNT]; // AF' BC' DE' HL'
static bool just_read;                        // The next instruction is the first one after the IN
static int instruction_count;

void Tape_ear_tracker_start(void)
{
    Tape_ear_tracker_active = true;
    just_read = true;
    instruction_count = 0;
}

void Tape_ear_tracker_stop(void)
{
    Tape_ear_tracker_active = false;
}

void Tape_ear_tracker_get_state(Tape_EarTrackerState* state)
{
    state->active = Tape_ear_tracker_active;
    state->just_read = just_read;
    state->instruction_count = instruction_count;
    memcpy(state->sources, sources, sizeof(sources));
    memcpy(state->shadow_sources, shadow_sources, sizeof(shadow_sources));
}

void Tape_ear_tracker_set_state(const Tape_EarTrackerState* state)
{
    Tape_ear_tracker_active = state->active;
    just_read = state->just_read;
    instruction_count = state->instruction_count;
    memcpy(sources, state->sources, sizeof(sources));
    memcpy(shadow_sources, state->shadow_sources, sizeof(shadow_sources));
}

#pragma region Sources
static inline Source join(Source a, Source b)
{
    return (Source){ (uint8_t)(a.ear | b.ear), (uint8_t)(a.keys | b.keys) };
}

static inline Source mask(Source source, uint8_t bits)
{
    return (Source){ (uint8_t)(source.ear & bits), (uint8_t)(source.keys & bits) };
}

static inline bool is_ear_alone(Source source)
{
    return source.ear != 0 && source.keys == 0;
}

// The lowest bit and all the ones over it, as a sum carries from it
static inline uint8_t carry_up(uint8_t bits)
{
    return (uint8_t)(bits | (0 - bits));
}

static void set_flag(uint8_t flag, Source source)
{
    Source* flags = &sources[REGISTER_F];
    flags->ear = (uint8_t)((flags->ear & ~flag) | (source.ear ? flag : 0));
    flags->keys = (uint8_t)((flags->keys & ~flag) | (source.keys ? flag : 0));
}

static void clear_flags(uint8_t flags)
{
    sources[REGISTER_F] = mask(sources[REGISTER_F], (uint8_t)~flags);
}

static void set_result_flags(Source result)
{
    set_flag(FLAG_S, mask(result, 0x80));
    set_flag(FLAG_Z, result);
    set_flag(FLAG_P, result);
}

static inline Source get_carry(void)
{
    return mask(sources[REGISTER_F], FLAG_C);
}

static void clear_register(int index)
{
    if (index != OPERAND_MEMORY)
    {
        sources[index] = NO_SOURCE;
    }
}

// The high register of a pair is the first one, and SP has none
static void clear_pair(int pair, int hl)
{
    if (pair < 3)
    {
        const int high = pair == 2 ? hl : pair * 2;
        sources[high] = NO_SOURCE;
        sources[high + 1] = NO_SOURCE;
    }
}

static void swap_sources(Source* a, Source* b, int count)
{
    for (int i = 0; i < count; i++)
    {
        const Source source = a[i];
        a[i] = b[i];
        b[i] = source;
    }
}
#pragma endregion

#pragma region Instructions
static uint8_t get_register(int index)
{
    switch (index)
    {
        case REGISTER_B:   return Z80_registers.bc.b.h;
        case REGISTER_C:   return Z80_registers.bc.b.l;
        case REGISTER_D:   return Z80_registers.de.b.h;
        case REGISTER_E:   return Z80_registers.de.b.l;
        case REGISTER_H:   return Z80_registers.hl.b.h;
        case REGISTER_L:   return Z80_registers.hl.b.l;
        case REGISTER_A:   return Z80_registers.af.b.h;
        case REGISTER_IXH: return Z80_registers.ix.b.h;
        case REGISTER_IXL: return Z80_registers.ix.b.l;
        case REGISTER_IYH: return Z80_registers.iy.b.h;
        case REGISTER_IYL: return Z80_registers.iy.b.l;
        default:           return 0;
    }
}

static inline bool checks_condition(int condition)
{
    return is_ear_alone(mask(sources[REGISTER_F], CONDITION_FLAGS[condition >> 1]));
}

// The bits of a value that can be 1
static inline uint8_t get_possible_bits(Source source, uint8_t value)
{
    return value | source.ear | source.keys;
}

// The bits of a value that can be 0
static inline uint8_t get_possible_zeros(Source source, uint8_t value)
{
    return (uint8_t)~value | source.ear | source.keys;
}

static Source add_sources(Source a, Source b)
{
    const Source sum = join(a, b);
    return (Source){ carry_up(sum.ear), carry_up(sum.keys) };
}

// Returns true if an AND leaves the EAR bit alone
static bool run_alu(AluOperation operation, Source operand, uint8_t value, bool is_a)
{
    const Source a = sources[REGISTER_A];
    const uint8_t a_value = Z80_registers.af.b.h;
    Source result = NO_SOURCE;

    switch (operation)
    {
        case ALU_AND:
            result = join(mask(a, get_possible_bits(operand, value)), mask(operand, get_possible_bits(a, a_value)));
            break;

        case ALU_OR:
            result = is_a ? a : join(mask(a, get_possible_zeros(operand, value)), mask(operand, get_possible_zeros(a, a_value)));
            break;

        case ALU_XOR:
            result = is_a ? NO_SOURCE : join(a, operand);
            break;

        default:
        {
            Source carry = NO_SOURCE;
            if (operation == ALU_ADC || operation == ALU_SBC)
            {
                carry = get_carry();
            }

            if (is_a && (operation == ALU_ADD || operation == ALU_ADC))
            {
                // A shift to the left
                result = join((Source){ (uint8_t)(a.ear << 1), (uint8_t)(a.keys << 1) }, carry);
                set_flag(FLAG_C, mask(a, 0x80));
                set_result_flags(result);
                set_flag(FLAG_P, mask(a, 0xc0)); // The overflow
            }
            else
            {
                result = add_sources(is_a ? NO_SOURCE : join(a, operand), carry);
                set_result_flags(result);
                set_flag(FLAG_C, result);
            }

            if (operation != ALU_CP)
            {
                sources[REGISTER_A] = result;
            }
            return false;
        }
    }

    sources[REGISTER_A] = result;
    set_result_flags(result);
    clear_flags(FLAG_C);
    return operation == ALU_AND && is_ear_alone(result);
}

// RLC, RRC, RL, RR, SLA, SRA, SLL and SRL. The rotations of A by a single opcode only change the carry
static void run_rotation(int operation, int index, bool only_carry)
{
    const Source source = sources[index];
    const Source carry = get_carry();
    const bool is_right = operation & 1;
    const Source out = mask(source, is_right ? 0x01 : 0x80);
    Source result;

    if (is_right)
    {
        result = (Source){ source.ear >> 1, source.keys >> 1 };
    }
    else
    {
        result = (Source){ (uint8_t)(source.ear << 1), (uint8_t)(source.keys << 1) };
    }

    // The bit that comes in
    const uint8_t bit = is_right ? 0x80 : 0x01;
    const Source in = operation < 2 ? out : operation < 4 ? carry : operation == 5 ? mask(source, 0x80) : NO_SOURCE;
    result.ear |= in.ear ? bit : 0;
    result.keys |= in.keys ? bit : 0;

    sources[index] = result;
    set_flag(FLAG_C, out);
    if (!only_carry)
    {
        set_result_flags(result);
    }
}

static bool run_cb(uint8_t opcode, bool is_indexed)
{
    const int operation = (opcode >> 3) & 7;
    const int index = opcode & 7;
    const uint8_t bit = (uint8_t)(1 << operation);
    const bool is_memory = is_indexed || index == OPERAND_MEMORY;

    switch (opcode >> 6)
    {
        case 0:
            if (is_memory)
            {
                // With IX or IY, the result also goes to the register
                clear_flags(FLAGS_ALL);
                clear_register(index);
            }
            else
            {
                run_rotation(operation, index, false);
            }
            return false;

        case 1:
        {
            const Source tested = is_memory ? NO_SOURCE : mask(sources[index], bit);
            set_flag(FLAG_Z, tested);
            set_flag(FLAG_P, tested);
            set_flag(FLAG_S, mask(tested, 0x80));
            return is_ear_alone(tested);
        }

        default:
            if (is_indexed)
            {
                clear_register(index);
            }
            else if (!is_memory)
            {
                sources[index] = mask(sources[index], (uint8_t)~bit);
            }
            return false;
    }
}

static void run_ed(uint8_t opcode)
{
    const int y = (opcode >> 3) & 7;

    if (opcode >= 0xa0 && opcode < 0xc0 && (opcode & 7) < 4)
    {
        // LDI, CPI, INI, OUTI and their repeated versions
        memset(sources, 0, REGISTER_F * sizeof(Source));
        clear_flags((opcode & 7) < 2 ? FLAGS_SZP : FLAGS_ALL);
        return;
    }
    if (opcode < 0x40 || opcode >= 0x80)
    {
        return;
    }

    switch (opcode & 7)
    {
        case 0: // IN r,(C)
            clear_register(y);
            clear_flags(FLAGS_SZP);
            break;

        case 2: // SBC HL,rr and ADC HL,rr
            clear_pair(2, REGISTER_H);
            clear_flags(FLAGS_ALL);
            break;

        case 3:
            if (y & 1) // LD rr,(nn)
            {
                clear_pair(y >> 1, REGISTER_H);
            }
            break;

        case 4: // NEG
            sources[REGISTER_A] = add_sources(sources[REGISTER_A], NO_SOURCE);
            set_result_flags(sources[REGISTER_A]);
            set_flag(FLAG_C, sources[REGISTER_A]);
            break;

        case 7:
            if (y == 2 || y == 3) // LD A,I and LD A,R
            {
                clear_register(REGISTER_A);
                clear_flags(FLAGS_SZP);
            }
            else if (y == 4 || y == 5) // RRD and RLD
            {
                sources[REGISTER_A] = mask(sources[REGISTER_A], 0xf0);
                set_result_flags(sources[REGISTER_A]);
            }
            break;
    }
}

// Opcodes 0x00 to 0x3f. H is the register that takes its place after a prefix
static bool run_first_quarter(uint8_t opcode, int h)
{
    const int y = (opcode >> 3) & 7;
    const int pair = y >> 1;
    const int index = y == 4 || y == 5 ? h + y - 4 : y;

    switch (opcode & 7)
    {
        case 0:
            if (y >= 4) // JR cc
            {
                return checks_condition(y - 4);
            }
            if (y == 1) // EX AF,AF'
            {
                swap_sources(&sources[REGISTER_F], &shadow_sources[REGISTER_F], 2);
            }
            else if (y == 2) // DJNZ
            {
                sources[REGISTER_B] = add_sources(sources[REGISTER_B], NO_SOURCE);
                return is_ear_alone(sources[REGISTER_B]);
            }
            break;

        case 1:
            if (y & 1) // ADD HL,rr
            {
                clear_pair(2, h);
                clear_flags(FLAG_C);
            }
            else // LD rr,nn
            {
                clear_pair(pair, h);
            }
            break;

        case 2:
            if (y == 5) // LD HL,(nn)
            {
                clear_pair(2, h);
            }
            else if (y & 1)
            {
                clear_register(REGISTER_A);
            }
            break;

        case 3: // INC rr and DEC rr
            clear_pair(pair, h);
            break;

        case 4: // INC r and DEC r
        case 5:
            if (y == OPERAND_MEMORY)
            {
                clear_flags(FLAGS_SZP);
            }
            else
            {
                sources[index] = add_sources(sources[index], NO_SOURCE);
                set_result_flags(sources[index]);
            }
            break;

        case 6: // LD r,n
            clear_register(index);
            break;

        case 7:
            if (y < 4)
            {
                run_rotation(y, REGISTER_A, true);
            }
            else if (y == 4) // DAA
            {
                sources[REGISTER_A] = add_sources(sources[REGISTER_A], get_carry());
                set_result_flags(sources[REGISTER_A]);
                set_flag(FLAG_C, sources[REGISTER_A]);
            }
            else if (y == 6) // SCF
            {
                clear_flags(FLAG_C);
            }
            break;
    }

    return false;
}

// Opcodes 0xc0 to 0xff, but for the prefixes
static bool run_last_quarter(uint8_t opcode, int h)
{
    const int y = (opcode >> 3) & 7;

    switch (opcode & 7)
    {
        case 0: // RET cc, JP cc and CALL cc
        case 2:
        case 4:
            return checks_condition(y);

        case 1:
            if (opcode == 0xf1) // POP AF
            {
                sources[REGISTER_A] = NO_SOURCE;
                sources[REGISTER_F] = NO_SOURCE;
            }
            else if (opcode == 0xd9) // EXX
            {
                swap_sources(sources, shadow_sources, REGISTER_F);
            }
            else if (!(y & 1)) // POP rr
            {
                clear_pair(y >> 1, h);
            }
            break;

        case 3:
            if (opcode == 0xdb) // IN A,(n)
            {
                clear_register(REGISTER_A);
            }
            else if (opcode == 0xe3) // EX (SP),HL
            {
                clear_pair(2, h);
            }
            else if (opcode == 0xeb) // EX DE,HL
            {
                swap_sources(&sources[REGISTER_D], &sources[REGISTER_H], 2);
            }
            break;

        case 6:
            return run_alu((AluOperation)y, NO_SOURCE, Memory_read(Z80_registers.pc.w + 1), false);
    }

    return false;
}
#pragma endregion

// The IN was the previous instruction, and it doesn't jump
static void read_port(void)
{
    const uint8_t first = Memory_read(Z80_registers.pc.w - 2);
    const uint8_t second = Memory_read(Z80_registers.pc.w - 1);

    memset(sources, 0, sizeof(sources));
    memset(shadow_sources, 0, sizeof(shadow_sources));

    const Source port = { EAR_BIT, KEY_BITS };
    if (first == 0xdb)
    {
        sources[REGISTER_A] = port;
    }
    else if (first == 0xed && (second & 0xc7) == 0x40)
    {
        const int index = (second >> 3) & 7;
        if (index != OPERAND_MEMORY)
        {
            sources[index] = port;
        }

        // The parity also depends on the keys, but only a loader has a use for it: without them pressed, it's the EAR bit
        set_flag(FLAG_Z, port);
        set_flag(FLAG_P, (Source){ EAR_BIT, 0 });
    }
}

// After a DD or FD prefix
static bool uses_index_register(uint8_t opcode)
{
    const int from = opcode & 7;
    const int to = (opcode >> 3) & 7;

    switch (opcode >> 6)
    {
        case 0:  return (opcode & 0x0f) == 0x09 || (to == 4 && from != 0 && from != 7) || (to == 5 && from >= 2 && from != 7) || (to == 6 && from >= 4 && from != 7);
        case 1:  return opcode != 0x76 && ((from >= 4 && from <= 6) || (to >= 4 && to <= 6));
        case 2:  return from >= 4 && from <= 6;
        default: return opcode == 0xe1 || opcode == 0xe3 || opcode == 0xe5 || opcode == 0xe9 || opcode == 0xf9;
    }
}

static bool run_instruction(void)
{
    const uint16_t pc = Z80_registers.pc.w;
    uint8_t opcode = Memory_read(pc);
    int h = REGISTER_H;

    if (opcode == 0xcb)
    {
        return run_cb(Memory_read(pc + 1), false);
    }
    if (opcode == PREFIX_IX || opcode == PREFIX_IY)
    {
        h = opcode == PREFIX_IX ? REGISTER_IXH : REGISTER_IYH;
        opcode = Memory_read(pc + 1);
        if (opcode == 0xcb)
        {
            return run_cb(Memory_read(pc + 3), true);
        }
        if (!uses_index_register(opcode))
        {
            // The prefix does nothing, and the Z80 runs the opcode in the next step
            return false;
        }
    }
    if (opcode == 0xed)
    {
        run_ed(Memory_read(pc + 1));
        return false;
    }

    int from = opcode & 7;
    int to = (opcode >> 3) & 7;
    const bool has_memory = from == OPERAND_MEMORY || (to == OPERAND_MEMORY && opcode < 0x80);
    if (!has_memory)
    {
        from = from == 4 || from == 5 ? h + from - 4 : from;
        to = to == 4 || to == 5 ? h + to - 4 : to;
    }

    switch (opcode >> 6)
    {
        case 0:
            return run_first_quarter(opcode, h);

        case 1: // LD r,r'
            if (to != OPERAND_MEMORY)
            {
                sources[to] = from == OPERAND_MEMORY ? NO_SOURCE : sources[from];
            }
            return false;

        case 2:
            if (from == OPERAND_MEMORY)
            {
                const uint16_t address = h == REGISTER_H ? Z80_registers.hl.w : (uint16_t)((h == REGISTER_IXH ? Z80_registers.ix.w : Z80_registers.iy.w) + (int8_t)Memory_read(pc + 2));

                // What is read with an address that depends on the port isn't followed: it counts as the keys
                const Source pair = join(sources[h], sources[h + 1]);
                const Source operand = { 0, pair.ear || pair.keys ? 0xff : 0 };
                return run_alu((AluOperation)((opcode >> 3) & 7), operand, Memory_read(address), false);
            }
            return run_alu((AluOperation)((opcode >> 3) & 7), sources[from], get_register(from), from == REGISTER_A);

        default:
            return run_last_quarter(opcode, h);
    }
}

bool Tape_ear_tracker_step(void)
{
    if (just_read)
    {
        just_read = false;
        read_port();
    }

    const bool is_checked = run_instruction();
    if (is_checked || ++instruction_count == MAX_INSTRUCTIONS)
    {
        Tape_ear_tracker_active = false;
    }
    return is_checked;
}
