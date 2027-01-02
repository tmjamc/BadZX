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

#define SNA_HEADER_SIZE            27
#define SNA_48K_SIZE               (SNA_HEADER_SIZE + SNAP_RAM_48K_SIZE)
#define SNA_128K_EXTRA_HEADER_SIZE 4
#define SNA_128K_MIN_SIZE          (SNA_48K_SIZE + SNA_128K_EXTRA_HEADER_SIZE)
#define SNA_IFF2_BIT               0x04
#define SNA_128K_SCREEN_BANK       5
#define SNA_128K_FIXED_BANK        2
#define PORT_7FFD_RAM_PAGE         0x07
#define SNA_128K_BANK_COUNT        8
#define SNA_128K_MAX_SIZE          (SNA_128K_MIN_SIZE + 6 * SNAPSHOT_BANK_SIZE)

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
    s->model = Model_get_info(Snapshot_model_for_48k());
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
    else if (Model_current->paging_enabled && !Model_current->has_gate_array)
    {
        s->model = Model_get_info(Model_current->id);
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

    for (int bank = 0; bank < SNA_128K_BANK_COUNT; bank++)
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
    for (int bank = 0; bank < SNA_128K_BANK_COUNT; bank++)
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

Snapshot_Z80Result Snapshot_parse_sna(const uint8_t* buffer, size_t length, Snapshot_Z80* s)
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

Snapshot_Z80Result Snapshot_sna_write(const Snapshot_Z80* snapshot, const char* file_name)
{
    if (snapshot->model->ram_pages_count > SNA_128K_BANK_COUNT)
    {
        return SNAPSHOT_Z80_ERR_TOO_MUCH_RAM;
    }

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
        result = Snapshot_write_file(file_name, buffer, length);
    }

    free(buffer);
    return result;
}
