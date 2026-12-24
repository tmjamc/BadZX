#ifndef SNAPSHOT_INTERNAL_H
#define SNAPSHOT_INTERNAL_H

// Shared by the snapshot formats: snapshot.c (loading, applying, capturing), snapshot_z80.c, snapshot_sna.c and snapshot_szx.c

#include <stddef.h>
#include <stdint.h>
#include "snapshot.h"

#define SNAP_RAM_48K_SIZE          (3 * SNAPSHOT_BANK_SIZE)
#define BORDER_MASK                0x07
#define ADDRESS_RAM_48K            0x4000

// The formats have no code for the Inves, so the 48K snapshots stay in it if it's the current model
int Snapshot_model_for_48k(void);
Snapshot_Z80Result Snapshot_write_file(const char* file_name, const uint8_t* buffer, size_t length);

Snapshot_Z80Result Snapshot_parse_z80(const uint8_t* buffer, size_t length, Snapshot_Z80* s);
Snapshot_Z80Result Snapshot_parse_sna(const uint8_t* buffer, size_t length, Snapshot_Z80* s);
Snapshot_Z80Result Snapshot_parse_szx(const uint8_t* buffer, size_t length, Snapshot_Z80* s);

#endif
