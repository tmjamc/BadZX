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

// .sp format of the "Spectrum" emulator by Pedro Gimeno (layout and status word: the comp.sys.sinclair FAQ). The old version has
// no signature, length nor start: it begins at the registers and always holds 48K from 0x4000.

#define SP_HEADER_SIZE              38
#define SP_OLD_HEADER_SIZE          32
#define SP_OLD_FILE_SIZE            (SP_OLD_HEADER_SIZE + SNAP_RAM_48K_SIZE)
#define SP_OFFSET_LENGTH            2
#define SP_OFFSET_START             4
#define SP_OFFSET_REGISTERS         6
#define SP_MEMORY_END               0x10000
#define SP_16K_MEMORY_END           0x8000

// From the registers
#define SP_REGISTER_BORDER          28
#define SP_REGISTER_STATUS          30

#define SP_STATUS_IFF1              0x01
#define SP_STATUS_IM2               0x02
#define SP_STATUS_IFF2              0x04
#define SP_STATUS_IM0               0x08

static void read_registers(const uint8_t* data, Snapshot_Z80* s)
{
    Z80_Registers* r = &s->registers;
    r->bc.w = (uint16_t)bytes_read16(data + 0);
    r->de.w = (uint16_t)bytes_read16(data + 2);
    r->hl.w = (uint16_t)bytes_read16(data + 4);
    r->af.w = (uint16_t)bytes_read16(data + 6);
    r->ix.w = (uint16_t)bytes_read16(data + 8);
    r->iy.w = (uint16_t)bytes_read16(data + 10);
    r->bc_.w = (uint16_t)bytes_read16(data + 12);
    r->de_.w = (uint16_t)bytes_read16(data + 14);
    r->hl_.w = (uint16_t)bytes_read16(data + 16);
    r->af_.w = (uint16_t)bytes_read16(data + 18);
    r->r = (uint8_t)(data[20] & 0x7f);
    r->r7 = (uint8_t)(data[20] & 0x80);
    r->i = data[21];
    r->sp.w = (uint16_t)bytes_read16(data + 22);
    r->pc.w = (uint16_t)bytes_read16(data + 24);

    const uint8_t status = data[SP_REGISTER_STATUS];
    r->iff1 = (status & SP_STATUS_IFF1) != 0;
    r->iff2 = (status & SP_STATUS_IFF2) != 0;
    r->im = (status & SP_STATUS_IM0) ? 0 : ((status & SP_STATUS_IM2) ? 2 : 1);

    s->border = (uint8_t)(data[SP_REGISTER_BORDER] & BORDER_MASK);
}

Snapshot_Z80Result Snapshot_parse_sp(const uint8_t* buffer, size_t length, Snapshot_Z80* s)
{
    const bool signature = length >= SP_HEADER_SIZE && buffer[0] == 'S' && buffer[1] == 'P';

    if (!signature)
    {
        if (length != SP_OLD_FILE_SIZE)
        {
            return SNAPSHOT_Z80_ERR_BAD_HEADER;
        }

        s->model = Model_get_info((Model_Id)Snapshot_model_for_48k());
        read_registers(buffer, s);
        memcpy(s->ram, buffer + SP_OLD_HEADER_SIZE, SNAP_RAM_48K_SIZE);
        return SNAPSHOT_Z80_OK;
    }

    const uint32_t memory_length = bytes_read16(buffer + SP_OFFSET_LENGTH);
    const uint32_t start = bytes_read16(buffer + SP_OFFSET_START);
    const uint32_t end = start + memory_length;

    if (end > SP_MEMORY_END)
    {
        return SNAPSHOT_Z80_ERR_BAD_HEADER;
    }
    if (length < SP_HEADER_SIZE + memory_length)
    {
        return SNAPSHOT_Z80_ERR_TRUNCATED;
    }

    s->model = Model_get_info(end <= SP_16K_MEMORY_END ? MODEL_ZX_SPECTRUM_16K_ID : (Model_Id)Snapshot_model_for_48k());
    read_registers(buffer + SP_OFFSET_REGISTERS, s);

    // The part under 0x4000 (a dump of the whole 64K) is the ROM
    const uint8_t* data = buffer + SP_HEADER_SIZE;
    uint32_t from = start;
    if (from < ADDRESS_RAM_48K)
    {
        data += ADDRESS_RAM_48K - from;
        from = ADDRESS_RAM_48K;
    }
    if (end > from)
    {
        memcpy(s->ram + (from - ADDRESS_RAM_48K), data, end - from);
    }

    return SNAPSHOT_Z80_OK;
}
