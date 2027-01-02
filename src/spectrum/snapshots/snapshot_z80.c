#include "snapshot_internal.h"

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "models.h"
#include "bytes.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SNAP_HEADER_SIZE           30
#define SNAP_HEADER_EXTENDED_SIZE  32

#define SNAP_END_OF_BLOCK          0xed
#define SNAP_BLOCK_RAW             0xffff
#define SNAP_BLOCK_HEADER_SIZE     3

#define OFFSET_FLAGS               12
#define OFFSET_EXTENDED_LENGTH     30
#define OFFSET_PC                  32
#define OFFSET_HARDWARE_MODE       34
#define OFFSET_PORT_7FFD           35
#define OFFSET_HARDWARE_MODIFIED   37
#define OFFSET_AY_SELECTED         38
#define OFFSET_AY_REGISTERS        39
#define OFFSET_LOW_TACT_COUNTER    55
#define OFFSET_HIGH_TACT_COUNTER   57
#define OFFSET_LOW_ROM_PAGED       61
#define OFFSET_PORT_1FFD           86

#define FLAGS_COMPRESSED           0x20
#define FLAGS_R_BIT_7              0x01
#define FLAGS_BORDER_SHIFT         1
#define R_MASK                     0x7f // Bit 7 is in the flags
#define IM_MASK                    0x03
#define LOW_ROM_PAGED              0xff
#define MODEL_NOT_SUPPORTED        (-1)

#define SNAP_RUN_MIN               5
#define SNAP_RUN_MAX               255

#define EXTENDED_LENGTH_VERSION_2  23
#define EXTENDED_LENGTH_VERSION_3  54
#define EXTENDED_LENGTH_VERSION_3B 55

#define HARDWARE_MODIFIED          0x80 // 48K -> 16K, 128K -> +2, +3 -> +2A
#define HARDWARE_48K               0
#define HARDWARE_128K_VERSION_2    3
#define HARDWARE_128K_VERSION_3    4
#define HARDWARE_PLUS3             7
#define HARDWARE_PLUS3_ALTERNATE   8
#define HARDWARE_PENTAGON          9
#define HARDWARE_SCORPION          10
#define HARDWARE_PLUS2             12
#define HARDWARE_PLUS2A            13

#define PAGE_48K_4000              8
#define PAGE_48K_8000              4
#define PAGE_48K_C000              5
#define PAGE_128K_FIRST            3

static bool decompress(const uint8_t* src, size_t src_size, uint8_t* dst, size_t dst_size, bool has_end_marker)
{
    size_t si = 0;
    size_t di = 0;

    while (di < dst_size)
    {
        if (si >= src_size)
        {
            return false;
        }

        if (has_end_marker && src_size - si >= 4 && src[si] == 0x00 && src[si + 1] == SNAP_END_OF_BLOCK && src[si + 2] == SNAP_END_OF_BLOCK && src[si + 3] == 0x00)
        {
            return false;
        }

        if (src[si] == SNAP_END_OF_BLOCK && si + 1 < src_size && src[si + 1] == SNAP_END_OF_BLOCK)
        {
            if (src_size - si < 4)
            {
                return false;
            }

            const uint8_t count = src[si + 2];
            const uint8_t value = src[si + 3];

            if (count == 0 || count > dst_size - di)
            {
                return false;
            }

            memset(dst + di, value, count);
            di += count;
            si += 4;
        }
        else
        {
            dst[di++] = src[si++];
        }
    }

    return true;
}

