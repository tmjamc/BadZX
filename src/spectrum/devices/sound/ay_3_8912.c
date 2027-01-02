#include "ay_3_8912.h"

#include <stdbool.h>
#include <string.h>
#include "audio.h"
#include "ula.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define STEP_TACT_MASK      0x1f
#define LEVEL_COUNT         16

#define MIXER_TONE_A_OFF    0x01
#define MIXER_NOISE_A_OFF   0x08
#define LEVEL_MASK          0x0f
#define LEVEL_ENVELOPE      0x10
#define NOISE_PERIOD_MASK   0x1f
#define COARSE_PERIOD_MASK  0x0f

#define ENV_CONT            8
#define ENV_ATTACK          4
#define ENV_ALT             2
#define ENV_HOLD            1

#define ENV_STEPS           16

#define NOISE_FEEDBACK      0x24000

// The 4 high bits of the register number are the address of the chip, which must be 0: with others it doesn't answer
#define CHIP_ADDRESS_MASK   0xf0
#define NO_CHIP_DATA        0xff

// Written to the select port of a TurboSound
#define SELECT_FIRST_CHIP   0xff
#define SELECT_SECOND_CHIP  0xfe

// Registers of the chip, in the order of their numbers
enum
{
    REG_TONE_A_FINE = 0,
    REG_TONE_A_COARSE,
    REG_TONE_B_FINE,
    REG_TONE_B_COARSE,
    REG_TONE_C_FINE,
    REG_TONE_C_COARSE,
    REG_NOISE_PERIOD,
    REG_MIXER,
    REG_LEVEL_A,
    REG_LEVEL_B,
    REG_LEVEL_C,
    REG_ENVELOPE_FINE,
    REG_ENVELOPE_COARSE,
    REG_ENVELOPE_SHAPE,
    REG_PORT_A,
    REG_PORT_B
};

int16_t AY_channel_a_sample;
int16_t AY_channel_b_sample;
int16_t AY_channel_c_sample;

// Bits that each register keeps: the AY-3-8912 reads the unused ones as 0 (the YM2149 keeps all 8)
static const uint8_t REGISTER_MASKS[AY_REGISTER_COUNT] =
{
    0xff, 0x0f, 0xff, 0x0f, 0xff, 0x0f, 0x1f, 0xff,
    0x1f, 0x1f, 0x1f, 0xff, 0xff, 0x0f, 0xff, 0xff
};

static const int LEVELS[LEVEL_COUNT] =
{
    0x0000, 0x0385, 0x053d, 0x0770,
    0x0ad7, 0x0fd5, 0x15b0, 0x230c,
    0x2b4c, 0x43c1, 0x5a4b, 0x732f,
    0x9204, 0xaff1, 0xd921, 0xffff
};

static AY_Chip chips[AY_CHIP_COUNT];
static AY_Chip* active_chip = &chips[0]; // The one that the ports use
static bool second_chip_used = false;

static int tone_levels[LEVEL_COUNT];

static void do_tone(AY_Chip* chip, int tone_volume, int channel)
{
    chip->samples[channel] = 0;

    chip->tone_tick[channel] += 2;

    if (chip->tone_tick[channel] >= chip->tone_period[channel])
    {
        chip->tone_tick[channel] -= chip->tone_period[channel];
        chip->tone_high[channel] = !chip->tone_high[channel];
    }

    if (tone_volume && chip->tone_high[channel])
    {
        chip->samples[channel] = (int16_t)tone_volume;
    }
}

