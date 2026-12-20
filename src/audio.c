#include "audio.h"

#include <stdint.h>
#include <windows.h>
#include <string.h>
#include "beeper.h"
#include "ay_3_8912.h"
#include "ula.h"
#include "tape_player.h"
#include "settings.h"
#include "str.h"
#include "ui_window_sound_manager.h"
#include "main.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define OUTPUT_HZ               48000
#define FRAMES_PER_SECOND       50
#define CHANNEL_COUNT           2
#define SAMPLES_PER_FRAME       (OUTPUT_HZ / FRAMES_PER_SECOND)
#define BYTES_PER_SAMPLE_FRAME  (CHANNEL_COUNT * sizeof(int16_t))
#define IN_BUFFER_SIZE          0x4000

#define SAMPLE_TACT_MASK        0x0f

ma_context Audio_context;
volatile long Audio_changed = false;

static int in_buffer_index;
static int16_t in_buffer[IN_BUFFER_SIZE];
static int16_t out_buffer[SAMPLES_PER_FRAME * CHANNEL_COUNT];
static ma_device device;
static ma_resampler resampler;

static volatile long next_frame_requested = false;
static volatile long muted = false;

static void data_callback(ma_device* device_ptr, void* output, const void* input, uint32_t frame_count)
{
    (void)device_ptr;
    (void)input;

    _InterlockedExchange(&next_frame_requested, true);

    if (_InterlockedCompareExchange(&muted, 0, 0) == true)
    {
        return;
    }

    memcpy(output, out_buffer, frame_count * BYTES_PER_SAMPLE_FRAME);
}

static bool show_error_message(const char* message)
{
    MessageBoxA(NULL, message, NULL, MB_OK | MB_ICONERROR);
    return false;
}

bool Audio_init(void)
{
    if (ma_context_init(NULL, 0, NULL, &Audio_context) != MA_SUCCESS)
    {
        return show_error_message("Failed to create audio context.");
    }

    Audio_context.threadPriority = ma_thread_priority_realtime;

    Audio_update_playback_devices();
    
    ma_device_config device_config = ma_device_config_init(ma_device_type_playback);

    if (Settings_current.devices.audio_device_id[0])
    {
        bool found = false;
        for (int i = 0; i < (int)Audio_context.playbackDeviceInfoCount; i++)
        {
            char* audio_device_id = string_wchar_to_cp1252(Audio_context.pDeviceInfos[i].id.wasapi);
            if (strcmp(Settings_current.devices.audio_device_id, audio_device_id) == 0)
            {
                device_config.playback.pDeviceID = &Audio_context.pDeviceInfos[i].id;
                found = true;
            }
            free(audio_device_id);

            if (found)
            {
                break;
            }
        }
    }

    device_config.playback.format = ma_format_s16;
    device_config.playback.channels = CHANNEL_COUNT;
    device_config.sampleRate = OUTPUT_HZ;
    device_config.periodSizeInFrames = SAMPLES_PER_FRAME;
    device_config.dataCallback = data_callback;
    device_config.pUserData = NULL;

    if (ma_device_init(&Audio_context, &device_config, &device) != MA_SUCCESS)
    {
        return show_error_message("Failed to open audio device.");
    }

    ma_resampler_config resampler_config = ma_resampler_config_init(ma_format_s16, CHANNEL_COUNT, OUTPUT_HZ, OUTPUT_HZ, ma_resample_algorithm_linear);
    resampler_config.linear.lpfOrder = MA_MAX_FILTER_ORDER;

    if (ma_resampler_init(&resampler_config, NULL, &resampler) != MA_SUCCESS)
    {
        Audio_clean_up();
        return show_error_message("Failed to start resampler.");
    }

    if (ma_device_start(&device) != MA_SUCCESS)
    {
        Audio_clean_up();
        return show_error_message("Failed to start playback on audio device.");
    }

    return true;
}

void Audio_clean_up(void)
{
    ma_resampler_uninit(&resampler, NULL);
    ma_device_uninit(&device);
    ma_context_uninit(&Audio_context);
}

void Audio_set_muted(bool value)
{
    _InterlockedExchange(&next_frame_requested, value);
}

bool Audio_take_next_frame_request(void)
{
    // if (_InterlockedCompareExchange(&Main_frame_audio_sync_active, 0, 0) == false)
    // {
    //     return true;
    // }

    if (_InterlockedCompareExchange(&next_frame_requested, 0, 0) == false)
    {
        return false;
    }

    _InterlockedExchange(&next_frame_requested, false);
    return true;
}

void Audio_start_frame(void)
{
    in_buffer_index = 0;
}

void Audio_tact(void)
{
    if (ULA_tacts & SAMPLE_TACT_MASK)
    {
        return;
    }

    Beeper_update_sample();

    Tape_player_get_signal(false);

    const int16_t common = (int16_t)(Tape_player_sample + Beeper_sample + AY_channel_c_sample);

    in_buffer[in_buffer_index++] = common + AY_channel_a_sample;
    in_buffer[in_buffer_index++] = common + AY_channel_b_sample;
}

void Audio_end_frame(void)
{
    if (_InterlockedCompareExchange(&Main_frame_audio_sync_active, 0, 0) == false)
    {
        return;
    }

    ma_uint64 frames_in = in_buffer_index / CHANNEL_COUNT;
    ma_uint64 frames_out = SAMPLES_PER_FRAME;

    ma_resampler_set_rate_ratio(&resampler, (float)frames_in / (float)frames_out);
    ma_resampler_process_pcm_frames(&resampler, in_buffer, &frames_in, out_buffer, &frames_out);
}

void Audio_clear_buffers(void)
{
    memset(in_buffer, 0, IN_BUFFER_SIZE * 2);
    memset(out_buffer, 0, SAMPLES_PER_FRAME * CHANNEL_COUNT * 2);
}

void Audio_update_playback_devices(void)
{
    ma_context_get_devices(&Audio_context, NULL, NULL, NULL, NULL);
}