static Snapshot_Z80Result parse_header(const uint8_t* buffer, Snapshot_Z80* s, uint8_t* flags)
{
    *flags = (buffer[OFFSET_FLAGS] == 0xff) ? 1 : buffer[OFFSET_FLAGS];

    Z80_Registers* r = &s->registers;
    r->af.b.h = buffer[0];
    r->af.b.l = buffer[1];
    r->bc.b.l = buffer[2];
    r->bc.b.h = buffer[3];
    r->hl.b.l = buffer[4];
    r->hl.b.h = buffer[5];
    r->pc.b.l = buffer[6];
    r->pc.b.h = buffer[7];
    r->sp.b.l = buffer[8];
    r->sp.b.h = buffer[9];
    r->i = buffer[10];
    r->r = buffer[11] & R_MASK;
    r->r7 = (uint8_t)((*flags & FLAGS_R_BIT_7) << 7);
    r->de.b.l = buffer[13];
    r->de.b.h = buffer[14];
    r->bc_.b.l = buffer[15];
    r->bc_.b.h = buffer[16];
    r->de_.b.l = buffer[17];
    r->de_.b.h = buffer[18];
    r->hl_.b.l = buffer[19];
    r->hl_.b.h = buffer[20];
    r->af_.b.h = buffer[21];
    r->af_.b.l = buffer[22];
    r->iy.b.l = buffer[23];
    r->iy.b.h = buffer[24];
    r->ix.b.l = buffer[25];
    r->ix.b.h = buffer[26];
    r->iff1 = (buffer[27] != 0);
    r->iff2 = (buffer[28] != 0);
    r->im = buffer[29] & IM_MASK;

    s->border = (*flags >> FLAGS_BORDER_SHIFT) & BORDER_MASK;

    return r->im > 2 ? SNAPSHOT_Z80_ERR_BAD_HEADER : SNAPSHOT_Z80_OK;
}

static Snapshot_Z80Result parse_version_1(const uint8_t* buffer, size_t length, uint8_t flags, Snapshot_Z80* s)
{
    s->model = Model_get_info(Snapshot_model_for_48k());

    const uint8_t* memory_block_start = buffer + SNAP_HEADER_SIZE;
    const size_t memory_block_size = length - SNAP_HEADER_SIZE;

    if (flags & FLAGS_COMPRESSED)
    {
        return decompress(memory_block_start, memory_block_size, s->ram, SNAP_RAM_48K_SIZE, true) ? SNAPSHOT_Z80_OK : SNAPSHOT_Z80_ERR_BAD_DATA;
    }

    if (memory_block_size < SNAP_RAM_48K_SIZE)
    {
        return SNAPSHOT_Z80_ERR_TRUNCATED;
    }

    memcpy(s->ram, memory_block_start, SNAP_RAM_48K_SIZE);
    return SNAPSHOT_Z80_OK;
}

static int page_chunk(const Model_Info* model, uint8_t page)
{
    if (!model->paging_enabled)
    {
        switch (page)
        {
            case PAGE_48K_4000:
                return 0;
            case PAGE_48K_8000:
                return 1;
            case PAGE_48K_C000:
                return 2;
        }

        return -1;
    }

    if (page >= PAGE_128K_FIRST && page < PAGE_128K_FIRST + model->ram_pages_count)
    {
        return page - PAGE_128K_FIRST;
    }

    return -1;
}

static int model_for_hardware(int version, uint8_t hardware, bool modified)
{
    if (hardware == HARDWARE_48K)
    {
        return modified ? MODEL_ZX_SPECTRUM_16K_ID : Snapshot_model_for_48k();
    }

    if ((version == 2 && hardware == HARDWARE_128K_VERSION_2) || (version == 3 && hardware == HARDWARE_128K_VERSION_3))
    {
        return modified ? MODEL_ZX_SPECTRUM_128K_PLUS2_ID : MODEL_ZX_SPECTRUM_128K_ID;
    }

    if (hardware == HARDWARE_PLUS2)
    {
        return MODEL_ZX_SPECTRUM_128K_PLUS2_ID;
    }

    if (hardware == HARDWARE_PLUS3 || hardware == HARDWARE_PLUS3_ALTERNATE)
    {
        return modified ? MODEL_ZX_SPECTRUM_128K_PLUS2A_ID : MODEL_ZX_SPECTRUM_128K_PLUS3_ID;
    }

    if (hardware == HARDWARE_PLUS2A)
    {
        return MODEL_ZX_SPECTRUM_128K_PLUS2A_ID;
    }

    if (hardware == HARDWARE_PENTAGON)
    {
        return MODEL_PENTAGON_128K_ID;
    }

    if (hardware == HARDWARE_SCORPION)
    {
        return MODEL_SCORPION_256K_ID;
    }

    return MODEL_NOT_SUPPORTED;
}

