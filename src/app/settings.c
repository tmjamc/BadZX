#include "settings.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include "cJSON.h"
#include "compiler.h"
#include "paths.h"
#include "file.h"
#include "code_page.h"
#include "models.h"
#include "ula.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MAX_FILE_SIZE (1024 * 1024)
#define LAYOUT_STATE  0x01 // open and pinned
#define LAYOUT_HEIGHT 0x02
#define KEY_SIZE      64

Settings Settings_current;

void Settings_reset_to_defaults(void)
{
    Settings_current.windows.ui_detached = false;
    Settings_current.windows.main_status = SETTINGS_WINDOW_STATUS_NORMAL;
    Settings_current.windows.main_left = 0;
    Settings_current.windows.main_top = 0;
    Settings_current.windows.main_width = 0;
    Settings_current.windows.main_height = 0;
    Settings_current.windows.ui_status = SETTINGS_WINDOW_STATUS_NORMAL;
    Settings_current.windows.ui_left = 0;
    Settings_current.windows.ui_top = 0;
    Settings_current.windows.ui_width = 0;
    Settings_current.windows.ui_height = 0;
    Settings_current.windows.top_menu_pinned = false;
    Settings_current.windows.rzx_info_expanded = false;
    Settings_current.windows.tape_manager = (Settings_WindowLayout){ 0 };
    Settings_current.windows.disk_manager = (Settings_WindowLayout){ 0 };
    Settings_current.windows.sound_manager = (Settings_WindowLayout){ 0 };
    Settings_current.windows.rzx_manager = (Settings_WindowLayout){ 0 };
    Settings_current.windows.keyboard = (Settings_WindowLayout){ 0 };
    Settings_current.windows.debugger = (Settings_WindowLayout){ 0 };
    Settings_current.windows.memory_search = (Settings_WindowLayout){ 0 };
    Settings_current.windows.card_manager = (Settings_WindowLayout){ 0 };
    Settings_current.windows.printer = (Settings_WindowLayout){ 0 };
    Settings_current.windows.open_file = (Settings_WindowLayout){ 0 };
    Settings_current.windows.open_file_path[0] = '\0';
    for (int i = 0; i < SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES; i++)
    {
        Settings_current.windows.open_file_recent_paths[i][0] = '\0';
    }

    Settings_current.display.horizontal_border_size = SETTINGS_DEFAULT_DISPLAY_HORIZONTAL_BORDER_SIZE;
    Settings_current.display.vertical_border_size = SETTINGS_DEFAULT_DISPLAY_VERTICAL_BORDER_SIZE;
    Settings_current.display.shader_id = SETTINGS_DEFAULT_DISPLAY_SHADER_ID;
    Settings_current.display.scanlines = SETTINGS_DEFAULT_DISPLAY_SCANLINES;
    Settings_current.display.ulaplus = SETTINGS_DEFAULT_DISPLAY_ULAPLUS;
    Settings_current.display.jailbars = SETTINGS_DEFAULT_DISPLAY_JAILBARS;
    Settings_current.display.bus_noise = SETTINGS_DEFAULT_DISPLAY_BUS_NOISE;
    Settings_current.display.power_ripple = SETTINGS_DEFAULT_DISPLAY_POWER_RIPPLE;
    Settings_current.display.gigascreen = SETTINGS_DEFAULT_DISPLAY_GIGASCREEN;
    Settings_current.display.ui_scale = SETTINGS_DEFAULT_DISPLAY_UI_SCALE;
    Settings_current.display.full_screen = SETTINGS_DEFAULT_DISPLAY_FULL_SCREEN;
    Settings_current.display.check_refresh_rate = SETTINGS_DEFAULT_DISPLAY_CHECK_REFRESH_RATE;
    Settings_current.display.screenshot_raw = false;
    Settings_current.display.screenshot_border = true;
    Settings_current.display.screenshot_disable_gigascreen = false;

    Settings_current.hardware.model_id = MODEL_ZX_SPECTRUM_48K_ID;
    Settings_current.hardware.custom_model = SETTINGS_NO_CUSTOM_MODEL;
    Settings_current.hardware.custom_model_count = 0;

    Settings_current.devices.ay_3_8912 = false;
    Settings_current.devices.beta_disk = false;
    Settings_current.devices.tape_auto_start_stop = SETTINGS_DEFAULT_TAPE_AUTO_START_STOP;
    Settings_current.devices.tape_fast_loading = SETTINGS_DEFAULT_TAPE_FAST_LOADING;
    Settings_current.devices.tape_instant_loading = SETTINGS_DEFAULT_TAPE_INSTANT_LOADING;
    Settings_current.devices.tape_fast_loading_mute = SETTINGS_DEFAULT_TAPE_FAST_LOADING_MUTE;
    Settings_current.devices.tape_expand_blocks = SETTINGS_DEFAULT_TAPE_EXPAND_BLOCKS;
    Settings_current.devices.tape_archive_info_expanded = false;
    Settings_current.devices.auto_load_media = true;
    Settings_current.devices.kempston_mouse = false;
    Settings_current.devices.mouse_middle_button_capture = false;
    Settings_current.devices.divmmc = false;
    Settings_current.devices.divmmc_rom_path[0] = '\0';
    Settings_current.devices.divmmc_card_path[0] = '\0';
    Settings_current.devices.divmmc_card_read_only = false;
    Settings_current.devices.zx_printer = false;
    Settings_current.game_lookup = SETTINGS_GAME_LOOKUP_ASK;
    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        Settings_current.devices.joysticks[i].type = JOYSTICK_TYPE_NONE;
        Settings_current.devices.joysticks[i].path[0] = '\0';
    }

    Settings_current.sound.beeper_volume = SETTINGS_DEFAULT_SOUND_BEEPER_VOLUME;
    Settings_current.sound.ay_volume = SETTINGS_DEFAULT_SOUND_AY_VOLUME;
    Settings_current.sound.dac_volume = SETTINGS_DEFAULT_SOUND_DAC_VOLUME;
    Settings_current.sound.tape_volume = SETTINGS_DEFAULT_SOUND_TAPE_VOLUME;
    Settings_current.sound.disk_drive_volume = SETTINGS_DEFAULT_SOUND_DISK_DRIVE_VOLUME;
    Settings_current.sound.ay_stereo_mode = SETTINGS_DEFAULT_SOUND_AY_STEREO_MODE;
    Settings_current.sound.turbosound = SETTINGS_DEFAULT_SOUND_TURBOSOUND;
    Settings_current.sound.dac = SETTINGS_DEFAULT_SOUND_DAC;
    Settings_current.sound.speaker = SETTINGS_DEFAULT_SOUND_SPEAKER;

    Settings_current.quirks.floating_bus = SETTINGS_DEFAULT_QUIRKS_FLOATING_BUS;
    Settings_current.quirks.snow = SETTINGS_DEFAULT_QUIRKS_SNOW;
    Settings_current.quirks.flash_bug = SETTINGS_DEFAULT_QUIRKS_FLASH_BUG;
    Settings_current.quirks.inves_border_snow = SETTINGS_DEFAULT_QUIRKS_INVES_BORDER_SNOW;
    Settings_current.quirks.ghost_keys = SETTINGS_DEFAULT_QUIRKS_GHOST_KEYS;
    Settings_current.quirks.narrow_ink = SETTINGS_DEFAULT_QUIRKS_NARROW_INK;

    for (int i = 0; i < SHORTCUTS_ACTION_COUNT; i++)
    {
        Settings_current.shortcuts[i] = Shortcuts_get_default(i);
    }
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

