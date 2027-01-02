#ifndef SNAPSHOT_H
#define SNAPSHOT_H

#include <stddef.h>
#include <stdint.h>
#include "z80.h"
#include "models.h"

#define SNAPSHOT_AY_REGISTER_COUNT  16
#define SNAPSHOT_BANKS_MIN          8  // Also in the models with less: the Inves keeps in the fourth the RAM under its ROM
#define SNAPSHOT_BANKS_MAX          16
#define SNAPSHOT_BANK_SIZE          0x4000

typedef enum
{
    SNAPSHOT_Z80_OK,
    SNAPSHOT_Z80_ERR_OPEN,
    SNAPSHOT_Z80_ERR_READ,
    SNAPSHOT_Z80_ERR_WRITE,
    SNAPSHOT_Z80_ERR_NO_MEMORY,
    SNAPSHOT_Z80_ERR_TOO_BIG,
    SNAPSHOT_Z80_ERR_TRUNCATED,
    SNAPSHOT_Z80_ERR_BAD_HEADER,
    SNAPSHOT_Z80_ERR_BAD_DATA,
    SNAPSHOT_Z80_ERR_MISSING_PAGE,
    SNAPSHOT_Z80_ERR_UNSUPPORTED_MACHINE,
    SNAPSHOT_Z80_ERR_STACK_IN_ROM, // A 48K .sna keeps PC on the stack
    SNAPSHOT_Z80_ERR_TOO_MUCH_RAM  // A .sna has up to 128K
} Snapshot_Z80Result;

typedef struct
{
    Z80_Registers registers;
    uint8_t border;
    const Model_Info* model;
    uint8_t port_7ffd_value;
    uint8_t port_1ffd_value;
    uint8_t ay_selected_register;
    uint8_t ay_registers_values[SNAPSHOT_AY_REGISTER_COUNT];
    int ula_tact; // Since the start of the interrupt
    bool trdos_paged; // Only saved in .sna files
    uint8_t ram[]; // The banks of its model, at least SNAPSHOT_BANKS_MIN
} Snapshot_Z80;

// A snapshot in the format of the extension of the file (z80, sna, szx, sp or sem). The machines that a .szx can have and BadZX does not
// emulate return SNAPSHOT_Z80_ERR_UNSUPPORTED_MACHINE
Snapshot_Z80* Snapshot_read_from_file(const char* file_name, Snapshot_Z80Result* result);
Snapshot_Z80* Snapshot_z80_read_from_resource(int resource_id, Snapshot_Z80Result* result);
// A snapshot in memory, in the format of that extension, any case (an RZX file holds its snapshot)
Snapshot_Z80* Snapshot_read_from_buffer(const uint8_t* buffer, size_t length, const char* extension, Snapshot_Z80Result* result);
void Snapshot_z80_free(Snapshot_Z80* snapshot);
void Snapshot_z80_apply(const Snapshot_Z80* snapshot);
// Only the memory, the registers and the position in the frame, for a machine that has gone on from there. Nothing starts again
void Snapshot_z80_return(const Snapshot_Z80* snapshot);
void Snapshot_z80_restore(const Snapshot_Z80* snapshot); // The same, if its model is the current one, without setting it again

// A snapshot has a known model. Before applying one opened by the user: it stays in the custom model that runs, if it's of its base
void Snapshot_z80_keep_custom_model(Snapshot_Z80* snapshot);
// Reads an embedded .z80 snapshot and applies it, on the given model or the snapshot's one if model is NULL.
// Returns false if the snapshot could not be read, leaving the machine unchanged.
bool Snapshot_z80_apply_resource(int resource_id, const Model_Info* model);
bool Snapshot_z80_apply_beta_disk_boot(int unit, Model_Id model_id); // On the Scorpion if it's that model, otherwise on the Pentagon
Snapshot_Z80* Snapshot_z80_capture(void);
const uint8_t* Snapshot_get_screen(const Snapshot_Z80* snapshot); // The memory of the screen that it shows
Snapshot_Z80Result Snapshot_z80_write(const Snapshot_Z80* snapshot, const char* file_name);
// The .z80 file in memory (malloc), NULL without memory
uint8_t* Snapshot_z80_write_to_buffer(const Snapshot_Z80* snapshot, size_t* length);
// 48K .sna for the models without paging (the 16K and the Inves as a 48K), 128K .sna for the others (without port 1ffd and
// the T-state of the frame, which the format doesn't have). Not for the models with more than 128K
Snapshot_Z80Result Snapshot_sna_write(const Snapshot_Z80* snapshot, const char* file_name);

#endif
