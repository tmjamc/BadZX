#include "disassembler.h"

#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define FLAG_C               0x01
#define FLAG_P               0x04
#define FLAG_Z               0x40
#define FLAG_S               0x80

#define PREFIX_CB            0xcb
#define PREFIX_DD            0xdd
#define PREFIX_ED            0xed
#define PREFIX_FD            0xfd

#define OPCODE_HALT          0x76

#define OPERAND_H            4 // Of the eight operands of 8 bits
#define OPERAND_L            5
#define OPERAND_MEMORY       6 // (HL), (IX+d) or (IY+d)
#define PAIR_HL              2 // HL, IX or IY

#define INDEXED_OPERAND_SIZE 12

// The fields of an opcode, xxyyyzzz. yyy is also ppq
#define X(opcode)            ((opcode) >> 6)
#define Y(opcode)            (((opcode) >> 3) & 0x07)
#define Z(opcode)            ((opcode) & 0x07)
#define P(opcode)            (((opcode) >> 4) & 0x03)
#define Q(opcode)            (((opcode) >> 3) & 0x01)

typedef struct
{
    Disassembler_Access* accesses;
    int count;
} AccessList;

static const char* const REGISTERS[8] = { "B", "C", "D", "E", "H", "L", "(HL)", "A" };
static const char* const PAIRS[4] = { "BC", "DE", "HL", "SP" };
static const char* const CONDITIONS[8] = { "NZ", "Z", "NC", "C", "PO", "PE", "P", "M" };
static const char* const OPERATIONS[8] = { "ADD A,", "ADC A,", "SUB ", "SBC A,", "AND ", "XOR ", "OR ", "CP " };
static const char* const ROTATIONS[8] = { "RLC", "RRC", "RL", "RR", "SLA", "SRA", "SLL", "SRL" };
static const char* const ACCUMULATOR_OPERATIONS[8] = { "RLCA", "RRCA", "RLA", "RRA", "DAA", "CPL", "SCF", "CCF" };
static const char* const INTERRUPT_MODES[8] = { "IM 0", "IM 0", "IM 1", "IM 2", "IM 0", "IM 0", "IM 1", "IM 2" };
static const char* const ED_OPERATIONS[6] = { "LD I,A", "LD R,A", "LD A,I", "LD A,R", "RRD", "RLD" };

static const char* const BLOCK_OPERATIONS[4][4] =
{
    { "LDI", "CPI", "INI", "OUTI" },
    { "LDD", "CPD", "IND", "OUTD" },
    { "LDIR", "CPIR", "INIR", "OTIR" },
    { "LDDR", "CPDR", "INDR", "OTDR" }
};

static inline uint16_t get_word(const uint8_t* bytes)
{
    return (uint16_t)(bytes[0] | (bytes[1] << 8));
}

static inline bool is_index_prefix(uint8_t byte)
{
    return byte == PREFIX_DD || byte == PREFIX_FD;
}

static inline bool is_block_operation(uint8_t ed_opcode)
{
    return X(ed_opcode) == 2 && Y(ed_opcode) >= 4 && Z(ed_opcode) <= 3;
}

// The opcodes without prefix, but CB, that read or write at (HL). With DD or FD, the next byte is their offset
static bool has_memory_operand(uint8_t opcode)
{
    switch (X(opcode))
    {
        case 0:
            return Y(opcode) == OPERAND_MEMORY && Z(opcode) >= 4 && Z(opcode) <= 6;

        case 1:
            return opcode != OPCODE_HALT && (Y(opcode) == OPERAND_MEMORY || Z(opcode) == OPERAND_MEMORY);

        case 2:
            return Z(opcode) == OPERAND_MEMORY;
    }

    return false;
}