// A shader that doesn't exist also leaves the value unchanged.
static void read_shader_id(const cJSON* object, const char* key, Display_ShaderId* shader_id)
{
    int value = *shader_id;
    read_int(object, key, &value, INT_MIN, INT_MAX);

    switch (value)
    {
        case DISPLAY_SHADER_ID_SHARP:
        case DISPLAY_SHADER_ID_BILINEAR:
        case DISPLAY_SHADER_ID_CRT_MONITOR_RGB:
        case DISPLAY_SHADER_ID_CRT_MONITOR_S_VIDEO:
        case DISPLAY_SHADER_ID_CRT_TV_COMPOSITE:
        case DISPLAY_SHADER_ID_CRT_TV_RF:
            *shader_id = value;
            break;
    }
}

// Copies the string of the key, cut to the size of the buffer. v0.4.0 and the older ones wrote the paths in cp1252
static void read_string(const cJSON* item, char* buffer, size_t size)
{
    if (cJSON_IsString(item))
    {
        char* converted = Code_page_is_utf8(item->valuestring) ? NULL : Code_page_cp1252_to_utf8(item->valuestring);
        Code_page_copy_utf8(buffer, size, converted != NULL ? converted : item->valuestring);
        free(converted);
    }
}

// The keys of a window layout are its name followed by Open, Pinned, Left, Top, Width and Height
static void read_layout(const cJSON* object, const char* name, Settings_WindowLayout* layout, int fields)
{
    char key[KEY_SIZE];
    if (fields & LAYOUT_STATE)
    {
        snprintf(key, sizeof(key), "%sOpen", name);
        read_bool(object, key, &layout->open);
        snprintf(key, sizeof(key), "%sPinned", name);
        read_bool(object, key, &layout->pinned);
    }
    snprintf(key, sizeof(key), "%sLeft", name);
    read_int(object, key, &layout->left, INT_MIN, INT_MAX);
    snprintf(key, sizeof(key), "%sTop", name);
    read_int(object, key, &layout->top, INT_MIN, INT_MAX);
    snprintf(key, sizeof(key), "%sWidth", name);
    read_int(object, key, &layout->width, INT_MIN, INT_MAX);
    if (fields & LAYOUT_HEIGHT)
    {
        snprintf(key, sizeof(key), "%sHeight", name);
        read_int(object, key, &layout->height, INT_MIN, INT_MAX);
    }
}

