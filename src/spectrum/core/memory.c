#include "memory.h"

#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "models.h"
#include "settings.h"
#include "ula.h"
#include "resources.h"
#include "file.h"
#include "random.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define PAGE_SIZE           0x4000
#define PAGE_SHIFT          14
#define BANK_COUNT          4
#define SLOTS_PER_BANK      (MEMORY_SLOT_COUNT / BANK_COUNT)

#define ROM_RESOURCE_TYPE   "ROM"

#define READ_ONLY_PAGE      -1

#define PAGING_RAM_PAGE     0x07
#define PAGING_SCREEN       0x08
#define PAGING_ROM          0x10
#define PAGING_LOCK         0x20

#define PAGING_SPECIAL      0x01
#define PAGING_SPECIAL_MASK 0x06
#define PAGING_ROM_HIGH     0x04

// Port 1ffd of the Scorpion
#define SCORPION_RAM_AT_0       0x01
#define SCORPION_MONITOR        0x02
#define SCORPION_RAM_PAGE_HIGH  0x10

#define SCORPION_MONITOR_PAGE   2
#define SCORPION_TR_DOS_PAGE    3

#define NO_ROM_PAGE         -1

#define SCREEN_PAGE_NORMAL  5
#define SCREEN_PAGE_SHADOW  7

#define PAGED_BANK_1_PAGE   5
#define PAGED_BANK_2_PAGE   2

#define INVES_UNDER_ROM_PAGE 3

// The tape loading routine of the 48K BASIC ROM, with the edge detection it calls. It's the same in the ROMs of all the models
#define LD_BYTES_ADDRESS    0x0556
#define LD_BYTES_SIZE       (0x0605 - LD_BYTES_ADDRESS)

// The tape saving routine, also the same in all the models. Without SA/LD-RET, which some programs skip
#define SA_BYTES_ADDRESS    0x04c2
#define SA_BYTES_SIZE       (0x053f - SA_BYTES_ADDRESS)

Memory_Map Memory_map;
uint8_t* Memory_screen;
int Memory_active_rom_page;
bool Memory_beta_disk_rom_enabled;
bool Memory_device_paged = false;
bool Memory_contended_bank[BANK_COUNT];

static const int SPECIAL_CONFIGURATIONS[4][BANK_COUNT] =
{
    { 0, 1, 2, 3 },
    { 4, 5, 6, 7 },
    { 4, 5, 6, 3 },
    { 4, 7, 6, 3 }
};

static bool paging_enabled = false;
static uint8_t port_7ffd;
static uint8_t port_1ffd;

static int bank_ram_pages[BANK_COUNT];
static uint8_t write_sink[PAGE_SIZE];
static uint8_t no_memory_page[PAGE_SIZE];

static uint8_t* rom;
static int rom_count = 0;
static bool has_original_ld_bytes;
static bool has_original_sa_bytes;

static uint8_t* ram;
static int ram_count = 0;

static int beta_disk_rom_page;

static uint8_t* device_low_page = NULL;
static uint8_t* device_high_page = NULL;
static bool is_device_high_page_writable = false;

// ROMs are embedded in the executable (see resources.rc). A resource that can't be found leaves the page filled
// with 0xff (RST 38h), which can only happen if resources.rc and the model tables are out of step.
static void load_rom_page(int page, int resource_id)
{
    uint8_t* page_ptr = rom + page * PAGE_SIZE;

    size_t size;
    const uint8_t* data = File_get_resource(resource_id, ROM_RESOURCE_TYPE, &size);

    if (data != NULL && size == PAGE_SIZE)
    {
        memcpy(page_ptr, data, PAGE_SIZE);
    }
    else
    {
        memset(page_ptr, 0xff, PAGE_SIZE);
    }
}

// Pointer for 'bank' such that pointer[addr] is page[addr - bank * PAGE_SIZE]. The arithmetic is done on
// integers, because the biased pointer itself usually does not point inside the page.
static inline uint8_t* biased(uint8_t* page, int bank)
{
    return (uint8_t*)((uintptr_t)page - ((uintptr_t)bank << PAGE_SHIFT));
}

// A whole bank of 16K. Its slots have the same pointer, as it's biased by the start of the bank
static void map_bank(uint8_t** slots, int bank, uint8_t* page)
{
    for (int i = 0; i < SLOTS_PER_BANK; i++)
    {
        slots[bank * SLOTS_PER_BANK + i] = biased(page, bank);
    }
}

