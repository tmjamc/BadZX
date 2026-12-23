#include "ay_3_8912.h"

#include <stdbool.h>
#include "audio.h"
#include "ula.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define STEP_TACT_MASK      0x1f
#define CHANNEL_COUNT       3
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
    REG_PORT_B,
    REGISTER_COUNT
};

// Bits that each register keeps: the AY-3-8912 reads the unused ones as 0 (the YM2149 keeps all 8)
static const uint8_t REGISTER_MASKS[REGISTER_COUNT] =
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

int16_t AY_channel_a_sample;
int16_t AY_channel_b_sample;
int16_t AY_channel_c_sample;

static int selected_register = 0;     // The whole value written to the select port, chip address included
static uint8_t registers[REGISTER_COUNT];

static int tone_levels[LEVEL_COUNT];
static int tone_tick[CHANNEL_COUNT];
static bool tone_high[CHANNEL_COUNT];
static int tone_period[CHANNEL_COUNT];
static int tone_level[CHANNEL_COUNT];

static int noise_tick;
static int noise_period;
static int noise_value = 1;
static bool noise_toggle = false;

static int env_internal_tick;
static int env_tick;
static int env_period;
static bool env_first = true;
static bool env_rev = false;
static int env_counter = ENV_STEPS - 1;
static int env_shape;

static int level;
static int mixer;

static void do_tone(int tone_volume, int16_t* sample, int channel)
{
    *sample = 0;

    tone_tick[channel] += 2;

    if (tone_tick[channel] >= tone_period[channel])
    {
        tone_tick[channel] -= tone_period[channel];
        tone_high[channel] = !tone_high[channel];
    }

    if (tone_volume && tone_high[channel])
    {
        *sample = (int16_t)tone_volume;
    }
}

static void step_envelope(void)
{
    if (++env_tick < env_period)
    {
        return;
    }

    env_tick -= env_period;

    if (env_first || ((env_shape & ENV_CONT) && !(env_shape & ENV_HOLD)))
    {
        if (env_rev)
        {
            env_counter -= (env_shape & ENV_ATTACK) ? 1 : -1;
        }
        else
        {
            env_counter += (env_shape & ENV_ATTACK) ? 1 : -1;
        }

        if (env_counter < 0)
        {
            env_counter = 0;
        }
        if (env_counter > ENV_STEPS - 1)
        {
            env_counter = ENV_STEPS - 1;
        }
    }

    if (++env_internal_tick >= ENV_STEPS)
    {
        env_internal_tick -= ENV_STEPS;

        if (!(env_shape & ENV_CONT))
        {
            env_counter = 0;
        }
        else if (env_shape & ENV_HOLD)
        {
            if (env_first && (env_shape & ENV_ALT))
            {
                env_counter = (env_counter ? 0 : ENV_STEPS - 1);
            }
        }
        else if (env_shape & ENV_ALT)
        {
            env_rev = !env_rev;
        }
        else
        {
            env_counter = (env_shape & ENV_ATTACK) ? 0 : ENV_STEPS - 1;
        }

        env_first = false;
    }
}

static void mix_channel(int channel, int16_t* sample)
{
    if ((mixer & (MIXER_TONE_A_OFF << channel)) == 0)
    {
        level = *sample;
        do_tone(level, sample, channel);
    }
    if ((mixer & (MIXER_NOISE_A_OFF << channel)) == 0 && noise_toggle)
    {
        *sample = 0;
    }
}

static void step_noise(void)
{
    if (++noise_tick < noise_period)
    {
        return;
    }

    noise_tick -= noise_period;

    if ((noise_value & 1) ^ ((noise_value & 2) ? 1 : 0))
    {
        noise_toggle = !noise_toggle;
    }

    if (noise_value & 1)
    {
        noise_value ^= NOISE_FEEDBACK;
    }

    noise_value >>= 1;
}

void AY_init(void)
{
    for (int i = 0; i < LEVEL_COUNT; i++)
    {
        tone_levels[i] = (LEVELS[i] * AY_MAX_AMPLITUDE - 0x8000) / 0xffff;
    }

    AY_channel_a_sample = 0;
    AY_channel_b_sample = 0;
    AY_channel_c_sample = 0;
    level = 0;
    mixer = 0;
    env_shape = 0;
    noise_value = 1;
    noise_toggle = false;

    noise_tick = 0;
    noise_period = 0;
    env_internal_tick = 0;
    env_tick = 0;
    env_period = 0;

    for (int i = 0; i < CHANNEL_COUNT; i++)
    {
        tone_level[i] = 0;
        tone_tick[i] = 0;
        tone_high[i] = false;
        tone_period[i] = 1;
    }

    for (int i = 0; i < REGISTER_COUNT; i++)
    {
        AY_select_register(i);
        AY_set_register_value(0);
    }
}

void AY_tact(void)
{
    if (ULA_tacts & STEP_TACT_MASK)
    {
        return;
    }

    env_shape = registers[REG_ENVELOPE_SHAPE];
    level = tone_levels[env_counter];

    for (int i = 0; i < CHANNEL_COUNT; i++)
    {
        const uint8_t channel_level = registers[REG_LEVEL_A + i];
        tone_level[i] = (channel_level & LEVEL_ENVELOPE) ? level : tone_levels[channel_level & LEVEL_MASK];
    }

    step_envelope();

    AY_channel_a_sample = (int16_t)tone_level[0];
    AY_channel_b_sample = (int16_t)tone_level[1];
    AY_channel_c_sample = (int16_t)tone_level[2];
    mixer = registers[REG_MIXER];

    mix_channel(0, &AY_channel_a_sample);
    mix_channel(1, &AY_channel_b_sample);
    mix_channel(2, &AY_channel_c_sample);

    step_noise();
}

void AY_select_register(int register_index)
{
    selected_register = register_index & 0xff;
}

void AY_set_register_value(uint8_t value)
{
    if (selected_register & CHIP_ADDRESS_MASK)
    {
        return;
    }

    registers[selected_register] = value & REGISTER_MASKS[selected_register];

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
            tone_period[r] = (registers[selected_register & ~1] | (registers[selected_register | 1] & COARSE_PERIOD_MASK) << 8);
            if (!tone_period[r])
            {
                tone_period[r]++;
            }
            const int tone_max = tone_period[r] << 1;
            if (tone_max && tone_tick[r] >= tone_max)
            {
                tone_tick[r] %= tone_max;
            }
            break;
        }

        case REG_NOISE_PERIOD:
            noise_tick = 0;
            noise_period = registers[REG_NOISE_PERIOD] & NOISE_PERIOD_MASK;
            if (noise_period == 0)
            {
                noise_period = 1;
            }
            break;

        case REG_ENVELOPE_FINE:
        case REG_ENVELOPE_COARSE:
        {
            const int period = registers[REG_ENVELOPE_FINE] | (registers[REG_ENVELOPE_COARSE] << 8);
            env_period = period ? period : 1;
            env_tick %= env_period;
            break;
        }

        case REG_ENVELOPE_SHAPE:
            env_internal_tick = env_tick = 0;
            env_first = true;
            env_rev = false;
            env_counter = (registers[REG_ENVELOPE_SHAPE] & ENV_ATTACK) ? 0 : ENV_STEPS - 1;
            break;
    }
}

uint8_t AY_get_register_value(void)
{
    if (selected_register & CHIP_ADDRESS_MASK)
    {
        return NO_CHIP_DATA;
    }

    return registers[selected_register];
}

int AY_get_selected_register(void)
{
    return selected_register;
}