static void write_layout(cJSON* object, const char* name, const Settings_WindowLayout* layout, int fields)
{
    char key[KEY_SIZE];
    if (fields & LAYOUT_STATE)
    {
        snprintf(key, sizeof(key), "%sOpen", name);
        cJSON_AddBoolToObject(object, key, layout->open);
        snprintf(key, sizeof(key), "%sPinned", name);
        cJSON_AddBoolToObject(object, key, layout->pinned);
    }
    snprintf(key, sizeof(key), "%sLeft", name);
    cJSON_AddNumberToObject(object, key, layout->left);
    snprintf(key, sizeof(key), "%sTop", name);
    cJSON_AddNumberToObject(object, key, layout->top);
    snprintf(key, sizeof(key), "%sWidth", name);
    cJSON_AddNumberToObject(object, key, layout->width);
    if (fields & LAYOUT_HEIGHT)
    {
        snprintf(key, sizeof(key), "%sHeight", name);
        cJSON_AddNumberToObject(object, key, layout->height);
    }
}

// Whether one of the first actions has the shortcut, and the action can't share it
static bool is_shortcut_taken(const int* shortcuts, int count, Shortcuts_Action action, int shortcut)
{
    for (int i = 0; i < count; i++)
    {
        if (shortcuts[i] == shortcut && !Shortcuts_can_share(i, action))
        {
            return true;
        }
    }

    return false;
}

// An action that isn't in the file, as the ones of a later version, takes its default shortcut unless the user gave it to another one
static void read_shortcuts(const cJSON* object, int* shortcuts)
{
    bool is_read[SHORTCUTS_ACTION_COUNT] = { false };
    int read[SHORTCUTS_ACTION_COUNT] = { 0 };

    for (int i = 0; i < SHORTCUTS_ACTION_COUNT; i++)
    {
        const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, Shortcuts_get_setting(i));
        const int shortcut = cJSON_IsString(item) ? Shortcuts_parse(item->valuestring) : -1;
        if (shortcut != -1)
        {
            is_read[i] = true;
            read[i] = is_shortcut_taken(read, i, i, shortcut) ? 0 : shortcut;
        }
    }

    // The files of v0.6.1 and earlier: the default of fast forward was the one that the rewind has now. It moves to the new one if it's free
    if (!is_read[SHORTCUTS_ACTION_REWIND] && read[SHORTCUTS_ACTION_FAST_FORWARD] == Shortcuts_get_default(SHORTCUTS_ACTION_REWIND) &&
        !is_shortcut_taken(read, SHORTCUTS_ACTION_COUNT, SHORTCUTS_ACTION_FAST_FORWARD, Shortcuts_get_default(SHORTCUTS_ACTION_FAST_FORWARD)))
    {
        is_read[SHORTCUTS_ACTION_FAST_FORWARD] = false;
        read[SHORTCUTS_ACTION_FAST_FORWARD] = 0;
    }

    for (int i = 0; i < SHORTCUTS_ACTION_COUNT; i++)
    {
        if (!is_read[i] && !is_shortcut_taken(read, SHORTCUTS_ACTION_COUNT, i, Shortcuts_get_default(i)))
        {
            read[i] = Shortcuts_get_default(i);
        }
        shortcuts[i] = read[i];
    }
}

