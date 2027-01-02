#include "models.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "settings.h"
#include "file.h"
#include "resources.h"
#include "rewind.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// T-states contended in each screen line. The gate array contends one more: its line is 16 groups of 7 ... 0 after the leading 1, 0 of
// the pattern, so it ends with a 1 (Rak's Timing Test, contended NOP on the +3)
#define ULA_CONTENTION_LINE_TACTS           128
#define GATE_ARRAY_CONTENTION_LINE_TACTS    129

static const uint8_t MODEL_16K_DEFAULT_BANK_PAGES[4] = { 0, 0, MODEL_NO_PAGE, MODEL_NO_PAGE };

static const uint8_t MODEL_48K_DEFAULT_BANK_PAGES[4] = { 0, 0, 1, 2 };
static const int MODEL_48K_ROM_IDS[1] = { IDR_ROM_48K };
static const int MODEL_INVES_ROM_IDS[1] = { IDR_ROM_INVES };

static const uint8_t MODEL_128K_DEFAULT_BANK_PAGES[4] = { 0, 5, 2, 0 };
static const int MODEL_128K_ROM_IDS[2] = { IDR_ROM_128K_0, IDR_ROM_128K_1 };
static const int MODEL_128K_PLUS2_ROM_IDS[2] = { IDR_ROM_PLUS2_0, IDR_ROM_PLUS2_1 };
static const int MODEL_128K_PLUS3_ROM_IDS[4] = { IDR_ROM_PLUS3_0, IDR_ROM_PLUS3_1, IDR_ROM_PLUS3_2, IDR_ROM_PLUS3_3 };
static const int MODEL_PENTAGON_128K_ROM_IDS[2] = { IDR_ROM_PENTAGON_0, IDR_ROM_PENTAGON_1 };
static const int MODEL_SCORPION_256K_ROM_IDS[4] = { IDR_ROM_SCORPION_0, IDR_ROM_SCORPION_1, IDR_ROM_SCORPION_2, IDR_ROM_SCORPION_3 };

static const uint8_t ULA_CONTENTION_PATTERN[8] = { 6, 5, 4, 3, 2, 1, 0, 0 };
static const uint8_t GATE_ARRAY_CONTENTION_PATTERN[8] = { 1, 0, 7, 6, 5, 4, 3, 2 };

const Model_Info* Model_current = &MODEL_ZX_SPECTRUM_48K;
Model_RomError Model_rom_error;

const Model_Info MODEL_ZX_SPECTRUM_16K =
{
    .id = MODEL_ZX_SPECTRUM_16K_ID,
    .name = "ZX Spectrum 16k",
    .tacts_per_frame = 69888,
    .tacts_per_line = 224,
    .tacts_to_first_screen_byte = 14340,
    .interrupt_tact = 0,
    .interrupt_signal_tacts = 32,
    .late_timings = MODEL_LATE_TIMINGS_AFTER_FETCH,
    .cpu_hz = 3500000,
    .hires_border = false,
    .contended_memory = true,
    .contended_pages = 0x01,
    .contention_pattern = ULA_CONTENTION_PATTERN,
    .contention_line_tacts = ULA_CONTENTION_LINE_TACTS,
    .contends_mreq_only = false,
    .even_m1 = false,
    .floating_bus = true,
    .banks_count = 4,
    .ram_pages_count = 1,
    .rom_pages_count = 1,
    .paging_enabled = false,
    .has_port_1ffd = false,
    .has_gate_array = false,
    .default_bank_pages = MODEL_16K_DEFAULT_BANK_PAGES,
    .active_screen_page = 0,
    .basic_rom_page = 0,
    .rom_resource_ids = MODEL_48K_ROM_IDS,
    .locked_subcarrier = false,
    .has_bus_noise = true,
    .has_jailbars = true,
    .has_snow = true,
    .has_flash_bug = true,
    .has_narrow_ink = true,
    .has_ear_fade = true,
    .ay_3_8912 = false,
    .beta_disk = false
};

