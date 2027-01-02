#include "divmmc.h"

#include <stdlib.h>
#include <string.h>
#include "sd_card.h"
#include "memory.h"
#include "settings.h"
#include "file.h"
#include "z80.h"
#include "ula.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define BANK_SIZE               MEMORY_SLOT_SIZE
#define BANK_COUNT              16

#define PORT_MASK               0x00ff
#define PORT_CONTROL            0x00e3
#define PORT_CARD_SELECT        0x00e7
#define PORT_CARD_DATA          0x00eb

#define CONTROL_BANK            0x0f // The interfaces with 512K use two more bits
#define CONTROL_MAPRAM          0x40
#define CONTROL_CONMEM          0x80
#define MAPRAM_BANK             3 // Takes the place of the ROM

#define CARD_SELECT_FIRST       0x01 // Active low. The second card is never there
#define NO_DATA                 0xff

#define TRAP_RESET              0x0000
#define TRAP_RST_8              0x0008
#define TRAP_INTERRUPT          0x0038
#define TRAP_NMI                0x0066
#define TRAP_TAPE_SAVE          0x04c6
#define TRAP_TAPE_LOAD          0x0562
#define TRAP_TR_DOS_HIGH_BYTE   0x3d
#define OFF_AREA_MASK           0xfff8
#define OFF_AREA                0x1ff8

#define NMI_FRAMES              2 // What the button waits for the routine of the interrupt to end

typedef enum
{
    START_NONE,    // Its RAM is empty: a snapshot came before its ROM had the control
    START_RUNNING, // From the address 0 to the first interrupt: esxDOS turns them off, and it also uses the ROM of the Spectrum meanwhile
    START_DONE
} Start;

struct DivMMC_State
{
    Start start;
    uint8_t control;
    bool automapped;
    bool card_selected;
    uint8_t received;
    SD_CardState card;
    uint8_t ram[BANK_COUNT * BANK_SIZE];
};

bool DivMMC_connected = false;
DivMMC_Result DivMMC_load_result = DIVMMC_OK;

static uint8_t rom[DIVMMC_ROM_SIZE];
static bool has_rom = false;

static DivMMC_State current;
static bool nmi_pressed = false;
static int nmi_frame;

static uint8_t* get_bank(int bank)
{
    return current.ram + bank * BANK_SIZE;
}

static bool is_paged(void)
{
    return current.automapped || (current.control & CONTROL_CONMEM) != 0;
}

static void update_memory(void)
{
    if (!is_paged())
    {
        Memory_set_device_pages(NULL, NULL, false);
        return;
    }

    const int bank = current.control & CONTROL_BANK;
    const bool uses_mapram = (current.control & (CONTROL_MAPRAM | CONTROL_CONMEM)) == CONTROL_MAPRAM;
    Memory_set_device_pages(uses_mapram ? get_bank(MAPRAM_BANK) : rom, get_bank(bank), !uses_mapram || bank != MAPRAM_BANK);
}

static DivMMC_Result load_rom(void)
{
    uint8_t* buffer;
    size_t length;
    const File_ReadResult result = File_read(Settings_current.devices.divmmc_rom_path, DIVMMC_ROM_SIZE, &buffer, &length);
    if (result != FILE_READ_OK)
    {
        return result == FILE_READ_ERR_TOO_BIG || result == FILE_READ_ERR_EMPTY ? DIVMMC_ERR_ROM_SIZE : DIVMMC_ERR_ROM_READ;
    }

    if (length == DIVMMC_ROM_SIZE)
    {
        memcpy(rom, buffer, DIVMMC_ROM_SIZE);
        has_rom = true;
    }

    free(buffer);
    return has_rom ? DIVMMC_OK : DIVMMC_ERR_ROM_SIZE;
}

static uint8_t transfer(uint8_t data)
{
    return current.card_selected ? SD_card_transfer(data) : NO_DATA;
}

static void set_automapped(bool automapped)
{
    // Its routines need what the start left in its RAM, and a real one always starts with the Spectrum
    if (current.start == START_NONE)
    {
        return;
    }

    if (current.automapped != automapped)
    {
        current.automapped = automapped;
        update_memory();
    }
}

