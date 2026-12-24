#include "snapshot.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "z80.h"
#include "models.h"
#include "memory.h"
#include "tape_player.h"
#include "ula.h"
#include "beeper.h"
#include "ay_3_8912.h"
#include "wd_1793.h"
#include "u_pd_765_a.h"
#include "bytes.h"
#include "file.h"
#include "audio.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SNAP_HEADER_SIZE           30
#define SNAP_HEADER_EXTENDED_SIZE  32
#define SNAP_RAM_48K_SIZE          (3 * SNAPSHOT_BANK_SIZE)
#define SNAP_MAX_FILE_SIZE         (1024 * 1024)
#define SNAP_RESOURCE_TYPE         "SNAPSHOT"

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

#define Z80_OPCODE_HALT            0x76

#define FLAGS_COMPRESSED           0x20
#define FLAGS_R_BIT_7              0x01
#define FLAGS_BORDER_SHIFT         1
#define BORDER_MASK                0x07
#define IM_MASK                    0x03
#define LOW_ROM_PAGED              0xff
#define PORT_1FFD_MOTOR            0x08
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
#define HARDWARE_PLUS2             12
#define HARDWARE_PLUS2A            13

#define PAGE_48K_4000              8
#define PAGE_48K_8000              4
#define PAGE_48K_C000              5
#define PAGE_128K_FIRST            3
#define PAGE_128K_LAST             10

#define ADDRESS_RAM_48K            0x4000
#define ADDRESS_PAGED_BANK         0xc000

#define SNA_HEADER_SIZE            27
#define SNA_48K_SIZE               (SNA_HEADER_SIZE + SNAP_RAM_48K_SIZE)
#define SNA_128K_EXTRA_HEADER_SIZE 4
#define SNA_128K_MIN_SIZE          (SNA_48K_SIZE + SNA_128K_EXTRA_HEADER_SIZE)
#define SNA_IFF2_BIT               0x04
#define SNA_128K_SCREEN_BANK       5
#define SNA_128K_FIXED_BANK        2
#define PORT_7FFD_RAM_PAGE         0x07
#define SNA_128K_MAX_SIZE          (SNA_128K_MIN_SIZE + 6 * SNAPSHOT_BANK_SIZE)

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

static Snapshot_Z80Result read_file(const char* file_name, uint8_t** buffer, size_t* length)
{
    switch (File_read(file_name, SNAP_MAX_FILE_SIZE, buffer, length))
    {
        case FILE_READ_OK:            return SNAPSHOT_Z80_OK;
        case FILE_READ_ERR_OPEN:      return SNAPSHOT_Z80_ERR_OPEN;
        case FILE_READ_ERR_TOO_BIG:   return SNAPSHOT_Z80_ERR_TOO_BIG;
        case FILE_READ_ERR_NO_MEMORY: return SNAPSHOT_Z80_ERR_NO_MEMORY;
        default:                      return SNAPSHOT_Z80_ERR_READ;
    }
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
    r->r = buffer[11] & 0x7f;
    r->r7 = ((uint8_t)((*flags & 0x01) << 7));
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
    r->im = (buffer[29] & 0x03);

    s->border = (*flags >> 1) & 0x07;

    return r->im > 2 ? SNAPSHOT_Z80_ERR_BAD_HEADER : SNAPSHOT_Z80_OK;
}

// The formats have no code for the Inves, so the 48K snapshots stay in it if it's the current model
static int model_for_48k(void)
{
    return Model_current->id == MODEL_INVES_SPECTRUM_PLUS_ID ? MODEL_INVES_SPECTRUM_PLUS_ID : MODEL_ZX_SPECTRUM_48K_ID;
}

static Snapshot_Z80Result parse_version_1(const uint8_t* buffer, size_t length, uint8_t flags, Snapshot_Z80* s)
{
    s->model = Model_get_info(model_for_48k());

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

    if (page >= PAGE_128K_FIRST && page <= PAGE_128K_LAST)
    {
        return page - PAGE_128K_FIRST;
    }

    return -1;
}

