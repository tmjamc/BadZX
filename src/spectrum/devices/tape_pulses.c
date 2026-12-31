#include "tape_pulses.h"

#include <stdlib.h>
#include <stdbool.h>
#include "bytes.h"
#include "miniz.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define TAPE_HZ                 3500000
#define FIRST_CAPACITY          4096
#define PART_TACTS              0x40000 // A longer pulse is taken in parts, so the player can stop in a silence

#define CSW_HEADER_SIZE         10
#define CSW_COMPRESSION_RLE     1
#define CSW_COMPRESSION_Z_RLE   2
#define CSW_LONG_PULSE_SIZE     4
#define CSW_PULSE_SECONDS_MAX   3600 // Only a damaged file has a longer one

#define GENERALIZED_HEADER_SIZE 14
#define SYMBOL_LEVEL_MASK       0x03
#define PILOT_RUN_SIZE          3

typedef struct
{
    Tape_Pulses* pulses;
    uint32_t capacity;
    uint32_t max_count;
    Tape_PulsesResult result;
} PulseList;

typedef struct
{
    PulseList list;
    uint32_t rate;
    uint64_t remainder;     // Of the times in samples, so their errors don't add up
    uint32_t long_pulse;
    int long_pulse_missing; // Bytes that are still missing of a pulse of 4 bytes
} CswReader;

// The symbols of the pilot or of the data: a byte with what the first pulse does with the level, and the times of the pulses
typedef struct
{
    const uint8_t* symbols;
    size_t symbol_size;
    int pulse_count;
    int symbol_count;
} Alphabet;

static PulseList create_list(uint32_t max_count, Tape_Pulses* pulses)
{
    *pulses = (Tape_Pulses){ NULL, 0, 0 };
    return (PulseList){ pulses, 0, max_count, TAPE_PULSES_OK };
}

static bool add_item(PulseList* list, Tape_PulseLevel level, uint32_t tacts)
{
    Tape_Pulses* pulses = list->pulses;

    if (pulses->count == list->max_count)
    {
        list->result = TAPE_PULSES_ERR_TOO_MANY;
        return false;
    }

    if (pulses->count == list->capacity)
    {
        const uint32_t capacity = list->capacity ? list->capacity * 2 : FIRST_CAPACITY;
        uint32_t* items = realloc(pulses->items, capacity * sizeof(uint32_t));
        if (items == NULL)
        {
            list->result = TAPE_PULSES_ERR_NO_MEMORY;
            return false;
        }
        pulses->items = items;
        list->capacity = capacity;
    }

    pulses->items[pulses->count++] = ((uint32_t)level << TAPE_PULSE_LEVEL_SHIFT) | tacts;
    pulses->tacts += tacts;
    return true;
}

static bool add_pulse(PulseList* list, Tape_PulseLevel level, uint64_t tacts)
{
    while (tacts > PART_TACTS)
    {
        if (!add_item(list, level, PART_TACTS))
        {
            return false;
        }
        level = TAPE_PULSE_SAME;
        tacts -= PART_TACTS;
    }
    return add_item(list, level, (uint32_t)tacts);
}

static Tape_PulsesResult finish_list(const PulseList* list)
{
    if (list->result != TAPE_PULSES_OK)
    {
        free(list->pulses->items);
        *list->pulses = (Tape_Pulses){ NULL, 0, 0 };
    }
    return list->result;
}

static bool add_csw_pulse(CswReader* reader, uint32_t samples)
{
    if (samples / reader->rate >= CSW_PULSE_SECONDS_MAX)
    {
        reader->list.result = TAPE_PULSES_ERR_DAMAGED;
        return false;
    }

    const uint64_t time = (uint64_t)samples * TAPE_HZ + reader->remainder;
    reader->remainder = time % reader->rate;
    return add_pulse(&reader->list, TAPE_PULSE_EDGE, time / reader->rate);
}

// Each byte is the time of a pulse in samples. After a 0, the time has 4 bytes. Called by miniz too, which stops when it returns 0
static int read_csw_bytes(const void* data, int length, void* user)
{
    CswReader* reader = user;
    const uint8_t* bytes = data;

    for (int i = 0; i < length; i++)
    {
        if (reader->long_pulse_missing > 0)
        {
            reader->long_pulse = (reader->long_pulse >> 8) | ((uint32_t)bytes[i] << 24);
            if (--reader->long_pulse_missing == 0 && !add_csw_pulse(reader, reader->long_pulse))
            {
                return 0;
            }
        }
        else if (bytes[i] == 0)
        {
            reader->long_pulse_missing = CSW_LONG_PULSE_SIZE;
        }
        else if (!add_csw_pulse(reader, bytes[i]))
        {
            return 0;
        }
    }
    return 1;
}