const Model_Info MODEL_ZX_SPECTRUM_48K =
{
    .id = MODEL_ZX_SPECTRUM_48K_ID,
    .name = "ZX Spectrum 48k",
    .tacts_per_frame = 69888,
    .tacts_per_line = 224,
    .tacts_to_first_screen_byte = 14340,
    .interrupt_tact = 0,
    .interrupt_signal_tacts = 32,
    .late_timings = MODEL_LATE_TIMINGS_AFTER_FETCH,
    .cpu_hz = 3500000,
    .hires_border = false,
    .contended_memory = true,
    .contended_pages = 0x01,
    .contention_pattern = ULA_CONTENTION_PATTERN,
    .contention_line_tacts = ULA_CONTENTION_LINE_TACTS,
    .contends_mreq_only = false,
    .even_m1 = false,
    .floating_bus = true,
    .banks_count = 4,
    .ram_pages_count = 3,
    .rom_pages_count = 1,
    .paging_enabled = false,
    .has_port_1ffd = false,
    .has_gate_array = false,
    .default_bank_pages = MODEL_48K_DEFAULT_BANK_PAGES,
    .active_screen_page = 0,
    .basic_rom_page = 0,
    .rom_resource_ids = MODEL_48K_ROM_IDS,
    .locked_subcarrier = false,
    .has_bus_noise = true,
    .has_jailbars = true,
    .has_snow = true,
    .has_flash_bug = true,
    .has_narrow_ink = true,
    .has_ear_fade = true,
    .ay_3_8912 = false,
    .beta_disk = false
};

const Model_Info MODEL_ZX_SPECTRUM_128K =
{
    .id = MODEL_ZX_SPECTRUM_128K_ID,
    .name = "ZX Spectrum 128k",
    .tacts_per_frame = 70908,
    .tacts_per_line = 228,
    .tacts_to_first_screen_byte = 14366,
    .interrupt_tact = 0,
    .interrupt_signal_tacts = 36,
    .late_timings = MODEL_LATE_TIMINGS_ALWAYS,
    .cpu_hz = 3546900,
    .hires_border = false,
    .contended_memory = true,
    .contended_pages = 0xaa,
    .contention_pattern = ULA_CONTENTION_PATTERN,
    .contention_line_tacts = ULA_CONTENTION_LINE_TACTS,
    .contends_mreq_only = false,
    .even_m1 = false,
    .floating_bus = true,
    .banks_count = 4,
    .ram_pages_count = 8,
    .rom_pages_count = 2,
    .paging_enabled = true,
    .has_port_1ffd = false,
    .has_gate_array = false,
    .default_bank_pages = MODEL_128K_DEFAULT_BANK_PAGES,
    .active_screen_page = 5,
    .basic_rom_page = 1,
    .rom_resource_ids = MODEL_128K_ROM_IDS,
    .locked_subcarrier = true,
    .has_bus_noise = false,
    .has_jailbars = true,
    .has_snow = true,
    .has_flash_bug = true,
    .has_narrow_ink = true,
    .has_ear_fade = false,
    .ay_3_8912 = true,
    .beta_disk = false
};

const Model_Info MODEL_ZX_SPECTRUM_128K_PLUS2 =
{
    .id = MODEL_ZX_SPECTRUM_128K_PLUS2_ID,
    .name = "ZX Spectrum +2",
    .tacts_per_frame = 70908,
    .tacts_per_line = 228,
    .tacts_to_first_screen_byte = 14366,
    .interrupt_tact = 0,
    .interrupt_signal_tacts = 36,
    .late_timings = MODEL_LATE_TIMINGS_ALWAYS,
    .cpu_hz = 3546900,
    .hires_border = false,
    .contended_memory = true,
    .contended_pages = 0xaa,
    .contention_pattern = ULA_CONTENTION_PATTERN,
    .contention_line_tacts = ULA_CONTENTION_LINE_TACTS,
    .contends_mreq_only = false,
    .even_m1 = false,
    .floating_bus = true,
    .banks_count = 4,
    .ram_pages_count = 8,
    .rom_pages_count = 2,
    .paging_enabled = true,
    .has_port_1ffd = false,
    .has_gate_array = false,
    .default_bank_pages = MODEL_128K_DEFAULT_BANK_PAGES,
    .active_screen_page = 5,
    .basic_rom_page = 1,
    .rom_resource_ids = MODEL_128K_PLUS2_ROM_IDS,
    .locked_subcarrier = true,
    .has_bus_noise = false,
    .has_jailbars = true,
    .has_snow = true,
    .has_flash_bug = true,
    .has_narrow_ink = true,
    .has_ear_fade = false,
    .ay_3_8912 = true,
    .beta_disk = false
};

