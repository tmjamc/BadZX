#include "io.h"

#include "ula.h"
#include "models.h"
#include "ay_3_8912.h"
#include "dac.h"
#include "memory.h"
#include "beeper.h"
#include "settings.h"
#include "wd_1793.h"
#include "u_pd_765_a.h"
#include "game_controller.h"
#include "kempston_mouse.h"
#include "divmmc.h"
#include "zx_printer.h"
#include "rzx.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define ULA_PORT_MASK               0x0001
#define PAGING_PORT_MASK            0x8002
#define PLUS2A_PORT_7FFD_MASK       0xc002
#define PLUS2A_PORT_7FFD            0x4000
#define PLUS2A_PORT_1FFD_MASK       0xf002
#define PLUS2A_PORT_1FFD            0x1000
#define SCORPION_PORT_MASK          0xc023 // The two paging ports (MAME)
#define SCORPION_PORT_7FFD          0x4021
#define SCORPION_PORT_1FFD          0x0021
#define SCORPION_BUS_PORT_MASK      0x0023 // Its port ff (MAME)
#define SCORPION_BUS_PORT           0x0023
#define SCORPION_JOYSTICK_PORT_MASK 0x00a3 // Its port 1f (MAME)
#define SCORPION_JOYSTICK_PORT      0x0003
#define SCORPION_AY_PORT_BIT        0x0020 // Its AY doesn't answer without it, which leaves the port dd to the Covox (MAME)
#define GATE_ARRAY_BUS_PORT_MASK    0xf003
#define GATE_ARRAY_BUS_PORT         0x0001
#define AY_PORT_MASK                0xc007
#define AY_PORT_SELECT              0xc005
#define AY_PORT_WRITE               0x8005
#define BETA_DISK_PORT_MASK         0x00ff
#define BETA_DISK_PORT_STATUS       0x001f
#define BETA_DISK_PORT_TRACK        0x003f
#define BETA_DISK_PORT_SECTOR       0x005f
#define BETA_DISK_PORT_DATA         0x007f
#define BETA_DISK_PORT_SYSTEM       0x00ff
#define PLUS3_DOS_PORT_MASK         0xf002
#define PLUS3_DOS_PORT_STATUS       0x3000
#define PLUS3_DOS_PORT_DATA         0x2000
#define PLUS3_DOS_PORT_MOTOR        0x1000
#define KEMPSTON_PORT_MASK          0x0020
#define KEMPSTON_PORT               0x0000
#define FULLER_PORT_MASK            0x00ff
#define FULLER_PORT                 0x007f

static inline bool is_beta_disk_port(uint16_t addr)
{
    switch (addr & BETA_DISK_PORT_MASK)
    {
        case BETA_DISK_PORT_STATUS:
        case BETA_DISK_PORT_TRACK:
        case BETA_DISK_PORT_SECTOR:
        case BETA_DISK_PORT_DATA:
        case BETA_DISK_PORT_SYSTEM:
            return true;
    }

    return false;
}

// A joystick interface is only connected when a joystick uses it. Without it, its port returns the floating bus, which Butler's 48K Timing
// Tests (36 and 37) read into B and use as the high byte of the next ports
static inline bool has_joystick_interface(Joystick_Type type)
{
    return Settings_current.devices.joysticks[0].type == type || Settings_current.devices.joysticks[1].type == type;
}

static inline bool is_ay_port(uint16_t addr, uint16_t port)
{
    return Settings_current.devices.ay_3_8912 && (addr & AY_PORT_MASK) == port
        && (Model_current->id != MODEL_SCORPION_256K_ID || (addr & SCORPION_AY_PORT_BIT));
}

static inline bool is_plus3_dos_disk_port(uint16_t addr)
{
    switch (addr & PLUS3_DOS_PORT_MASK)
    {
        case PLUS3_DOS_PORT_STATUS:
        case PLUS3_DOS_PORT_DATA:
        case PLUS3_DOS_PORT_MOTOR:
            return true;
    }

    return false;
}

static uint8_t device_io_read(uint16_t addr)
{
    if (!(addr & ULA_PORT_MASK))
    {
        return ULA_io_read(addr);
    }

    if (is_ay_port(addr, AY_PORT_SELECT))
    {
        return AY_get_register_value();
    }

    if (DivMMC_connected && !Rzx_playing && DivMMC_is_port(addr))
    {
        return DivMMC_io_read(addr);
    }

    if (ZX_printer_is_port(addr))
    {
        return ZX_printer_io_read();
    }

    // Before the Kempston joystick, which also answers in these ports
    if (Settings_current.devices.kempston_mouse && Kempston_mouse_is_port(addr))
    {
        return Kempston_mouse_read(addr);
    }

    if ((addr & KEMPSTON_PORT_MASK) == KEMPSTON_PORT && !Memory_beta_disk_rom_enabled && has_joystick_interface(JOYSTICK_TYPE_KEMPSTON))
    {
        return Joystick_kempston_data;
    }

    if ((addr & FULLER_PORT_MASK) == FULLER_PORT && !Memory_beta_disk_rom_enabled && has_joystick_interface(JOYSTICK_TYPE_FULLER))
    {
        return Joystick_fuller_data;
    }

    // The Scorpion has the port of the Kempston joystick on its board: without a joystick, nothing is pressed
    if (Model_current->id == MODEL_SCORPION_256K_ID && (addr & SCORPION_JOYSTICK_PORT_MASK) == SCORPION_JOYSTICK_PORT && !Memory_beta_disk_rom_enabled)
    {
        return 0;
    }

    if (Memory_beta_disk_rom_enabled && is_beta_disk_port(addr))
    {
        return WD_io_read(addr);
    }

    if (Model_current->id == MODEL_ZX_SPECTRUM_128K_PLUS3_ID && is_plus3_dos_disk_port(addr))
    {
        return UPD_io_read(addr);
    }

    if (Settings_current.display.ulaplus && addr == ULAPLUS_PORT_DATA)
    {
        return ULA_ulaplus_data_read();
    }

    if (!Settings_current.quirks.floating_bus)
    {
        return 0xff;
    }

    // The +2A and +3 only show their bus on the ports 0000xxxxxxxxxx01, and only until the paging is locked (Float+3, Hikaru's test)
    if (Model_current->has_gate_array)
    {
        return ((addr & GATE_ARRAY_BUS_PORT_MASK) == GATE_ARRAY_BUS_PORT && !Memory_is_paging_locked()) ? ULA_read_gate_array_bus() : 0xff;
    }

    // The Scorpion only shows its bus on the port ff, and not while TR-DOS is paged
    if (Model_current->id == MODEL_SCORPION_256K_ID && ((addr & SCORPION_BUS_PORT_MASK) != SCORPION_BUS_PORT || Memory_beta_disk_rom_enabled))
    {
        return 0xff;
    }

    return ULA_read_bus();
}