// Reads the memory pages, which start at index, after the header
static Snapshot_Z80Result read_pages(const uint8_t* buffer, size_t length, size_t index, Snapshot_Z80* s)
{
    uint32_t found_chunks = 0;
    // The Inves has 4 pages, but the one under the ROM is not in the file
    const int ram_pages_count = s->model->ram_pages_count == 4 ? 3 : s->model->ram_pages_count;
    const uint32_t required_chunks = (1u << ram_pages_count) - 1;

    while (length - index >= SNAP_BLOCK_HEADER_SIZE)
    {
        const int block_length = bytes_read16(buffer + index);
        const uint8_t page = buffer[index + 2];
        const bool is_raw = (block_length == SNAP_BLOCK_RAW);
        const size_t stored = is_raw ? SNAPSHOT_BANK_SIZE : block_length;

        index += SNAP_BLOCK_HEADER_SIZE;

        if (length - index < stored)
        {
            return SNAPSHOT_Z80_ERR_TRUNCATED;
        }

        const int chunk = page_chunk(s->model, page);
        if (chunk >= 0)
        {
            uint8_t* dst = s->ram + (size_t)(chunk * SNAPSHOT_BANK_SIZE);

            if (is_raw)
            {
                memcpy(dst, buffer + index, SNAPSHOT_BANK_SIZE);
            }
            else if (!decompress(buffer + index, stored, dst, SNAPSHOT_BANK_SIZE, false))
            {
                return SNAPSHOT_Z80_ERR_BAD_DATA;
            }

            found_chunks |= 1u << chunk;
        }

        index += stored;
    }

    if ((found_chunks & required_chunks) != required_chunks)
    {
        return SNAPSHOT_Z80_ERR_MISSING_PAGE;
    }

    return SNAPSHOT_Z80_OK;
}

// The T-state from the interrupt, or 0 if the counters of the file are not valid
static int read_ula_tact(const uint8_t* buffer, const Model_Info* model)
{
    const int quarter_tacts = model->tacts_per_frame >> 2;
    const int high = buffer[OFFSET_HIGH_TACT_COUNTER];
    const int low = bytes_read16(buffer + OFFSET_LOW_TACT_COUNTER);
    const int tact = (((high + 1) % 4) + 1) * quarter_tacts - (low + 1);

    return tact >= 0 && tact < model->tacts_per_frame ? tact : 0;
}

static Snapshot_Z80Result parse_version_2_3(const uint8_t* buffer, size_t length, Snapshot_Z80* s)
{
    if (length < SNAP_HEADER_EXTENDED_SIZE)
    {
        return SNAPSHOT_Z80_ERR_TRUNCATED;
    }

    const size_t extended_header_length = bytes_read16(buffer + OFFSET_EXTENDED_LENGTH);
    int version;
    if (extended_header_length == EXTENDED_LENGTH_VERSION_2)
    {
        version = 2;
    }
    else if (extended_header_length == EXTENDED_LENGTH_VERSION_3 || extended_header_length == EXTENDED_LENGTH_VERSION_3B)
    {
        version = 3;
    }
    else
    {
        return SNAPSHOT_Z80_ERR_BAD_HEADER;
    }

    if (length - SNAP_HEADER_EXTENDED_SIZE < extended_header_length)
    {
        return SNAPSHOT_Z80_ERR_TRUNCATED;
    }

    s->registers.pc.w = bytes_read16(buffer + OFFSET_PC);

    const uint8_t hardware = buffer[OFFSET_HARDWARE_MODE];
    const bool hardware_modified = (buffer[OFFSET_HARDWARE_MODIFIED] & HARDWARE_MODIFIED);

    const int model_id = model_for_hardware(version, hardware, hardware_modified);
    if (model_id == MODEL_NOT_SUPPORTED)
    {
        return SNAPSHOT_Z80_ERR_UNSUPPORTED_MACHINE;
    }

    s->model = Model_get_info(model_id);
    if (s->model == NULL)
    {
        return SNAPSHOT_Z80_ERR_UNSUPPORTED_MACHINE;
    }

    s->port_7ffd_value = buffer[OFFSET_PORT_7FFD];
    s->port_1ffd_value = extended_header_length == EXTENDED_LENGTH_VERSION_3B ? buffer[OFFSET_PORT_1FFD] : 0;
    s->ay_selected_register = buffer[OFFSET_AY_SELECTED];
    memcpy(s->ay_registers_values, buffer + OFFSET_AY_REGISTERS, SNAPSHOT_AY_REGISTER_COUNT);

    if (version == 3)
    {
        s->ula_tact = read_ula_tact(buffer, s->model);
    }

    return read_pages(buffer, length, SNAP_HEADER_EXTENDED_SIZE + extended_header_length, s);
}

