#include "snapshot.h"

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "compiler.h"
#include "z80.h"
#include "models.h"
#include "memory.h"
#include "pokes.h"
#include "memory_search.h"
#include "tape_player.h"
#include "tape_saver.h"
#include "ula.h"
#include "keyboard.h"
#include "beeper.h"
#include "ay_3_8912.h"
#include "dac.h"
#include "wd_1793.h"
#include "divmmc.h"
#include "zx_printer.h"
#include "u_pd_765_a.h"
#include "file.h"
#include "paths.h"
#include "audio.h"
#include "snapshot_internal.h"
#include "rzx.h"
#include "spectrum.h"
#include "resources.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SNAP_MAX_FILE_SIZE         (1024 * 1024)
#define SNAP_RESOURCE_TYPE         "SNAPSHOT"

#define FORMAT_COUNT               (sizeof(FORMATS) / sizeof(FORMATS[0]))

#define PORT_1FFD_MOTOR            0x08
#define PORT_7FFD_SCREEN           0x08 // The screen is in bank 7
#define TRD_RUN_NAME_BANK          5      // The file name in the RUN command of the Beta disk snapshots, at 0x5d3e
#define TRD_RUN_NAME_OFFSET        0x1d3e

typedef enum
{
    FORMAT_Z80,
    FORMAT_SNA,
    FORMAT_SZX,
    FORMAT_SP,
    FORMAT_SEM
} Format;

static const struct
{
    const char* extension;
    Format format;
} FORMATS[] =
{
    { "z80", FORMAT_Z80 },
    { "sna", FORMAT_SNA },
    { "szx", FORMAT_SZX },
    { "sp",  FORMAT_SP },
    { "sem", FORMAT_SEM }
};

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

static size_t snapshot_size(int bank_count)
{
    return sizeof(Snapshot_Z80) + (size_t)max(bank_count, SNAPSHOT_BANKS_MIN) * SNAPSHOT_BANK_SIZE;
}

static Snapshot_Z80* load_from_buffer(const uint8_t* buffer, size_t length, Format format, Snapshot_Z80Result* result)
{
    // The model isn't known yet
    Snapshot_Z80* s = calloc(1, snapshot_size(SNAPSHOT_BANKS_MAX));
    if (s == NULL)
    {
        *result = SNAPSHOT_Z80_ERR_NO_MEMORY;
        return NULL;
    }

    switch (format)
    {
        case FORMAT_SNA: *result = Snapshot_parse_sna(buffer, length, s); break;
        case FORMAT_SZX: *result = Snapshot_parse_szx(buffer, length, s); break;
        case FORMAT_SP:  *result = Snapshot_parse_sp(buffer, length, s); break;
        case FORMAT_SEM: *result = Snapshot_parse_sem(buffer, length, s); break;
        default:         *result = Snapshot_parse_z80(buffer, length, s); break;
    }

    if (*result != SNAPSHOT_Z80_OK)
    {
        free(s);
        return NULL;
    }

    Snapshot_Z80* fitted = realloc(s, snapshot_size(s->model->ram_pages_count));
    return fitted != NULL ? fitted : s;
}

static Snapshot_Z80* load_from_file(const char* file_name, Format format, Snapshot_Z80Result* result)
{
    uint8_t* buffer = NULL;
    size_t length = 0;

    *result = read_file(file_name, &buffer, &length);
    if (*result != SNAPSHOT_Z80_OK)
    {
        return NULL;
    }

    Snapshot_Z80* s = load_from_buffer(buffer, length, format, result);
    free(buffer);

    return s;
}

// Applies the snapshot of a tape or disk auto-load, which replaces the machine that a recording plays on, and frees it
static void apply_auto_load(Snapshot_Z80* snapshot)
{
    Rzx_playback_stop(RZX_PLAYBACK_STOPPED);
    Snapshot_z80_apply(snapshot);
    Snapshot_z80_free(snapshot);
}

// The formats have no code for the Inves, so it's saved as a 48K, and a custom model as its base
static const Model_Info* file_model(const Model_Info* model)
{
    return Model_get_info(model->id == MODEL_INVES_SPECTRUM_PLUS_ID ? MODEL_ZX_SPECTRUM_48K_ID : model->id);
}

