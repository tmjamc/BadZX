#include "models.h"

#include "settings.h"
#include "resources.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static const uint8_t MODEL_16K_DEFAULT_BANK_PAGES[4] = { 0, 0, MODEL_NO_PAGE, MODEL_NO_PAGE };

static const uint8_t MODEL_48K_DEFAULT_BANK_PAGES[4] = { 0, 0, 1, 2 };
static const int MODEL_48K_ROM_IDS[1] = { IDR_ROM_48K };

static const uint8_t MODEL_128K_DEFAULT_BANK_PAGES[4] = { 0, 5, 2, 0 };
static const int MODEL_128K_ROM_IDS[2] = { IDR_ROM_128K_0, IDR_ROM_128K_1 };
static const int MODEL_128K_PLUS2_ROM_IDS[2] = { IDR_ROM_PLUS2_0, IDR_ROM_PLUS2_1 };
static const int MODEL_128K_PLUS3_ROM_IDS[4] = { IDR_ROM_PLUS3_0, IDR_ROM_PLUS3_1, IDR_ROM_PLUS3_2, IDR_ROM_PLUS3_3 };
static const int MODEL_PENTAGON_128K_ROM_IDS[2] = { IDR_ROM_PENTAGON_0, IDR_ROM_PENTAGON_1 };

static const uint8_t ULA_CONTENTION_PATTERN[8] = { 6, 5, 4, 3, 2, 1, 0, 0 };
static const uint8_t GATE_ARRAY_CONTENTION_PATTERN[8] = { 1, 0, 7, 6, 5, 4, 3, 2 };

const Model_Info* Model_current = &MODEL_ZX_SPECTRUM_48K;

const Model_Info MODEL_ZX_SPECTRUM_16K =
{
    .id = MODEL_ZX_SPECTRUM_16K_ID,
    .name = "ZX Spectrum 16k",
    .tacts_per_frame = 69888,
    .tacts_per_line = 224,
    .tacts_to_first_screen_byte = 14340,
    .interrupt_signal_tacts = 32,
    .cpu_hz = 3500000,
    .hires_border = false,
    .contended_memory = true,
    .contended_pages = 0x01,
    .contention_pattern = ULA_CONTENTION_PATTERN,
    .contends_mreq_only = false,
    .floating_bus = true,
    .banks_count = 4,
    .ram_pages_count = 1,
    .rom_pages_count = 1,
    .paging_enabled = false,
    .has_port_1ffd = false,
    .default_bank_pages = MODEL_16K_DEFAULT_BANK_PAGES,
    .active_screen_page = 0,
    .rom_resource_ids = MODEL_48K_ROM_IDS,
    .jailbars_mode = MODEL_JAILBARS_MODE_ALWAYS,
    .has_snow = true,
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
    .interrupt_signal_tacts = 32,
    .cpu_hz = 3500000,
    .hires_border = false,
    .contended_memory = true,
    .contended_pages = 0x01,
    .contention_pattern = ULA_CONTENTION_PATTERN,
    .contends_mreq_only = false,
    .floating_bus = true,
    .banks_count = 4,
    .ram_pages_count = 3,
    .rom_pages_count = 1,
    .paging_enabled = false,
    .has_port_1ffd = false,
    .default_bank_pages = MODEL_48K_DEFAULT_BANK_PAGES,
    .active_screen_page = 0,
    .rom_resource_ids = MODEL_48K_ROM_IDS,
    .jailbars_mode = MODEL_JAILBARS_MODE_ALWAYS,
    .has_snow = true,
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
    .interrupt_signal_tacts = 36,
    .cpu_hz = 3546900,
    .hires_border = false,
    .contended_memory = true,
    .contended_pages = 0xaa,
    .contention_pattern = ULA_CONTENTION_PATTERN,
    .contends_mreq_only = false,
    .floating_bus = true,
    .banks_count = 4,
    .ram_pages_count = 8,
    .rom_pages_count = 2,
    .paging_enabled = true,
    .has_port_1ffd = false,
    .default_bank_pages = MODEL_128K_DEFAULT_BANK_PAGES,
    .active_screen_page = 5,
    .rom_resource_ids = MODEL_128K_ROM_IDS,
    .jailbars_mode = MODEL_JAILBARS_MODE_SCREEN,
    .has_snow = false,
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
    .interrupt_signal_tacts = 36,
    .cpu_hz = 3546900,
    .hires_border = false,
    .contended_memory = true,
    .contended_pages = 0xaa,
    .contention_pattern = ULA_CONTENTION_PATTERN,
    .contends_mreq_only = false,
    .floating_bus = true,
    .banks_count = 4,
    .ram_pages_count = 8,
    .rom_pages_count = 2,
    .paging_enabled = true,
    .has_port_1ffd = false,
    .default_bank_pages = MODEL_128K_DEFAULT_BANK_PAGES,
    .active_screen_page = 5,
    .rom_resource_ids = MODEL_128K_PLUS2_ROM_IDS,
    .jailbars_mode = MODEL_JAILBARS_MODE_SCREEN,
    .has_snow = false,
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
    .interrupt_signal_tacts = 32,
    .cpu_hz = 3546900,
    .hires_border = false,
    .contended_memory = true,
    .contended_pages = 0xf0,
    .contention_pattern = GATE_ARRAY_CONTENTION_PATTERN,
    .contends_mreq_only = true,
    .floating_bus = false,
    .banks_count = 4,
    .ram_pages_count = 8,
    .rom_pages_count = 4,
    .paging_enabled = true,
    .has_port_1ffd = true,
    .default_bank_pages = MODEL_128K_DEFAULT_BANK_PAGES,
    .active_screen_page = 5,
    .rom_resource_ids = MODEL_128K_PLUS3_ROM_IDS,
    .jailbars_mode = MODEL_JAILBARS_MODE_NONE,
    .has_snow = false,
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
    .interrupt_signal_tacts = 32,
    .cpu_hz = 3546900,
    .hires_border = false,
    .contended_memory = true,
    .contended_pages = 0xf0,
    .contention_pattern = GATE_ARRAY_CONTENTION_PATTERN,
    .contends_mreq_only = true,
    .floating_bus = false,
    .banks_count = 4,
    .ram_pages_count = 8,
    .rom_pages_count = 4,
    .paging_enabled = true,
    .has_port_1ffd = true,
    .default_bank_pages = MODEL_128K_DEFAULT_BANK_PAGES,
    .active_screen_page = 5,
    .rom_resource_ids = MODEL_128K_PLUS3_ROM_IDS,
    .jailbars_mode = MODEL_JAILBARS_MODE_NONE,
    .has_snow = false,
    .ay_3_8912 = true,
    .beta_disk = false
};