static void write_shortcuts(cJSON* object, const int* shortcuts)
{
    for (int i = 0; i < SHORTCUTS_ACTION_COUNT; i++)
    {
        char text[SHORTCUTS_TEXT_SIZE];
        Shortcuts_get_text(shortcuts[i], text, sizeof(text));
        cJSON_AddStringToObject(object, Shortcuts_get_setting(i), text);
    }
}

// A model without a known base is left out, so the index of the selected one can change
static void read_custom_models(const cJSON* object, Settings_Hardware* hardware)
{
    int selected = SETTINGS_NO_CUSTOM_MODEL;
    read_int(object, "customModel", &selected, INT_MIN, INT_MAX);

    int index = -1;
    const cJSON* item = NULL;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(object, "customModels"))
    {
        index++;
        if (hardware->custom_model_count == SETTINGS_CUSTOM_MODELS_MAX)
        {
            break;
        }

        int base_id = 0;
        read_int(item, "baseModelId", &base_id, INT_MIN, INT_MAX);
        const Model_Info* base = Model_get_info((Model_Id)base_id);
        if ((int)base->id != base_id)
        {
            continue;
        }

        Settings_CustomModel* model = &hardware->custom_models[hardware->custom_model_count];
        *model = (Settings_CustomModel){ .name = SETTINGS_DEFAULT_CUSTOM_MODEL_NAME, .base_id = base->id, .ay_3_8912 = base->ay_3_8912, .beta_disk = base->beta_disk };
        read_string(cJSON_GetObjectItemCaseSensitive(item, "name"), model->name, sizeof(model->name));
        read_bool(item, "ay-3-8912", &model->ay_3_8912);
        read_bool(item, "betaDisk", &model->beta_disk);

        int page = 0;
        const cJSON* path = NULL;
        cJSON_ArrayForEach(path, cJSON_GetObjectItemCaseSensitive(item, "romPaths"))
        {
            if (page == MODEL_ROM_PAGES_MAX)
            {
                break;
            }
            read_string(path, model->rom_paths[page++], sizeof(model->rom_paths[0]));
        }

        if (index == selected)
        {
            hardware->custom_model = hardware->custom_model_count;
            hardware->model_id = base->id;
        }
        hardware->custom_model_count++;
    }
}

static void write_custom_models(cJSON* object, const Settings_Hardware* hardware)
{
    cJSON_AddNumberToObject(object, "customModel", hardware->custom_model);

    cJSON* models = cJSON_AddArrayToObject(object, "customModels");
    for (int i = 0; i < hardware->custom_model_count; i++)
    {
        const Settings_CustomModel* model = &hardware->custom_models[i];
        cJSON* item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "name", model->name);
        cJSON_AddNumberToObject(item, "baseModelId", model->base_id);
        cJSON_AddBoolToObject(item, "ay-3-8912", model->ay_3_8912);
        cJSON_AddBoolToObject(item, "betaDisk", model->beta_disk);

        cJSON* paths = cJSON_AddArrayToObject(item, "romPaths");
        for (int page = 0; page < MODEL_ROM_PAGES_MAX; page++)
        {
            cJSON_AddItemToArray(paths, cJSON_CreateString(model->rom_paths[page]));
        }
        cJSON_AddItemToArray(models, item);
    }
}

