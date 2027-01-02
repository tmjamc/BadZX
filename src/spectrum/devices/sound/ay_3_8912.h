#ifndef AY_3_8912_H
#define AY_3_8912_H

#include <stdint.h>
#include <stdbool.h>

#define AY_CHIP_COUNT       2
#define AY_CHANNEL_COUNT    3
#define AY_REGISTER_COUNT   16

// With Settings_current.sound.turbosound there are two chips (TurboSound), and the program chooses the one that the ports use. The samples are the sum of both

typedef struct
{
    int selected_register; // The whole value written to the select port, chip address included
    uint8_t registers[AY_REGISTER_COUNT];
    int16_t samples[AY_CHANNEL_COUNT];

    int tone_tick[AY_CHANNEL_COUNT];
    bool tone_high[AY_CHANNEL_COUNT];
    int tone_period[AY_CHANNEL_COUNT];

    int noise_tick;
    int noise_period;
    int noise_value;
    bool noise_toggle;

    int env_internal_tick;
    int env_tick;
    int env_period;
    bool env_first;
    bool env_rev;
    int env_counter;
} AY_Chip;

typedef struct
{
    AY_Chip chips[AY_CHIP_COUNT];
    int active_chip; // The one that the ports use
    bool second_chip_used; // Until a program chooses it, it isn't emulated
} AY_State;

// The last sample of each channel, without the volume of the settings
extern int16_t AY_channel_a_sample;
extern int16_t AY_channel_b_sample;
extern int16_t AY_channel_c_sample;

void AY_init(void);
void AY_tact(void); // Called every 16 T-states. It works every 32
void AY_select_register(int register_index); // What is written to the port 0xfffd: it can also choose the chip of a TurboSound
void AY_set_register_value(uint8_t value);
uint8_t AY_get_register_value(void); // Of the selected register, as the port gives it
void AY_get_state(AY_State* state);
void AY_set_state(const AY_State* state);
uint8_t AY_get_first_chip(uint8_t* values); // Its 16 registers, for the snapshots. Returns the selected one

#endif