const Model_Info MODEL_PENTAGON_128K =
{
    .id = MODEL_PENTAGON_128K_ID,
    .name = "Pentagon 128k",
    .tacts_per_frame = 71680,
    .tacts_per_line = 224,
    .tacts_to_first_screen_byte = 17987,
    .interrupt_signal_tacts = 32,
    .cpu_hz = 3500000,
    .hires_border = true,
    .contended_memory = false,
    .contended_pages = 0x00,
    .contention_pattern = ULA_CONTENTION_PATTERN,
    .contends_mreq_only = false,
    .floating_bus = false,
    .banks_count = 4,
    .ram_pages_count = 8,
    .rom_pages_count = 2,
    .paging_enabled = true,
    .has_port_1ffd = false,
    .default_bank_pages = MODEL_128K_DEFAULT_BANK_PAGES,
    .active_screen_page = 5,
    .rom_resource_ids = MODEL_PENTAGON_128K_ROM_IDS,
    .jailbars_mode = MODEL_JAILBARS_MODE_NONE,
    .has_snow = false,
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
    &MODEL_PENTAGON_128K
};

const Model_Info* Model_get_info(Model_Id id)
{
    switch (id)
    {
        case MODEL_ZX_SPECTRUM_16K_ID:         return &MODEL_ZX_SPECTRUM_16K;
        case MODEL_ZX_SPECTRUM_128K_ID:        return &MODEL_ZX_SPECTRUM_128K;
        case MODEL_PENTAGON_128K_ID:           return &MODEL_PENTAGON_128K;
        case MODEL_ZX_SPECTRUM_128K_PLUS2_ID:  return &MODEL_ZX_SPECTRUM_128K_PLUS2;
        case MODEL_ZX_SPECTRUM_128K_PLUS2A_ID: return &MODEL_ZX_SPECTRUM_128K_PLUS2A;
        case MODEL_ZX_SPECTRUM_128K_PLUS3_ID:  return &MODEL_ZX_SPECTRUM_128K_PLUS3;
        default:                               return &MODEL_ZX_SPECTRUM_48K;
    }
}

void Model_set(Model_Id id)
{
    Model_current = Model_get_info(id);
    Settings_current.hardware.model_id = id;
    Settings_current.devices.ay_3_8912 = Model_current->ay_3_8912;
    Settings_current.devices.beta_disk = Model_current->beta_disk;
}