// The opcodes that change with DD or FD: the ones that use HL, H, L or (HL), but EX DE,HL and EXX
static bool is_changed_by_index(uint8_t opcode)
{
    const bool is_y_changed = Y(opcode) >= OPERAND_H && Y(opcode) <= OPERAND_MEMORY;
    const bool is_z_changed = Z(opcode) >= OPERAND_H && Z(opcode) <= OPERAND_MEMORY;

    switch (X(opcode))
    {
        case 0:
            switch (Z(opcode))
            {
                case 1:
                    return Q(opcode) == 1 || P(opcode) == PAIR_HL;

                case 2:
                case 3:
                    return P(opcode) == PAIR_HL;
            }
            return is_y_changed && is_z_changed;

        case 1:
            return opcode != OPCODE_HALT && (is_y_changed || is_z_changed);

        case 2:
            return is_z_changed;
    }

    switch (opcode)
    {
        case PREFIX_CB:
        case 0xe1: // POP HL
        case 0xe3: // EX (SP),HL
        case 0xe5: // PUSH HL
        case 0xe9: // JP (HL)
        case 0xf9: // LD SP,HL
            return true;
    }

    return false;
}

#pragma region Text
#define WRITE_TEXT(...) snprintf(text, DISASSEMBLER_TEXT_SIZE, __VA_ARGS__)

static void write_indexed_operand(char operand[INDEXED_OPERAND_SIZE], const char* index, uint8_t byte)
{
    const int offset = (int8_t)byte;
    snprintf(operand, INDEXED_OPERAND_SIZE, "(%s%c$%02X)", index, offset < 0 ? '-' : '+', offset < 0 ? -offset : offset);
}

static void write_cb_text(uint8_t opcode, const char* operand, char* text)
{
    switch (X(opcode))
    {
        case 0:
            WRITE_TEXT("%s %s", ROTATIONS[Y(opcode)], operand);
            break;

        case 1:
            WRITE_TEXT("BIT %d,%s", Y(opcode), operand);
            break;

        case 2:
            WRITE_TEXT("RES %d,%s", Y(opcode), operand);
            break;

        case 3:
            WRITE_TEXT("SET %d,%s", Y(opcode), operand);
            break;
    }
}

// DD CB and FD CB: the offset comes before the opcode, and most of the results are also copied to a register
static void write_indexed_cb_text(const char* index, uint8_t offset, uint8_t opcode, char* text)
{
    char operand[INDEXED_OPERAND_SIZE + 2]; // With the comma and the register
    write_indexed_operand(operand, index, offset);

    if (X(opcode) != 1 && Z(opcode) != OPERAND_MEMORY)
    {
        const size_t length = strlen(operand);
        operand[length] = ',';
        operand[length + 1] = REGISTERS[Z(opcode)][0];
        operand[length + 2] = '\0';
    }

    write_cb_text(opcode, operand, text);
}

// The bytes start at the ED
static int write_ed_text(const uint8_t* bytes, char* text)
{
    const uint8_t opcode = bytes[1];
    const int y = Y(opcode);
    const char* pair = PAIRS[P(opcode)];

    if (is_block_operation(opcode))
    {
        WRITE_TEXT("%s", BLOCK_OPERATIONS[y - 4][Z(opcode)]);
        return 2;
    }

    if (X(opcode) != 1 || (Z(opcode) == 7 && y >= 6))
    {
        WRITE_TEXT("DEFB $%02X,$%02X", PREFIX_ED, opcode);
        return 2;
    }

    switch (Z(opcode))
    {
        case 0:
            WRITE_TEXT("IN %s,(C)", y == OPERAND_MEMORY ? "F" : REGISTERS[y]);
            break;

        case 1:
            WRITE_TEXT("OUT (C),%s", y == OPERAND_MEMORY ? "0" : REGISTERS[y]);
            break;

        case 2:
            WRITE_TEXT("%s HL,%s", Q(opcode) == 1 ? "ADC" : "SBC", pair);
            break;

        case 3:
            if (Q(opcode) == 1)
            {
                WRITE_TEXT("LD %s,($%04X)", pair, get_word(bytes + 2));
            }
            else
            {
                WRITE_TEXT("LD ($%04X),%s", get_word(bytes + 2), pair);
            }
            return 4;

        case 4:
            WRITE_TEXT("NEG");
            break;

        case 5:
            WRITE_TEXT("%s", y == 1 ? "RETI" : "RETN");
            break;

        case 6:
            WRITE_TEXT("%s", INTERRUPT_MODES[y]);
            break;

        case 7:
            WRITE_TEXT("%s", ED_OPERATIONS[y]);
            break;
    }
    return 2;
}