static int model_for_hardware(int version, uint8_t hardware, bool modified)
{
    if (hardware == HARDWARE_48K)
    {
        return modified ? MODEL_ZX_SPECTRUM_16K_ID : model_for_48k();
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

    return MODEL_NOT_SUPPORTED;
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

    s->registers.pc.w = (uint16_t)bytes_read16(buffer + OFFSET_PC);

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

    size_t index = SNAP_HEADER_EXTENDED_SIZE + extended_header_length;
    uint8_t found_chunks = 0;
    // The Inves has 4 pages, but the one under the ROM is not in the file
    const int ram_pages_count = s->model->ram_pages_count == 4 ? 3 : s->model->ram_pages_count;
    const uint8_t required_chunks = (uint8_t)((1 << ram_pages_count) - 1);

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

            found_chunks |= (uint8_t)(1 << chunk);
        }

        index += stored;
    }

    if ((found_chunks & required_chunks) != required_chunks)
    {
        return SNAPSHOT_Z80_ERR_MISSING_PAGE;
    }

    if (version == 3)
    {
        const int quarter_tacts = s->model->tacts_per_frame >> 2;
        const int high = buffer[OFFSET_HIGH_TACT_COUNTER];
        const int low = bytes_read16(buffer + OFFSET_LOW_TACT_COUNTER);
        s->ula_tact = (((high + 1) % 4) + 1) * quarter_tacts - (low + 1);
        if (s->ula_tact < 0 || s->ula_tact >= s->model->tacts_per_frame)
        {
            s->ula_tact = 0;
        }
    }

    return SNAPSHOT_Z80_OK;
}

static Snapshot_Z80Result parse(const uint8_t* buffer, size_t length, Snapshot_Z80* s)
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

static Snapshot_Z80Result parse_sna_header(const uint8_t* buffer, Snapshot_Z80* s)
{
    Z80_Registers* r = &s->registers;
    r->i = buffer[0];
    r->hl_.b.l = buffer[1];
    r->hl_.b.h = buffer[2];
    r->de_.b.l = buffer[3];
    r->de_.b.h = buffer[4];
    r->bc_.b.l = buffer[5];
    r->bc_.b.h = buffer[6];
    r->af_.b.l = buffer[7];
    r->af_.b.h = buffer[8];
    r->hl.b.l = buffer[9];
    r->hl.b.h = buffer[10];
    r->de.b.l = buffer[11];
    r->de.b.h = buffer[12];
    r->bc.b.l = buffer[13];
    r->bc.b.h = buffer[14];
    r->iy.b.l = buffer[15];
    r->iy.b.h = buffer[16];
    r->ix.b.l = buffer[17];
    r->ix.b.h = buffer[18];
    r->iff1 = r->iff2 = (buffer[19] & SNA_IFF2_BIT) != 0;
    r->r = buffer[20] & 0x7f;
    r->r7 = buffer[20] & 0x80;
    r->af.b.l = buffer[21];
    r->af.b.h = buffer[22];
    r->sp.b.l = buffer[23];
    r->sp.b.h = buffer[24];
    r->im = buffer[25];

    s->border = buffer[26] & BORDER_MASK;

    return r->im > 2 ? SNAPSHOT_Z80_ERR_BAD_HEADER : SNAPSHOT_Z80_OK;
}

// 48K .sna: PC is on the stack, as the snapshot was taken inside an interrupt routine that ends with RETN
static Snapshot_Z80Result parse_sna_48k(const uint8_t* buffer, Snapshot_Z80* s)
{
    s->model = Model_get_info(model_for_48k());
    memcpy(s->ram, buffer + SNA_HEADER_SIZE, SNAP_RAM_48K_SIZE);

    Z80_Registers* r = &s->registers;
    if (r->sp.w < ADDRESS_RAM_48K || r->sp.w == 0xffff)
    {
        return SNAPSHOT_Z80_ERR_BAD_DATA;
    }

    const size_t offset = (size_t)(r->sp.w - ADDRESS_RAM_48K);
    r->pc.b.l = s->ram[offset];
    r->pc.b.h = s->ram[offset + 1];
    r->sp.w += 2;

    return SNAPSHOT_Z80_OK;
}

