#include "settings.h"

#include <stdio.h>
#include <limits.h>
#include "cJSON.h"
#include "paths.h"
#include "file.h"
#include "models.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MAX_FILE_SIZE (1024 * 1024)

Settings Settings_current;

void Settings_reset_to_defaults(void)
{
    Settings_current.windows.ui_detached = false;
    Settings_current.windows.main_monitor[0] = '\0';
    Settings_current.windows.main_status = SW_SHOWNORMAL;
    Settings_current.windows.main_left = 0;
    Settings_current.windows.main_top = 0;
    Settings_current.windows.main_width = 0;
    Settings_current.windows.main_height = 0;
    Settings_current.windows.ui_monitor[0] = '\0';
    Settings_current.windows.ui_status = SW_SHOWNORMAL;
    Settings_current.windows.ui_left = 0;
    Settings_current.windows.ui_top = 0;
    Settings_current.windows.ui_width = 0;
    Settings_current.windows.ui_height = 0;
    Settings_current.windows.top_menu_pinned = false;
    Settings_current.windows.tape_manager_open = false;
    Settings_current.windows.tape_manager_pinned = false;
    Settings_current.windows.tape_manager_left = 0;
    Settings_current.windows.tape_manager_top = 0;
    Settings_current.windows.tape_manager_width = 0;
    Settings_current.windows.tape_manager_height = 0;
    Settings_current.windows.disk_manager_open = false;
    Settings_current.windows.disk_manager_pinned = false;
    Settings_current.windows.disk_manager_left = 0;
    Settings_current.windows.disk_manager_top = 0;
    Settings_current.windows.disk_manager_width = 0;
    Settings_current.windows.sound_manager_open = false;
    Settings_current.windows.sound_manager_pinned = false;
    Settings_current.windows.sound_manager_left = 0;
    Settings_current.windows.sound_manager_top = 0;
    Settings_current.windows.sound_manager_width = 0;
    Settings_current.windows.open_file_left = 0;
    Settings_current.windows.open_file_top = 0;
    Settings_current.windows.open_file_width = 0;
    Settings_current.windows.open_file_height = 0;
    Settings_current.windows.open_file_path[0] = '\0';
    for (int i = 0; i < SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES; i++)
    {
        Settings_current.windows.open_file_recent_paths[i][0] = '\0';
    }

    Settings_current.display.horizontal_border_size = SETTINGS_DEFAULT_DISPLAY_HORIZONTAL_BORDER_SIZE;
    Settings_current.display.vertical_border_size = SETTINGS_DEFAULT_DISPLAY_VERTICAL_BORDER_SIZE;
    Settings_current.display.shader_id = SETTINGS_DEFAULT_DISPLAY_SHADER_ID;
    Settings_current.display.jailbars = SETTINGS_DEFAULT_DISPLAY_JAILBARS;
    Settings_current.display.gigascreen = SETTINGS_DEFAULT_DISPLAY_GIGASCREEN;
    Settings_current.display.full_screen = SETTINGS_DEFAULT_DISPLAY_FULL_SCREEN;
    Settings_current.display.check_refresh_rate = SETTINGS_DEFAULT_DISPLAY_CHECK_REFRESH_RATE;

    Settings_current.hardware.model_id = MODEL_ZX_SPECTRUM_48K_ID;

    Settings_current.devices.ay_3_8912 = false;
    Settings_current.devices.beta_disk = false;
    Settings_current.devices.tape_auto_start_stop = true;
    Settings_current.devices.tape_fast_loading = true;
    Settings_current.devices.tape_instant_loading = true;
    Settings_current.devices.tape_expand_blocks = false;
    Settings_current.devices.auto_load_media = true;
    Settings_current.devices.joystick_1_type = JOYSTICK_TYPE_NONE;
    Settings_current.devices.joystick_2_type = JOYSTICK_TYPE_NONE;
    Settings_current.devices.joystick_1_path[0] = '\0';
    Settings_current.devices.joystick_2_path[0] = '\0';

    Settings_current.sound.beeper_volume = SETTINGS_DEFAULT_SOUND_BEEPER_VOLUME;
    Settings_current.sound.ay_volume = SETTINGS_DEFAULT_SOUND_AY_VOLUME;
    Settings_current.sound.tape_volume = SETTINGS_DEFAULT_SOUND_TAPE_VOLUME;
    Settings_current.sound.disk_drive_volume = SETTINGS_DEFAULT_SOUND_DISK_DRIVE_VOLUME;
    Settings_current.sound.ay_stereo_mode = SETTINGS_DEFAULT_SOUND_AY_STEREO_MODE;
    Settings_current.sound.speaker = SETTINGS_DEFAULT_SOUND_SPEAKER;
}

