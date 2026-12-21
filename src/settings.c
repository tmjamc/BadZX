#include "settings.h"

#include <stdio.h>
#include "cJSON.h"
#include "paths.h"
#include "models.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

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

void Settings_init(void)
{
    Settings_reset_to_defaults();

    FILE* file = fopen(Paths_settings, "rb");

    if (file == NULL)
    {
        return;
    }

    fseek(file, 0, SEEK_END);
    size_t size = (size_t)ftell(file);
    fseek(file, 0, SEEK_SET);

    char* json_string = malloc(size + 1);

    fread(json_string, 1, size, file);
    json_string[size] = '\0';

    fclose(file);

    cJSON* root = cJSON_ParseWithLength(json_string, size);
    if (root)
    {
        cJSON* windows = cJSON_GetObjectItemCaseSensitive(root, "windows");
        if (windows)
        {
            cJSON* ui_detached = cJSON_GetObjectItemCaseSensitive(windows, "uiDetached");
            if (cJSON_IsBool(ui_detached))
            {
                Settings_current.windows.ui_detached = cJSON_IsTrue(ui_detached);
            }
            cJSON* main_monitor = cJSON_GetObjectItemCaseSensitive(windows, "mainMonitor");
            if (cJSON_IsString(main_monitor))
            {
                strcpy_s(Settings_current.windows.main_monitor, SETTINGS_MONITOR_SIZE, main_monitor->valuestring);
            }
            cJSON* main_status = cJSON_GetObjectItemCaseSensitive(windows, "mainStatus");
            if (cJSON_IsNumber(main_status))
            {
                Settings_current.windows.main_status = main_status->valueint;
            }
            cJSON* main_left = cJSON_GetObjectItemCaseSensitive(windows, "mainLeft");
            if (cJSON_IsNumber(main_left))
            {
                Settings_current.windows.main_left = main_left->valueint;
            }
            cJSON* main_top = cJSON_GetObjectItemCaseSensitive(windows, "mainTop");
            if (cJSON_IsNumber(main_top))
            {
                Settings_current.windows.main_top = main_top->valueint;
            }
            cJSON* main_width = cJSON_GetObjectItemCaseSensitive(windows, "mainWidth");
            if (cJSON_IsNumber(main_width))
            {
                Settings_current.windows.main_width = main_width->valueint;
            }
            cJSON* main_height = cJSON_GetObjectItemCaseSensitive(windows, "mainHeight");
            if (cJSON_IsNumber(main_height))
            {
                Settings_current.windows.main_height = main_height->valueint;
            }
            cJSON* ui_monitor = cJSON_GetObjectItemCaseSensitive(windows, "uiMonitor");
            if (cJSON_IsString(ui_monitor))
            {
                strcpy_s(Settings_current.windows.ui_monitor, SETTINGS_MONITOR_SIZE, ui_monitor->valuestring);
            }
            cJSON* ui_status = cJSON_GetObjectItemCaseSensitive(windows, "uiStatus");
            if (cJSON_IsNumber(ui_status))
            {
                Settings_current.windows.ui_status = ui_status->valueint;
            }
            cJSON* ui_left = cJSON_GetObjectItemCaseSensitive(windows, "uiLeft");
            if (cJSON_IsNumber(ui_left))
            {
                Settings_current.windows.ui_left = ui_left->valueint;
            }
            cJSON* ui_top = cJSON_GetObjectItemCaseSensitive(windows, "uiTop");
            if (cJSON_IsNumber(ui_top))
            {
                Settings_current.windows.ui_top = ui_top->valueint;
            }
            cJSON* ui_width = cJSON_GetObjectItemCaseSensitive(windows, "uiWidth");
            if (cJSON_IsNumber(ui_width))
            {
                Settings_current.windows.ui_width = ui_width->valueint;
            }
            cJSON* ui_height = cJSON_GetObjectItemCaseSensitive(windows, "uiHeight");
            if (cJSON_IsNumber(ui_height))
            {
                Settings_current.windows.ui_height = ui_height->valueint;
            }
            cJSON* top_menu_pinned = cJSON_GetObjectItemCaseSensitive(windows, "topMenuPinned");
            if (cJSON_IsBool(top_menu_pinned))
            {
                Settings_current.windows.top_menu_pinned = cJSON_IsTrue(top_menu_pinned);
            }

            cJSON* tape_manager_open = cJSON_GetObjectItemCaseSensitive(windows, "tapeManagerOpen");
            if (cJSON_IsBool(tape_manager_open))
            {
                Settings_current.windows.tape_manager_open = cJSON_IsTrue(tape_manager_open);
            }
            cJSON* tape_manager_pinned = cJSON_GetObjectItemCaseSensitive(windows, "tapeManagerPinned");
            if (cJSON_IsBool(tape_manager_pinned))
            {
                Settings_current.windows.tape_manager_pinned = cJSON_IsTrue(tape_manager_pinned);
            }
            cJSON* tape_manager_left = cJSON_GetObjectItemCaseSensitive(windows, "tapeManagerLeft");
            if (cJSON_IsNumber(tape_manager_left))
            {
                Settings_current.windows.tape_manager_left = tape_manager_left->valueint;
            }
            cJSON* tape_manager_top = cJSON_GetObjectItemCaseSensitive(windows, "tapeManagerTop");
            if (cJSON_IsNumber(tape_manager_top))
            {
                Settings_current.windows.tape_manager_top = tape_manager_top->valueint;
            }
            cJSON* tape_manager_width = cJSON_GetObjectItemCaseSensitive(windows, "tapeManagerWidth");
            if (cJSON_IsNumber(tape_manager_width))
            {
                Settings_current.windows.tape_manager_width = tape_manager_width->valueint;
            }
            cJSON* tape_manager_height = cJSON_GetObjectItemCaseSensitive(windows, "tapeManagerHeight");
            if (cJSON_IsNumber(tape_manager_height))
            {
                Settings_current.windows.tape_manager_height = tape_manager_height->valueint;
            }
            
            cJSON* disk_manager_open = cJSON_GetObjectItemCaseSensitive(windows, "diskManagerOpen");
            if (cJSON_IsBool(disk_manager_open))
            {
                Settings_current.windows.disk_manager_open = cJSON_IsTrue(disk_manager_open);
            }
            cJSON* disk_manager_pinned = cJSON_GetObjectItemCaseSensitive(windows, "diskManagerPinned");
            if (cJSON_IsBool(disk_manager_pinned))
            {
                Settings_current.windows.disk_manager_pinned = cJSON_IsTrue(disk_manager_pinned);
            }
            cJSON* disk_manager_left = cJSON_GetObjectItemCaseSensitive(windows, "diskManagerLeft");
            if (cJSON_IsNumber(disk_manager_left))
            {
                Settings_current.windows.disk_manager_left = disk_manager_left->valueint;
            }
            cJSON* disk_manager_top = cJSON_GetObjectItemCaseSensitive(windows, "diskManagerTop");
            if (cJSON_IsNumber(disk_manager_top))
            {
                Settings_current.windows.disk_manager_top = disk_manager_top->valueint;
            }
            cJSON* disk_manager_width = cJSON_GetObjectItemCaseSensitive(windows, "diskManagerWidth");
            if (cJSON_IsNumber(disk_manager_width))
            {
                Settings_current.windows.disk_manager_width = disk_manager_width->valueint;
            }
            cJSON* sound_manager_open = cJSON_GetObjectItemCaseSensitive(windows, "soundManagerOpen");
            if (cJSON_IsBool(sound_manager_open))
            {
                Settings_current.windows.sound_manager_open = cJSON_IsTrue(sound_manager_open);
            }
            cJSON* sound_manager_pinned = cJSON_GetObjectItemCaseSensitive(windows, "soundManagerPinned");
            if (cJSON_IsBool(sound_manager_pinned))
            {
                Settings_current.windows.sound_manager_pinned = cJSON_IsTrue(sound_manager_pinned);
            }
            cJSON* sound_manager_left = cJSON_GetObjectItemCaseSensitive(windows, "soundManagerLeft");
            if (cJSON_IsNumber(sound_manager_left))
            {
                Settings_current.windows.sound_manager_left = sound_manager_left->valueint;
            }
            cJSON* sound_manager_top = cJSON_GetObjectItemCaseSensitive(windows, "soundManagerTop");
            if (cJSON_IsNumber(sound_manager_top))
            {
                Settings_current.windows.sound_manager_top = sound_manager_top->valueint;
            }
            cJSON* sound_manager_width = cJSON_GetObjectItemCaseSensitive(windows, "soundManagerWidth");
            if (cJSON_IsNumber(sound_manager_width))
            {
                Settings_current.windows.sound_manager_width = sound_manager_width->valueint;
            }
            cJSON* open_file_left = cJSON_GetObjectItemCaseSensitive(windows, "openFileLeft");
            if (cJSON_IsNumber(open_file_left))
            {
                Settings_current.windows.open_file_left = open_file_left->valueint;
            }
            cJSON* open_file_top = cJSON_GetObjectItemCaseSensitive(windows, "openFileTop");
            if (cJSON_IsNumber(open_file_top))
            {
                Settings_current.windows.open_file_top = open_file_top->valueint;
            }
            cJSON* open_file_width = cJSON_GetObjectItemCaseSensitive(windows, "openFileWidth");
            if (cJSON_IsNumber(open_file_width))
            {
                Settings_current.windows.open_file_width = open_file_width->valueint;
            }
            cJSON* open_file_height = cJSON_GetObjectItemCaseSensitive(windows, "openFileHeight");
            if (cJSON_IsNumber(open_file_height))
            {
                Settings_current.windows.open_file_height = open_file_height->valueint;
            }
            cJSON* open_file_path = cJSON_GetObjectItemCaseSensitive(windows, "openFilePath");
            if (cJSON_IsString(open_file_path))
            {
                strcpy_s(Settings_current.windows.open_file_path, SETTINGS_PATH_SIZE, open_file_path->valuestring);
            }

            int i = 0;
            const cJSON* entry = NULL;
            cJSON* open_file_recent_paths = cJSON_GetObjectItemCaseSensitive(windows, "openFileRecentPaths");
            cJSON_ArrayForEach(entry, open_file_recent_paths)
            {
                if (cJSON_IsString(entry))
                {
                    strcpy_s(Settings_current.windows.open_file_recent_paths[i], SETTINGS_PATH_SIZE, entry->valuestring);
                }

                i++;
            }
        }

        cJSON* hardware = cJSON_GetObjectItemCaseSensitive(root, "hardware");
        if (hardware)
        {
            cJSON* model = cJSON_GetObjectItemCaseSensitive(hardware, "modelId");
            if (cJSON_IsNumber(model))
            {
                Settings_current.hardware.model_id = model->valueint;
            }
        }

        cJSON* display = cJSON_GetObjectItemCaseSensitive(root, "display");
        if (display)
        {
            cJSON* horizontal_border_size = cJSON_GetObjectItemCaseSensitive(display, "horizontalBorderSize");
            if (cJSON_IsNumber(horizontal_border_size))
            {
                Settings_current.display.horizontal_border_size = horizontal_border_size->valueint;
            }
            cJSON* vertical_border_size = cJSON_GetObjectItemCaseSensitive(display, "verticalBorderSize");
            if (cJSON_IsNumber(vertical_border_size))
            {
                Settings_current.display.vertical_border_size = vertical_border_size->valueint;
            }
            cJSON* shader_id = cJSON_GetObjectItemCaseSensitive(display, "shaderId");
            if (cJSON_IsNumber(shader_id))
            {
                Settings_current.display.shader_id = shader_id->valueint;
            }
            cJSON* jailbars = cJSON_GetObjectItemCaseSensitive(display, "jailbars");
            if (cJSON_IsBool(jailbars))
            {
                Settings_current.display.jailbars = cJSON_IsTrue(jailbars);
            }
            cJSON* gigascreen = cJSON_GetObjectItemCaseSensitive(display, "gigascreen");
            if (cJSON_IsNumber(gigascreen))
            {
                Settings_current.display.gigascreen = gigascreen->valueint;
            }
            cJSON* full_screen = cJSON_GetObjectItemCaseSensitive(display, "fullScreen");
            if (cJSON_IsBool(full_screen))
            {
                Settings_current.display.full_screen = cJSON_IsTrue(full_screen);
            }
            cJSON* check_refresh_rate = cJSON_GetObjectItemCaseSensitive(display, "checkRefreshRate");
            if (cJSON_IsBool(check_refresh_rate))
            {
                Settings_current.display.check_refresh_rate = cJSON_IsTrue(check_refresh_rate);
            }
        }

        cJSON* devices = cJSON_GetObjectItemCaseSensitive(root, "devices");
        if (devices)
        {
            cJSON* ay_3_8912 = cJSON_GetObjectItemCaseSensitive(devices, "ay-3-8912");
            if (cJSON_IsBool(ay_3_8912))
            {
                Settings_current.devices.ay_3_8912 = cJSON_IsTrue(ay_3_8912);
            }
            cJSON* beta_disk = cJSON_GetObjectItemCaseSensitive(devices, "betaDisk");
            if (cJSON_IsBool(beta_disk))
            {
                Settings_current.devices.beta_disk = cJSON_IsTrue(beta_disk);
            }
            cJSON * tape_auto_start_stop = cJSON_GetObjectItemCaseSensitive(devices, "tapeAutoStartStop");
            if (cJSON_IsBool(tape_auto_start_stop))
            {
                Settings_current.devices.tape_auto_start_stop = cJSON_IsTrue(tape_auto_start_stop);
            }
            cJSON * tape_fast_loading = cJSON_GetObjectItemCaseSensitive(devices, "tapeFastLoading");
            if (cJSON_IsBool(tape_fast_loading))
            {
                Settings_current.devices.tape_fast_loading = cJSON_IsTrue(tape_fast_loading);
            }
            cJSON * tape_instant_loading = cJSON_GetObjectItemCaseSensitive(devices, "tapeInstantLoading");
            if (cJSON_IsBool(tape_instant_loading))
            {
                Settings_current.devices.tape_instant_loading = cJSON_IsTrue(tape_instant_loading);
            }
            cJSON * tape_expand_blocks = cJSON_GetObjectItemCaseSensitive(devices, "tapeExpandBlocks");
            if (cJSON_IsBool(tape_expand_blocks))
            {
                Settings_current.devices.tape_expand_blocks = cJSON_IsTrue(tape_expand_blocks);
            }
            cJSON * auto_load_media = cJSON_GetObjectItemCaseSensitive(devices, "autoLoadMedia");
            if (cJSON_IsBool(auto_load_media))
            {
                Settings_current.devices.auto_load_media = cJSON_IsTrue(auto_load_media);
            }
            cJSON* joystick_1_type = cJSON_GetObjectItemCaseSensitive(devices, "joystick1Type");
            if (cJSON_IsNumber(joystick_1_type))
            {
                Settings_current.devices.joystick_1_type = joystick_1_type->valueint;
            }
            cJSON* joystick_2_type = cJSON_GetObjectItemCaseSensitive(devices, "joystick2Type");
            if (cJSON_IsNumber(joystick_2_type))
            {
                Settings_current.devices.joystick_2_type = joystick_2_type->valueint;
            }
            cJSON* joystick_1_path = cJSON_GetObjectItemCaseSensitive(devices, "joystick1Path");
            if (cJSON_IsString(joystick_1_path))
            {
                strcpy_s(Settings_current.devices.joystick_1_path, SETTINGS_DEVICE_PATH_SIZE, joystick_1_path->valuestring);
            }
            cJSON* joystick_2_path = cJSON_GetObjectItemCaseSensitive(devices, "joystick2Path");
            if (cJSON_IsString(joystick_2_path))
            {
                strcpy_s(Settings_current.devices.joystick_2_path, SETTINGS_DEVICE_PATH_SIZE, joystick_2_path->valuestring);
            }
        }

        cJSON* sound = cJSON_GetObjectItemCaseSensitive(root, "sound");
        if (sound)
        {
            cJSON* beeper_volume = cJSON_GetObjectItemCaseSensitive(sound, "beeperVolume");
            if (cJSON_IsNumber(beeper_volume))
            {
                Settings_current.sound.beeper_volume = min(max(beeper_volume->valueint, 0), 100);
            }
            cJSON* ay_volume = cJSON_GetObjectItemCaseSensitive(sound, "ayVolume");
            if (cJSON_IsNumber(ay_volume))
            {
                Settings_current.sound.ay_volume = min(max(ay_volume->valueint, 0), 100);
            }
            cJSON* tape_volume = cJSON_GetObjectItemCaseSensitive(sound, "tapeVolume");
            if (cJSON_IsNumber(tape_volume))
            {
                Settings_current.sound.tape_volume = min(max(tape_volume->valueint, 0), 100);
            }
            cJSON* disk_drive_volume = cJSON_GetObjectItemCaseSensitive(sound, "diskDriveVolume");
            if (cJSON_IsNumber(disk_drive_volume))
            {
                Settings_current.sound.disk_drive_volume = min(max(disk_drive_volume->valueint, 0), 100);
            }
            cJSON* ay_stereo_mode = cJSON_GetObjectItemCaseSensitive(sound, "ayStereoMode");
            if (cJSON_IsNumber(ay_stereo_mode))
            {
                Settings_current.sound.ay_stereo_mode = min(max(ay_stereo_mode->valueint, SETTINGS_AY_STEREO_MODE_ACB), SETTINGS_AY_STEREO_MODE_MONO);
            }
            cJSON* speaker = cJSON_GetObjectItemCaseSensitive(sound, "speaker");
            if (cJSON_IsNumber(speaker))
            {
                Settings_current.sound.speaker = min(max(speaker->valueint, SETTINGS_SPEAKER_OFF), SETTINGS_SPEAKER_TV);
            }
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