void Settings_delete_custom_model(int index)
{
    Settings_Hardware* hardware = &Settings_current.hardware;

    hardware->custom_model_count--;
    for (int i = index; i < hardware->custom_model_count; i++)
    {
        hardware->custom_models[i] = hardware->custom_models[i + 1];
    }

    if (hardware->custom_model == index)
    {
        hardware->custom_model = SETTINGS_NO_CUSTOM_MODEL;
    }
    else if (hardware->custom_model > index)
    {
        hardware->custom_model--;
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
            read_int(windows, "mainStatus", &w->main_status, INT_MIN, INT_MAX);
            read_int(windows, "mainLeft", &w->main_left, INT_MIN, INT_MAX);
            read_int(windows, "mainTop", &w->main_top, INT_MIN, INT_MAX);
            read_int(windows, "mainWidth", &w->main_width, INT_MIN, INT_MAX);
            read_int(windows, "mainHeight", &w->main_height, INT_MIN, INT_MAX);
            read_int(windows, "uiStatus", &w->ui_status, INT_MIN, INT_MAX);
            read_int(windows, "uiLeft", &w->ui_left, INT_MIN, INT_MAX);
            read_int(windows, "uiTop", &w->ui_top, INT_MIN, INT_MAX);
            read_int(windows, "uiWidth", &w->ui_width, INT_MIN, INT_MAX);
            read_int(windows, "uiHeight", &w->ui_height, INT_MIN, INT_MAX);
            read_bool(windows, "topMenuPinned", &w->top_menu_pinned);
            read_bool(windows, "rzxInfoExpanded", &w->rzx_info_expanded);

            read_layout(windows, "tapeManager", &w->tape_manager, LAYOUT_STATE | LAYOUT_HEIGHT);
            read_layout(windows, "diskManager", &w->disk_manager, LAYOUT_STATE);
            read_layout(windows, "soundManager", &w->sound_manager, LAYOUT_STATE);
            read_layout(windows, "rzxManager", &w->rzx_manager, LAYOUT_STATE);
            read_layout(windows, "keyboard", &w->keyboard, LAYOUT_STATE);
            read_layout(windows, "debugger", &w->debugger, LAYOUT_STATE | LAYOUT_HEIGHT);
            read_layout(windows, "memorySearch", &w->memory_search, LAYOUT_STATE | LAYOUT_HEIGHT);
            read_layout(windows, "cardManager", &w->card_manager, LAYOUT_STATE);
            read_layout(windows, "printer", &w->printer, LAYOUT_STATE | LAYOUT_HEIGHT);
            read_layout(windows, "openFile", &w->open_file, LAYOUT_HEIGHT);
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
            Settings_current.hardware.model_id = Model_get_info(Settings_current.hardware.model_id)->id; // The 48K if it doesn't exist
            read_custom_models(hardware, &Settings_current.hardware);
        }

        const cJSON* display = cJSON_GetObjectItemCaseSensitive(root, "display");
        if (display)
        {
            Settings_Display* d = &Settings_current.display;
            read_int(display, "horizontalBorderSize", &d->horizontal_border_size, 0, ULA_FRAME_BORDER);
            read_int(display, "verticalBorderSize", &d->vertical_border_size, 0, ULA_FRAME_BORDER);
            read_shader_id(display, "shaderId", &d->shader_id);
            read_bool(display, "scanlines", &d->scanlines);
            read_bool(display, "ulaplus", &d->ulaplus);
            read_int(display, "jailbars", &d->jailbars, 0, SETTINGS_DISPLAY_NOISE_LEVELS);
            read_int(display, "busNoise", &d->bus_noise, 0, SETTINGS_DISPLAY_NOISE_LEVELS);
            read_int(display, "powerRipple", &d->power_ripple, 0, SETTINGS_DISPLAY_NOISE_LEVELS);
            read_int(display, "gigascreen", (int*)&d->gigascreen, SETTINGS_GIGASCREEN_OFF, SETTINGS_GIGASCREEN_HIGH);
            read_int(display, "uiScale", &d->ui_scale, 0, SETTINGS_DISPLAY_UI_SCALE_MAX);
            read_bool(display, "fullScreen", &d->full_screen);
            read_bool(display, "checkRefreshRate", &d->check_refresh_rate);
            read_bool(display, "screenshotRaw", &d->screenshot_raw);
            read_bool(display, "screenshotBorder", &d->screenshot_border);
            read_bool(display, "screenshotDisableGigascreen", &d->screenshot_disable_gigascreen);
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
            read_bool(devices, "tapeFastLoadingMute", &d->tape_fast_loading_mute);
            read_bool(devices, "tapeExpandBlocks", &d->tape_expand_blocks);
            read_bool(devices, "tapeArchiveInfoExpanded", &d->tape_archive_info_expanded);
            read_bool(devices, "autoLoadMedia", &d->auto_load_media);
            read_bool(devices, "kempstonMouse", &d->kempston_mouse);
            read_bool(devices, "mouseMiddleButtonCapture", &d->mouse_middle_button_capture);
            read_bool(devices, "divmmc", &d->divmmc);
            read_string(cJSON_GetObjectItemCaseSensitive(devices, "divmmcRomPath"), d->divmmc_rom_path, sizeof(d->divmmc_rom_path));
            read_string(cJSON_GetObjectItemCaseSensitive(devices, "divmmcCardPath"), d->divmmc_card_path, sizeof(d->divmmc_card_path));
            read_bool(devices, "divmmcCardReadOnly", &d->divmmc_card_read_only);
            read_bool(devices, "zxPrinter", &d->zx_printer);
            read_int(devices, "joystick1Type", (int*)&d->joysticks[0].type, JOYSTICK_TYPE_NONE, JOYSTICK_TYPE_COUNT - 1);
            read_int(devices, "joystick2Type", (int*)&d->joysticks[1].type, JOYSTICK_TYPE_NONE, JOYSTICK_TYPE_COUNT - 1);
            read_string(cJSON_GetObjectItemCaseSensitive(devices, "joystick1Path"), d->joysticks[0].path, sizeof(d->joysticks[0].path));
            read_string(cJSON_GetObjectItemCaseSensitive(devices, "joystick2Path"), d->joysticks[1].path, sizeof(d->joysticks[1].path));
        }

        const cJSON* sound = cJSON_GetObjectItemCaseSensitive(root, "sound");
        if (sound)
        {
            Settings_Sound* s = &Settings_current.sound;
            read_int(sound, "beeperVolume", &s->beeper_volume, 0, 100);
            read_int(sound, "ayVolume", &s->ay_volume, 0, 100);
            read_int(sound, "dacVolume", &s->dac_volume, 0, 100);
            read_int(sound, "tapeVolume", &s->tape_volume, 0, 100);
            read_int(sound, "diskDriveVolume", &s->disk_drive_volume, 0, 100);
            read_int(sound, "ayStereoMode", (int*)&s->ay_stereo_mode, SETTINGS_AY_STEREO_MODE_ACB, SETTINGS_AY_STEREO_MODE_MONO);
            read_bool(sound, "turbosound", &s->turbosound);
            read_int(sound, "dac", (int*)&s->dac, SETTINGS_DAC_OFF, SETTINGS_DAC_SPECDRUM);
            read_int(sound, "speaker", (int*)&s->speaker, SETTINGS_SPEAKER_OFF, SETTINGS_SPEAKER_TV);
        }

        const cJSON* quirks = cJSON_GetObjectItemCaseSensitive(root, "quirks");
        if (quirks)
        {
            Settings_Quirks* q = &Settings_current.quirks;
            read_bool(quirks, "floatingBus", &q->floating_bus);
            read_bool(quirks, "snow", &q->snow);
            read_bool(quirks, "flashBug", &q->flash_bug);
            read_bool(quirks, "invesBorderSnow", &q->inves_border_snow);
            read_bool(quirks, "ghostKeys", &q->ghost_keys);
            read_bool(quirks, "narrowInk", &q->narrow_ink);
        }

        const cJSON* game_lookup = cJSON_GetObjectItemCaseSensitive(root, "gameLookup");
        if (cJSON_IsBool(game_lookup))
        {
            Settings_current.game_lookup = cJSON_IsTrue(game_lookup) ? SETTINGS_GAME_LOOKUP_ON : SETTINGS_GAME_LOOKUP_OFF;
        }

        const cJSON* shortcuts = cJSON_GetObjectItemCaseSensitive(root, "shortcuts");
        if (shortcuts)
        {
            read_shortcuts(shortcuts, Settings_current.shortcuts);
        }
    }

    cJSON_Delete(root);
    free(json_string);
}