static void step_envelope(AY_Chip* chip)
{
    const int env_shape = chip->registers[REG_ENVELOPE_SHAPE];

    if (++chip->env_tick < chip->env_period)
    {
        return;
    }

    chip->env_tick -= chip->env_period;

    if (chip->env_first || ((env_shape & ENV_CONT) && !(env_shape & ENV_HOLD)))
    {
        if (chip->env_rev)
        {
            chip->env_counter -= (env_shape & ENV_ATTACK) ? 1 : -1;
        }
        else
        {
            chip->env_counter += (env_shape & ENV_ATTACK) ? 1 : -1;
        }

        if (chip->env_counter < 0)
        {
            chip->env_counter = 0;
        }
        if (chip->env_counter > ENV_STEPS - 1)
        {
            chip->env_counter = ENV_STEPS - 1;
        }
    }

    if (++chip->env_internal_tick >= ENV_STEPS)
    {
        chip->env_internal_tick -= ENV_STEPS;

        if (!(env_shape & ENV_CONT))
        {
            chip->env_counter = 0;
        }
        else if (env_shape & ENV_HOLD)
        {
            if (chip->env_first && (env_shape & ENV_ALT))
            {
                chip->env_counter = (chip->env_counter ? 0 : ENV_STEPS - 1);
            }
        }
        else if (env_shape & ENV_ALT)
        {
            chip->env_rev = !chip->env_rev;
        }
        else
        {
            chip->env_counter = (env_shape & ENV_ATTACK) ? 0 : ENV_STEPS - 1;
        }

        chip->env_first = false;
    }
}

static void mix_channel(AY_Chip* chip, int channel)
{
    const uint8_t mixer = chip->registers[REG_MIXER];

    if ((mixer & (MIXER_TONE_A_OFF << channel)) == 0)
    {
        do_tone(chip, chip->samples[channel], channel);
    }
    if ((mixer & (MIXER_NOISE_A_OFF << channel)) == 0 && chip->noise_toggle)
    {
        chip->samples[channel] = 0;
    }
}

static void step_noise(AY_Chip* chip)
{
    if (++chip->noise_tick < chip->noise_period)
    {
        return;
    }

    chip->noise_tick -= chip->noise_period;

    if ((chip->noise_value & 1) ^ ((chip->noise_value & 2) ? 1 : 0))
    {
        chip->noise_toggle = !chip->noise_toggle;
    }

    if (chip->noise_value & 1)
    {
        chip->noise_value ^= NOISE_FEEDBACK;
    }

    chip->noise_value >>= 1;
}

static void set_register(AY_Chip* chip, uint8_t value)
{
    const int selected_register = chip->selected_register;
    if (selected_register & CHIP_ADDRESS_MASK)
    {
        return;
    }

    chip->registers[selected_register] = value & REGISTER_MASKS[selected_register];

    switch (selected_register)
    {
        case REG_TONE_A_FINE:
        case REG_TONE_A_COARSE:
        case REG_TONE_B_FINE:
        case REG_TONE_B_COARSE:
        case REG_TONE_C_FINE:
        case REG_TONE_C_COARSE:
        {
            const int r = selected_register >> 1;
            chip->tone_period[r] = (chip->registers[selected_register & ~1] | (chip->registers[selected_register | 1] & COARSE_PERIOD_MASK) << 8);
            if (!chip->tone_period[r])
            {
                chip->tone_period[r]++;
            }
            const int tone_max = chip->tone_period[r] << 1;
            if (tone_max && chip->tone_tick[r] >= tone_max)
            {
                chip->tone_tick[r] %= tone_max;
            }
            break;
        }

        case REG_NOISE_PERIOD:
            chip->noise_tick = 0;
            chip->noise_period = chip->registers[REG_NOISE_PERIOD] & NOISE_PERIOD_MASK;
            if (chip->noise_period == 0)
            {
                chip->noise_period = 1;
            }
            break;

        case REG_ENVELOPE_FINE:
        case REG_ENVELOPE_COARSE:
        {
            const int period = chip->registers[REG_ENVELOPE_FINE] | (chip->registers[REG_ENVELOPE_COARSE] << 8);
            chip->env_period = period ? period : 1;
            chip->env_tick %= chip->env_period;
            break;
        }

        case REG_ENVELOPE_SHAPE:
            chip->env_internal_tick = chip->env_tick = 0;
            chip->env_first = true;
            chip->env_rev = false;
            chip->env_counter = (chip->registers[REG_ENVELOPE_SHAPE] & ENV_ATTACK) ? 0 : ENV_STEPS - 1;
            break;
    }
}

