#include "audio.h"

#include <stdint.h>
#include <string.h>
#include "compiler.h"
#include "miniaudio.h"
#include "beeper.h"
#include "ay_3_8912.h"
#include "dac.h"
#include "ula.h"
#include "tape_player.h"
#include "tape_saver.h"
#include "floppy_sound.h"
#include "rewind.h"
#include "settings.h"
#include "spectrum.h"
#include "app.h"
#include "platform.h"
#include "measure.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define OUTPUT_HZ               48000
#define FRAMES_PER_SECOND       50
#define CHANNEL_COUNT           2
#define SAMPLES_PER_FRAME       (OUTPUT_HZ / FRAMES_PER_SECOND)
#define BYTES_PER_SAMPLE_FRAME  (CHANNEL_COUNT * sizeof(int16_t))
#define IN_BUFFER_SIZE          (AUDIO_WAVE_SIZE * CHANNEL_COUNT)

#define SAMPLE_TACT_MASK        0x0f

// While the monitor sets the pace, the frames wait in a queue. All in samples
#define QUEUE_SIZE              (SAMPLES_PER_FRAME * 8)
#define QUEUE_TARGET            (SAMPLES_PER_FRAME + 240) // One frame and 5 ms, for the callbacks that come early
#define QUEUE_MARGIN            480
#define QUEUE_CORRECTION        0.01f                     // Part of the error corrected in each frame
#define QUEUE_MAX_CORRECTION    5.0f                      // 0.5 % of a frame, too little to be heard
#define QUEUE_FRAME_MAX         (SAMPLES_PER_FRAME + 16)

// The small speaker of a TV can't reproduce the lowest and highest frequencies
#define TV_SPEAKER_LOW_HZ       250
#define TV_SPEAKER_HIGH_HZ      4000
#define TV_SPEAKER_FILTER_ORDER 2

// What Audio_init got to create, so that Audio_clean_up only releases that, and only once
typedef enum
{
    INIT_STAGE_NONE,
    INIT_STAGE_CONTEXT,
    INIT_STAGE_DEVICE,
    INIT_STAGE_RESAMPLER,
    INIT_STAGE_HIGH_PASS,
    INIT_STAGE_LOW_PASS
} InitStage;

int16_t Audio_waves[AUDIO_WAVE_COUNT][AUDIO_WAVE_SIZE];
int Audio_wave_sample_count = 0;

static int in_buffer_index;
static int16_t in_buffer[IN_BUFFER_SIZE];
static int16_t out_buffer[SAMPLES_PER_FRAME * CHANNEL_COUNT];

static InitStage init_stage = INIT_STAGE_NONE;
static ma_device device;
static ma_context context;
static ma_resampler resampler;
static ma_hpf tv_speaker_high_pass;
static ma_lpf tv_speaker_low_pass;

// Shared with the thread of miniaudio
static Platform_Atomic next_frame_requested;
static Platform_Atomic paused;

static Platform_Lock queue_lock = PLATFORM_LOCK_INIT; // For the variables of the queue
static bool queue_enabled = false;
static int16_t queue[QUEUE_SIZE][CHANNEL_COUNT];
static int queue_start = 0;
static int queue_count = 0;
static int64_t last_callback_tick = 0;

static bool muted = false;

// Returns how many samples were missing
static int take_from_queue(int16_t* output, int count)
{
    int taken = 0;
    for (; taken < count && queue_count > 0; taken++)
    {
        memcpy(&output[taken * CHANNEL_COUNT], queue[queue_start], BYTES_PER_SAMPLE_FRAME);
        queue_start = (queue_start + 1) % QUEUE_SIZE;
        queue_count--;
    }

    return count - taken;
}

// With silence if there are no samples
static void add_to_queue(const int16_t* samples, int count)
{
    for (int i = 0; i < count && queue_count < QUEUE_SIZE; i++)
    {
        int16_t* const sample = queue[(queue_start + queue_count) % QUEUE_SIZE];
        if (samples != NULL)
        {
            memcpy(sample, &samples[i * CHANNEL_COUNT], BYTES_PER_SAMPLE_FRAME);
        }
        else
        {
            memset(sample, 0, BYTES_PER_SAMPLE_FRAME);
        }
        queue_count++;
    }
}

