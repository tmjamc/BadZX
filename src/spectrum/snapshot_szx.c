#include "snapshot_internal.h"

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "models.h"
#include "bytes.h"
#include "miniz.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// .szx (zx-state) format, as written by Spectaculator, Fuse and others: a header and a list of chunks (id, length, data).
// Only the chunks of the emulated state are read; the others (keyboard, joystick, disks, creator...) are skipped.

#define SZX_HEADER_SIZE             8
#define SZX_CHUNK_HEADER_SIZE       8
#define SZX_MAJOR_VERSION           1
#define SZX_VERSION_1_4             0x0104

#define SZX_HEADER_MAJOR_VERSION    4
#define SZX_HEADER_MINOR_VERSION    5
#define SZX_HEADER_MACHINE          6

#define SZX_MACHINE_16K             0
#define SZX_MACHINE_48K             1
#define SZX_MACHINE_128K            2
#define SZX_MACHINE_PLUS2           3
#define SZX_MACHINE_PLUS2A          4
#define SZX_MACHINE_PLUS3           5
#define SZX_MACHINE_PENTAGON_128K   7

#define SZX_Z80R_SIZE               37
#define SZX_Z80R_CYCLES_START       29
#define SZX_Z80R_MEMPTR             35

#define SZX_SPCR_SIZE               8
#define SZX_AY_SIZE                 18
#define SZX_RAMP_HEADER_SIZE        3
#define SZX_RAMP_COMPRESSED         0x0001

#define SZX_PAGE_COUNT_128K         8

static const char SZX_MAGIC[] = { 'Z', 'X', 'S', 'T' };

static int model_for_machine(uint8_t machine)
{
    switch (machine)
    {
        case SZX_MACHINE_16K:           return MODEL_ZX_SPECTRUM_16K_ID;
        case SZX_MACHINE_48K:           return Snapshot_model_for_48k();
        case SZX_MACHINE_128K:          return MODEL_ZX_SPECTRUM_128K_ID;
        case SZX_MACHINE_PLUS2:         return MODEL_ZX_SPECTRUM_128K_PLUS2_ID;
        case SZX_MACHINE_PLUS2A:        return MODEL_ZX_SPECTRUM_128K_PLUS2A_ID;
        case SZX_MACHINE_PLUS3:         return MODEL_ZX_SPECTRUM_128K_PLUS3_ID;
        case SZX_MACHINE_PENTAGON_128K: return MODEL_PENTAGON_128K_ID;
        default:                        return -1;
    }
}

static bool is_chunk(const uint8_t* id, const char* name)
{
    return memcmp(id, name, 4) == 0;
}

static Snapshot_Z80Result read_z80r(const uint8_t* data, uint32_t length, int version, Snapshot_Z80* s)
{
    if (length < SZX_Z80R_SIZE)
    {
        return SNAPSHOT_Z80_ERR_BAD_DATA;
    }

    Z80_Registers* r = &s->registers;
    r->af.b.l = data[0];
    r->af.b.h = data[1];
    r->bc.w = (uint16_t)bytes_read16(data + 2);
    r->de.w = (uint16_t)bytes_read16(data + 4);
    r->hl.w = (uint16_t)bytes_read16(data + 6);
    r->af_.b.l = data[8];
    r->af_.b.h = data[9];
    r->bc_.w = (uint16_t)bytes_read16(data + 10);
    r->de_.w = (uint16_t)bytes_read16(data + 12);
    r->hl_.w = (uint16_t)bytes_read16(data + 14);
    r->ix.w = (uint16_t)bytes_read16(data + 16);
    r->iy.w = (uint16_t)bytes_read16(data + 18);
    r->sp.w = (uint16_t)bytes_read16(data + 20);
    r->pc.w = (uint16_t)bytes_read16(data + 22);
    r->i = data[24];
    r->r = (uint8_t)(data[25] & 0x7f);
    r->r7 = (uint8_t)(data[25] & 0x80);
    r->iff1 = (data[26] != 0);
    r->iff2 = (data[27] != 0);
    r->im = data[28];

    // The halted flag isn't needed: PC points to the HALT, which Snapshot_z80_apply detects
    if (version >= SZX_VERSION_1_4)
    {
        r->mem_ptr.w = (uint16_t)bytes_read16(data + SZX_Z80R_MEMPTR);
    }

    const uint32_t tact = bytes_read32(data + SZX_Z80R_CYCLES_START);
    s->ula_tact = tact < (uint32_t)s->model->tacts_per_frame ? (int)tact : 0;

    return r->im > 2 ? SNAPSHOT_Z80_ERR_BAD_DATA : SNAPSHOT_Z80_OK;
}

static Snapshot_Z80Result read_spcr(const uint8_t* data, uint32_t length, Snapshot_Z80* s)
{
    if (length < SZX_SPCR_SIZE)
    {
        return SNAPSHOT_Z80_ERR_BAD_DATA;
    }

    s->border = (uint8_t)(data[0] & BORDER_MASK);
    s->port_7ffd_value = data[1];
    s->port_1ffd_value = s->model->has_port_1ffd ? data[2] : 0;

    return SNAPSHOT_Z80_OK;
}