// Each read_* leaves the value unchanged if the key is missing or has another type.
static void read_bool(const cJSON* object, const char* key, bool* value)
{
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (cJSON_IsBool(item))
    {
        *value = cJSON_IsTrue(item);
    }
}

// The number is limited to min_value..max_value.
static void read_int(const cJSON* object, const char* key, int* value, int min_value, int max_value)
{
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (cJSON_IsNumber(item))
    {
        *value = min(max(item->valueint, min_value), max_value);
    }
}

// Copies the string of the key, cut to the size of the buffer.
static void read_string(const cJSON* item, char* buffer, size_t size)
{
    if (cJSON_IsString(item))
    {
        snprintf(buffer, size, "%s", item->valuestring);
    }
}

void Settings_init(void)
{
    Settings_reset_to_defaults();

    uint8_t* json_string;
    size_t length;
    if (File_read(Paths_settings, MAX_FILE_SIZE, &json_string, &length) != FILE_READ_OK)
    {
        return;
    }

    cJSON* root = cJSON_ParseWithLength((const char*)json_string, length);
    if (root)
    {
        const cJSON* windows = cJSON_GetObjectItemCaseSensitive(root, "windows");
        if (windows)
        {
            Settings_Windows* w = &Settings_current.windows;
            read_bool(windows, "uiDetached", &w->ui_detached);
            read_string(cJSON_GetObjectItemCaseSensitive(windows, "mainMonitor"), w->main_monitor, sizeof(w->main_monitor));
            read_int(windows, "mainStatus", &w->main_status, INT_MIN, INT_MAX);
            read_int(windows, "mainLeft", &w->main_left, INT_MIN, INT_MAX);
            read_int(windows, "mainTop", &w->main_top, INT_MIN, INT_MAX);
            read_int(windows, "mainWidth", &w->main_width, INT_MIN, INT_MAX);
            read_int(windows, "mainHeight", &w->main_height, INT_MIN, INT_MAX);
            read_string(cJSON_GetObjectItemCaseSensitive(windows, "uiMonitor"), w->ui_monitor, sizeof(w->ui_monitor));
            read_int(windows, "uiStatus", &w->ui_status, INT_MIN, INT_MAX);
            read_int(windows, "uiLeft", &w->ui_left, INT_MIN, INT_MAX);
            read_int(windows, "uiTop", &w->ui_top, INT_MIN, INT_MAX);
            read_int(windows, "uiWidth", &w->ui_width, INT_MIN, INT_MAX);
            read_int(windows, "uiHeight", &w->ui_height, INT_MIN, INT_MAX);
            read_bool(windows, "topMenuPinned", &w->top_menu_pinned);

            read_bool(windows, "tapeManagerOpen", &w->tape_manager_open);
            read_bool(windows, "tapeManagerPinned", &w->tape_manager_pinned);
            read_int(windows, "tapeManagerLeft", &w->tape_manager_left, INT_MIN, INT_MAX);
            read_int(windows, "tapeManagerTop", &w->tape_manager_top, INT_MIN, INT_MAX);
            read_int(windows, "tapeManagerWidth", &w->tape_manager_width, INT_MIN, INT_MAX);
            read_int(windows, "tapeManagerHeight", &w->tape_manager_height, INT_MIN, INT_MAX);

            read_bool(windows, "diskManagerOpen", &w->disk_manager_open);
            read_bool(windows, "diskManagerPinned", &w->disk_manager_pinned);
            read_int(windows, "diskManagerLeft", &w->disk_manager_left, INT_MIN, INT_MAX);
            read_int(windows, "diskManagerTop", &w->disk_manager_top, INT_MIN, INT_MAX);
            read_int(windows, "diskManagerWidth", &w->disk_manager_width, INT_MIN, INT_MAX);

            read_bool(windows, "soundManagerOpen", &w->sound_manager_open);
            read_bool(windows, "soundManagerPinned", &w->sound_manager_pinned);
            read_int(windows, "soundManagerLeft", &w->sound_manager_left, INT_MIN, INT_MAX);
            read_int(windows, "soundManagerTop", &w->sound_manager_top, INT_MIN, INT_MAX);
            read_int(windows, "soundManagerWidth", &w->sound_manager_width, INT_MIN, INT_MAX);

            read_int(windows, "openFileLeft", &w->open_file_left, INT_MIN, INT_MAX);
            read_int(windows, "openFileTop", &w->open_file_top, INT_MIN, INT_MAX);
            read_int(windows, "openFileWidth", &w->open_file_width, INT_MIN, INT_MAX);
            read_int(windows, "openFileHeight", &w->open_file_height, INT_MIN, INT_MAX);
            read_string(cJSON_GetObjectItemCaseSensitive(windows, "openFilePath"), w->open_file_path, sizeof(w->open_file_path));

            int i = 0;
            const cJSON* entry = NULL;
            cJSON_ArrayForEach(entry, cJSON_GetObjectItemCaseSensitive(windows, "openFileRecentPaths"))
            {
                if (i == SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES)
                {
                    break;
                }
                read_string(entry, w->open_file_recent_paths[i++], sizeof(w->open_file_recent_paths[0]));
            }
        }

        const cJSON* hardware = cJSON_GetObjectItemCaseSensitive(root, "hardware");
        if (hardware)
        {
            read_int(hardware, "modelId", (int*)&Settings_current.hardware.model_id, INT_MIN, INT_MAX);
        }

        const cJSON* display = cJSON_GetObjectItemCaseSensitive(root, "display");
        if (display)
        {
            Settings_Display* d = &Settings_current.display;
            read_int(display, "horizontalBorderSize", &d->horizontal_border_size, INT_MIN, INT_MAX);
            read_int(display, "verticalBorderSize", &d->vertical_border_size, INT_MIN, INT_MAX);
            read_int(display, "shaderId", (int*)&d->shader_id, INT_MIN, INT_MAX);
            read_bool(display, "jailbars", &d->jailbars);
            read_int(display, "gigascreen", (int*)&d->gigascreen, INT_MIN, INT_MAX);
            read_bool(display, "fullScreen", &d->full_screen);
            read_bool(display, "checkRefreshRate", &d->check_refresh_rate);
        }

        const cJSON* devices = cJSON_GetObjectItemCaseSensitive(root, "devices");
        if (devices)
        {
            Settings_Devices* d = &Settings_current.devices;
            read_bool(devices, "ay-3-8912", &d->ay_3_8912);
            read_bool(devices, "betaDisk", &d->beta_disk);
            read_bool(devices, "tapeAutoStartStop", &d->tape_auto_start_stop);
            read_bool(devices, "tapeFastLoading", &d->tape_fast_loading);
            read_bool(devices, "tapeInstantLoading", &d->tape_instant_loading);
            read_bool(devices, "tapeExpandBlocks", &d->tape_expand_blocks);
            read_bool(devices, "autoLoadMedia", &d->auto_load_media);
            read_int(devices, "joystick1Type", (int*)&d->joystick_1_type, INT_MIN, INT_MAX);
            read_int(devices, "joystick2Type", (int*)&d->joystick_2_type, INT_MIN, INT_MAX);
            read_string(cJSON_GetObjectItemCaseSensitive(devices, "joystick1Path"), d->joystick_1_path, sizeof(d->joystick_1_path));
            read_string(cJSON_GetObjectItemCaseSensitive(devices, "joystick2Path"), d->joystick_2_path, sizeof(d->joystick_2_path));
        }

        const cJSON* sound = cJSON_GetObjectItemCaseSensitive(root, "sound");
        if (sound)
        {
            Settings_Sound* s = &Settings_current.sound;
            read_int(sound, "beeperVolume", &s->beeper_volume, 0, 100);
            read_int(sound, "ayVolume", &s->ay_volume, 0, 100);
            read_int(sound, "tapeVolume", &s->tape_volume, 0, 100);
            read_int(sound, "diskDriveVolume", &s->disk_drive_volume, 0, 100);
            read_int(sound, "ayStereoMode", (int*)&s->ay_stereo_mode, SETTINGS_AY_STEREO_MODE_ACB, SETTINGS_AY_STEREO_MODE_MONO);
            read_int(sound, "speaker", (int*)&s->speaker, SETTINGS_SPEAKER_OFF, SETTINGS_SPEAKER_TV);
        }
    }

    cJSON_Delete(root);
    free(json_string);
}