// The opcodes 0x00 to 0x3f. The operands follow the opcode, and the offset of the index if it has one
static int write_first_quarter_text(uint8_t opcode, const uint8_t* operands, uint16_t next_address, const char* const* registers, const char* const* pairs, char* text)
{
    const int y = Y(opcode);
    const char* pair = pairs[P(opcode)];
    const bool q = Q(opcode) == 1;
    const uint16_t target = (uint16_t)(next_address + 1 + (int8_t)operands[0]); // Of a relative jump
    const char* loaded = P(opcode) == PAIR_HL ? pair : "A";

    switch (Z(opcode))
    {
        case 0:
            if (y == 0)
            {
                WRITE_TEXT("NOP");
                return 0;
            }
            if (y == 1)
            {
                WRITE_TEXT("EX AF,AF'");
                return 0;
            }

            if (y <= 3)
            {
                WRITE_TEXT("%s $%04X", y == 2 ? "DJNZ" : "JR", target);
            }
            else
            {
                WRITE_TEXT("JR %s,$%04X", CONDITIONS[y - 4], target);
            }
            return 1;

        case 1:
            if (q)
            {
                WRITE_TEXT("ADD %s,%s", pairs[PAIR_HL], pair);
                return 0;
            }
            WRITE_TEXT("LD %s,$%04X", pair, get_word(operands));
            return 2;

        case 2:
            if (P(opcode) <= 1)
            {
                if (q)
                {
                    WRITE_TEXT("LD A,(%s)", pair);
                }
                else
                {
                    WRITE_TEXT("LD (%s),A", pair);
                }
                return 0;
            }

            if (q)
            {
                WRITE_TEXT("LD %s,($%04X)", loaded, get_word(operands));
            }
            else
            {
                WRITE_TEXT("LD ($%04X),%s", get_word(operands), loaded);
            }
            return 2;

        case 3:
            WRITE_TEXT("%s %s", q ? "DEC" : "INC", pair);
            return 0;

        case 4:
            WRITE_TEXT("INC %s", registers[y]);
            return 0;

        case 5:
            WRITE_TEXT("DEC %s", registers[y]);
            return 0;

        case 6:
            WRITE_TEXT("LD %s,$%02X", registers[y], operands[0]);
            return 1;
    }

    WRITE_TEXT("%s", ACCUMULATOR_OPERATIONS[y]);
    return 0;
}

// The opcodes 0xc0 to 0xff, but the prefixes
static int write_last_quarter_text(uint8_t opcode, const uint8_t* operands, const char* const* pairs, char* text)
{
    const int y = Y(opcode);
    const char* index = pairs[PAIR_HL];
    const char* stack_pair = P(opcode) == 3 ? "AF" : pairs[P(opcode)];

    switch (Z(opcode))
    {
        case 0:
            WRITE_TEXT("RET %s", CONDITIONS[y]);
            return 0;

        case 1:
            if (Q(opcode) == 0)
            {
                WRITE_TEXT("POP %s", stack_pair);
                return 0;
            }

            switch (P(opcode))
            {
                case 0:
                    WRITE_TEXT("RET");
                    break;

                case 1:
                    WRITE_TEXT("EXX");
                    break;

                case 2:
                    WRITE_TEXT("JP (%s)", index);
                    break;

                case 3:
                    WRITE_TEXT("LD SP,%s", index);
                    break;
            }
            return 0;

        case 2:
            WRITE_TEXT("JP %s,$%04X", CONDITIONS[y], get_word(operands));
            return 2;

        case 3:
            switch (y)
            {
                case 0:
                    WRITE_TEXT("JP $%04X", get_word(operands));
                    return 2;

                case 2:
                    WRITE_TEXT("OUT ($%02X),A", operands[0]);
                    return 1;

                case 3:
                    WRITE_TEXT("IN A,($%02X)", operands[0]);
                    return 1;

                case 4:
                    WRITE_TEXT("EX (SP),%s", index);
                    return 0;

                case 5:
                    WRITE_TEXT("EX DE,HL");
                    return 0;

                case 6:
                    WRITE_TEXT("DI");
                    return 0;
            }
            WRITE_TEXT("EI");
            return 0;

        case 4:
            WRITE_TEXT("CALL %s,$%04X", CONDITIONS[y], get_word(operands));
            return 2;

        case 5:
            if (Q(opcode) == 0)
            {
                WRITE_TEXT("PUSH %s", stack_pair);
                return 0;
            }
            WRITE_TEXT("CALL $%04X", get_word(operands));
            return 2;

        case 6:
            WRITE_TEXT("%s$%02X", OPERATIONS[y], operands[0]);
            return 1;
    }

    WRITE_TEXT("RST $%02X", y * 8);
    return 0;
}