bool Settings_save(void)
{
    cJSON* root = cJSON_CreateObject();
    if (!root)
    {
        return false;
    }

    cJSON* windows = cJSON_AddObjectToObject(root, "windows");
    cJSON_AddBoolToObject(windows, "uiDetached", Settings_current.windows.ui_detached);
    cJSON_AddNumberToObject(windows, "mainStatus", Settings_current.windows.main_status);
    cJSON_AddNumberToObject(windows, "mainLeft", Settings_current.windows.main_left);
    cJSON_AddNumberToObject(windows, "mainTop", Settings_current.windows.main_top);
    cJSON_AddNumberToObject(windows, "mainWidth", Settings_current.windows.main_width);
    cJSON_AddNumberToObject(windows, "mainHeight", Settings_current.windows.main_height);
    cJSON_AddNumberToObject(windows, "uiStatus", Settings_current.windows.ui_status);
    cJSON_AddNumberToObject(windows, "uiLeft", Settings_current.windows.ui_left);
    cJSON_AddNumberToObject(windows, "uiTop", Settings_current.windows.ui_top);
    cJSON_AddNumberToObject(windows, "uiWidth", Settings_current.windows.ui_width);
    cJSON_AddNumberToObject(windows, "uiHeight", Settings_current.windows.ui_height);
    cJSON_AddBoolToObject(windows, "topMenuPinned", Settings_current.windows.top_menu_pinned);
    cJSON_AddBoolToObject(windows, "rzxInfoExpanded", Settings_current.windows.rzx_info_expanded);
    write_layout(windows, "tapeManager", &Settings_current.windows.tape_manager, LAYOUT_STATE | LAYOUT_HEIGHT);
    write_layout(windows, "diskManager", &Settings_current.windows.disk_manager, LAYOUT_STATE);
    write_layout(windows, "soundManager", &Settings_current.windows.sound_manager, LAYOUT_STATE);
    write_layout(windows, "rzxManager", &Settings_current.windows.rzx_manager, LAYOUT_STATE);
    write_layout(windows, "keyboard", &Settings_current.windows.keyboard, LAYOUT_STATE);
    write_layout(windows, "debugger", &Settings_current.windows.debugger, LAYOUT_STATE | LAYOUT_HEIGHT);
    write_layout(windows, "memorySearch", &Settings_current.windows.memory_search, LAYOUT_STATE | LAYOUT_HEIGHT);
    write_layout(windows, "cardManager", &Settings_current.windows.card_manager, LAYOUT_STATE);
    write_layout(windows, "printer", &Settings_current.windows.printer, LAYOUT_STATE | LAYOUT_HEIGHT);
    write_layout(windows, "openFile", &Settings_current.windows.open_file, LAYOUT_HEIGHT);
    cJSON_AddStringToObject(windows, "openFilePath", Settings_current.windows.open_file_path);

    cJSON* open_file_recent_paths = cJSON_AddArrayToObject(windows, "openFileRecentPaths");
    for (int i = 0; i < SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES; i++)
    {
        cJSON_AddItemToArray(open_file_recent_paths, cJSON_CreateString(Settings_current.windows.open_file_recent_paths[i]));
    }

    cJSON* hardware = cJSON_AddObjectToObject(root, "hardware");
    cJSON_AddNumberToObject(hardware, "modelId", Settings_current.hardware.model_id);
    write_custom_models(hardware, &Settings_current.hardware);

    cJSON* display = cJSON_AddObjectToObject(root, "display");
    cJSON_AddNumberToObject(display, "horizontalBorderSize", Settings_current.display.horizontal_border_size);
    cJSON_AddNumberToObject(display, "verticalBorderSize", Settings_current.display.vertical_border_size);
    cJSON_AddNumberToObject(display, "shaderId", Settings_current.display.shader_id);
    cJSON_AddBoolToObject(display, "scanlines", Settings_current.display.scanlines);
    cJSON_AddBoolToObject(display, "ulaplus", Settings_current.display.ulaplus);
    cJSON_AddNumberToObject(display, "jailbars", Settings_current.display.jailbars);
    cJSON_AddNumberToObject(display, "busNoise", Settings_current.display.bus_noise);
    cJSON_AddNumberToObject(display, "powerRipple", Settings_current.display.power_ripple);
    cJSON_AddNumberToObject(display, "gigascreen", Settings_current.display.gigascreen);
    cJSON_AddNumberToObject(display, "uiScale", Settings_current.display.ui_scale);
    cJSON_AddBoolToObject(display, "fullScreen", Settings_current.display.full_screen);
    cJSON_AddBoolToObject(display, "checkRefreshRate", Settings_current.display.check_refresh_rate);
    cJSON_AddBoolToObject(display, "screenshotRaw", Settings_current.display.screenshot_raw);
    cJSON_AddBoolToObject(display, "screenshotBorder", Settings_current.display.screenshot_border);
    cJSON_AddBoolToObject(display, "screenshotDisableGigascreen", Settings_current.display.screenshot_disable_gigascreen);

    cJSON* devices = cJSON_AddObjectToObject(root, "devices");
    cJSON_AddBoolToObject(devices, "ay-3-8912", Settings_current.devices.ay_3_8912);
    cJSON_AddBoolToObject(devices, "betaDisk", Settings_current.devices.beta_disk);
    cJSON_AddBoolToObject(devices, "tapeAutoStartStop", Settings_current.devices.tape_auto_start_stop);
    cJSON_AddBoolToObject(devices, "tapeFastLoading", Settings_current.devices.tape_fast_loading);
    cJSON_AddBoolToObject(devices, "tapeInstantLoading", Settings_current.devices.tape_instant_loading);
    cJSON_AddBoolToObject(devices, "tapeFastLoadingMute", Settings_current.devices.tape_fast_loading_mute);
    cJSON_AddBoolToObject(devices, "tapeExpandBlocks", Settings_current.devices.tape_expand_blocks);
    cJSON_AddBoolToObject(devices, "tapeArchiveInfoExpanded", Settings_current.devices.tape_archive_info_expanded);
    cJSON_AddBoolToObject(devices, "autoLoadMedia", Settings_current.devices.auto_load_media);
    cJSON_AddBoolToObject(devices, "kempstonMouse", Settings_current.devices.kempston_mouse);
    cJSON_AddBoolToObject(devices, "mouseMiddleButtonCapture", Settings_current.devices.mouse_middle_button_capture);
    cJSON_AddBoolToObject(devices, "divmmc", Settings_current.devices.divmmc);
    cJSON_AddStringToObject(devices, "divmmcRomPath", Settings_current.devices.divmmc_rom_path);
    cJSON_AddStringToObject(devices, "divmmcCardPath", Settings_current.devices.divmmc_card_path);
    cJSON_AddBoolToObject(devices, "divmmcCardReadOnly", Settings_current.devices.divmmc_card_read_only);
    cJSON_AddBoolToObject(devices, "zxPrinter", Settings_current.devices.zx_printer);
    cJSON_AddNumberToObject(devices, "joystick1Type", Settings_current.devices.joysticks[0].type);
    cJSON_AddNumberToObject(devices, "joystick2Type", Settings_current.devices.joysticks[1].type);
    cJSON_AddStringToObject(devices, "joystick1Path", Settings_current.devices.joysticks[0].path);
    cJSON_AddStringToObject(devices, "joystick2Path", Settings_current.devices.joysticks[1].path);

    cJSON* sound = cJSON_AddObjectToObject(root, "sound");
    cJSON_AddNumberToObject(sound, "beeperVolume", Settings_current.sound.beeper_volume);
    cJSON_AddNumberToObject(sound, "ayVolume", Settings_current.sound.ay_volume);
    cJSON_AddNumberToObject(sound, "dacVolume", Settings_current.sound.dac_volume);
    cJSON_AddNumberToObject(sound, "tapeVolume", Settings_current.sound.tape_volume);
    cJSON_AddNumberToObject(sound, "diskDriveVolume", Settings_current.sound.disk_drive_volume);
    cJSON_AddNumberToObject(sound, "ayStereoMode", Settings_current.sound.ay_stereo_mode);
    cJSON_AddBoolToObject(sound, "turbosound", Settings_current.sound.turbosound);
    cJSON_AddNumberToObject(sound, "dac", Settings_current.sound.dac);
    cJSON_AddNumberToObject(sound, "speaker", Settings_current.sound.speaker);

    cJSON* quirks = cJSON_AddObjectToObject(root, "quirks");
    cJSON_AddBoolToObject(quirks, "floatingBus", Settings_current.quirks.floating_bus);
    cJSON_AddBoolToObject(quirks, "snow", Settings_current.quirks.snow);
    cJSON_AddBoolToObject(quirks, "flashBug", Settings_current.quirks.flash_bug);
    cJSON_AddBoolToObject(quirks, "invesBorderSnow", Settings_current.quirks.inves_border_snow);
    cJSON_AddBoolToObject(quirks, "ghostKeys", Settings_current.quirks.ghost_keys);
    cJSON_AddBoolToObject(quirks, "narrowInk", Settings_current.quirks.narrow_ink);

    if (Settings_current.game_lookup != SETTINGS_GAME_LOOKUP_ASK)
    {
        cJSON_AddBoolToObject(root, "gameLookup", Settings_current.game_lookup == SETTINGS_GAME_LOOKUP_ON);
    }

    cJSON* shortcuts = cJSON_AddObjectToObject(root, "shortcuts");
    write_shortcuts(shortcuts, Settings_current.shortcuts);

    char* json_string = cJSON_Print(root);

    cJSON_Delete(root);

    if (json_string == NULL)
    {
        return false;
    }

    Paths_create_folders(Paths_settings);

    const bool saved = File_write(Paths_settings, json_string, strlen(json_string)) == FILE_WRITE_OK;
    free(json_string);
    return saved;
}
