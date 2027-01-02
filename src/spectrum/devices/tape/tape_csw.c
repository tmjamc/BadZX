#include "tape_csw.h"

#include <stdlib.h>
#include <string.h>
#include "array.h"
#include "bytes.h"
#include "tape_pulses.h"
#include "tape_wav.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SIGNATURE         "Compressed Square Wave\x1a"
#define SIGNATURE_SIZE    23
#define VERSION_OFFSET    23
#define HEADER_1_SIZE     32
#define HEADER_2_SIZE     52 // Without its extension

#define FLAG_STARTS_HIGH  0x01

#define MIN_HZ            8000
#define MAX_HZ            0xffffff           // The most of a block of a .tzx
#define MAX_PULSE_SECONDS 3600               // Only a damaged file has a longer one
#define MAX_EDGES         (16 * 1024 * 1024)

typedef struct
{
    uint32_t hz;
    int compression;
    bool starts_high;
    size_t data_offset;
} Header;

// The samples where the level changes. The level before the first one is low
typedef struct
{
    uint32_t* items;
    uint32_t count;
    size_t capacity;
    uint32_t hz;
    uint32_t sample; // Where the next pulse starts
    Tape_CswResult result;
} Edges;

static bool read_header(const uint8_t* file, size_t length, Header* header)
{
    if (!Tape_csw_is_csw(file, length))
    {
        return false;
    }

    const int version = file[VERSION_OFFSET];
    if (version == 1 && length >= HEADER_1_SIZE)
    {
        header->hz = bytes_read16(file + 25);
        header->compression = file[27];
        header->starts_high = (file[28] & FLAG_STARTS_HIGH) != 0;
        header->data_offset = HEADER_1_SIZE;
    }
    else if (version == 2 && length >= HEADER_2_SIZE)
    {
        header->hz = bytes_read32(file + 25);
        header->compression = file[33];
        header->starts_high = (file[34] & FLAG_STARTS_HIGH) != 0;
        header->data_offset = HEADER_2_SIZE + (size_t)file[35];
    }
    else
    {
        return false;
    }

    return header->hz >= MIN_HZ && header->hz <= MAX_HZ && header->data_offset <= length;
}

static bool add_edge(Edges* edges)
{
    // Two changes at once are none
    if (edges->count > 0 && edges->items[edges->count - 1] == edges->sample)
    {
        edges->count--;
        return true;
    }

    if (edges->count == MAX_EDGES)
    {
        edges->result = TAPE_CSW_ERR_TOO_BIG;
        return false;
    }

    uint32_t* items = array_reserve(edges->items, &edges->capacity, (size_t)edges->count + 1, sizeof(uint32_t));
    if (items == NULL)
    {
        edges->result = TAPE_CSW_ERR_NO_MEMORY;
        return false;
    }
    edges->items = items;

    edges->items[edges->count++] = edges->sample;
    return true;
}

// The level changes at the end of each pulse, also of the last one
static bool add_pulse(void* user, uint32_t samples)
{
    Edges* edges = user;

    if (samples / edges->hz >= MAX_PULSE_SECONDS)
    {
        edges->result = TAPE_CSW_ERR_TRUNCATED;
        return false;
    }
    if (samples > UINT32_MAX - edges->sample)
    {
        edges->result = TAPE_CSW_ERR_TOO_BIG;
        return false;
    }

    edges->sample += samples;
    return add_edge(edges);
}

bool Tape_csw_is_csw(const uint8_t* file, size_t length)
{
    return length > VERSION_OFFSET && memcmp(file, SIGNATURE, SIGNATURE_SIZE) == 0;
}

Tape_CswResult Tape_csw_to_tzx(const uint8_t* file, size_t length, uint8_t** tzx, size_t* tzx_length)
{
    Header header;
    if (!read_header(file, length, &header))
    {
        return TAPE_CSW_ERR_HEADER;
    }

    Edges edges = { .hz = header.hz };
    bool complete = !header.starts_high || add_edge(&edges);
    complete = complete && Tape_pulses_unpack_csw(file + header.data_offset, length - header.data_offset, header.compression, add_pulse, &edges);

    Tape_CswResult result = edges.result;
    if (result == TAPE_CSW_OK && !complete)
    {
        result = TAPE_CSW_ERR_TRUNCATED;
    }
    if (result == TAPE_CSW_OK && edges.sample == 0)
    {
        result = TAPE_CSW_ERR_EMPTY;
    }
    if (result == TAPE_CSW_OK && Tape_wav_edges_to_tzx(edges.items, edges.count, edges.sample, (int)header.hz, tzx, tzx_length) != TAPE_WAV_OK)
    {
        result = TAPE_CSW_ERR_NO_MEMORY;
    }

    free(edges.items);
    return result;
}
