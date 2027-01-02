#include "dac.h"

#include "audio.h"
#include "settings.h"
#include "models.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define PORT_MASK           0x00ff
#define PORT_COVOX          0x00fb // The one of the Pentagon
#define PORT_COVOX_SCORPION 0x00dd
#define PORT_SPECDRUM       0x00df
#define MAX_VALUE           255
#define SILENCE_VALUE       128

int16_t DAC_sample = 0;

void DAC_init(void)
{
    DAC_sample = 0;
}

bool DAC_is_port(uint16_t addr)
{
    switch (Settings_current.sound.dac)
    {
        case SETTINGS_DAC_COVOX:
            return (addr & PORT_MASK) == (Model_current->id == MODEL_SCORPION_256K_ID ? PORT_COVOX_SCORPION : PORT_COVOX);

        case SETTINGS_DAC_SPECDRUM:
            return (addr & PORT_MASK) == PORT_SPECDRUM;

        case SETTINGS_DAC_OFF:
        default:
            return false;
    }
}

void DAC_write(uint8_t data)
{
    DAC_sample = (int16_t)((data - SILENCE_VALUE) * DAC_MAX_AMPLITUDE / MAX_VALUE);
}