// The device takes a whole frame at once. This is what would be left if it took the samples one by one, so it doesn't depend on when the
// last callback came
static int get_queue_level(void)
{
    const int64_t elapsed = (Platform_get_ticks() - last_callback_tick) * OUTPUT_HZ / PLATFORM_TICKS_PER_SECOND;
    return queue_count - (int)min(elapsed, SAMPLES_PER_FRAME);
}

static void data_callback(ma_device* device_ptr, void* output, const void* input, uint32_t frame_count)
{
    (void)device_ptr;
    (void)input;

    bool direct = false;
    int missing = 0;

    Platform_lock(&queue_lock);
    last_callback_tick = Platform_get_ticks();

    if (!Platform_atomic_load(&paused))
    {
        if (queue_enabled)
        {
            missing = take_from_queue(output, (int)frame_count);
        }
        else
        {
            memcpy(output, out_buffer, frame_count * BYTES_PER_SAMPLE_FRAME);
            direct = true;
        }
    }
    Platform_unlock(&queue_lock);

    // After the copy, as the emulation thread writes the next frame in the same buffer
    Platform_atomic_store(&next_frame_requested, true);

    Measure_sound_request(direct, missing);
}

// The percentage is squared because loudness is not perceived linearly: this makes the slider feel more even.
static inline int16_t apply_volume(int16_t sample, int volume)
{
    return (int16_t)(sample * volume * volume / (100 * 100));
}

// Only two AY chips (TurboSound) with other sources at their maximum pass the limits
static inline int16_t limit_sample(int sample)
{
    return (int16_t)max(INT16_MIN, min(sample, INT16_MAX));
}

// The filters work in floating point: with 16 bit samples the high-pass filter isn't accurate at such a low frequency.
static void apply_tv_speaker(int16_t* samples, ma_uint64 frame_count)
{
    static float buffer[QUEUE_FRAME_MAX * CHANNEL_COUNT];

    ma_pcm_s16_to_f32(buffer, samples, frame_count * CHANNEL_COUNT, ma_dither_mode_none);
    ma_hpf_process_pcm_frames(&tv_speaker_high_pass, buffer, buffer, frame_count);
    ma_lpf_process_pcm_frames(&tv_speaker_low_pass, buffer, buffer, frame_count);
    ma_pcm_f32_to_s16(samples, buffer, frame_count * CHANNEL_COUNT, ma_dither_mode_none);
}

// Resamples the frame to about length samples, at most max_count. Returns how many
static int make_output(int16_t* output, float length, int max_count)
{
    // Silence, and the waves of the sound manager keep the last frame
    if (muted)
    {
        memset(output, 0, SAMPLES_PER_FRAME * BYTES_PER_SAMPLE_FRAME);
        Floppy_sound_mix(output, SAMPLES_PER_FRAME);
        return SAMPLES_PER_FRAME;
    }

    Audio_wave_sample_count = in_buffer_index / CHANNEL_COUNT;

    ma_uint64 frames_in = Audio_wave_sample_count;
    ma_uint64 frames_out = max_count;

    ma_resampler_set_rate_ratio(&resampler, (float)frames_in / length);
    ma_resampler_process_pcm_frames(&resampler, in_buffer, &frames_in, output, &frames_out);

    if (Settings_current.sound.speaker == SETTINGS_SPEAKER_TV)
    {
        apply_tv_speaker(output, frames_out);
    }

    // After the filter, because the drive isn't heard through the speaker
    Floppy_sound_mix(output, (int)frames_out);

    return (int)frames_out;
}