static void init_chip(AY_Chip* chip)
{
    *chip = (AY_Chip){ .noise_value = 1 };

    for (int i = 0; i < AY_CHANNEL_COUNT; i++)
    {
        chip->tone_period[i] = 1;
    }

    for (int i = 0; i < AY_REGISTER_COUNT; i++)
    {
        chip->selected_register = i;
        set_register(chip, 0);
    }
}

static void step_chip(AY_Chip* chip)
{
    const int envelope_level = tone_levels[chip->env_counter];

    for (int i = 0; i < AY_CHANNEL_COUNT; i++)
    {
        const uint8_t channel_level = chip->registers[REG_LEVEL_A + i];
        chip->samples[i] = (int16_t)((channel_level & LEVEL_ENVELOPE) ? envelope_level : tone_levels[channel_level & LEVEL_MASK]);
    }

    step_envelope(chip);

    for (int i = 0; i < AY_CHANNEL_COUNT; i++)
    {
        mix_channel(chip, i);
    }

    step_noise(chip);
}

void AY_init(void)
{
    for (int i = 0; i < LEVEL_COUNT; i++)
    {
        tone_levels[i] = (LEVELS[i] * AY_MAX_AMPLITUDE - 0x8000) / 0xffff;
    }

    for (int i = 0; i < AY_CHIP_COUNT; i++)
    {
        init_chip(&chips[i]);
    }

    active_chip = &chips[0];
    second_chip_used = false;

    AY_channel_a_sample = 0;
    AY_channel_b_sample = 0;
    AY_channel_c_sample = 0;
}

void AY_tact(void)
{
    if (ULA_tacts & STEP_TACT_MASK)
    {
        return;
    }

    step_chip(&chips[0]);

    AY_channel_a_sample = chips[0].samples[0];
    AY_channel_b_sample = chips[0].samples[1];
    AY_channel_c_sample = chips[0].samples[2];

    if (!second_chip_used)
    {
        return;
    }

    // TurboSound was turned off
    if (!Settings_current.sound.turbosound)
    {
        init_chip(&chips[1]);
        active_chip = &chips[0];
        second_chip_used = false;
        return;
    }

    step_chip(&chips[1]);

    AY_channel_a_sample += chips[1].samples[0];
    AY_channel_b_sample += chips[1].samples[1];
    AY_channel_c_sample += chips[1].samples[2];
}

void AY_select_register(int register_index)
{
    if (Settings_current.sound.turbosound)
    {
        if (register_index == SELECT_FIRST_CHIP)
        {
            active_chip = &chips[0];
            return;
        }
        if (register_index == SELECT_SECOND_CHIP)
        {
            active_chip = &chips[1];
            second_chip_used = true;
            return;
        }
    }

    active_chip->selected_register = register_index & 0xff;
}

void AY_set_register_value(uint8_t value)
{
    set_register(active_chip, value);
}

uint8_t AY_get_register_value(void)
{
    if (active_chip->selected_register & CHIP_ADDRESS_MASK)
    {
        return NO_CHIP_DATA;
    }

    return active_chip->registers[active_chip->selected_register];
}

uint8_t AY_get_first_chip(uint8_t* values)
{
    memcpy(values, chips[0].registers, AY_REGISTER_COUNT);
    return (uint8_t)chips[0].selected_register;
}

void AY_get_state(AY_State* state)
{
    memcpy(state->chips, chips, sizeof(chips));
    state->active_chip = (int)(active_chip - chips);
    state->second_chip_used = second_chip_used;
}

void AY_set_state(const AY_State* state)
{
    memcpy(chips, state->chips, sizeof(chips));
    active_chip = &chips[state->active_chip];
    second_chip_used = state->second_chip_used;

    // They last 32 T-states, so the next one to be heard can still be this one
    AY_channel_a_sample = chips[0].samples[0];
    AY_channel_b_sample = chips[0].samples[1];
    AY_channel_c_sample = chips[0].samples[2];
    if (second_chip_used)
    {
        AY_channel_a_sample += chips[1].samples[0];
        AY_channel_b_sample += chips[1].samples[1];
        AY_channel_c_sample += chips[1].samples[2];
    }
}