void Settings_save(void)
{
    cJSON* root = cJSON_CreateObject();
    if (!root)
    {
        return;
    }

    cJSON* windows = cJSON_AddObjectToObject(root, "windows");
    cJSON_AddBoolToObject(windows, "uiDetached", Settings_current.windows.ui_detached);
    cJSON_AddStringToObject(windows, "mainMonitor", Settings_current.windows.main_monitor);
    cJSON_AddNumberToObject(windows, "mainStatus", Settings_current.windows.main_status);
    cJSON_AddNumberToObject(windows, "mainLeft", Settings_current.windows.main_left);
    cJSON_AddNumberToObject(windows, "mainTop", Settings_current.windows.main_top);
    cJSON_AddNumberToObject(windows, "mainWidth", Settings_current.windows.main_width);
    cJSON_AddNumberToObject(windows, "mainHeight", Settings_current.windows.main_height);
    cJSON_AddStringToObject(windows, "uiMonitor", Settings_current.windows.ui_monitor);
    cJSON_AddNumberToObject(windows, "uiStatus", Settings_current.windows.ui_status);
    cJSON_AddNumberToObject(windows, "uiLeft", Settings_current.windows.ui_left);
    cJSON_AddNumberToObject(windows, "uiTop", Settings_current.windows.ui_top);
    cJSON_AddNumberToObject(windows, "uiWidth", Settings_current.windows.ui_width);
    cJSON_AddNumberToObject(windows, "uiHeight", Settings_current.windows.ui_height);
    cJSON_AddBoolToObject(windows, "topMenuPinned", Settings_current.windows.top_menu_pinned);
    cJSON_AddBoolToObject(windows, "tapeManagerOpen", Settings_current.windows.tape_manager_open);
    cJSON_AddBoolToObject(windows, "tapeManagerPinned", Settings_current.windows.tape_manager_pinned);
    cJSON_AddNumberToObject(windows, "tapeManagerLeft", Settings_current.windows.tape_manager_left);
    cJSON_AddNumberToObject(windows, "tapeManagerTop", Settings_current.windows.tape_manager_top);
    cJSON_AddNumberToObject(windows, "tapeManagerWidth", Settings_current.windows.tape_manager_width);
    cJSON_AddNumberToObject(windows, "tapeManagerHeight", Settings_current.windows.tape_manager_height);
    cJSON_AddBoolToObject(windows, "diskManagerOpen", Settings_current.windows.disk_manager_open);
    cJSON_AddBoolToObject(windows, "diskManagerPinned", Settings_current.windows.disk_manager_pinned);
    cJSON_AddNumberToObject(windows, "diskManagerLeft", Settings_current.windows.disk_manager_left);
    cJSON_AddNumberToObject(windows, "diskManagerTop", Settings_current.windows.disk_manager_top);
    cJSON_AddNumberToObject(windows, "diskManagerWidth", Settings_current.windows.disk_manager_width);
    cJSON_AddBoolToObject(windows, "soundManagerOpen", Settings_current.windows.sound_manager_open);
    cJSON_AddBoolToObject(windows, "soundManagerPinned", Settings_current.windows.sound_manager_pinned);
    cJSON_AddNumberToObject(windows, "soundManagerLeft", Settings_current.windows.sound_manager_left);
    cJSON_AddNumberToObject(windows, "soundManagerTop", Settings_current.windows.sound_manager_top);
    cJSON_AddNumberToObject(windows, "soundManagerWidth", Settings_current.windows.sound_manager_width);
    cJSON_AddNumberToObject(windows, "openFileLeft", Settings_current.windows.open_file_left);
    cJSON_AddNumberToObject(windows, "openFileTop", Settings_current.windows.open_file_top);
    cJSON_AddNumberToObject(windows, "openFileWidth", Settings_current.windows.open_file_width);
    cJSON_AddNumberToObject(windows, "openFileHeight", Settings_current.windows.open_file_height);
    cJSON_AddStringToObject(windows, "openFilePath", Settings_current.windows.open_file_path);

    cJSON* open_file_recent_paths = cJSON_AddArrayToObject(windows, "openFileRecentPaths");
    for (int i = 0; i < SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES; i++)
    {
        cJSON_AddItemToArray(open_file_recent_paths, cJSON_CreateString(Settings_current.windows.open_file_recent_paths[i]));
    }

    cJSON* hardware = cJSON_AddObjectToObject(root, "hardware");
    cJSON_AddNumberToObject(hardware, "modelId", Settings_current.hardware.model_id);

    cJSON* display = cJSON_AddObjectToObject(root, "display");
    cJSON_AddNumberToObject(display, "horizontalBorderSize", Settings_current.display.horizontal_border_size);
    cJSON_AddNumberToObject(display, "verticalBorderSize", Settings_current.display.vertical_border_size);
    cJSON_AddNumberToObject(display, "shaderId", Settings_current.display.shader_id);
    cJSON_AddBoolToObject(display, "jailbars", Settings_current.display.jailbars);
    cJSON_AddNumberToObject(display, "gigascreen", Settings_current.display.gigascreen);
    cJSON_AddBoolToObject(display, "fullScreen", Settings_current.display.full_screen);
    cJSON_AddBoolToObject(display, "checkRefreshRate", Settings_current.display.check_refresh_rate);

    cJSON* devices = cJSON_AddObjectToObject(root, "devices");
    cJSON_AddBoolToObject(devices, "ay-3-8912", Settings_current.devices.ay_3_8912);
    cJSON_AddBoolToObject(devices, "betaDisk", Settings_current.devices.beta_disk);
    cJSON_AddBoolToObject(devices, "tapeAutoStartStop", Settings_current.devices.tape_auto_start_stop);
    cJSON_AddBoolToObject(devices, "tapeFastLoading", Settings_current.devices.tape_fast_loading);
    cJSON_AddBoolToObject(devices, "tapeInstantLoading", Settings_current.devices.tape_instant_loading);
    cJSON_AddBoolToObject(devices, "tapeExpandBlocks", Settings_current.devices.tape_expand_blocks);
    cJSON_AddBoolToObject(devices, "autoLoadMedia", Settings_current.devices.auto_load_media);
    cJSON_AddNumberToObject(devices, "joystick1Type", Settings_current.devices.joystick_1_type);
    cJSON_AddNumberToObject(devices, "joystick2Type", Settings_current.devices.joystick_2_type);
    cJSON_AddStringToObject(devices, "joystick1Path", Settings_current.devices.joystick_1_path);
    cJSON_AddStringToObject(devices, "joystick2Path", Settings_current.devices.joystick_2_path);

    cJSON* sound = cJSON_AddObjectToObject(root, "sound");
    cJSON_AddNumberToObject(sound, "beeperVolume", Settings_current.sound.beeper_volume);
    cJSON_AddNumberToObject(sound, "ayVolume", Settings_current.sound.ay_volume);
    cJSON_AddNumberToObject(sound, "tapeVolume", Settings_current.sound.tape_volume);
    cJSON_AddNumberToObject(sound, "diskDriveVolume", Settings_current.sound.disk_drive_volume);
    cJSON_AddNumberToObject(sound, "ayStereoMode", Settings_current.sound.ay_stereo_mode);
    cJSON_AddNumberToObject(sound, "speaker", Settings_current.sound.speaker);

    char* json_string = cJSON_Print(root);

    cJSON_Delete(root);

    Paths_create_folders(Paths_settings);

    FILE* file = fopen(Paths_settings, "w");

    if (file != NULL)
    {
        fputs(json_string, file);
        fclose(file);
    }

    free(json_string);
}