int Disassembler_get_text(const uint8_t bytes[DISASSEMBLER_BYTES_MAX], uint16_t address, char text[DISASSEMBLER_TEXT_SIZE])
{
    const char* registers[8];
    const char* pairs[4];
    char indexed_operand[INDEXED_OPERAND_SIZE];
    memcpy((void*)registers, REGISTERS, sizeof(registers));
    memcpy((void*)pairs, PAIRS, sizeof(pairs));

    int length = 0; // Of the prefix, the opcode and the offset

    if (is_index_prefix(bytes[0]))
    {
        if (!is_changed_by_index(bytes[1]))
        {
            WRITE_TEXT("DEFB $%02X", bytes[0]);
            return 1;
        }

        const bool is_ix = bytes[0] == PREFIX_DD;
        const char* index = is_ix ? "IX" : "IY";

        if (bytes[1] == PREFIX_CB)
        {
            write_indexed_cb_text(index, bytes[2], bytes[3], text);
            return 4;
        }

        pairs[PAIR_HL] = index;
        length++;

        if (has_memory_operand(bytes[1]))
        {
            // The other operand is still H or L
            write_indexed_operand(indexed_operand, index, bytes[2]);
            registers[OPERAND_MEMORY] = indexed_operand;
            length++;
        }
        else
        {
            registers[OPERAND_H] = is_ix ? "IXH" : "IYH";
            registers[OPERAND_L] = is_ix ? "IXL" : "IYL";
        }
    }
    else if (bytes[0] == PREFIX_CB)
    {
        write_cb_text(bytes[1], REGISTERS[Z(bytes[1])], text);
        return 2;
    }
    else if (bytes[0] == PREFIX_ED)
    {
        return write_ed_text(bytes, text);
    }

    const uint8_t opcode = bytes[length > 0 ? 1 : 0];
    length++;

    switch (X(opcode))
    {
        case 0:
            return length + write_first_quarter_text(opcode, bytes + length, (uint16_t)(address + length), registers, pairs, text);

        case 1:
            if (opcode == OPCODE_HALT)
            {
                WRITE_TEXT("HALT");
            }
            else
            {
                WRITE_TEXT("LD %s,%s", registers[Y(opcode)], registers[Z(opcode)]);
            }
            return length;

        case 2:
            WRITE_TEXT("%s%s", OPERATIONS[Y(opcode)], registers[Z(opcode)]);
            return length;
    }

    return length + write_last_quarter_text(opcode, bytes + length, pairs, text);
}

int Disassembler_get_jump(const uint8_t bytes[DISASSEMBLER_BYTES_MAX], uint16_t address)
{
    const uint8_t opcode = bytes[0];

    // DJNZ, JR and JR with a condition
    if (opcode == 0x10 || opcode == 0x18 || (opcode & 0xe7) == 0x20)
    {
        return (uint16_t)(address + 2 + (int8_t)bytes[1]);
    }

    // JP and CALL, also with a condition
    if (opcode == 0xc3 || opcode == 0xcd || (opcode & 0xc7) == 0xc2 || (opcode & 0xc7) == 0xc4)
    {
        return get_word(bytes + 1);
    }

    // RST
    return (opcode & 0xc7) == 0xc7 ? opcode & 0x38 : -1;
}
#pragma endregion