static size_t compress(const uint8_t* src, size_t size, uint8_t* dst)
{
    size_t si = 0;
    size_t di = 0;

    while (si < size)
    {
        const uint8_t value = src[si];
        size_t run = 1;
        while (si + run < size && run < SNAP_RUN_MAX && src[si + run] == value)
        {
            run++;
        }

        if (run >= SNAP_RUN_MIN || (value == SNAP_END_OF_BLOCK && run >= 2))
        {
            dst[di++] = SNAP_END_OF_BLOCK;
            dst[di++] = SNAP_END_OF_BLOCK;
            dst[di++] = (uint8_t)run;
            dst[di++] = value;
            si += run;
        }
        else if (value == SNAP_END_OF_BLOCK)
        {
            dst[di++] = src[si++];
            if (si < size)
            {
                dst[di++] = src[si++];
            }
        }
        else
        {
            dst[di++] = src[si++];
        }
    }

    return di;
}

static uint8_t hardware_mode(int model_id)
{
    switch (model_id)
    {
        case MODEL_ZX_SPECTRUM_128K_ID:
            return HARDWARE_128K_VERSION_3;
        case MODEL_ZX_SPECTRUM_128K_PLUS2_ID:
            return HARDWARE_PLUS2;
        case MODEL_ZX_SPECTRUM_128K_PLUS2A_ID:
            return HARDWARE_PLUS2A;
        case MODEL_ZX_SPECTRUM_128K_PLUS3_ID:
            return HARDWARE_PLUS3;
        case MODEL_PENTAGON_128K_ID:
            return HARDWARE_PENTAGON;
        case MODEL_SCORPION_256K_ID:
            return HARDWARE_SCORPION;
    }

    return HARDWARE_48K;
}

static size_t build_header(const Snapshot_Z80* s, uint8_t* buffer)
{
    const Z80_Registers* r = &s->registers;
    buffer[0] = r->af.b.h;
    buffer[1] = r->af.b.l;
    buffer[2] = r->bc.b.l;
    buffer[3] = r->bc.b.h;
    buffer[4] = r->hl.b.l;
    buffer[5] = r->hl.b.h;
    buffer[8] = r->sp.b.l;
    buffer[9] = r->sp.b.h;
    buffer[10] = r->i;
    buffer[11] = r->r & R_MASK;
    buffer[OFFSET_FLAGS] = (uint8_t)(((r->r7 >> 7) & FLAGS_R_BIT_7) | ((s->border & BORDER_MASK) << FLAGS_BORDER_SHIFT));
    buffer[13] = r->de.b.l;
    buffer[14] = r->de.b.h;
    buffer[15] = r->bc_.b.l;
    buffer[16] = r->bc_.b.h;
    buffer[17] = r->de_.b.l;
    buffer[18] = r->de_.b.h;
    buffer[19] = r->hl_.b.l;
    buffer[20] = r->hl_.b.h;
    buffer[21] = r->af_.b.h;
    buffer[22] = r->af_.b.l;
    buffer[23] = r->iy.b.l;
    buffer[24] = r->iy.b.h;
    buffer[25] = r->ix.b.l;
    buffer[26] = r->ix.b.h;
    buffer[27] = r->iff1;
    buffer[28] = r->iff2;
    buffer[29] = r->im & IM_MASK;

    const int extended_length = s->model->has_port_1ffd ? EXTENDED_LENGTH_VERSION_3B : EXTENDED_LENGTH_VERSION_3;
    bytes_write16(buffer + OFFSET_EXTENDED_LENGTH, (uint32_t)extended_length);
    buffer[OFFSET_PC] = r->pc.b.l;
    buffer[OFFSET_PC + 1] = r->pc.b.h;
    buffer[OFFSET_HARDWARE_MODE] = hardware_mode(s->model->id);
    buffer[OFFSET_HARDWARE_MODIFIED] = s->model->id == MODEL_ZX_SPECTRUM_16K_ID ? HARDWARE_MODIFIED : 0;
    buffer[OFFSET_PORT_7FFD] = s->model->paging_enabled ? s->port_7ffd_value : 0;
    buffer[OFFSET_AY_SELECTED] = s->ay_selected_register;
    memcpy(buffer + OFFSET_AY_REGISTERS, s->ay_registers_values, SNAPSHOT_AY_REGISTER_COUNT);

    const int quarter_tacts = s->model->tacts_per_frame >> 2;
    const int tact = (s->ula_tact >= 0 && s->ula_tact < 4 * quarter_tacts) ? s->ula_tact : 0;
    const int low = quarter_tacts - (tact % quarter_tacts) - 1;
    bytes_write16(buffer + OFFSET_LOW_TACT_COUNTER, (uint32_t)low);
    buffer[OFFSET_HIGH_TACT_COUNTER] = (uint8_t)((tact / quarter_tacts + 3) % 4);

    buffer[OFFSET_LOW_ROM_PAGED] = LOW_ROM_PAGED;
    buffer[OFFSET_LOW_ROM_PAGED + 1] = LOW_ROM_PAGED;

    if (s->model->has_port_1ffd)
    {
        buffer[OFFSET_PORT_1FFD] = s->port_1ffd_value;
    }

    return SNAP_HEADER_EXTENDED_SIZE + (size_t)extended_length;
}