static void set_ram_bank(int bank, int page)
{
    uint8_t* ptr = ram + page * PAGE_SIZE;

    map_bank(Memory_map.read, bank, ptr);
    map_bank(Memory_map.write, bank, ptr);
    bank_ram_pages[bank] = page;
}

// Bank without memory (16K model): reads return 0xff and writes are ignored
static void set_empty_bank(int bank)
{
    map_bank(Memory_map.read, bank, no_memory_page);
    map_bank(Memory_map.write, bank, write_sink);
    bank_ram_pages[bank] = READ_ONLY_PAGE;
}

static void set_rom_bank(int page)
{
    map_bank(Memory_map.read, 0, rom + page * PAGE_SIZE);
    map_bank(Memory_map.write, 0, Model_current->id == MODEL_INVES_SPECTRUM_PLUS_ID ? ram + INVES_UNDER_ROM_PAGE * PAGE_SIZE : write_sink);
    bank_ram_pages[0] = READ_ONLY_PAGE;
}

static bool is_scorpion(void)
{
    return Model_current->id == MODEL_SCORPION_256K_ID;
}

// TR-DOS is one of its ROMs: the signal of the Beta disk only changes which one is read. The TR-DOS ROM pages the monitor and goes on in
// it, so the monitor goes first. The rest of the order is the one of MAME
static void set_scorpion_bank_0(void)
{
    const bool basic_48k = (port_7ffd & PAGING_ROM) != 0;

    if (port_1ffd & SCORPION_RAM_AT_0)
    {
        Memory_active_rom_page = NO_ROM_PAGE;
        set_ram_bank(0, 0);
        return;
    }

    if ((port_1ffd & SCORPION_MONITOR) || (Memory_beta_disk_rom_enabled && !basic_48k))
    {
        Memory_active_rom_page = SCORPION_MONITOR_PAGE;
    }
    else
    {
        Memory_active_rom_page = Memory_beta_disk_rom_enabled ? SCORPION_TR_DOS_PAGE : basic_48k;
    }
    set_rom_bank(Memory_active_rom_page);
}

// What a device puts over the ROM of the model, which stays there when the model pages its banks
static void map_device(void)
{
    if (Memory_beta_disk_rom_enabled && !is_scorpion())
    {
        map_bank(Memory_map.read, 0, rom + beta_disk_rom_page * PAGE_SIZE);
    }

    Memory_device_paged = device_low_page != NULL && bank_ram_pages[0] == READ_ONLY_PAGE;
    if (Memory_device_paged)
    {
        uint8_t* high_page = (uint8_t*)((uintptr_t)device_high_page - MEMORY_SLOT_SIZE);
        Memory_map.read[0] = device_low_page;
        Memory_map.read[1] = high_page;
        if (is_device_high_page_writable)
        {
            Memory_map.write[1] = high_page;
        }
    }
}

static void update_contended_banks(void)
{
    for (int bank = 0; bank < BANK_COUNT; bank++)
    {
        const int page = bank_ram_pages[bank];
        Memory_contended_bank[bank] = Model_current->contended_memory && page != READ_ONLY_PAGE && (Model_current->contended_pages & (1 << page)) != 0;
    }
}

static void update_banks(void)
{
    Memory_screen = ram + ((port_7ffd & PAGING_SCREEN) ? SCREEN_PAGE_SHADOW : SCREEN_PAGE_NORMAL) * PAGE_SIZE;

    if (Model_current->has_gate_array && (port_1ffd & PAGING_SPECIAL))
    {
        const int* pages = SPECIAL_CONFIGURATIONS[(port_1ffd & PAGING_SPECIAL_MASK) >> 1];
        for (int bank = 0; bank < BANK_COUNT; bank++)
        {
            set_ram_bank(bank, pages[bank]);
        }
    }
    else if (is_scorpion())
    {
        set_scorpion_bank_0();
        set_ram_bank(1, PAGED_BANK_1_PAGE);
        set_ram_bank(2, PAGED_BANK_2_PAGE);
        set_ram_bank(3, (port_7ffd & PAGING_RAM_PAGE) | ((port_1ffd & SCORPION_RAM_PAGE_HIGH) >> 1));
    }
    else
    {
        Memory_active_rom_page = ((port_7ffd & PAGING_ROM) >> 4) | (Model_current->has_gate_array ? (port_1ffd & PAGING_ROM_HIGH) >> 1 : 0);
        set_rom_bank(Memory_active_rom_page);
        set_ram_bank(1, PAGED_BANK_1_PAGE);
        set_ram_bank(2, PAGED_BANK_2_PAGE);
        set_ram_bank(3, port_7ffd & PAGING_RAM_PAGE);
    }

    map_device();
    update_contended_banks();
}