// Into the banks of after a reset
static void restore_memory(const Snapshot_Z80* snapshot)
{
    if (snapshot->model->paging_enabled)
    {
        for (int bank = 0; bank < snapshot->model->ram_pages_count; bank++)
        {
            Memory_set_ram_page(bank, snapshot->ram + (size_t)(bank * SNAPSHOT_BANK_SIZE));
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
}

// The formats have no code for the Inves, so the 48K snapshots stay in it if it's the current model
int Snapshot_model_for_48k(void)
{
    return Model_current->id == MODEL_INVES_SPECTRUM_PLUS_ID ? MODEL_INVES_SPECTRUM_PLUS_ID : MODEL_ZX_SPECTRUM_48K_ID;
}

Snapshot_Z80* Snapshot_read_from_file(const char* file_name, Snapshot_Z80Result* result)
{
    for (size_t i = 0; i < FORMAT_COUNT; i++)
    {
        if (Paths_has_file_extension(file_name, FORMATS[i].extension))
        {
            return load_from_file(file_name, FORMATS[i].format, result);
        }
    }

    *result = SNAPSHOT_Z80_ERR_BAD_HEADER;
    return NULL;
}

Snapshot_Z80* Snapshot_read_from_buffer(const uint8_t* buffer, size_t length, const char* extension, Snapshot_Z80Result* result)
{
    for (size_t i = 0; i < FORMAT_COUNT; i++)
    {
        if (_stricmp(extension, FORMATS[i].extension) == 0)
        {
            return load_from_buffer(buffer, length, FORMATS[i].format, result);
        }
    }

    *result = SNAPSHOT_Z80_ERR_BAD_HEADER;
    return NULL;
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

    return load_from_buffer(data, size, FORMAT_Z80, result);
}

bool Snapshot_z80_apply_resource(int resource_id, const Model_Info* model)
{
    Snapshot_Z80Result result;
    Snapshot_Z80* snapshot = Snapshot_z80_read_from_resource(resource_id, &result);
    if (snapshot == NULL)
    {
        return false;
    }

    if (model != NULL)
    {
        snapshot->model = model;
    }

    apply_auto_load(snapshot);
    return true;
}

// Applies the snapshot that runs a program of the Beta disk in a drive, chosen from its catalog
bool Snapshot_z80_apply_beta_disk_boot(int unit, Model_Id model_id)
{
    const int resource_id = model_id == MODEL_SCORPION_256K_ID ? IDR_SNAPSHOT_256K_SCORPION_TRD_RUN : IDR_SNAPSHOT_128K_PENTAGON_TRD_RUN;

    Snapshot_Z80Result result;
    Snapshot_Z80* snapshot = Snapshot_z80_read_from_resource(resource_id, &result);
    if (snapshot == NULL)
    {
        return false;
    }

    // In the snapshot, not in the memory after applying it: an RZX recording keeps the state that is applied
    uint8_t name[WD_FILE_NAME_LENGTH];
    if (WD_get_boot_file(unit, name))
    {
        memcpy(snapshot->ram + TRD_RUN_NAME_BANK * SNAPSHOT_BANK_SIZE + TRD_RUN_NAME_OFFSET, name, WD_FILE_NAME_LENGTH);
    }

    apply_auto_load(snapshot);
    return true;
}

void Snapshot_z80_apply(const Snapshot_Z80* snapshot)
{
    Model_set(snapshot->model);
    Memory_search_machine_replaced();
    Snapshot_z80_restore(snapshot);
}

void Snapshot_z80_return(const Snapshot_Z80* snapshot)
{
    Memory_reset_paging();
    restore_memory(snapshot);
    Z80_registers = snapshot->registers;
    ULA_set_current_tact((snapshot->ula_tact + Model_current->interrupt_tact) % Model_current->tacts_per_frame);
}

void Snapshot_z80_restore(const Snapshot_Z80* snapshot)
{
    Spectrum_forget_stopped_frame();
    Audio_clear_buffers();

    Memory_clean_up();
    Memory_init();
    DivMMC_machine_replaced();
    Pokes_forget_changes();

    restore_memory(snapshot);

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
    DAC_init();
    ZX_printer_reset();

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
    Tape_saver_cancel_block();
    Keyboard_stop_typing();

    ULA_set_current_tact((snapshot->ula_tact + Model_current->interrupt_tact) % Model_current->tacts_per_frame);

    Rzx_record_break();
}

void Snapshot_z80_free(Snapshot_Z80* snapshot)
{
    free(snapshot);
}

void Snapshot_z80_keep_custom_model(Snapshot_Z80* snapshot)
{
    if (Model_is_custom(Model_current) && snapshot->model->id == Model_current->id)
    {
        snapshot->model = Model_current;
    }
}

const uint8_t* Snapshot_get_screen(const Snapshot_Z80* snapshot)
{
    if (!snapshot->model->paging_enabled)
    {
        return snapshot->ram;
    }

    return snapshot->ram + (snapshot->port_7ffd_value & PORT_7FFD_SCREEN ? 7 : 5) * SNAPSHOT_BANK_SIZE;
}

Snapshot_Z80* Snapshot_z80_capture(void)
{
    const Model_Info* model = file_model(Model_current);
    Snapshot_Z80* s = calloc(1, snapshot_size(model->ram_pages_count));
    if (s == NULL)
    {
        return NULL;
    }

    s->model = model;
    s->registers = Z80_registers;
    s->border = ULA_port_data & BORDER_MASK;
    s->ula_tact = (ULA_current_tact - Model_current->interrupt_tact + Model_current->tacts_per_frame) % Model_current->tacts_per_frame;
    s->trdos_paged = Memory_beta_disk_rom_enabled;

    if (s->model->paging_enabled)
    {
        s->port_7ffd_value = Memory_get_paging_7ffd();
        s->port_1ffd_value = s->model->has_port_1ffd ? Memory_get_paging_1ffd() : 0;
        for (int bank = 0; bank < s->model->ram_pages_count; bank++)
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

    // The second chip of a TurboSound has no place in the formats
    s->ay_selected_register = AY_get_first_chip(s->ay_registers_values);

    return s;
}

Snapshot_Z80Result Snapshot_write_file(const char* file_name, const uint8_t* buffer, size_t length)
{
    switch (File_write(file_name, buffer, length))
    {
        case FILE_WRITE_OK:       return SNAPSHOT_Z80_OK;
        case FILE_WRITE_ERR_OPEN: return SNAPSHOT_Z80_ERR_OPEN;
        default:                  return SNAPSHOT_Z80_ERR_WRITE;
    }
}