static Snapshot_Z80Result read_ay(const uint8_t* data, uint32_t length, Snapshot_Z80* s)
{
    if (length < SZX_AY_SIZE)
    {
        return SNAPSHOT_Z80_ERR_BAD_DATA;
    }

    s->ay_selected_register = data[1];
    memcpy(s->ay_registers_values, data + 2, SNAPSHOT_AY_REGISTER_COUNT);

    return SNAPSHOT_Z80_OK;
}

// Where the page goes in s->ram: by bank with paging, at 0x4000, 0x8000, 0xc000 without it. -1 if the model doesn't have it.
static int page_offset(const Model_Info* model, uint8_t page)
{
    if (model->paging_enabled)
    {
        return page < SZX_PAGE_COUNT_128K ? page * SNAPSHOT_BANK_SIZE : -1;
    }

    switch (page)
    {
        case 5: return 0;
        case 2: return model->id == MODEL_ZX_SPECTRUM_16K_ID ? -1 : SNAPSHOT_BANK_SIZE;
        case 0: return model->id == MODEL_ZX_SPECTRUM_16K_ID ? -1 : 2 * SNAPSHOT_BANK_SIZE;
        default: return -1;
    }
}

static Snapshot_Z80Result read_ramp(const uint8_t* data, uint32_t length, Snapshot_Z80* s, uint32_t* pages_read)
{
    if (length < SZX_RAMP_HEADER_SIZE)
    {
        return SNAPSHOT_Z80_ERR_BAD_DATA;
    }

    const uint16_t flags = (uint16_t)bytes_read16(data);
    const uint8_t page = data[2];
    const uint8_t* src = data + SZX_RAMP_HEADER_SIZE;
    const size_t src_length = length - SZX_RAMP_HEADER_SIZE;

    const int offset = page_offset(s->model, page);
    if (offset < 0)
    {
        return SNAPSHOT_Z80_OK;
    }

    uint8_t* dst = s->ram + offset;

    if (flags & SZX_RAMP_COMPRESSED)
    {
        if (tinfl_decompress_mem_to_mem(dst, SNAPSHOT_BANK_SIZE, src, src_length, TINFL_FLAG_PARSE_ZLIB_HEADER) != SNAPSHOT_BANK_SIZE)
        {
            return SNAPSHOT_Z80_ERR_BAD_DATA;
        }
    }
    else
    {
        if (src_length != SNAPSHOT_BANK_SIZE)
        {
            return SNAPSHOT_Z80_ERR_BAD_DATA;
        }
        memcpy(dst, src, SNAPSHOT_BANK_SIZE);
    }

    *pages_read |= 1u << page;
    return SNAPSHOT_Z80_OK;
}

static uint32_t pages_needed(const Model_Info* model)
{
    if (model->paging_enabled)
    {
        return (1u << SZX_PAGE_COUNT_128K) - 1;
    }
    return model->id == MODEL_ZX_SPECTRUM_16K_ID ? (1u << 5) : (1u << 5) | (1u << 2) | (1u << 0);
}

Snapshot_Z80Result Snapshot_parse_szx(const uint8_t* buffer, size_t length, Snapshot_Z80* s)
{
    if (length < SZX_HEADER_SIZE || memcmp(buffer, SZX_MAGIC, sizeof(SZX_MAGIC)) != 0 ||
        buffer[SZX_HEADER_MAJOR_VERSION] != SZX_MAJOR_VERSION)
    {
        return SNAPSHOT_Z80_ERR_BAD_HEADER;
    }

    const int version = (buffer[SZX_HEADER_MAJOR_VERSION] << 8) | buffer[SZX_HEADER_MINOR_VERSION];

    const int model_id = model_for_machine(buffer[SZX_HEADER_MACHINE]);
    if (model_id < 0)
    {
        return SNAPSHOT_Z80_ERR_UNSUPPORTED_MACHINE;
    }
    s->model = Model_get_info((Model_Id)model_id);

    bool registers_read = false;
    uint32_t pages_read = 0;
    size_t position = SZX_HEADER_SIZE;

    while (position < length)
    {
        if (length - position < SZX_CHUNK_HEADER_SIZE)
        {
            return SNAPSHOT_Z80_ERR_TRUNCATED;
        }

        const uint8_t* id = buffer + position;
        const uint32_t chunk_length = bytes_read32(buffer + position + 4);
        position += SZX_CHUNK_HEADER_SIZE;

        if (chunk_length > length - position)
        {
            return SNAPSHOT_Z80_ERR_TRUNCATED;
        }

        const uint8_t* data = buffer + position;
        Snapshot_Z80Result result = SNAPSHOT_Z80_OK;

        if (is_chunk(id, "Z80R"))
        {
            result = read_z80r(data, chunk_length, version, s);
            registers_read = true;
        }
        else if (is_chunk(id, "SPCR"))
        {
            result = read_spcr(data, chunk_length, s);
        }
        else if (is_chunk(id, "AY\0\0"))
        {
            result = read_ay(data, chunk_length, s);
        }
        else if (is_chunk(id, "RAMP"))
        {
            result = read_ramp(data, chunk_length, s, &pages_read);
        }

        if (result != SNAPSHOT_Z80_OK)
        {
            return result;
        }
        position += chunk_length;
    }

    if (!registers_read)
    {
        return SNAPSHOT_Z80_ERR_BAD_DATA;
    }

    const uint32_t needed = pages_needed(s->model);
    return (pages_read & needed) == needed ? SNAPSHOT_Z80_OK : SNAPSHOT_Z80_ERR_MISSING_PAGE;
}
