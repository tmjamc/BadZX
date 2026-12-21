#include "floppy_sound.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <windows.h>
#include "resources.h"
#include "bytes.h"
#include "models.h"
#include "settings.h"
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
#define SAMPLE_INCREMENT      ((double)SAMPLE_HZ / OUTPUT_HZ)

// The recordings are quiet compared to the other sound sources
#define GAIN                  2

#define MAX_STEPS_PER_FRAME   32

// Steps that are closer than this are a seek, which has its own sounds
#define SEEK_MAX_INTERVAL     (OUTPUT_HZ * 25 / 1000)
#define SEEK_MAX_SPEED        2.0

// Changing the sample of the head leaves a jump in the wave that sounds as a click. It fades out in about 2 ms.
#define HEAD_JUMP_DECAY       0.97

typedef enum
{
    DRIVE_525,
    DRIVE_35,
    DRIVE_COUNT
} Drive;

typedef enum
{
    SAMPLE_STEP,
    SAMPLE_SPIN_START_EMPTY,
    SAMPLE_SPIN_START_LOADED,
    SAMPLE_SPIN_EMPTY,
    SAMPLE_SPIN_LOADED,
    SAMPLE_SPIN_END,
    SAMPLE_SEEK_2MS,
    SAMPLE_SEEK_6MS,
    SAMPLE_SEEK_12MS,
    SAMPLE_SEEK_20MS,
    SAMPLE_COUNT
} SampleId;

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
    double speed;
} Voice;

static const int RESOURCE_IDS[DRIVE_COUNT][SAMPLE_COUNT] =
{
    {
        IDR_SOUND_FLOPPY_525_STEP,
        IDR_SOUND_FLOPPY_525_SPIN_START_EMPTY,
        IDR_SOUND_FLOPPY_525_SPIN_START_LOADED,
        IDR_SOUND_FLOPPY_525_SPIN_EMPTY,
        IDR_SOUND_FLOPPY_525_SPIN_LOADED,
        IDR_SOUND_FLOPPY_525_SPIN_END,
        IDR_SOUND_FLOPPY_525_SEEK_2MS,
        IDR_SOUND_FLOPPY_525_SEEK_6MS,
        IDR_SOUND_FLOPPY_525_SEEK_12MS,
        IDR_SOUND_FLOPPY_525_SEEK_20MS
    },
    {
        IDR_SOUND_FLOPPY_35_STEP,
        IDR_SOUND_FLOPPY_35_SPIN_START_EMPTY,
        IDR_SOUND_FLOPPY_35_SPIN_START_LOADED,
        IDR_SOUND_FLOPPY_35_SPIN_EMPTY,
        IDR_SOUND_FLOPPY_35_SPIN_LOADED,
        IDR_SOUND_FLOPPY_35_SPIN_END,
        IDR_SOUND_FLOPPY_35_SEEK_2MS,
        IDR_SOUND_FLOPPY_35_SEEK_6MS,
        IDR_SOUND_FLOPPY_35_SEEK_12MS,
        IDR_SOUND_FLOPPY_35_SEEK_20MS
    }
};

static Sample samples[DRIVE_COUNT][SAMPLE_COUNT];

static Voice spin_voice;
static bool motor_was_on;

static Voice head_voice;
static bool head_changed;
static int head_value;
static double head_jump;
static bool seeking;
static int seek_timeout;
static int time_since_step = SEEK_MAX_INTERVAL + 1; // In output samples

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
    voice->speed = 1.0;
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

    voice->position += SAMPLE_INCREMENT * voice->speed;
    if (voice->position < sample->length)
    {
        return true;
    }

    voice->position -= sample->length;
    return false;
}

static void update_motor(const Sample* drive_samples, bool on, bool loaded)
{
    if (on != motor_was_on)
    {
        const SampleId start = loaded ? SAMPLE_SPIN_START_LOADED : SAMPLE_SPIN_START_EMPTY;
        play(&spin_voice, &drive_samples[on ? start : SAMPLE_SPIN_END]);
        motor_was_on = on;
    }
}

static void play_head(const Sample* sample)
{
    play(&head_voice, sample);
    head_changed = true;
}