DivMMC_Result DivMMC_load(void)
{
    DivMMC_clean_up();
    DivMMC_load_result = DIVMMC_OK;

    if (Settings_current.devices.divmmc)
    {
        const char* card_path = Settings_current.devices.divmmc_card_path;
        DivMMC_load_result = load_rom();
        if (DivMMC_load_result == DIVMMC_OK && card_path[0] != '\0' && !SD_card_insert(card_path, Settings_current.devices.divmmc_card_read_only))
        {
            DivMMC_load_result = DIVMMC_ERR_CARD;
        }
    }

    return DivMMC_load_result;
}

void DivMMC_clean_up(void)
{
    SD_card_eject();
    has_rom = false;
}

void DivMMC_reset(void)
{
    memset(&current, 0, sizeof(current));
    current.received = NO_DATA;
    SD_card_reset();
    DivMMC_machine_replaced();
}

void DivMMC_machine_replaced(void)
{
    DivMMC_connected = DivMMC_is_for_model(Model_current);
    nmi_pressed = false;
    current.automapped = false;
    current.control &= ~CONTROL_CONMEM;
    if (current.start == START_RUNNING)
    {
        current.start = START_NONE;
    }

    update_memory();
}

bool DivMMC_is_for_model(const Model_Info* model)
{
    return Settings_current.devices.divmmc && has_rom && !model->beta_disk;
}

bool DivMMC_is_port(uint16_t port)
{
    switch (port & PORT_MASK)
    {
        case PORT_CONTROL:
        case PORT_CARD_SELECT:
        case PORT_CARD_DATA:
            return true;
    }

    return false;
}

uint8_t DivMMC_io_read(uint16_t port)
{
    if ((port & PORT_MASK) != PORT_CARD_DATA)
    {
        return NO_DATA;
    }

    // The CPU gets the byte of the last transfer, and starts the next one
    const uint8_t data = current.received;
    current.received = transfer(NO_DATA);
    return data;
}

void DivMMC_io_write(uint16_t port, uint8_t data)
{
    switch (port & PORT_MASK)
    {
        case PORT_CONTROL:
            // MAPRAM can't be turned off
            current.control = data | (current.control & CONTROL_MAPRAM);
            update_memory();
            break;

        case PORT_CARD_SELECT:
            current.card_selected = !(data & CARD_SELECT_FIRST);
            if (!current.card_selected)
            {
                SD_card_deselect();
            }
            break;

        case PORT_CARD_DATA:
            current.received = transfer(data);
            break;
    }
}

bool DivMMC_before_fetch(uint16_t pc)
{
    if (nmi_pressed)
    {
        // Not while it's already paged: a second one would enter its routine again
        if (ULA_current_frame - nmi_frame >= NMI_FRAMES)
        {
            nmi_pressed = false;
        }
        else if (!is_paged() && DivMMC_has_started() && Z80_request_nmi())
        {
            nmi_pressed = false;
            return false;
        }
    }

    if ((pc >> 8) == TRAP_TR_DOS_HIGH_BYTE)
    {
        set_automapped(true);
    }

    return true;
}

// The entry points work with any ROM of the Spectrum. The instruction there is the one of that ROM, and the next one is already of the DivMMC
void DivMMC_after_fetch(uint16_t pc)
{
    switch (pc)
    {
        case TRAP_RESET:
            if (current.start == START_NONE)
            {
                current.start = START_RUNNING;
            }

            set_automapped(true);
            return;

        case TRAP_INTERRUPT:
            if (current.start == START_RUNNING)
            {
                current.start = START_DONE;
            }

            set_automapped(true);
            return;

        case TRAP_RST_8:
        case TRAP_NMI:
        case TRAP_TAPE_SAVE:
        case TRAP_TAPE_LOAD:
            set_automapped(true);
            return;
    }

    if ((pc & OFF_AREA_MASK) == OFF_AREA)
    {
        set_automapped(false);
    }
}

bool DivMMC_has_started(void)
{
    return current.start != START_NONE;
}

void DivMMC_press_nmi_button(void)
{
    nmi_pressed = DivMMC_connected;
    nmi_frame = ULA_current_frame;
}

bool DivMMC_is_nmi_waiting(void)
{
    return nmi_pressed;
}

DivMMC_State* DivMMC_get_state(void)
{
    DivMMC_State* state = DivMMC_connected ? malloc(sizeof(DivMMC_State)) : NULL;
    if (state != NULL)
    {
        *state = current;
        SD_card_get_state(&state->card);
    }

    return state;
}

void DivMMC_set_state(const DivMMC_State* state)
{
    DivMMC_machine_replaced();

    if (state != NULL && DivMMC_connected)
    {
        current = *state;
        SD_card_set_state(&state->card);
        update_memory();
    }
}