bool Audio_init(void)
{
    if (ma_context_init(NULL, 0, NULL, &context) != MA_SUCCESS)
    {
        return App_show_error("Failed to create audio context.");
    }

    init_stage = INIT_STAGE_CONTEXT;

    context.threadPriority = ma_thread_priority_realtime;

    ma_device_config device_config = ma_device_config_init(ma_device_type_playback);
    device_config.playback.format = ma_format_s16;
    device_config.playback.channels = CHANNEL_COUNT;
    device_config.sampleRate = OUTPUT_HZ;
    device_config.periodSizeInFrames = SAMPLES_PER_FRAME;
    device_config.dataCallback = data_callback;
    device_config.pUserData = NULL;

    if (ma_device_init(&context, &device_config, &device) != MA_SUCCESS)
    {
        return App_show_error("Failed to open audio device.");
    }

    init_stage = INIT_STAGE_DEVICE;

    ma_resampler_config resampler_config = ma_resampler_config_init(ma_format_s16, CHANNEL_COUNT, OUTPUT_HZ, OUTPUT_HZ, ma_resample_algorithm_linear);
    resampler_config.linear.lpfOrder = MA_MAX_FILTER_ORDER;

    if (ma_resampler_init(&resampler_config, NULL, &resampler) != MA_SUCCESS)
    {
        return App_show_error("Failed to start resampler.");
    }

    init_stage = INIT_STAGE_RESAMPLER;

    const ma_hpf_config high_pass_config = ma_hpf_config_init(ma_format_f32, CHANNEL_COUNT, OUTPUT_HZ, TV_SPEAKER_LOW_HZ, TV_SPEAKER_FILTER_ORDER);
    const ma_lpf_config low_pass_config = ma_lpf_config_init(ma_format_f32, CHANNEL_COUNT, OUTPUT_HZ, TV_SPEAKER_HIGH_HZ, TV_SPEAKER_FILTER_ORDER);

    if (ma_hpf_init(&high_pass_config, NULL, &tv_speaker_high_pass) != MA_SUCCESS)
    {
        return App_show_error("Failed to create speaker filters.");
    }

    init_stage = INIT_STAGE_HIGH_PASS;

    if (ma_lpf_init(&low_pass_config, NULL, &tv_speaker_low_pass) != MA_SUCCESS)
    {
        return App_show_error("Failed to create speaker filters.");
    }

    init_stage = INIT_STAGE_LOW_PASS;

    if (ma_device_start(&device) != MA_SUCCESS)
    {
        return App_show_error("Failed to start playback on audio device.");
    }

    Measure_note("Sound: %s, %u Hz, %u periods of %u samples", ma_get_backend_name(context.backend), device.playback.internalSampleRate,
        device.playback.internalPeriods, device.playback.internalPeriodSizeInFrames);

    return true;
}

// Called by Main_clean_up also when Audio_init failed
void Audio_clean_up(void)
{
    if (init_stage >= INIT_STAGE_LOW_PASS)
    {
        ma_lpf_uninit(&tv_speaker_low_pass, NULL);
    }

    if (init_stage >= INIT_STAGE_HIGH_PASS)
    {
        ma_hpf_uninit(&tv_speaker_high_pass, NULL);
    }

    if (init_stage >= INIT_STAGE_RESAMPLER)
    {
        ma_resampler_uninit(&resampler, NULL);
    }

    if (init_stage >= INIT_STAGE_DEVICE)
    {
        ma_device_uninit(&device);
    }

    if (init_stage >= INIT_STAGE_CONTEXT)
    {
        ma_context_uninit(&context);
    }

    init_stage = INIT_STAGE_NONE;
}

void Audio_set_paused(bool value)
{
    Platform_atomic_store(&paused, value);
}

bool Audio_take_next_frame_request(void)
{
    return Platform_atomic_exchange(&next_frame_requested, false);
}

void Audio_set_queue_enabled(bool enabled)
{
    Platform_lock(&queue_lock);
    if (enabled != queue_enabled)
    {
        queue_enabled = enabled;
        queue_start = 0;
        queue_count = 0;
        memset(out_buffer, 0, sizeof(out_buffer));
    }
    Platform_unlock(&queue_lock);
}

bool Audio_is_queue_full(void)
{
    Platform_lock(&queue_lock);
    const bool full = get_queue_level() > QUEUE_TARGET + QUEUE_MARGIN;
    Platform_unlock(&queue_lock);
    return full;
}

void Audio_start_frame(void)
{
    in_buffer_index = 0;
    Floppy_sound_start_frame();

    // The frames that are only drawn aren't heard. Optional while a tape loads fast: without the sound the emulation runs about 50 % faster.
    // The fast forward key alone keeps it
    muted = Rewind_previewing || (Settings_current.devices.tape_fast_loading_mute && Spectrum_throttle && Tape_player_is_fast_loading());
}