const Model_Info MODEL_ZX_SPECTRUM_128K_PLUS2A =
{
    .id = MODEL_ZX_SPECTRUM_128K_PLUS2A_ID,
    .name = "ZX Spectrum +2A",
    .tacts_per_frame = 70908,
    .tacts_per_line = 228,
    .tacts_to_first_screen_byte = 14366,
    .interrupt_tact = 0,
    .interrupt_signal_tacts = 32,
    .late_timings = MODEL_LATE_TIMINGS_NONE,
    .cpu_hz = 3546900,
    .hires_border = false,
    .contended_memory = true,
    .contended_pages = 0xf0,
    .contention_pattern = GATE_ARRAY_CONTENTION_PATTERN,
    .contention_line_tacts = GATE_ARRAY_CONTENTION_LINE_TACTS,
    .contends_mreq_only = true,
    .even_m1 = false,
    .floating_bus = false,
    .banks_count = 4,
    .ram_pages_count = 8,
    .rom_pages_count = 4,
    .paging_enabled = true,
    .has_port_1ffd = true,
    .has_gate_array = true,
    .default_bank_pages = MODEL_128K_DEFAULT_BANK_PAGES,
    .active_screen_page = 5,
    .basic_rom_page = 3,
    .rom_resource_ids = MODEL_128K_PLUS3_ROM_IDS,
    .locked_subcarrier = true,
    .has_bus_noise = false,
    .has_jailbars = false,
    .has_snow = false,
    .has_flash_bug = false,
    .has_narrow_ink = false,
    .has_ear_fade = false,
    .ay_3_8912 = true,
    .beta_disk = false
};

const Model_Info MODEL_ZX_SPECTRUM_128K_PLUS3 =
{
    .id = MODEL_ZX_SPECTRUM_128K_PLUS3_ID,
    .name = "ZX Spectrum +3",
    .tacts_per_frame = 70908,
    .tacts_per_line = 228,
    .tacts_to_first_screen_byte = 14366,
    .interrupt_tact = 0,
    .interrupt_signal_tacts = 32,
    .late_timings = MODEL_LATE_TIMINGS_NONE,
    .cpu_hz = 3546900,
    .hires_border = false,
    .contended_memory = true,
    .contended_pages = 0xf0,
    .contention_pattern = GATE_ARRAY_CONTENTION_PATTERN,
    .contention_line_tacts = GATE_ARRAY_CONTENTION_LINE_TACTS,
    .contends_mreq_only = true,
    .even_m1 = false,
    .floating_bus = false,
    .banks_count = 4,
    .ram_pages_count = 8,
    .rom_pages_count = 4,
    .paging_enabled = true,
    .has_port_1ffd = true,
    .has_gate_array = true,
    .default_bank_pages = MODEL_128K_DEFAULT_BANK_PAGES,
    .active_screen_page = 5,
    .basic_rom_page = 3,
    .rom_resource_ids = MODEL_128K_PLUS3_ROM_IDS,
    .locked_subcarrier = true,
    .has_bus_noise = false,
    .has_jailbars = false,
    .has_snow = false,
    .has_flash_bug = false,
    .has_narrow_ink = false,
    .has_ear_fade = false,
    .ay_3_8912 = true,
    .beta_disk = false
};