#pragma region Accesses
static inline void add_access(AccessList* list, Disassembler_AccessType type, int address)
{
    list->accesses[list->count++] = (Disassembler_Access){ type, (uint16_t)address };
}

static inline void add_word_access(AccessList* list, Disassembler_AccessType type, int address)
{
    add_access(list, type, address);
    add_access(list, type, address + 1);
}

static void add_push(AccessList* list, const Z80_Registers* registers)
{
    add_access(list, DISASSEMBLER_ACCESS_WRITE, registers->sp.w - 1);
    add_access(list, DISASSEMBLER_ACCESS_WRITE, registers->sp.w - 2);
}

static void add_pop(AccessList* list, const Z80_Registers* registers)
{
    add_word_access(list, DISASSEMBLER_ACCESS_READ, registers->sp.w);
}

static bool is_condition_true(int condition, const Z80_Registers* registers)
{
    static const uint8_t FLAGS[4] = { FLAG_Z, FLAG_C, FLAG_P, FLAG_S };
    const bool is_set = (registers->af.b.l & FLAGS[condition >> 1]) != 0;
    return is_set == ((condition & 1) != 0);
}

// BIT only reads
static void add_cb_accesses(AccessList* list, uint8_t opcode, int address)
{
    add_access(list, DISASSEMBLER_ACCESS_READ, address);
    if (X(opcode) != 1)
    {
        add_access(list, DISASSEMBLER_ACCESS_WRITE, address);
    }
}

// The bytes start at the ED
static void add_ed_accesses(AccessList* list, const uint8_t* bytes, const Z80_Registers* registers)
{
    const uint8_t opcode = bytes[1];
    const uint16_t bc = registers->bc.w;
    const uint16_t hl = registers->hl.w;

    if (is_block_operation(opcode))
    {
        switch (Z(opcode))
        {
            case 0:
                add_access(list, DISASSEMBLER_ACCESS_READ, hl);
                add_access(list, DISASSEMBLER_ACCESS_WRITE, registers->de.w);
                break;

            case 1:
                add_access(list, DISASSEMBLER_ACCESS_READ, hl);
                break;

            case 2:
                add_access(list, DISASSEMBLER_ACCESS_IN, bc);
                add_access(list, DISASSEMBLER_ACCESS_WRITE, hl);
                break;

            case 3:
                add_access(list, DISASSEMBLER_ACCESS_READ, hl);
                add_access(list, DISASSEMBLER_ACCESS_OUT, bc - 0x100); // B is decremented before
                break;
        }
        return;
    }

    if (X(opcode) != 1)
    {
        return;
    }

    switch (Z(opcode))
    {
        case 0:
            add_access(list, DISASSEMBLER_ACCESS_IN, bc);
            break;

        case 1:
            add_access(list, DISASSEMBLER_ACCESS_OUT, bc);
            break;

        case 3:
            add_word_access(list, Q(opcode) == 1 ? DISASSEMBLER_ACCESS_READ : DISASSEMBLER_ACCESS_WRITE, get_word(bytes + 2));
            break;

        case 5:
            add_pop(list, registers);
            break;

        case 7:
            if (Y(opcode) == 4 || Y(opcode) == 5) // RRD and RLD
            {
                add_access(list, DISASSEMBLER_ACCESS_READ, hl);
                add_access(list, DISASSEMBLER_ACCESS_WRITE, hl);
            }
            break;
    }
}