void Audio_tact(void)
{
    if (ULA_tacts & SAMPLE_TACT_MASK)
    {
        return;
    }

    Beeper_update_sample();

    Tape_player_get_signal(false);

    // A muted frame isn't mixed (Audio_end_frame outputs silence). The two calls above keep their state
    if (muted)
    {
        return;
    }

    const Settings_Sound* sound = &Settings_current.sound;
    const int16_t beeper = apply_volume(Beeper_sample, sound->beeper_volume);
    const int16_t tape = apply_volume(Tape_saver_is_saving ? Tape_saver_get_sample() : Tape_player_sample, sound->tape_volume);
    const int16_t dac = sound->dac == SETTINGS_DAC_OFF ? 0 : apply_volume(DAC_sample, sound->dac_volume);
    const int16_t ay_a = apply_volume(AY_channel_a_sample, sound->ay_volume);
    const int16_t ay_b = apply_volume(AY_channel_b_sample, sound->ay_volume);
    const int16_t ay_c = apply_volume(AY_channel_c_sample, sound->ay_volume);

    const int wave_index = in_buffer_index / CHANNEL_COUNT;
    Audio_waves[AUDIO_WAVE_BEEPER][wave_index] = beeper;
    Audio_waves[AUDIO_WAVE_AY_A][wave_index] = ay_a;
    Audio_waves[AUDIO_WAVE_AY_B][wave_index] = ay_b;
    Audio_waves[AUDIO_WAVE_AY_C][wave_index] = ay_c;
    Audio_waves[AUDIO_WAVE_DAC][wave_index] = dac;

    int ay_left;
    int ay_right;
    switch (sound->ay_stereo_mode)
    {
        case SETTINGS_AY_STEREO_MODE_ABC:
            ay_left = ay_a + ay_b;
            ay_right = ay_c + ay_b;
            break;

        case SETTINGS_AY_STEREO_MODE_MONO:
            // Three channels per side instead of two, scaled to keep the same maximum level as the stereo modes
            ay_left = (ay_a + ay_b + ay_c) * 2 / 3;
            ay_right = ay_left;
            break;

        case SETTINGS_AY_STEREO_MODE_ACB:
        default:
            ay_left = ay_a + ay_c;
            ay_right = ay_b + ay_c;
            break;
    }

    in_buffer[in_buffer_index++] = limit_sample(beeper + tape + dac + ay_left);
    in_buffer[in_buffer_index++] = limit_sample(beeper + tape + dac + ay_right);
}

void Audio_end_frame(void)
{
    // Only this thread changes it
    if (!queue_enabled)
    {
        make_output(out_buffer, SAMPLES_PER_FRAME, SAMPLES_PER_FRAME);
        Measure_sound_made();
        return;
    }

    Platform_lock(&queue_lock);
    int missing = QUEUE_TARGET - SAMPLES_PER_FRAME - get_queue_level();

    // The queue has just started, or a frame came too late
    if (missing > QUEUE_MARGIN)
    {
        add_to_queue(NULL, missing);
        missing = 0;
    }
    Platform_unlock(&queue_lock);

    // The clocks of the monitor and the sound card are never equal: a slightly longer or shorter frame keeps the level of the queue
    static int16_t frame[QUEUE_FRAME_MAX * CHANNEL_COUNT];
    const float correction = max(-QUEUE_MAX_CORRECTION, min(missing * QUEUE_CORRECTION, QUEUE_MAX_CORRECTION));
    const int count = make_output(frame, SAMPLES_PER_FRAME + correction, QUEUE_FRAME_MAX);

    Platform_lock(&queue_lock);
    add_to_queue(frame, count);
    Platform_unlock(&queue_lock);
}

void Audio_clear_buffers(void)
{
    memset(in_buffer, 0, IN_BUFFER_SIZE * 2);
    memset(out_buffer, 0, SAMPLES_PER_FRAME * CHANNEL_COUNT * 2);
    memset(Audio_waves, 0, sizeof(Audio_waves));
}