// Measurements and hardware description: http://www.zxprojects.com/inves/
// - The ULA (TAHC10) shares the RAM with the CPU without contention, and unused ports always return 0xff.
// - The interrupt starts 216 T-states before the first pixel of the screen, not in the vertical retrace. The frame still starts
//   with the top border, like in the other models, and interrupt_tact is the position of the interrupt in it.
// - There are 64K of RAM. Writes to the ROM go to the 16K under it, which can't be read by the CPU.
// - The data written to port 0xfe is combined (AND) with the RAM at the address of the port.
// - The speaker is EAR xor MIC, so using both bits is silent.
// - The refresh cycle of the interrupt acknowledge writes 0xff to the RAM at the address IR.
const Model_Info MODEL_INVES_SPECTRUM_PLUS =
{
    .id = MODEL_INVES_SPECTRUM_PLUS_ID,
    .name = "Inves Spectrum+",
    .tacts_per_frame = 70908,
    .tacts_per_line = 228,
    .tacts_to_first_screen_byte = 14366,
    .interrupt_tact = 14366 - 216,
    .interrupt_signal_tacts = 32,
    .late_timings = MODEL_LATE_TIMINGS_NONE,
    .cpu_hz = 3546900,
    .hires_border = false,
    .contended_memory = false,
    .contended_pages = 0x00,
    .contention_pattern = ULA_CONTENTION_PATTERN,
    .contention_line_tacts = ULA_CONTENTION_LINE_TACTS,
    .contends_mreq_only = false,
    .even_m1 = false,
    .floating_bus = false,
    .banks_count = 4,
    .ram_pages_count = 4,
    .rom_pages_count = 1,
    .paging_enabled = false,
    .has_port_1ffd = false,
    .has_gate_array = false,
    .default_bank_pages = MODEL_48K_DEFAULT_BANK_PAGES,
    .active_screen_page = 0,
    .basic_rom_page = 0,
    .rom_resource_ids = MODEL_INVES_ROM_IDS,
    .locked_subcarrier = true,
    .has_bus_noise = false,
    .has_jailbars = false,
    .has_snow = false,
    .has_flash_bug = false,
    .has_narrow_ink = false,
    .has_ear_fade = false,
    .ay_3_8912 = false,
    .beta_disk = false
};

const Model_Info MODEL_PENTAGON_128K =
{
    .id = MODEL_PENTAGON_128K_ID,
    .name = "Pentagon 128k",
    .tacts_per_frame = 71680,
    .tacts_per_line = 224,
    .tacts_to_first_screen_byte = 17987,
    .interrupt_tact = 0,
    .interrupt_signal_tacts = 32,
    .late_timings = MODEL_LATE_TIMINGS_NONE,
    .cpu_hz = 3500000,
    .hires_border = true,
    .contended_memory = false,
    .contended_pages = 0x00,
    .contention_pattern = ULA_CONTENTION_PATTERN,
    .contention_line_tacts = ULA_CONTENTION_LINE_TACTS,
    .contends_mreq_only = false,
    .even_m1 = false,
    .floating_bus = false,
    .banks_count = 4,
    .ram_pages_count = 8,
    .rom_pages_count = 2,
    .paging_enabled = true,
    .has_port_1ffd = false,
    .has_gate_array = false,
    .default_bank_pages = MODEL_128K_DEFAULT_BANK_PAGES,
    .active_screen_page = 5,
    .basic_rom_page = 1,
    .rom_resource_ids = MODEL_PENTAGON_128K_ROM_IDS,
    .locked_subcarrier = false,
    .has_bus_noise = false,
    .has_jailbars = false,
    .has_snow = false,
    .has_flash_bug = false,
    .has_narrow_ink = false,
    .has_ear_fade = false,
    .ay_3_8912 = true,
    .beta_disk = true
};