static size_t build_block(const uint8_t* page_data, uint8_t page, uint8_t* buffer)
{
    size_t length = compress(page_data, SNAPSHOT_BANK_SIZE, buffer + SNAP_BLOCK_HEADER_SIZE);
    uint16_t block_length = (uint16_t)length;

    if (length >= SNAPSHOT_BANK_SIZE)
    {
        memcpy(buffer + SNAP_BLOCK_HEADER_SIZE, page_data, SNAPSHOT_BANK_SIZE);
        length = SNAPSHOT_BANK_SIZE;
        block_length = SNAP_BLOCK_RAW;
    }

    bytes_write16(buffer, block_length);
    buffer[2] = page;
    return SNAP_BLOCK_HEADER_SIZE + length;
}

static size_t build(const Snapshot_Z80* s, uint8_t* buffer)
{
    static const uint8_t PAGES_48K[] = { PAGE_48K_4000, PAGE_48K_8000, PAGE_48K_C000 };

    size_t length = build_header(s, buffer);

    for (int chunk = 0; chunk < s->model->ram_pages_count; chunk++)
    {
        const uint8_t page = s->model->paging_enabled ? (uint8_t)(PAGE_128K_FIRST + chunk) : PAGES_48K[chunk];
        length += build_block(s->ram + (size_t)(chunk * SNAPSHOT_BANK_SIZE), page, buffer + length);
    }

    return length;
}

Snapshot_Z80Result Snapshot_parse_z80(const uint8_t* buffer, size_t length, Snapshot_Z80* s)
{
    if (length < SNAP_HEADER_SIZE)
    {
        return SNAPSHOT_Z80_ERR_TRUNCATED;
    }

    uint8_t flags;
    const Snapshot_Z80Result result = parse_header(buffer, s, &flags);
    if (result != SNAPSHOT_Z80_OK)
    {
        return result;
    }

    if (s->registers.pc.w != 0)
    {
        return parse_version_1(buffer, length, flags, s);
    }

    return parse_version_2_3(buffer, length, s);
}

uint8_t* Snapshot_z80_write_to_buffer(const Snapshot_Z80* snapshot, size_t* length)
{
    const size_t buffer_size = SNAP_HEADER_EXTENDED_SIZE + EXTENDED_LENGTH_VERSION_3B +
                               SNAPSHOT_BANKS_MAX * (SNAP_BLOCK_HEADER_SIZE + SNAPSHOT_BANK_SIZE);
    uint8_t* buffer = calloc(1, buffer_size);
    if (buffer != NULL)
    {
        *length = build(snapshot, buffer);
    }

    return buffer;
}

Snapshot_Z80Result Snapshot_z80_write(const Snapshot_Z80* snapshot, const char* file_name)
{
    size_t length;
    uint8_t* buffer = Snapshot_z80_write_to_buffer(snapshot, &length);
    if (buffer == NULL)
    {
        return SNAPSHOT_Z80_ERR_NO_MEMORY;
    }

    const Snapshot_Z80Result result = Snapshot_write_file(file_name, buffer, length);

    free(buffer);
    return result;
}