// Plays the sample of the closest step rate, with the speed adjusted to the real one
static void play_seek(const Sample* drive_samples, int interval)
{
    static const struct
    {
        SampleId id;
        double rate;
        double max_rate;
    } SEEKS[] =
    {
        { SAMPLE_SEEK_2MS, 2.0, 3.5 },
        { SAMPLE_SEEK_6MS, 6.0, 8.5 },
        { SAMPLE_SEEK_12MS, 12.0, 15.5 },
        { SAMPLE_SEEK_20MS, 20.0, 0.0 }
    };

    const double rate = interval * 1000.0 / OUTPUT_HZ;

    int index = 0;
    while (index < (int)(sizeof(SEEKS) / sizeof(SEEKS[0])) - 1 && rate > SEEKS[index].max_rate)
    {
        index++;
    }

    const Sample* sample = &drive_samples[SEEKS[index].id];
    if (head_voice.sample != sample)
    {
        play_head(sample);
    }

    const double speed = rate > 0.0 ? SEEKS[index].rate / rate : SEEK_MAX_SPEED;
    head_voice.speed = speed < SEEK_MAX_SPEED ? speed : SEEK_MAX_SPEED;

    seeking = true;
    seek_timeout = interval * 3 / 2;
}

static void step_head(const Sample* drive_samples)
{
    if (time_since_step <= SEEK_MAX_INTERVAL)
    {
        play_seek(drive_samples, time_since_step);
    }
    else
    {
        seeking = false;
        play_head(&drive_samples[SAMPLE_STEP]);
    }

    time_since_step = 0;
}

static void update_seek(const Sample* drive_samples)
{
    if (time_since_step <= SEEK_MAX_INTERVAL * 2)
    {
        time_since_step++;
    }

    // The seek has ended: continue with the rest of the sound of its last step
    if (seeking && time_since_step > seek_timeout)
    {
        seeking = false;
        play_head(&drive_samples[SAMPLE_STEP]);
        head_voice.position = time_since_step * SAMPLE_INCREMENT;
    }
}

static int get_head_value(void)
{
    int value = 0;

    // The seek sounds are loops
    if (!advance(&head_voice, &value) && !seeking)
    {
        head_voice.sample = NULL;
    }

    if (head_changed)
    {
        head_jump = head_value - value;
        head_changed = false;
    }

    head_value = value + (int)head_jump;
    head_jump *= HEAD_JUMP_DECAY;

    return head_value;
}

static inline int16_t saturate(int value)
{
    return (int16_t)(value < INT16_MIN ? INT16_MIN : value > INT16_MAX ? INT16_MAX : value);
}

void Floppy_sound_init(void)
{
    for (int drive = 0; drive < DRIVE_COUNT; drive++)
    {
        for (int id = 0; id < SAMPLE_COUNT; id++)
        {
            samples[drive][id] = load_sample(RESOURCE_IDS[drive][id]);
        }
    }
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
void Floppy_sound_mix(int16_t* output, int frame_count)
{
    const int64_t start_tact = frame_start_tact;
    const int64_t frame_tacts = ULA_tacts - start_tact;
    const int steps = step_count;

    frame_start_tact = ULA_tacts;
    step_count = 0;

    // The emulation runs too fast to play the sounds of the drive
    if (Spectrum_throttle)
    {
        head_voice.sample = NULL;
        head_value = 0;
        head_jump = 0.0;
        seeking = false;
        time_since_step = SEEK_MAX_INTERVAL + 1;
        return;
    }

    const bool plus3 = Model_current->id == MODEL_ZX_SPECTRUM_128K_PLUS3_ID;
    const bool loaded = !plus3 || UPD_disks[0] != NULL || UPD_disks[1] != NULL;

    // There are no recordings of the 3" drive of the +3, a 3.5" one is the closest
    const Sample* drive_samples = samples[plus3 ? DRIVE_35 : DRIVE_525];

    update_motor(drive_samples, WD_is_motor_on() || (plus3 && UPD_motor), loaded);

    // Squared like the other volumes in the mixer, for a more even response of the slider
    const int volume = Settings_current.sound.disk_drive_volume * Settings_current.sound.disk_drive_volume;

    int step = 0;

    for (int i = 0; i < frame_count; i++)
    {
        while (step < steps && (step_tacts[step] - start_tact) * frame_count <= i * frame_tacts)
        {
            step_head(drive_samples);
            step++;
        }

        update_seek(drive_samples);

        int value = get_head_value();

        if (!advance(&spin_voice, &value))
        {
            spin_voice.sample = motor_was_on ? &drive_samples[loaded ? SAMPLE_SPIN_LOADED : SAMPLE_SPIN_EMPTY] : NULL;
        }

        value = value * volume / (100 * 100);

        output[i * 2] = saturate(output[i * 2] + value);
        output[i * 2 + 1] = saturate(output[i * 2 + 1] + value);
    }
}