// The one with the yellow board, whose instructions wait for an even T-state. Its border changes in cells of 8 pixels, from the start of the
// cell where the port is written (Spectramine). The ROMs are the 128K BASIC, the 48K BASIC, the service monitor and its own TR-DOS
const Model_Info MODEL_SCORPION_256K =
{
    .id = MODEL_SCORPION_256K_ID,
    .name = "Scorpion ZS-256",
    .tacts_per_frame = 69888,
    .tacts_per_line = 224,
    .tacts_to_first_screen_byte = 14338,
    .interrupt_tact = 0,
    .interrupt_signal_tacts = 36,
    .late_timings = MODEL_LATE_TIMINGS_NONE,
    .cpu_hz = 3500000,
    .hires_border = false,
    .contended_memory = false,
    .contended_pages = 0x00,
    .contention_pattern = ULA_CONTENTION_PATTERN,
    .contention_line_tacts = ULA_CONTENTION_LINE_TACTS,
    .contends_mreq_only = false,
    .even_m1 = true,
    .floating_bus = true,
    .banks_count = 4,
    .ram_pages_count = 16,
    .rom_pages_count = 4,
    .paging_enabled = true,
    .has_port_1ffd = true,
    .has_gate_array = false,
    .default_bank_pages = MODEL_128K_DEFAULT_BANK_PAGES,
    .active_screen_page = 5,
    .basic_rom_page = 1,
    .rom_resource_ids = MODEL_SCORPION_256K_ROM_IDS,
    .locked_subcarrier = false,
    .has_bus_noise = false,
    .has_jailbars = false,
    .has_snow = false,
    .has_flash_bug = false,
    .has_narrow_ink = false,
    .has_ear_fade = false,
    .ay_3_8912 = true,
    .beta_disk = true
};

const Model_Info* Model_models[MODEL_COUNT] =
{
    &MODEL_ZX_SPECTRUM_16K,
    &MODEL_ZX_SPECTRUM_48K,
    &MODEL_ZX_SPECTRUM_128K,
    &MODEL_ZX_SPECTRUM_128K_PLUS2,
    &MODEL_ZX_SPECTRUM_128K_PLUS2A,
    &MODEL_ZX_SPECTRUM_128K_PLUS3,
    &MODEL_INVES_SPECTRUM_PLUS,
    &MODEL_PENTAGON_128K,
    &MODEL_SCORPION_256K
};

// The running copy of a custom model, which has the ID of its base: changing or deleting the original doesn't affect the machine
static Model_Info custom_model;
static char custom_name[MODEL_NAME_SIZE];
static uint8_t custom_rom_pages[MODEL_ROM_PAGES_MAX][MODEL_ROM_PAGE_SIZE];

static void copy_custom_model(const Model_Info* model)
{
    custom_model = *model;

    snprintf(custom_name, sizeof(custom_name), "%s", model->name);
    custom_model.name = custom_name;

    for (int i = 0; i < MODEL_ROM_PAGES_MAX; i++)
    {
        if (model->rom_pages[i] != NULL)
        {
            memcpy(custom_rom_pages[i], model->rom_pages[i], MODEL_ROM_PAGE_SIZE);
            custom_model.rom_pages[i] = custom_rom_pages[i];
        }
    }
}

// The caller frees the buffer if it returns MODEL_ROM_OK. The length is the one of a page or of all of them
static Model_RomResult read_rom_file(const char* file_name, int page_count, uint8_t** buffer, size_t* length)
{
    const size_t all_pages_size = (size_t)page_count * MODEL_ROM_PAGE_SIZE;

    const File_ReadResult result = File_read(file_name, all_pages_size, buffer, length);
    if (result != FILE_READ_OK)
    {
        return result == FILE_READ_ERR_TOO_BIG || result == FILE_READ_ERR_EMPTY ? MODEL_ROM_ERR_SIZE : MODEL_ROM_ERR_READ;
    }

    if (*length != MODEL_ROM_PAGE_SIZE && *length != all_pages_size)
    {
        free(*buffer);
        return MODEL_ROM_ERR_SIZE;
    }

    return MODEL_ROM_OK;
}

static const Settings_CustomModel* get_custom_choice(int choice)
{
    return &Settings_current.hardware.custom_models[choice - MODEL_COUNT];
}

const Model_Info* Model_get_info(Model_Id id)
{
    for (int i = 0; i < MODEL_COUNT; i++)
    {
        if (Model_models[i]->id == id)
        {
            return Model_models[i];
        }
    }

    return &MODEL_ZX_SPECTRUM_48K;
}

bool Model_is_custom(const Model_Info* model)
{
    return Model_get_info(model->id) != model;
}