static void device_io_write(uint16_t addr, uint8_t data)
{
    if (Model_current->id == MODEL_ZX_SPECTRUM_128K_PLUS3_ID && is_plus3_dos_disk_port(addr))
    {
        UPD_io_write(addr, data);
    }

    if (Model_current->has_gate_array)
    {
        if ((addr & PLUS2A_PORT_7FFD_MASK) == PLUS2A_PORT_7FFD)
        {
            Memory_set_paging_7ffd(data);
            return;
        }
        if ((addr & PLUS2A_PORT_1FFD_MASK) == PLUS2A_PORT_1FFD)
        {
            Memory_set_paging_1ffd(data);
            return;
        }
    }
    else if (Model_current->id == MODEL_SCORPION_256K_ID)
    {
        if ((addr & SCORPION_PORT_MASK) == SCORPION_PORT_7FFD)
        {
            Memory_set_paging_7ffd(data);
            return;
        }
        if ((addr & SCORPION_PORT_MASK) == SCORPION_PORT_1FFD)
        {
            Memory_set_paging_1ffd(data);
            return;
        }
    }
    else if (Model_current->paging_enabled && !(addr & PAGING_PORT_MASK))
    {
        Memory_set_paging_7ffd(data);
        return;
    }

    if (!(addr & ULA_PORT_MASK))
    {
        Beeper_update_port();
        if (Model_current->id == MODEL_INVES_SPECTRUM_PLUS_ID)
        {
            ULA_port_write(data & Memory_read_inves_ram(addr));
            if (Settings_current.quirks.inves_border_snow)
            {
                ULA_border_snow_tact = ULA_tacts;
                ULA_border_snow_data = data;
            }
        }
        else
        {
            ULA_port_write(data);
        }
        return;
    }

    if (is_ay_port(addr, AY_PORT_SELECT))
    {
        AY_select_register(data);
        return;
    }
    if (is_ay_port(addr, AY_PORT_WRITE))
    {
        AY_set_register_value(data);
        return;
    }

    if (Memory_beta_disk_rom_enabled && is_beta_disk_port(addr))
    {
        WD_io_write(addr, data);
        return;
    }

    if (DivMMC_connected && !Rzx_playing && DivMMC_is_port(addr))
    {
        DivMMC_io_write(addr, data);
        return;
    }

    // Before the Covox, which has the same port
    if (ZX_printer_is_port(addr))
    {
        ZX_printer_io_write(data);
        return;
    }

    if (DAC_is_port(addr))
    {
        DAC_write(data);
        return;
    }

    if (Settings_current.display.ulaplus && addr == ULAPLUS_PORT_REGISTER)
    {
        ULA_ulaplus_register_write(data);
        return;
    }

    if (Settings_current.display.ulaplus && addr == ULAPLUS_PORT_DATA)
    {
        ULA_ulaplus_data_write(data);
        return;
    }
}

uint8_t IO_read(uint16_t addr)
{
    ULA_io_pre_tacts(addr);
    ULA_io_post_tacts(addr);

    // During RZX playback the INs return the recorded bytes
    uint8_t data;
    if (!Rzx_playing || !Rzx_playback_in(&data))
    {
        data = device_io_read(addr);
    }

    if (Rzx_recording)
    {
        Rzx_record_in(data);
    }

    // The paging latch of the 128K and +2 doesn't look at RD or WR, so a read from its port also stores the byte on the data bus
    // (FloatFFD, photo of a real 128K: IN A,(0xfd) with A = 0x7f reads 0xff from the floating bus and pages bank 7)
    if ((Model_current->id == MODEL_ZX_SPECTRUM_128K_ID || Model_current->id == MODEL_ZX_SPECTRUM_128K_PLUS2_ID) && !(addr & PAGING_PORT_MASK))
    {
        Memory_set_paging_7ffd(data);
    }

    ULA_tact();

    return data;
}

void IO_write(uint16_t addr, uint8_t data)
{
    ULA_io_pre_tacts(addr);
    ULA_io_write_wait(addr);

    device_io_write(addr, data);

    ULA_io_post_tacts(addr);
    ULA_tact();
}
