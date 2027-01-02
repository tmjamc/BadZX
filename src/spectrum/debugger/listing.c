#include "listing.h"

#include <stdio.h>
#include <string.h>
#include "compiler.h"
#include "memory.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define BACK_BYTES       16 // To find the instruction before an address
#define TEXT_BYTES       22 // In a line
#define REPEATED_MIN     8
#define WORD_TABLE_MIN   4  // Only two bytes: a word after a call, usually an address of another ROM

static inline bool is_data(Rom_NamesKind kind)
{
    return kind >= ROM_NAMES_BYTES;
}

static inline bool is_character(uint8_t byte)
{
    return byte >= ' ' && byte < 0x7f && byte != '"';
}

static void find_target(int address, Listing_Line* line)
{
    Rom_NamesPlace place;
    if (address >= 0 && Rom_names_find((uint16_t)address, &place) && place.start == address)
    {
        line->target = place.name;
        line->target_kind = place.kind;
    }
}

static void read_instruction(uint16_t address, Listing_Line* line)
{
    for (int i = 0; i < DISASSEMBLER_BYTES_MAX; i++)
    {
        line->bytes[i] = Memory_read((uint16_t)(address + i));
    }

    line->length = Disassembler_get_text(line->bytes, address, line->text);
    line->bytes_count = line->length;
    find_target(Disassembler_get_jump(line->bytes, address), line);
}

static void read_bytes(uint16_t address, int length, Listing_Line* line)
{
    int text_length = snprintf(line->text, sizeof(line->text), "DEFB ");
    for (int i = 0; i < length; i++)
    {
        line->bytes[i] = Memory_read((uint16_t)(address + i));
        text_length += snprintf(line->text + text_length, sizeof(line->text) - (size_t)text_length, i ? ",$%02X" : "$%02X", line->bytes[i]);
    }

    line->length = length;
    line->bytes_count = length;
}

// Returns false if they aren't enough
static bool read_repeated_bytes(uint16_t address, int left, Listing_Line* line)
{
    const uint8_t byte = Memory_read(address);
    int count = 1;
    while (count < left && Memory_read((uint16_t)(address + count)) == byte)
    {
        count++;
    }
    if (count < REPEATED_MIN)
    {
        return false;
    }

    snprintf(line->text, sizeof(line->text), "DEFS $%04X,$%02X", count, byte);
    line->length = count;
    return true;
}

static void read_word(uint16_t address, bool in_table, Listing_Line* line)
{
    read_bytes(address, 2, line);
    const uint16_t word = (uint16_t)(line->bytes[0] | (line->bytes[1] << 8));
    snprintf(line->text, sizeof(line->text), "DEFW $%04X", word);
    if (in_table)
    {
        find_target(word, line);
    }
}

// Many texts mark their last character with the bit 7. Returns false if it doesn't start with a character
static bool read_text(uint16_t address, int left, Listing_Line* line)
{
    char characters[TEXT_BYTES + 1];
    const int length_max = min(left, TEXT_BYTES);
    int length = 0;
    bool is_last = false;
    while (length < length_max && !is_last)
    {
        const uint8_t byte = Memory_read((uint16_t)(address + length));
        if (!is_character(byte & 0x7f))
        {
            break;
        }
        characters[length] = (char)(byte & 0x7f);
        is_last = (byte & 0x80) != 0;
        length++;
    }
    if (length == 0)
    {
        return false;
    }

    characters[length] = 0;
    snprintf(line->text, sizeof(line->text), "DEFM \"%s\"%s", characters, is_last ? "+$80" : "");
    line->length = length;
    return true;
}

// The bytes between two texts, as their control codes
static int count_no_characters(uint16_t address, int left)
{
    const int length_max = min(left, DISASSEMBLER_BYTES_MAX);
    int length = 1;
    while (length < length_max && !is_character(Memory_read((uint16_t)(address + length)) & 0x7f))
    {
        length++;
    }

    return length;
}

static void read_data(uint16_t address, int pc, const Rom_NamesPlace* place, Listing_Line* line)
{
    const int end = pc > address && pc < place->end ? pc : place->end;
    const int left = end - address;

    if (place->kind == ROM_NAMES_TEXT)
    {
        if (!read_text(address, left, line))
        {
            read_bytes(address, count_no_characters(address, left), line);
        }
    }
    else if (place->kind == ROM_NAMES_WORDS && left >= 2)
    {
        read_word(address, place->end - place->start >= WORD_TABLE_MIN, line);
    }
    else if (!read_repeated_bytes(address, left, line))
    {
        read_bytes(address, min(left, DISASSEMBLER_BYTES_MAX), line);
    }
}

// The start of the line that has the address, from a place before it that is the start of a line
static uint16_t walk_to(uint16_t start, uint16_t address, int pc)
{
    while (true)
    {
        const uint16_t next = Listing_get_next(start, pc);
        if (next > address || next <= start)
        {
            return start;
        }
        start = next;
    }
}

void Listing_get_line(uint16_t address, int pc, Listing_Line* line)
{
    memset(line, 0, sizeof(*line));
    line->address = address;
    line->kind = ROM_NAMES_CODE;

    Rom_NamesPlace place;
    if (Rom_names_find(address, &place))
    {
        line->kind = place.kind;
        if (place.start == address)
        {
            line->name = place.name;
            line->starts_block = place.kind == ROM_NAMES_ROUTINE || (is_data(place.kind) && place.name != NULL);
        }
        if (is_data(place.kind) && address != pc)
        {
            read_data(address, pc, &place, line);
            return;
        }
    }

    read_instruction(address, line);

    // The program jumped into the middle of it
    if (pc > address && pc < address + line->length)
    {
        line->target = NULL;
        read_bytes(address, pc - address, line);
    }
}

uint16_t Listing_get_next(uint16_t address, int pc)
{
    Listing_Line line;
    Listing_get_line(address, pc, &line);
    return (uint16_t)(address + line.length);
}

uint16_t Listing_get_start(uint16_t address, int pc)
{
    Rom_NamesPlace place;
    return Rom_names_find(address, &place) ? walk_to(place.start, address, pc) : address;
}

// Where nothing is known the instructions can only be read forward: it starts some bytes before, until one of them ends just at the address
uint16_t Listing_get_previous(uint16_t address, int pc)
{
    Rom_NamesPlace place;
    const uint16_t last = (uint16_t)(address - 1);
    if (Rom_names_find(last, &place))
    {
        const uint16_t start = walk_to(place.start, last, pc);
        if (Listing_get_next(start, pc) == address)
        {
            return start;
        }
    }

    for (int back = BACK_BYTES; back > 0; back--)
    {
        uint16_t start = (uint16_t)(address - back);
        int left = back;
        while (left > 0)
        {
            const uint16_t next = Listing_get_next(start, pc);
            left -= (uint16_t)(next - start);
            if (left == 0)
            {
                return start;
            }
            start = next;
        }
    }

    return last;
}