// The opcodes 0x00 to 0x3f. The address is the one of (HL), (IX+d) or (IY+d)
static void add_first_quarter_accesses(AccessList* list, uint8_t opcode, const uint8_t* operands, const Z80_Registers* registers, int address)
{
    switch (Z(opcode))
    {
        case 2:
        {
            const Disassembler_AccessType type = Q(opcode) == 1 ? DISASSEMBLER_ACCESS_READ : DISASSEMBLER_ACCESS_WRITE;
            switch (P(opcode))
            {
                case 0:
                    add_access(list, type, registers->bc.w);
                    break;

                case 1:
                    add_access(list, type, registers->de.w);
                    break;

                case PAIR_HL:
                    add_word_access(list, type, get_word(operands));
                    break;

                case 3:
                    add_access(list, type, get_word(operands));
                    break;
            }
            break;
        }

        case 4:
        case 5:
            if (Y(opcode) == OPERAND_MEMORY)
            {
                add_access(list, DISASSEMBLER_ACCESS_READ, address);
                add_access(list, DISASSEMBLER_ACCESS_WRITE, address);
            }
            break;

        case 6:
            if (Y(opcode) == OPERAND_MEMORY)
            {
                add_access(list, DISASSEMBLER_ACCESS_WRITE, address);
            }
            break;
    }
}

// The opcodes 0xc0 to 0xff, but the prefixes
static void add_last_quarter_accesses(AccessList* list, uint8_t opcode, const uint8_t* operands, const Z80_Registers* registers)
{
    const int port = operands[0] | (registers->af.b.h << 8);

    switch (Z(opcode))
    {
        case 0:
            if (is_condition_true(Y(opcode), registers))
            {
                add_pop(list, registers);
            }
            break;

        case 1:
            if (Q(opcode) == 0 || P(opcode) == 0) // POP and RET
            {
                add_pop(list, registers);
            }
            break;

        case 3:
            if (Y(opcode) == 2)
            {
                add_access(list, DISASSEMBLER_ACCESS_OUT, port);
            }
            else if (Y(opcode) == 3)
            {
                add_access(list, DISASSEMBLER_ACCESS_IN, port);
            }
            else if (Y(opcode) == 4) // EX (SP),HL
            {
                add_word_access(list, DISASSEMBLER_ACCESS_READ, registers->sp.w);
                add_access(list, DISASSEMBLER_ACCESS_WRITE, registers->sp.w + 1);
                add_access(list, DISASSEMBLER_ACCESS_WRITE, registers->sp.w);
            }
            break;

        case 4:
            if (is_condition_true(Y(opcode), registers))
            {
                add_push(list, registers);
            }
            break;

        case 5: // PUSH and CALL
        case 7: // RST
            add_push(list, registers);
            break;
    }
}

int Disassembler_get_accesses(const uint8_t bytes[DISASSEMBLER_BYTES_MAX], const Z80_Registers* registers, Disassembler_Access accesses[DISASSEMBLER_ACCESSES_MAX])
{
    AccessList list = { accesses, 0 };
    int address = registers->hl.w;
    int length = 0; // Of the prefix, the opcode and the offset

    if (is_index_prefix(bytes[0]))
    {
        if (!is_changed_by_index(bytes[1]))
        {
            return 0;
        }

        address = (bytes[0] == PREFIX_DD ? registers->ix.w : registers->iy.w) + (int8_t)bytes[2];

        if (bytes[1] == PREFIX_CB)
        {
            add_cb_accesses(&list, bytes[3], address);
            return list.count;
        }

        length = has_memory_operand(bytes[1]) ? 2 : 1;
    }
    else if (bytes[0] == PREFIX_CB)
    {
        if (Z(bytes[1]) == OPERAND_MEMORY)
        {
            add_cb_accesses(&list, bytes[1], address);
        }
        return list.count;
    }
    else if (bytes[0] == PREFIX_ED)
    {
        add_ed_accesses(&list, bytes, registers);
        return list.count;
    }

    const uint8_t opcode = bytes[length > 0 ? 1 : 0];
    length++;

    switch (X(opcode))
    {
        case 0:
            add_first_quarter_accesses(&list, opcode, bytes + length, registers, address);
            break;

        case 1:
        case 2:
            if (has_memory_operand(opcode))
            {
                const bool is_write = X(opcode) == 1 && Y(opcode) == OPERAND_MEMORY;
                add_access(&list, is_write ? DISASSEMBLER_ACCESS_WRITE : DISASSEMBLER_ACCESS_READ, address);
            }
            break;

        case 3:
            add_last_quarter_accesses(&list, opcode, bytes + length, registers);
            break;
    }

    return list.count;
}
#pragma endregion
