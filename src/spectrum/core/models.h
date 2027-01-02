#ifndef MODELS_H
#define MODELS_H

#include <stdint.h>
#include <stdbool.h>

#define MODEL_COUNT 9

#define MODEL_NAME_SIZE 64 // Bytes, with the final zero

#define MODEL_NO_PAGE 0xff // Bank without memory in default_bank_pages

#define MODEL_ROM_PAGES_MAX 4
#define MODEL_ROM_PAGE_SIZE 0x4000

typedef enum
{
    MODEL_ZX_SPECTRUM_48K_ID         = 0x01,
    MODEL_ZX_SPECTRUM_16K_ID         = 0x02,
    MODEL_ZX_SPECTRUM_128K_ID        = 0x10,
    MODEL_ZX_SPECTRUM_128K_PLUS2_ID  = 0x11,
    MODEL_ZX_SPECTRUM_128K_PLUS2A_ID = 0x12,
    MODEL_ZX_SPECTRUM_128K_PLUS3_ID  = 0x13,
    MODEL_INVES_SPECTRUM_PLUS_ID     = 0x20,
    MODEL_PENTAGON_128K_ID           = 0x30,
    MODEL_SCORPION_256K_ID           = 0x31
} Model_Id;

// When the interrupt comes 1 T-state earlier on the machines with late timings (the screen is the one that seems to be late)
typedef enum
{
    MODEL_LATE_TIMINGS_NONE,
    MODEL_LATE_TIMINGS_AFTER_FETCH, // Only after an instruction whose last machine cycle is an opcode fetch of 4 T-states
    MODEL_LATE_TIMINGS_ALWAYS
} Model_LateTimings;

typedef struct
{
    Model_Id id;
    const char* name;
    int tacts_per_frame;
    int tacts_per_line;
    int tacts_to_first_screen_byte;
    int interrupt_tact;
    int interrupt_signal_tacts;
    Model_LateTimings late_timings;
    int cpu_hz;
    bool hires_border;
    bool contended_memory;
    int contended_pages;
    const uint8_t* contention_pattern;
    int contention_line_tacts;
    bool contends_mreq_only;
    bool even_m1;                // The fetch of an instruction waits for an even T-state, counted from the interrupt
    bool floating_bus;
    int banks_count;
    int ram_pages_count;
    int rom_pages_count;
    bool paging_enabled;
    bool has_port_1ffd;
    bool has_gate_array;         // The +2A and +3: its special paging, its bus, and no speaker in the EAR input
    const uint8_t* default_bank_pages;
    int active_screen_page;
    int basic_rom_page;          // The 48K BASIC
    const int* rom_resource_ids;
    const uint8_t* rom_pages[MODEL_ROM_PAGES_MAX]; // Custom models: the 16K that replace each page of rom_resource_ids, NULL to keep it
    bool locked_subcarrier;      // The pixels and the PAL colour subcarrier come from the same crystal: 1.25 cycles per T-state (display.c)
    bool has_bus_noise;          // Lines from the noise of the CPU's accesses outside the ROM, diagonal in the border (jailbars.frag)
    bool has_jailbars;           // Vertical bands on the screen from the noise of the ULA's memory reads (jailbars.frag)
    bool has_snow;
    bool has_flash_bug;          // The flash signal of the ULA is one pixel late (see render_screen_cell in ula.c)
    bool has_narrow_ink;         // The ULA selects the paper later than the ink (see ink_edges in ula.c)
    bool has_ear_fade;           // The EAR input takes some time to lose the 1 of the speaker bit (ear_fade_tacts in ula.c). Only measured on the 48K
    bool ay_3_8912;
    bool beta_disk;
} Model_Info;

typedef enum
{
    MODEL_ROM_OK,
    MODEL_ROM_ERR_READ,
    MODEL_ROM_ERR_SIZE
} Model_RomResult;

// Why a custom model could not be started, to tell the user
typedef struct
{
    Model_RomResult result;
    int custom_model; // Index in Settings_current.hardware.custom_models
    int page;         // The ROM file that failed
} Model_RomError;

extern const Model_Info* Model_current;
extern Model_RomError Model_rom_error;

extern const Model_Info MODEL_ZX_SPECTRUM_16K;
extern const Model_Info MODEL_ZX_SPECTRUM_48K;
extern const Model_Info MODEL_ZX_SPECTRUM_128K;
extern const Model_Info MODEL_ZX_SPECTRUM_128K_PLUS2;
extern const Model_Info MODEL_ZX_SPECTRUM_128K_PLUS2A;
extern const Model_Info MODEL_ZX_SPECTRUM_128K_PLUS3;
extern const Model_Info MODEL_INVES_SPECTRUM_PLUS;
extern const Model_Info MODEL_PENTAGON_128K;
extern const Model_Info MODEL_SCORPION_256K;

extern const Model_Info* Model_models[MODEL_COUNT];

const Model_Info* Model_get_info(Model_Id id);
bool Model_is_custom(const Model_Info* model);
// A model that isn't in Model_models is custom: the machine runs on a copy of it and of its ROMs, so Model_current is another pointer
void Model_set(const Model_Info* model);

// Sets a custom model of Settings_current.hardware.custom_models. If one of its ROM files can't be used it returns false, with the
// reason in Model_rom_error, and the current model stays.
bool Model_set_custom(int index);

// What the user can choose: the known models (0 to MODEL_COUNT - 1, as in Model_models) and then the custom ones of the settings
int Model_choice_count(void);
int Model_current_choice(void); // The base, if the custom model that runs was deleted
const char* Model_choice_name(int choice);
Model_Id Model_choice_id(int choice); // The base of a custom model
bool Model_choice_is_custom(int choice);
bool Model_choice_has_original_roms(int choice);
bool Model_set_choice(int choice); // As Model_set_custom

// Reads a ROM page of a custom model into data (MODEL_ROM_PAGE_SIZE bytes, unchanged if it fails). The file has only that page, or
// all the pages of the model one after another.
Model_RomResult Model_read_rom_page(const char* file_name, int page, int page_count, uint8_t* data);

// Whether the file can be used in Model_read_rom_page, and if it has all the pages (always true with only one)
Model_RomResult Model_check_rom_file(const char* file_name, int page_count, bool* all_pages);

#endif
