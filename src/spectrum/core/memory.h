#ifndef MEMORY_H
#define MEMORY_H

#include <stdint.h>
#include <stdbool.h>
#include "compiler.h"
#include "ula.h"

// Pixels and attributes of the screen: a write there makes the ULA draw the frame up to now first
#define MEMORY_SCREEN_DATA_SIZE 0x1b00

#define MEMORY_SLOT_SHIFT 13 // 8K
#define MEMORY_SLOT_COUNT 8
#define MEMORY_SLOT_SIZE  (1 << MEMORY_SLOT_SHIFT)

// Memory map used by the inline accessors below, one pointer per slot of 8K. The models page banks of 16K, some devices only 8K.
// The pointers are pre-biased by the start address of their slot, so a slot is indexed with the whole
// 16 bit address (no masking). Writes to ROM or to a bank without memory are redirected to a scratch page, so they need no check.
// In the Inves, writes to ROM go to the RAM under it.
typedef struct
{
    _Alignas(64) uint8_t* read[MEMORY_SLOT_COUNT]; // A cache line each
    uint8_t* write[MEMORY_SLOT_COUNT];
} Memory_Map;

typedef enum
{
    MEMORY_PAGE_NONE      = 0,
    MEMORY_PAGE_ROM       = 1,
    MEMORY_PAGE_RAM       = 2,
    MEMORY_PAGE_BETA_DISK = 3,
    MEMORY_PAGE_DEVICE    = 4 // See Memory_set_device_pages
} Memory_PageType;

typedef struct
{
    Memory_PageType type;
    int number;
} Memory_Page;

extern Memory_Map Memory_map;
extern uint8_t* Memory_screen;
extern int Memory_active_rom_page;
extern bool Memory_beta_disk_rom_enabled;
extern bool Memory_device_paged;
extern bool Memory_contended_bank[4];

void Memory_init(void);
void Memory_clean_up(void);
void Memory_reset_paging(void); // The banks of after Memory_init, with the same data in the memory
void Memory_set_paging_7ffd(uint8_t data);
void Memory_set_paging_1ffd(uint8_t data);
uint8_t Memory_get_paging_7ffd(void);
uint8_t Memory_get_paging_1ffd(void);
Memory_Page Memory_get_page(int bank); // What the CPU reads in each 16K
const uint8_t* Memory_get_ram_page(int page);
const uint8_t* Memory_get_rom_page(int page);
const uint8_t* Memory_get_beta_disk_rom(void); // NULL without the Beta disk, and in the Scorpion, where it's one of its ROMs
void Memory_set_ram_page(int page, const uint8_t* data); // The 16K, also if they aren't in the map
void Memory_write_ram_page(int page, uint16_t offset, uint8_t data); // Also if it isn't in the map
uint8_t Memory_read_inves_ram(uint16_t addr); // RAM at any address in the Inves, also under the ROM
bool Memory_is_ram(uint16_t addr); // The CPU can write there and read it back
void Memory_set_beta_disk_rom(bool enable);
void Memory_page_scorpion_button(void); // The ROM that the NMI of the Magic button runs: TR-DOS, which goes on in the monitor, or the monitor

// Two pages of 8K of a device over the ROM of the model, which stay there until it changes them, or NULL for the ROM. The low one can't be
// written. They aren't seen with RAM at 0 (the special paging of the +2A and +3), as a device can only turn off the ROM
void Memory_set_device_pages(uint8_t* low_page, uint8_t* high_page, bool is_high_page_writable);
bool Memory_is_ld_bytes_paged(void); // The 48K BASIC ROM, with the original tape loading routine
bool Memory_is_sa_bytes_paged(void); // The same with the saving routine
bool Memory_is_paging_locked(void);

// Replaces a ROM page of the model with 16K of data (for the test runner). Returns false if the page or the size is wrong.
bool Memory_set_rom_page(int page, const uint8_t* data, size_t size);

static FORCE_INLINE uint8_t Memory_read(uint16_t addr)
{
    return Memory_map.read[addr >> MEMORY_SLOT_SHIFT][addr];
}

static FORCE_INLINE void Memory_write(uint16_t addr, uint8_t data)
{
    uint8_t* ptr = &Memory_map.write[addr >> MEMORY_SLOT_SHIFT][addr];
    if ((uintptr_t)ptr - (uintptr_t)Memory_screen < MEMORY_SCREEN_DATA_SIZE)
    {
        ULA_render_catch_up();
    }

    *ptr = data;
}

#endif