// 128K .sna: banks 5, 2 and the paged one, then PC, port 7ffd, TR-DOS flag and the remaining banks in ascending order
static Snapshot_Z80Result parse_sna_128k(const uint8_t* buffer, size_t length, Snapshot_Z80* s)
{
    const uint8_t* extra = buffer + SNA_48K_SIZE;
    const bool trdos_paged = extra[3] != 0;

    s->registers.pc.b.l = extra[0];
    s->registers.pc.b.h = extra[1];
    s->port_7ffd_value = extra[2];

    if (trdos_paged)
    {
        s->model = Model_get_info(MODEL_PENTAGON_128K_ID);
    }
    else if (Model_current->paging_enabled && !Model_current->has_port_1ffd)
    {
        s->model = Model_current;
    }
    else
    {
        s->model = Model_get_info(MODEL_ZX_SPECTRUM_128K_ID);
    }

    const int paged_bank = s->port_7ffd_value & PORT_7FFD_RAM_PAGE;
    const uint8_t* src = buffer + SNA_HEADER_SIZE;

    memcpy(s->ram + (size_t)(SNA_128K_SCREEN_BANK * SNAPSHOT_BANK_SIZE), src, SNAPSHOT_BANK_SIZE);
    memcpy(s->ram + (size_t)(SNA_128K_FIXED_BANK * SNAPSHOT_BANK_SIZE), src + SNAPSHOT_BANK_SIZE, SNAPSHOT_BANK_SIZE);
    memcpy(s->ram + (size_t)(paged_bank * SNAPSHOT_BANK_SIZE), src + 2 * SNAPSHOT_BANK_SIZE, SNAPSHOT_BANK_SIZE);

    src = buffer + SNA_128K_MIN_SIZE;
    const uint8_t* end = buffer + length;

    for (int bank = 0; bank < SNAPSHOT_BANKS_MAX; bank++)
    {
        if (bank == SNA_128K_SCREEN_BANK || bank == SNA_128K_FIXED_BANK || bank == paged_bank)
        {
            continue;
        }

        if (end - src < SNAPSHOT_BANK_SIZE)
        {
            return SNAPSHOT_Z80_ERR_TRUNCATED;
        }

        memcpy(s->ram + (size_t)(bank * SNAPSHOT_BANK_SIZE), src, SNAPSHOT_BANK_SIZE);
        src += SNAPSHOT_BANK_SIZE;
    }

    return SNAPSHOT_Z80_OK;
}

