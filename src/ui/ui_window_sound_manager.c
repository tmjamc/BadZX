#include "ui_window_sound_manager.h"

#include <stdlib.h>
#include "settings.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_list.h"
#include "audio.h"
#include "str.h"
#include "jobs.h"
#include "main.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static char** device_options = NULL;
static int prev_device_options_selected_index;

static void devices_list_click(void);

static UI_List devices_list =
{
    "Playback devices", 200.0f, 0.0f, UI_LIST_SHOW_SELECTION | UI_LIST_AUTO_HEIGHT, 0, NULL, 0, devices_list_click
};

static void device_options_clean_up(void)
{
    for (int i = 1; i < devices_list.count; i++)
    {
        free(device_options[i]);
    }

    free(device_options);

    device_options = NULL;
    devices_list.count = 0;
}

static void update_device_options(void)
{
    device_options_clean_up();
    device_options = malloc((Audio_context.playbackDeviceInfoCount + 1) * sizeof(char*));
    device_options[0] = "Default device";
    devices_list.selected_index = 0;

    for (int i = 0; i < (int)Audio_context.playbackDeviceInfoCount; i++)
    {
        device_options[i + 1] = string_copy(Audio_context.pDeviceInfos[i].name);
        char* audio_device_id = string_wchar_to_cp1252(Audio_context.pDeviceInfos[i].id.wasapi);
        if (strcmp(Settings_current.devices.audio_device_id, audio_device_id) == 0)
        {
            devices_list.selected_index = i + 1;
        }
        free(audio_device_id);
    }

    devices_list.options = device_options;
    devices_list.count = Audio_context.playbackDeviceInfoCount + 1;
}

static void select_device_work(void* data)
{
    (void)data;

    if (devices_list.selected_index)
    {
        char* audio_device_id = string_wchar_to_cp1252(Audio_context.pDeviceInfos[devices_list.selected_index - 1].id.wasapi);
        strcpy(Settings_current.devices.audio_device_id, audio_device_id);
        free(audio_device_id);
    }
    else
    {
        Settings_current.devices.audio_device_id[0] = '\0';
    }

    Audio_clean_up();
    Audio_init();

    update_device_options();
}

static void select_device_done(void* data, bool completed)
{
    (void)data;
    (void)completed;

    prev_device_options_selected_index = devices_list.selected_index;

    _InterlockedExchange(&Main_frame_audio_sync_active, true);
}

static void update_devices_work(void* data)
{
    (void)data;

    // Wait about 2 seconds for device driver to finish initializing

    int count = 0;
    int devices_count = Audio_context.playbackDeviceInfoCount;
    while (devices_count == (int)Audio_context.playbackDeviceInfoCount)
    {
        Audio_update_playback_devices();

        Sleep(20);

        if (++count == 100)
        {
            return;
        }
    }

    // Check if current device has been removed

    bool removed = Settings_current.devices.audio_device_id[0];
    if (removed)
    {
        for (int i = 0; i < (int)Audio_context.playbackDeviceInfoCount; i++)
        {
            char* audio_device_id = string_wchar_to_cp1252(Audio_context.pDeviceInfos[i].id.wasapi);
            if (strcmp(Settings_current.devices.audio_device_id, audio_device_id) == 0)
            {
                removed = false;
            }
            free(audio_device_id);

            if (!removed)
            {
                break;
            }
        }
    }

    if (removed)
    {
        Audio_clean_up();
        Audio_init();
    }

    update_device_options();
}

static void devices_list_click(void)
{
    if (prev_device_options_selected_index == devices_list.selected_index)
    {
        return;
    }

    _InterlockedExchange(&Main_frame_audio_sync_active, false);
    Jobs_run(select_device_work, select_device_done, NULL);
}

static void on_close(void)
{
    device_options_clean_up();

    Settings_current.windows.sound_manager_pinned = (UI_window_sound_manager.flags & UI_WINDOW_PINNED) != 0;
    Settings_current.windows.sound_manager_left = (int)UI_window_sound_manager.x;
    Settings_current.windows.sound_manager_top = (int)UI_window_sound_manager.y;
    Settings_current.windows.sound_manager_width = (int)UI_window_sound_manager.width;
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    #pragma region output device
    devices_list.width = window->width - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f;
    if (_InterlockedCompareExchange(&Main_frame_audio_sync_active, 0, 0) == true)
    {
        devices_list.flags &= ~UI_LIST_DISABLED;
    }
    else
    {
        devices_list.flags |= UI_LIST_DISABLED;
    }
    UI_list_render(window, &devices_list, &x, &y);
    #pragma endregion

    #pragma region volumes
    #pragma endregion

    #pragma region ay stereo mode
    #pragma endregion

    #pragma region waves
    #pragma endregion
}

UI_Window UI_window_sound_manager =
{
    "Sound manager", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    360.0f, 600.0f, 0.0f, 600.0f
};

void UI_window_sound_manager_open(void)
{
    UI_window_sound_manager.flags |= (Settings_current.windows.sound_manager_pinned ? UI_WINDOW_PINNED : 0);
    UI_window_sound_manager.x = (float)Settings_current.windows.sound_manager_left;
    UI_window_sound_manager.y = (float)Settings_current.windows.sound_manager_top;
    UI_window_sound_manager.width = max(UI_window_sound_manager.min_width, (float)Settings_current.windows.sound_manager_width);
    UI_window_sound_manager.height = UI_window_sound_manager.min_height;

    if (UI_window_sound_manager.x == 0.0f && UI_window_sound_manager.y == 0.0f)
    {
        UI_window_sound_manager.x = UI_viewport_width - UI_window_sound_manager.width - 10.0f;
        UI_window_sound_manager.y = 10.0f;
    }

    if (UI_window_sound_manager.width == 0.0f)
    {
        UI_window_sound_manager.width = 400.0f;
    }

    update_device_options();

    UI_window_open(&UI_window_sound_manager);
}

void UI_window_sound_manager_update_devices(void)
{
    _InterlockedExchange(&Main_frame_audio_sync_active, false);
    Jobs_run(update_devices_work, select_device_done, NULL);
}
