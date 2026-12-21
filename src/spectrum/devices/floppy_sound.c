#include "floppy_sound.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <windows.h>
#include "resources.h"
#include "bytes.h"
#include "models.h"
#include "spectrum.h"
#include "ula.h"
#include "wd_1793.h"
#include "u_pd_765_a.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SOUND_RESOURCE_TYPE   "SOUND"

#define RIFF_HEADER_SIZE      12
#define RIFF_CHUNK_HEADER     8

#define SAMPLE_HZ             44100
#define OUTPUT_HZ             48000
#define SAMPLE_STEP           ((double)SAMPLE_HZ / OUTPUT_HZ)

// The recordings are quiet compared to the other sound sources
#define GAIN                  2

#define MAX_STEPS_PER_FRAME   32

// 16 bit mono, points to the resource
typedef struct
{
    const int16_t* data;
    int length;
} Sample;

typedef struct
{
    const Sample* sample;
    double position;
} Voice;

static Sample step_sample;
static Sample spin_start_samples[2]; // Without and with a disk
static Sample spin_samples[2];
static Sample spin_end_sample;

static Voice spin_voice;
static Voice step_voice;
static bool motor_was_on;

static int64_t step_tacts[MAX_STEPS_PER_FRAME];
static int step_count;
static int64_t frame_start_tact;

static Sample load_sample(int resource_id)
{
    Sample sample = { NULL, 0 };

    const HMODULE module = GetModuleHandleA(NULL);
    const HRSRC resource = FindResourceA(module, MAKEINTRESOURCEA(resource_id), SOUND_RESOURCE_TYPE);
    const HGLOBAL loaded = resource != NULL ? LoadResource(module, resource) : NULL;
    const uint8_t* wav = loaded != NULL ? LockResource(loaded) : NULL;

    if (wav == NULL)
    {
        return sample;
    }

    const uint32_t size = SizeofResource(module, resource);
    uint32_t offset = RIFF_HEADER_SIZE;

    while (offset + RIFF_CHUNK_HEADER <= size)
    {
        const uint32_t chunk_size = bytes_read32(wav + offset + 4);
        const uint8_t* chunk = wav + offset + RIFF_CHUNK_HEADER;

        if (chunk_size > size - offset - RIFF_CHUNK_HEADER)
        {
            break;
        }

        if (memcmp(wav + offset, "data", 4) == 0)
        {
            sample.data = (const int16_t*)chunk;
            sample.length = (int)(chunk_size / sizeof(int16_t));
            break;
        }

        offset += RIFF_CHUNK_HEADER + chunk_size + (chunk_size & 1);
    }

    return sample;
}

static void play(Voice* voice, const Sample* sample)
{
    voice->sample = sample->length > 0 ? sample : NULL;
    voice->position = 0.0;
}

// Returns false when the sample has finished. The position keeps the excess, to continue with another sample.
static bool advance(Voice* voice, int* output)
{
    const Sample* sample = voice->sample;
    if (sample == NULL)
    {
        return true;
    }

    const int index = (int)voice->position;
    const int next = index + 1 < sample->length ? index + 1 : index;
    const double fraction = voice->position - index;

    *output += (int)((sample->data[index] + (sample->data[next] - sample->data[index]) * fraction) * GAIN);

    voice->position += SAMPLE_STEP;
    if (voice->position < sample->length)
    {
        return true;
    }

    voice->position -= sample->length;
    return false;
}

static void update_motor(bool on, bool loaded)
{
    if (on != motor_was_on)
    {
        play(&spin_voice, on ? &spin_start_samples[loaded] : &spin_end_sample);
        motor_was_on = on;
    }
}

static inline int16_t saturate(int value)
{
    return (int16_t)(value < INT16_MIN ? INT16_MIN : value > INT16_MAX ? INT16_MAX : value);
}

void Floppy_sound_init(void)
{
    step_sample = load_sample(IDR_SOUND_FLOPPY_STEP);
    spin_start_samples[0] = load_sample(IDR_SOUND_FLOPPY_SPIN_START_EMPTY);
    spin_start_samples[1] = load_sample(IDR_SOUND_FLOPPY_SPIN_START_LOADED);
    spin_samples[0] = load_sample(IDR_SOUND_FLOPPY_SPIN_EMPTY);
    spin_samples[1] = load_sample(IDR_SOUND_FLOPPY_SPIN_LOADED);
    spin_end_sample = load_sample(IDR_SOUND_FLOPPY_SPIN_END);
}

// Called by the disk controllers every time the head moves to another track
void Floppy_sound_step(void)
{
    if (step_count < MAX_STEPS_PER_FRAME)
    {
        step_tacts[step_count++] = ULA_tacts;
    }
}

// Adds the sound of the drive to a finished frame of stereo samples. The state of the motor is checked once per frame,
// but the steps are played at their position in the frame, because their rhythm is noticeable.
void Floppy_sound_mix(int16_t* samples, int frame_count)
{
    const int64_t start_tact = frame_start_tact;
    const int64_t frame_tacts = ULA_tacts - start_tact;
    const int steps = step_count;

    frame_start_tact = ULA_tacts;
    step_count = 0;

    // The emulation runs too fast to play the sounds of the drive
    if (Spectrum_throttle)
    {
        step_voice.sample = NULL;
        return;
    }

    const bool plus3 = Model_current->id == MODEL_ZX_SPECTRUM_128K_PLUS3_ID;
    const bool loaded = !plus3 || UPD_disks[0] != NULL || UPD_disks[1] != NULL;

    update_motor(WD_is_motor_on() || (plus3 && UPD_motor), loaded);

    int step = 0;

    for (int i = 0; i < frame_count; i++)
    {
        while (step < steps && (step_tacts[step] - start_tact) * frame_count <= i * frame_tacts)
        {
            play(&step_voice, &step_sample);
            step++;
        }

        int output = 0;

        if (!advance(&step_voice, &output))
        {
            step_voice.sample = NULL;
        }

        if (!advance(&spin_voice, &output))
        {
            spin_voice.sample = motor_was_on ? &spin_samples[loaded] : NULL;
        }

        samples[i * 2] = saturate(samples[i * 2] + output);
        samples[i * 2 + 1] = saturate(samples[i * 2 + 1] + output);
    }
}
