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

// .sem format of the German "ZX Spectrum-Emulator" (SpecEmu): the signature, 48K from 0x4000 and the registers as words, maybe
// followed by POKEs (ignored). No description of the format was found: the layout comes from Woodmass's Snap Test, whose state is
// known. Its IFF1 and IFF2 are both 0 there, so their order isn't confirmed.

#define SEM_SIGNATURE_SIZE          6
#define SEM_REGISTERS_SIZE          34
#define SEM_MIN_FILE_SIZE           (SEM_SIGNATURE_SIZE + SNAP_RAM_48K_SIZE + SEM_REGISTERS_SIZE)

static const uint8_t SEM_SIGNATURE[SEM_SIGNATURE_SIZE] = { 0x05, 'S', 'P', 'E', 'C', '1' };

Snapshot_Z80Result Snapshot_parse_sem(const uint8_t* buffer, size_t length, Snapshot_Z80* s)
{
    if (length < SEM_SIGNATURE_SIZE || memcmp(buffer, SEM_SIGNATURE, SEM_SIGNATURE_SIZE) != 0)
    {
        return SNAPSHOT_Z80_ERR_BAD_HEADER;
    }
    if (length < SEM_MIN_FILE_SIZE)
    {
        return SNAPSHOT_Z80_ERR_TRUNCATED;
    }

    s->model = Model_get_info((Model_Id)Snapshot_model_for_48k());
    memcpy(s->ram, buffer + SEM_SIGNATURE_SIZE, SNAP_RAM_48K_SIZE);

    const uint8_t* data = buffer + SEM_SIGNATURE_SIZE + SNAP_RAM_48K_SIZE;
    Z80_Registers* r = &s->registers;
    r->af.w = (uint16_t)bytes_read16(data + 0);
    r->bc.w = (uint16_t)bytes_read16(data + 2);
    r->de.w = (uint16_t)bytes_read16(data + 4);
    r->hl.w = (uint16_t)bytes_read16(data + 6);
    r->af_.w = (uint16_t)bytes_read16(data + 8);
    r->bc_.w = (uint16_t)bytes_read16(data + 10);
    r->de_.w = (uint16_t)bytes_read16(data + 12);
    r->hl_.w = (uint16_t)bytes_read16(data + 14);
    r->pc.w = (uint16_t)bytes_read16(data + 16);
    r->sp.w = (uint16_t)bytes_read16(data + 18);
    r->ix.w = (uint16_t)bytes_read16(data + 20);
    r->iy.w = (uint16_t)bytes_read16(data + 22);
    r->i = data[24];
    r->r = (uint8_t)(data[26] & 0x7f);
    r->r7 = (uint8_t)(data[26] & 0x80);
    r->iff1 = data[28] != 0;
    r->iff2 = data[30] != 0;
    r->im = data[32];

    // The format has no border
    s->border = 7;

    return r->im > 2 ? SNAPSHOT_Z80_ERR_BAD_DATA : SNAPSHOT_Z80_OK;
}