static Snapshot_Z80Result parse_sna(const uint8_t* buffer, size_t length, Snapshot_Z80* s)
{
    if (length < SNA_48K_SIZE || (length > SNA_48K_SIZE && length < SNA_128K_MIN_SIZE))
    {
        return SNAPSHOT_Z80_ERR_TRUNCATED;
    }

    const Snapshot_Z80Result result = parse_sna_header(buffer, s);
    if (result != SNAPSHOT_Z80_OK)
    {
        return result;
    }

    return length == SNA_48K_SIZE ? parse_sna_48k(buffer, s) : parse_sna_128k(buffer, length, s);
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
    buffer[11] = r->r & 0x7f;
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

static Snapshot_Z80* load_from_buffer(const uint8_t* buffer, size_t length, bool sna, Snapshot_Z80Result* result)
{
    Snapshot_Z80* s = calloc(1, sizeof(Snapshot_Z80));
    if (s == NULL)
    {
        *result = SNAPSHOT_Z80_ERR_NO_MEMORY;
        return NULL;
    }

    *result = sna ? parse_sna(buffer, length, s) : parse(buffer, length, s);

    if (*result != SNAPSHOT_Z80_OK)
    {
        free(s);
        return NULL;
    }
    return s;
}

static Snapshot_Z80* load_from_file(const char* file_name, bool sna, Snapshot_Z80Result* result)
{
    uint8_t* buffer = NULL;
    size_t length = 0;

    *result = read_file(file_name, &buffer, &length);
    if (*result != SNAPSHOT_Z80_OK)
    {
        return NULL;
    }

    Snapshot_Z80* s = load_from_buffer(buffer, length, sna, result);
    free(buffer);

    return s;
}

Snapshot_Z80* Snapshot_z80_read_from_file(const char* file_name, Snapshot_Z80Result* result)
{
    return load_from_file(file_name, false, result);
}

Snapshot_Z80* Snapshot_sna_read_from_file(const char* file_name, Snapshot_Z80Result* result)
{
    return load_from_file(file_name, true, result);
}

Snapshot_Z80* Snapshot_z80_read_from_resource(int resource_id, Snapshot_Z80Result* result)
{
    size_t size;
    const uint8_t* data = File_get_resource(resource_id, SNAP_RESOURCE_TYPE, &size);
    if (data == NULL)
    {
        *result = SNAPSHOT_Z80_ERR_OPEN;
        return NULL;
    }

    return load_from_buffer(data, size, false, result);
}

bool Snapshot_z80_apply_resource(int resource_id, const Model_Info* model)
{
    Snapshot_Z80Result result;
    Snapshot_Z80* snapshot = Snapshot_z80_read_from_resource(resource_id, &result);
    if (snapshot == NULL || result != SNAPSHOT_Z80_OK)
    {
        Snapshot_z80_free(snapshot);
        return false;
    }

    if (model != NULL)
    {
        snapshot->model = model;
    }

    Snapshot_z80_apply(snapshot);
    Snapshot_z80_free(snapshot);
    return true;
}

void Snapshot_z80_apply(const Snapshot_Z80* snapshot)
{
    Model_set(snapshot->model->id);
    
    Audio_clear_buffers();

    Memory_clean_up();
    Memory_init();

    if (snapshot->model->paging_enabled)
    {
        for (int bank = 0; bank < SNAPSHOT_BANKS_MAX; bank++)
        {
            const uint8_t* src = snapshot->ram + (size_t)(bank * SNAPSHOT_BANK_SIZE);

            Memory_set_paging_7ffd((uint8_t)bank);

            for (int i = 0, addr = ADDRESS_PAGED_BANK; i < SNAPSHOT_BANK_SIZE; i++, addr++)
            {
                Memory_write((uint16_t)addr, src[i]);
            }
        }

        if (snapshot->model->has_port_1ffd)
        {
            Memory_set_paging_1ffd(snapshot->port_1ffd_value);
        }
        Memory_set_paging_7ffd(snapshot->port_7ffd_value);
    }
    else
    {
        for (int i = 0, addr = ADDRESS_RAM_48K; i < SNAP_RAM_48K_SIZE; i++, addr++)
        {
            Memory_write((uint16_t)addr, snapshot->ram[i]);
        }
    }

    Z80_init();
    Z80_registers = snapshot->registers;
    if (Memory_read(snapshot->registers.pc.w) == Z80_OPCODE_HALT)
    {
        Z80_set_halted(true);
    }

    ULA_clean_up();
    ULA_init();
    Beeper_init();

    ULA_port_write(snapshot->border);

    AY_init();

    if (snapshot->model->ay_3_8912)
    {
        for (int i = 0; i < SNAPSHOT_AY_REGISTER_COUNT; i++)
        {
            AY_select_register(i);
            AY_set_register_value(snapshot->ay_registers_values[i]);
        }
        AY_select_register(snapshot->ay_selected_register);
    }

    WD_reset();

    if (snapshot->model->id == MODEL_ZX_SPECTRUM_128K_PLUS3_ID)
    {
        UPD_reset();
        UPD_set_motor((snapshot->port_1ffd_value & PORT_1FFD_MOTOR) != 0);
    }

    Tape_player_stop();

    ULA_set_current_tact((snapshot->ula_tact + Model_current->interrupt_tact) % Model_current->tacts_per_frame);
}

void Snapshot_z80_free(Snapshot_Z80* snapshot)
{
    free(snapshot);
}

// The format has no code for the Inves, so it's saved as a 48K
static const Model_Info* file_model(const Model_Info* model)
{
    return model->id == MODEL_INVES_SPECTRUM_PLUS_ID ? &MODEL_ZX_SPECTRUM_48K : model;
}

Snapshot_Z80* Snapshot_z80_capture(void)
{
    Snapshot_Z80* s = calloc(1, sizeof(Snapshot_Z80));
    if (s == NULL)
    {
        return NULL;
    }

    s->model = file_model(Model_current);
    s->registers = Z80_registers;
    s->border = ULA_port_data & BORDER_MASK;
    s->ula_tact = (ULA_current_tact - Model_current->interrupt_tact + Model_current->tacts_per_frame) % Model_current->tacts_per_frame;
    s->trdos_paged = Memory_beta_disk_rom_enabled;

    if (s->model->paging_enabled)
    {
        s->port_7ffd_value = Memory_get_paging_7ffd();
        s->port_1ffd_value = s->model->has_port_1ffd ? Memory_get_paging_1ffd() : 0;
        for (int bank = 0; bank < SNAPSHOT_BANKS_MAX; bank++)
        {
            const uint8_t* page = Memory_get_ram_page(bank);
            if (page != NULL)
            {
                memcpy(s->ram + (size_t)(bank * SNAPSHOT_BANK_SIZE), page, SNAPSHOT_BANK_SIZE);
            }
        }
    }
    else
    {
        for (int chunk = 0; chunk < 3; chunk++)
        {
            const uint8_t* page = Memory_get_ram_page(s->model->default_bank_pages[chunk + 1]);
            if (page != NULL)
            {
                memcpy(s->ram + (size_t)(chunk * SNAPSHOT_BANK_SIZE), page, SNAPSHOT_BANK_SIZE);
            }
        }
    }

    const int selected = AY_get_selected_register();
    s->ay_selected_register = (uint8_t)selected;
    for (int i = 0; i < SNAPSHOT_AY_REGISTER_COUNT; i++)
    {
        AY_select_register(i);
        s->ay_registers_values[i] = AY_get_register_value();
    }
    AY_select_register(selected);

    return s;
}

static Snapshot_Z80Result write_file(const char* file_name, const uint8_t* buffer, size_t length)
{
    Snapshot_Z80Result result = SNAPSHOT_Z80_OK;
    FILE* file = fopen(file_name, "wb");
    if (file == NULL)
    {
        result = SNAPSHOT_Z80_ERR_OPEN;
    }
    else
    {
        if (fwrite(buffer, 1, length, file) != length)
        {
            result = SNAPSHOT_Z80_ERR_WRITE;
        }
        if (fclose(file) != 0)
        {
            result = SNAPSHOT_Z80_ERR_WRITE;
        }
    }

    return result;
}

Snapshot_Z80Result Snapshot_z80_write(const Snapshot_Z80* snapshot, const char* file_name)
{
    const size_t buffer_size = SNAP_HEADER_EXTENDED_SIZE + EXTENDED_LENGTH_VERSION_3B +
                               SNAPSHOT_BANKS_MAX * (SNAP_BLOCK_HEADER_SIZE + SNAPSHOT_BANK_SIZE);
    uint8_t* buffer = calloc(1, buffer_size);
    if (buffer == NULL)
    {
        return SNAPSHOT_Z80_ERR_NO_MEMORY;
    }

    const size_t length = build(snapshot, buffer);
    const Snapshot_Z80Result result = write_file(file_name, buffer, length);

    free(buffer);
    return result;
}

// The opposite of parse_sna_header
static void build_sna_header(const Snapshot_Z80* s, uint16_t sp, uint8_t* buffer)
{
    const Z80_Registers* r = &s->registers;
    buffer[0] = r->i;
    bytes_write16(buffer + 1, r->hl_.w);
    bytes_write16(buffer + 3, r->de_.w);
    bytes_write16(buffer + 5, r->bc_.w);
    bytes_write16(buffer + 7, r->af_.w);
    bytes_write16(buffer + 9, r->hl.w);
    bytes_write16(buffer + 11, r->de.w);
    bytes_write16(buffer + 13, r->bc.w);
    bytes_write16(buffer + 15, r->iy.w);
    bytes_write16(buffer + 17, r->ix.w);
    buffer[19] = r->iff2 ? SNA_IFF2_BIT : 0;
    buffer[20] = (uint8_t)((r->r & 0x7f) | (r->r7 & 0x80));
    bytes_write16(buffer + 21, r->af.w);
    bytes_write16(buffer + 23, sp);
    buffer[25] = r->im;
    buffer[26] = s->border & BORDER_MASK;
}

// 48K: PC is pushed on the stack, as if the snapshot was taken inside an interrupt routine that ends with RETN. The two
// bytes under SP are overwritten, as in every .sna. A stack in the ROM can't hold it (parse_sna_48k refuses it too)
static Snapshot_Z80Result build_sna_48k(const Snapshot_Z80* s, uint8_t* buffer, size_t* length)
{
    const uint16_t sp = (uint16_t)(s->registers.sp.w - 2);
    if (sp < ADDRESS_RAM_48K || sp == 0xffff)
    {
        return SNAPSHOT_Z80_ERR_STACK_IN_ROM;
    }

    build_sna_header(s, sp, buffer);

    uint8_t* ram = buffer + SNA_HEADER_SIZE;
    memcpy(ram, s->ram, SNAP_RAM_48K_SIZE);
    bytes_write16(ram + (sp - ADDRESS_RAM_48K), s->registers.pc.w);

    *length = SNA_48K_SIZE;
    return SNAPSHOT_Z80_OK;
}

// 128K: the opposite of parse_sna_128k. When the paged bank is 5 or 2, it's stored twice, and the file has one bank more
static size_t build_sna_128k(const Snapshot_Z80* s, uint8_t* buffer)
{
    build_sna_header(s, s->registers.sp.w, buffer);

    const int paged_bank = s->port_7ffd_value & PORT_7FFD_RAM_PAGE;
    uint8_t* dst = buffer + SNA_HEADER_SIZE;

    memcpy(dst, s->ram + (size_t)(SNA_128K_SCREEN_BANK * SNAPSHOT_BANK_SIZE), SNAPSHOT_BANK_SIZE);
    memcpy(dst + SNAPSHOT_BANK_SIZE, s->ram + (size_t)(SNA_128K_FIXED_BANK * SNAPSHOT_BANK_SIZE), SNAPSHOT_BANK_SIZE);
    memcpy(dst + 2 * SNAPSHOT_BANK_SIZE, s->ram + (size_t)(paged_bank * SNAPSHOT_BANK_SIZE), SNAPSHOT_BANK_SIZE);

    uint8_t* extra = buffer + SNA_48K_SIZE;
    bytes_write16(extra, s->registers.pc.w);
    extra[2] = s->port_7ffd_value;
    extra[3] = s->trdos_paged ? 1 : 0;

    dst = buffer + SNA_128K_MIN_SIZE;
    for (int bank = 0; bank < SNAPSHOT_BANKS_MAX; bank++)
    {
        if (bank == SNA_128K_SCREEN_BANK || bank == SNA_128K_FIXED_BANK || bank == paged_bank)
        {
            continue;
        }

        memcpy(dst, s->ram + (size_t)(bank * SNAPSHOT_BANK_SIZE), SNAPSHOT_BANK_SIZE);
        dst += SNAPSHOT_BANK_SIZE;
    }

    return (size_t)(dst - buffer);
}

Snapshot_Z80Result Snapshot_sna_write(const Snapshot_Z80* snapshot, const char* file_name)
{
    uint8_t* buffer = calloc(1, SNA_128K_MAX_SIZE);
    if (buffer == NULL)
    {
        return SNAPSHOT_Z80_ERR_NO_MEMORY;
    }

    size_t length = 0;
    Snapshot_Z80Result result = SNAPSHOT_Z80_OK;

    if (snapshot->model->paging_enabled)
    {
        length = build_sna_128k(snapshot, buffer);
    }
    else
    {
        result = build_sna_48k(snapshot, buffer, &length);
    }

    if (result == SNAPSHOT_Z80_OK)
    {
        result = write_file(file_name, buffer, length);
    }

    free(buffer);
    return result;
}