void Model_set(const Model_Info* model)
{
    Rewind_clear(); // They are of another machine

    if (!Model_is_custom(model))
    {
        Settings_current.hardware.custom_model = SETTINGS_NO_CUSTOM_MODEL;
    }
    else if (model != &custom_model)
    {
        copy_custom_model(model);
        model = &custom_model;
    }

    Model_current = model;
    Settings_current.hardware.model_id = model->id;
    Settings_current.devices.ay_3_8912 = Model_current->ay_3_8912;
    Settings_current.devices.beta_disk = Model_current->beta_disk;
}

Model_RomResult Model_read_rom_page(const char* file_name, int page, int page_count, uint8_t* data)
{
    uint8_t* buffer;
    size_t length;
    const Model_RomResult result = read_rom_file(file_name, page_count, &buffer, &length);
    if (result != MODEL_ROM_OK)
    {
        return result;
    }

    memcpy(data, length == MODEL_ROM_PAGE_SIZE ? buffer : buffer + (size_t)page * MODEL_ROM_PAGE_SIZE, MODEL_ROM_PAGE_SIZE);
    free(buffer);
    return MODEL_ROM_OK;
}

Model_RomResult Model_check_rom_file(const char* file_name, int page_count, bool* all_pages)
{
    uint8_t* buffer;
    size_t length;
    const Model_RomResult result = read_rom_file(file_name, page_count, &buffer, &length);
    if (result == MODEL_ROM_OK)
    {
        *all_pages = length == (size_t)page_count * MODEL_ROM_PAGE_SIZE;
        free(buffer);
    }

    return result;
}

bool Model_set_custom(int index)
{
    static uint8_t rom_pages[MODEL_ROM_PAGES_MAX][MODEL_ROM_PAGE_SIZE];

    const Settings_CustomModel* settings = &Settings_current.hardware.custom_models[index];

    Model_Info model = *Model_get_info(settings->base_id);
    model.name = settings->name;
    model.ay_3_8912 = settings->ay_3_8912;
    model.beta_disk = settings->beta_disk && !model.has_gate_array; // The Beta disk doesn't work with the +2A and +3

    for (int i = 0; i < model.rom_pages_count; i++)
    {
        if (settings->rom_paths[i][0] == '\0')
        {
            continue;
        }

        const Model_RomResult result = Model_read_rom_page(settings->rom_paths[i], i, model.rom_pages_count, rom_pages[i]);
        if (result != MODEL_ROM_OK)
        {
            Model_rom_error = (Model_RomError){ result, index, i };
            return false;
        }
        model.rom_pages[i] = rom_pages[i];
    }

    Model_set(&model);
    Settings_current.hardware.custom_model = index;
    return true;
}

int Model_choice_count(void)
{
    return MODEL_COUNT + Settings_current.hardware.custom_model_count;
}

int Model_current_choice(void)
{
    if (Settings_current.hardware.custom_model != SETTINGS_NO_CUSTOM_MODEL)
    {
        return MODEL_COUNT + Settings_current.hardware.custom_model;
    }

    int choice = 0;
    while (choice < MODEL_COUNT - 1 && Model_models[choice]->id != Model_current->id)
    {
        choice++;
    }

    return choice;
}

const char* Model_choice_name(int choice)
{
    return Model_choice_is_custom(choice) ? get_custom_choice(choice)->name : Model_models[choice]->name;
}

Model_Id Model_choice_id(int choice)
{
    return Model_choice_is_custom(choice) ? get_custom_choice(choice)->base_id : Model_models[choice]->id;
}

bool Model_choice_is_custom(int choice)
{
    return choice >= MODEL_COUNT;
}

bool Model_choice_has_original_roms(int choice)
{
    if (!Model_choice_is_custom(choice))
    {
        return true;
    }

    const int rom_pages_count = Model_get_info(Model_choice_id(choice))->rom_pages_count;
    for (int i = 0; i < rom_pages_count; i++)
    {
        if (get_custom_choice(choice)->rom_paths[i][0] != '\0')
        {
            return false;
        }
    }

    return true;
}

bool Model_set_choice(int choice)
{
    if (Model_choice_is_custom(choice))
    {
        return Model_set_custom(choice - MODEL_COUNT);
    }

    Model_set(Model_models[choice]);
    return true;
}