static void init_ram(void)
{
    ram_count = Model_current->ram_pages_count * PAGE_SIZE;
    ram = malloc(ram_count);

    for (int addr = 0; addr < ram_count; addr++)
    {
        if (Model_current->id == MODEL_INVES_SPECTRUM_PLUS_ID)
        {
            // The border and the speaker only work because the even addresses start with 0xff
            ram[addr] = (addr & 1) ? 0x00 : 0xff;
        }
        else
        {
            ram[addr] = (uint8_t)(((Random_next() % 5) == 0) ? Random_next() & 0xff : ((addr % 8) < 4) ? 0x00 : 0xff);
        }
    }
}

// The ROM of the user can have other routines
static void check_tape_routines(void)
{
    size_t size;
    const uint8_t* original = File_get_resource(IDR_ROM_48K, ROM_RESOURCE_TYPE, &size);
    const uint8_t* basic_rom = rom + Model_current->basic_rom_page * PAGE_SIZE;

    const bool found = original != NULL && size == PAGE_SIZE;
    has_original_ld_bytes = found && memcmp(basic_rom + LD_BYTES_ADDRESS, original + LD_BYTES_ADDRESS, LD_BYTES_SIZE) == 0;
    has_original_sa_bytes = found && memcmp(basic_rom + SA_BYTES_ADDRESS, original + SA_BYTES_ADDRESS, SA_BYTES_SIZE) == 0;
}

static void init_rom(void)
{
    rom_count = Model_current->rom_pages_count * PAGE_SIZE;

    if (Settings_current.devices.beta_disk && !is_scorpion())
    {
        beta_disk_rom_page = Model_current->rom_pages_count;
        rom_count += PAGE_SIZE;
    }

    rom = malloc(rom_count);

    for (int i = 0; i < Model_current->rom_pages_count; i++)
    {
        if (Model_current->rom_pages[i] != NULL)
        {
            memcpy(rom + i * PAGE_SIZE, Model_current->rom_pages[i], PAGE_SIZE);
        }
        else
        {
            load_rom_page(i, Model_current->rom_resource_ids[i]);
        }
    }

    if (Settings_current.devices.beta_disk && !is_scorpion())
    {
        load_rom_page(beta_disk_rom_page, IDR_ROM_TRDOS);
    }

    check_tape_routines();
}

// The banks of the models without paging
static void set_default_banks(void)
{
    Memory_active_rom_page = Model_current->default_bank_pages[0];
    set_rom_bank(Memory_active_rom_page);

    for (int bank = 1; bank < BANK_COUNT; bank++)
    {
        const int page = Model_current->default_bank_pages[bank];
        if (page == MODEL_NO_PAGE)
        {
            set_empty_bank(bank);
        }
        else
        {
            set_ram_bank(bank, page);
        }
    }

    Memory_screen = ram + Model_current->active_screen_page * PAGE_SIZE;
    update_contended_banks();
}

static bool is_basic_rom_paged(void)
{
    return !Memory_beta_disk_rom_enabled && !Memory_device_paged && bank_ram_pages[0] == READ_ONLY_PAGE && Memory_active_rom_page == Model_current->basic_rom_page;
}

void Memory_init(void)
{
    memset(no_memory_page, 0xff, PAGE_SIZE);

    init_ram();
    init_rom();
    Memory_reset_paging();
}

void Memory_reset_paging(void)
{
    paging_enabled = Model_current->paging_enabled;
    port_7ffd = 0;
    port_1ffd = 0;
    Memory_beta_disk_rom_enabled = false;
    device_low_page = NULL;
    Memory_device_paged = false;

    if (paging_enabled)
    {
        update_banks();
    }
    else
    {
        set_default_banks();
    }
}

void Memory_clean_up(void)
{
    free(ram);
    free(rom);
}

bool Memory_is_paging_locked(void)
{
    return Model_current->paging_enabled && !paging_enabled;
}

// The banks point into the ROM buffer, so the new data is seen at once
bool Memory_set_rom_page(int page, const uint8_t* data, size_t size)
{
    if (page < 0 || page >= Model_current->rom_pages_count || size != PAGE_SIZE)
    {
        return false;
    }

    memcpy(rom + page * PAGE_SIZE, data, PAGE_SIZE);
    check_tape_routines();
    return true;
}