Tape_PulsesResult Tape_pulses_read_csw(const uint8_t* data, size_t length, uint32_t max_count, Tape_Pulses* pulses)
{
    CswReader reader = { .list = create_list(max_count, pulses) };

    if (length < CSW_HEADER_SIZE)
    {
        return TAPE_PULSES_ERR_DAMAGED;
    }

    reader.rate = bytes_read24(data + 2);
    reader.remainder = reader.rate / 2;
    const uint8_t compression = data[5];
    if (reader.rate == 0 || (compression != CSW_COMPRESSION_RLE && compression != CSW_COMPRESSION_Z_RLE))
    {
        return TAPE_PULSES_ERR_DAMAGED;
    }

    data += CSW_HEADER_SIZE;
    length -= CSW_HEADER_SIZE;

    const bool complete = compression == CSW_COMPRESSION_RLE ? read_csw_bytes(data, (int)length, &reader) == 1
                                                             : tinfl_decompress_mem_to_callback(data, &length, read_csw_bytes, &reader, TINFL_FLAG_PARSE_ZLIB_HEADER) == 1;

    if (reader.list.result == TAPE_PULSES_OK && (!complete || reader.long_pulse_missing > 0))
    {
        reader.list.result = TAPE_PULSES_ERR_DAMAGED;
    }
    return finish_list(&reader.list);
}

// Moves the data past the alphabet. Returns false if it isn't complete
static bool read_alphabet(Alphabet* alphabet, const uint8_t** data, const uint8_t* end)
{
    alphabet->symbols = *data;
    alphabet->symbol_size = 1 + 2 * (size_t)alphabet->pulse_count;

    const size_t size = alphabet->symbol_size * alphabet->symbol_count;
    if (alphabet->pulse_count == 0 || (size_t)(end - *data) < size)
    {
        return false;
    }

    *data += size;
    return true;
}

// The first pulse always counts, even without time: it can be only a change of the level. Another one without time ends the symbol
static bool add_symbol(PulseList* list, const Alphabet* alphabet, int index)
{
    if (index >= alphabet->symbol_count)
    {
        list->result = TAPE_PULSES_ERR_DAMAGED;
        return false;
    }

    const uint8_t* symbol = alphabet->symbols + index * alphabet->symbol_size;
    if (!add_pulse(list, (Tape_PulseLevel)(symbol[0] & SYMBOL_LEVEL_MASK), bytes_read16(symbol + 1)))
    {
        return false;
    }

    for (int i = 1; i < alphabet->pulse_count; i++)
    {
        const uint16_t tacts = bytes_read16(symbol + 1 + i * 2);
        if (tacts == 0)
        {
            break;
        }
        if (!add_pulse(list, TAPE_PULSE_EDGE, tacts))
        {
            return false;
        }
    }
    return true;
}

static void add_pilot(PulseList* list, const Alphabet* alphabet, const uint8_t* runs, uint32_t run_count)
{
    for (uint32_t i = 0; i < run_count; i++)
    {
        const uint8_t* run = runs + (size_t)i * PILOT_RUN_SIZE;
        for (int repetitions = bytes_read16(run + 1); repetitions > 0; repetitions--)
        {
            if (!add_symbol(list, alphabet, run[0]))
            {
                return;
            }
        }
    }
}

static void add_data(PulseList* list, const Alphabet* alphabet, const uint8_t* data, uint32_t symbol_count, int symbol_bits)
{
    uint64_t bit = 0;
    for (uint32_t i = 0; i < symbol_count; i++)
    {
        int symbol = 0;
        for (int j = 0; j < symbol_bits; j++, bit++)
        {
            symbol = (symbol << 1) | ((data[bit >> 3] >> (7 - (bit & 7))) & 1);
        }
        if (!add_symbol(list, alphabet, symbol))
        {
            return;
        }
    }
}

Tape_PulsesResult Tape_pulses_read_generalized(const uint8_t* data, size_t length, uint32_t max_count, Tape_Pulses* pulses)
{
    PulseList list = create_list(max_count, pulses);

    if (length < GENERALIZED_HEADER_SIZE)
    {
        return TAPE_PULSES_ERR_DAMAGED;
    }

    // An alphabet of 256 symbols is stored as 0
    const uint32_t pilot_run_count = bytes_read32(data + 2);
    Alphabet pilot = { .pulse_count = data[6], .symbol_count = data[7] ? data[7] : 0x100 };
    const uint32_t data_symbol_count = bytes_read32(data + 8);
    Alphabet bits = { .pulse_count = data[12], .symbol_count = data[13] ? data[13] : 0x100 };

    const uint8_t* end = data + length;
    data += GENERALIZED_HEADER_SIZE;

    if (pilot_run_count > 0)
    {
        if (!read_alphabet(&pilot, &data, end) || (size_t)(end - data) / PILOT_RUN_SIZE < pilot_run_count)
        {
            return TAPE_PULSES_ERR_DAMAGED;
        }
        add_pilot(&list, &pilot, data, pilot_run_count);
        data += (size_t)pilot_run_count * PILOT_RUN_SIZE;
    }

    if (data_symbol_count > 0 && list.result == TAPE_PULSES_OK)
    {
        int symbol_bits = 0;
        while ((1 << symbol_bits) < bits.symbol_count)
        {
            symbol_bits++;
        }

        if (!read_alphabet(&bits, &data, end) || (uint64_t)(end - data) * 8 < (uint64_t)data_symbol_count * symbol_bits)
        {
            list.result = TAPE_PULSES_ERR_DAMAGED;
        }
        else
        {
            add_data(&list, &bits, data, data_symbol_count, symbol_bits);
        }
    }

    return finish_list(&list);
}