void Memory_set_paging_7ffd(uint8_t data)
{
    ULA_render_catch_up();

    if (!paging_enabled)
    {
        return;
    }

    port_7ffd = data;
    update_banks();

    if ((data & PAGING_LOCK) != 0)
    {
        paging_enabled = false;
    }
}

void Memory_set_paging_1ffd(uint8_t data)
{
    ULA_render_catch_up();

    // In the Scorpion the lock is only of the port 7ffd
    if (!paging_enabled && !is_scorpion())
    {
        return;
    }

    port_1ffd = data;
    update_banks();
}

uint8_t Memory_get_paging_7ffd(void)
{
    return port_7ffd;
}

uint8_t Memory_get_paging_1ffd(void)
{
    return port_1ffd;
}

Memory_Page Memory_get_page(int bank)
{
    if (bank == 0 && Memory_beta_disk_rom_enabled && !is_scorpion())
    {
        return (Memory_Page){ MEMORY_PAGE_BETA_DISK, 0 };
    }

    if (bank == 0 && Memory_device_paged)
    {
        return (Memory_Page){ MEMORY_PAGE_DEVICE, 0 };
    }

    if (bank_ram_pages[bank] != READ_ONLY_PAGE)
    {
        return (Memory_Page){ MEMORY_PAGE_RAM, bank_ram_pages[bank] };
    }

    return bank == 0 ? (Memory_Page){ MEMORY_PAGE_ROM, Memory_active_rom_page } : (Memory_Page){ MEMORY_PAGE_NONE, 0 };
}

const uint8_t* Memory_get_ram_page(int page)
{
    if (page < 0 || page >= Model_current->ram_pages_count)
    {
        return NULL;
    }

    return ram + page * PAGE_SIZE;
}

const uint8_t* Memory_get_rom_page(int page)
{
    return page >= 0 && page < Model_current->rom_pages_count ? rom + page * PAGE_SIZE : NULL;
}

const uint8_t* Memory_get_beta_disk_rom(void)
{
    const size_t size = (size_t)Model_current->rom_pages_count * PAGE_SIZE;
    return (size_t)rom_count > size ? rom + size : NULL;
}

void Memory_set_ram_page(int page, const uint8_t* data)
{
    if (page < 0 || page >= Model_current->ram_pages_count)
    {
        return;
    }

    ULA_render_catch_up();
    memcpy(ram + page * PAGE_SIZE, data, PAGE_SIZE);
}

void Memory_write_ram_page(int page, uint16_t offset, uint8_t data)
{
    if (page < 0 || page >= Model_current->ram_pages_count || offset >= PAGE_SIZE)
    {
        return;
    }

    ULA_render_catch_up();
    ram[page * PAGE_SIZE + offset] = data;
}

bool Memory_is_ram(uint16_t addr)
{
    return Memory_map.read[addr >> MEMORY_SLOT_SHIFT] == Memory_map.write[addr >> MEMORY_SLOT_SHIFT];
}

void Memory_set_beta_disk_rom(bool enable)
{
    Memory_beta_disk_rom_enabled = enable;
    if (is_scorpion())
    {
        set_scorpion_bank_0();
    }
    else
    {
        set_rom_bank(Memory_active_rom_page);
    }
    map_device();
}

void Memory_page_scorpion_button(void)
{
    // With its RAM at 0 too, until the monitor writes the port
    port_1ffd &= (uint8_t)~SCORPION_RAM_AT_0;
    Memory_set_beta_disk_rom(true);
}

void Memory_set_device_pages(uint8_t* low_page, uint8_t* high_page, bool is_high_page_writable)
{
    device_low_page = low_page;
    device_high_page = high_page;
    is_device_high_page_writable = is_high_page_writable;

    if (bank_ram_pages[0] == READ_ONLY_PAGE)
    {
        set_rom_bank(Memory_active_rom_page);
        map_device();
    }
}

uint8_t Memory_read_inves_ram(uint16_t addr)
{
    return addr < PAGE_SIZE ? ram[INVES_UNDER_ROM_PAGE * PAGE_SIZE + addr] : Memory_read(addr);
}

bool Memory_is_ld_bytes_paged(void)
{
    return has_original_ld_bytes && is_basic_rom_paged();
}

bool Memory_is_sa_bytes_paged(void)
{
    return has_original_sa_bytes && is_basic_rom_paged();
}
