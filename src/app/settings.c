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

static void read_windows(const cJSON* object, Settings_Windows* windows)
{
    read_bool(object, "uiDetached", &windows->ui_detached);
    read_int(object, "mainStatus", &windows->main_status, INT_MIN, INT_MAX);
    read_int(object, "mainLeft", &windows->main_left, INT_MIN, INT_MAX);
    read_int(object, "mainTop", &windows->main_top, INT_MIN, INT_MAX);
    read_int(object, "mainWidth", &windows->main_width, INT_MIN, INT_MAX);
    read_int(object, "mainHeight", &windows->main_height, INT_MIN, INT_MAX);
    read_int(object, "uiStatus", &windows->ui_status, INT_MIN, INT_MAX);
    read_int(object, "uiLeft", &windows->ui_left, INT_MIN, INT_MAX);
    read_int(object, "uiTop", &windows->ui_top, INT_MIN, INT_MAX);
    read_int(object, "uiWidth", &windows->ui_width, INT_MIN, INT_MAX);
    read_int(object, "uiHeight", &windows->ui_height, INT_MIN, INT_MAX);
    read_bool(object, "topMenuPinned", &windows->top_menu_pinned);
    read_bool(object, "rzxInfoExpanded", &windows->rzx_info_expanded);

    read_layout(object, "tapeManager", &windows->tape_manager, LAYOUT_STATE | LAYOUT_HEIGHT);
    read_layout(object, "diskManager", &windows->disk_manager, LAYOUT_STATE);
    read_layout(object, "soundManager", &windows->sound_manager, LAYOUT_STATE);
    read_layout(object, "rzxManager", &windows->rzx_manager, LAYOUT_STATE);
    read_layout(object, "keyboard", &windows->keyboard, LAYOUT_STATE);
    read_layout(object, "debugger", &windows->debugger, LAYOUT_STATE | LAYOUT_HEIGHT);
    read_layout(object, "memorySearch", &windows->memory_search, LAYOUT_STATE | LAYOUT_HEIGHT);
    read_layout(object, "cardManager", &windows->card_manager, LAYOUT_STATE);
    read_layout(object, "printer", &windows->printer, LAYOUT_STATE | LAYOUT_HEIGHT);
    read_layout(object, "openFile", &windows->open_file, LAYOUT_HEIGHT);
    read_string(cJSON_GetObjectItemCaseSensitive(object, "openFilePath"), windows->open_file_path, sizeof(windows->open_file_path));

    int i = 0;
    const cJSON* entry = NULL;
    cJSON_ArrayForEach(entry, cJSON_GetObjectItemCaseSensitive(object, "openFileRecentPaths"))
    {
        if (i == SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES)
        {
            break;
        }
        read_string(entry, windows->open_file_recent_paths[i++], sizeof(windows->open_file_recent_paths[0]));
    }
}

static void write_windows(cJSON* object, const Settings_Windows* windows)
{
    cJSON_AddBoolToObject(object, "uiDetached", windows->ui_detached);
    cJSON_AddNumberToObject(object, "mainStatus", windows->main_status);
    cJSON_AddNumberToObject(object, "mainLeft", windows->main_left);
    cJSON_AddNumberToObject(object, "mainTop", windows->main_top);
    cJSON_AddNumberToObject(object, "mainWidth", windows->main_width);
    cJSON_AddNumberToObject(object, "mainHeight", windows->main_height);
    cJSON_AddNumberToObject(object, "uiStatus", windows->ui_status);
    cJSON_AddNumberToObject(object, "uiLeft", windows->ui_left);
    cJSON_AddNumberToObject(object, "uiTop", windows->ui_top);
    cJSON_AddNumberToObject(object, "uiWidth", windows->ui_width);
    cJSON_AddNumberToObject(object, "uiHeight", windows->ui_height);
    cJSON_AddBoolToObject(object, "topMenuPinned", windows->top_menu_pinned);
    cJSON_AddBoolToObject(object, "rzxInfoExpanded", windows->rzx_info_expanded);
    write_layout(object, "tapeManager", &windows->tape_manager, LAYOUT_STATE | LAYOUT_HEIGHT);
    write_layout(object, "diskManager", &windows->disk_manager, LAYOUT_STATE);
    write_layout(object, "soundManager", &windows->sound_manager, LAYOUT_STATE);
    write_layout(object, "rzxManager", &windows->rzx_manager, LAYOUT_STATE);
    write_layout(object, "keyboard", &windows->keyboard, LAYOUT_STATE);
    write_layout(object, "debugger", &windows->debugger, LAYOUT_STATE | LAYOUT_HEIGHT);
    write_layout(object, "memorySearch", &windows->memory_search, LAYOUT_STATE | LAYOUT_HEIGHT);
    write_layout(object, "cardManager", &windows->card_manager, LAYOUT_STATE);
    write_layout(object, "printer", &windows->printer, LAYOUT_STATE | LAYOUT_HEIGHT);
    write_layout(object, "openFile", &windows->open_file, LAYOUT_HEIGHT);
    cJSON_AddStringToObject(object, "openFilePath", windows->open_file_path);

    cJSON* open_file_recent_paths = cJSON_AddArrayToObject(object, "openFileRecentPaths");
    for (int i = 0; i < SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES; i++)
    {
        cJSON_AddItemToArray(open_file_recent_paths, cJSON_CreateString(windows->open_file_recent_paths[i]));
    }
}

static void read_hardware(const cJSON* object, Settings_Hardware* hardware)
{
    read_int(object, "modelId", (int*)&hardware->model_id, INT_MIN, INT_MAX);
    hardware->model_id = Model_get_info(hardware->model_id)->id; // The 48K if it doesn't exist
    read_custom_models(object, hardware);
}

static void write_hardware(cJSON* object, const Settings_Hardware* hardware)
{
    cJSON_AddNumberToObject(object, "modelId", hardware->model_id);
    write_custom_models(object, hardware);
}

static void read_display(const cJSON* object, Settings_Display* display)
{
    read_int(object, "horizontalBorderSize", &display->horizontal_border_size, 0, ULA_FRAME_BORDER);
    read_int(object, "verticalBorderSize", &display->vertical_border_size, 0, ULA_FRAME_BORDER);
    read_shader_id(object, "shaderId", &display->shader_id);
    read_bool(object, "scanlines", &display->scanlines);
    read_bool(object, "ulaplus", &display->ulaplus);
    read_int(object, "jailbars", &display->jailbars, 0, SETTINGS_DISPLAY_NOISE_LEVELS);
    read_int(object, "busNoise", &display->bus_noise, 0, SETTINGS_DISPLAY_NOISE_LEVELS);
    read_int(object, "powerRipple", &display->power_ripple, 0, SETTINGS_DISPLAY_NOISE_LEVELS);
    read_int(object, "gigascreen", (int*)&display->gigascreen, SETTINGS_GIGASCREEN_OFF, SETTINGS_GIGASCREEN_HIGH);
    read_int(object, "runAhead", &display->run_ahead, 0, SETTINGS_DISPLAY_RUN_AHEAD_MAX);
    read_int(object, "uiScale", &display->ui_scale, 0, SETTINGS_DISPLAY_UI_SCALE_MAX);
    read_bool(object, "fullScreen", &display->full_screen);
    read_bool(object, "checkRefreshRate", &display->check_refresh_rate);
    read_bool(object, "screenshotRaw", &display->screenshot_raw);
    read_bool(object, "screenshotBorder", &display->screenshot_border);
    read_bool(object, "screenshotDisableGigascreen", &display->screenshot_disable_gigascreen);
}

static void write_display(cJSON* object, const Settings_Display* display)
{
    cJSON_AddNumberToObject(object, "horizontalBorderSize", display->horizontal_border_size);
    cJSON_AddNumberToObject(object, "verticalBorderSize", display->vertical_border_size);
    cJSON_AddNumberToObject(object, "shaderId", display->shader_id);
    cJSON_AddBoolToObject(object, "scanlines", display->scanlines);
    cJSON_AddBoolToObject(object, "ulaplus", display->ulaplus);
    cJSON_AddNumberToObject(object, "jailbars", display->jailbars);
    cJSON_AddNumberToObject(object, "busNoise", display->bus_noise);
    cJSON_AddNumberToObject(object, "powerRipple", display->power_ripple);
    cJSON_AddNumberToObject(object, "gigascreen", display->gigascreen);
    cJSON_AddNumberToObject(object, "runAhead", display->run_ahead);
    cJSON_AddNumberToObject(object, "uiScale", display->ui_scale);
    cJSON_AddBoolToObject(object, "fullScreen", display->full_screen);
    cJSON_AddBoolToObject(object, "checkRefreshRate", display->check_refresh_rate);
    cJSON_AddBoolToObject(object, "screenshotRaw", display->screenshot_raw);
    cJSON_AddBoolToObject(object, "screenshotBorder", display->screenshot_border);
    cJSON_AddBoolToObject(object, "screenshotDisableGigascreen", display->screenshot_disable_gigascreen);
}

static void read_devices(const cJSON* object, Settings_Devices* devices)
{
    read_bool(object, "ay-3-8912", &devices->ay_3_8912);
    read_bool(object, "betaDisk", &devices->beta_disk);
    read_bool(object, "tapeAutoStartStop", &devices->tape_auto_start_stop);
    read_bool(object, "tapeFastLoading", &devices->tape_fast_loading);
    read_bool(object, "tapeInstantLoading", &devices->tape_instant_loading);
    read_bool(object, "tapeFastLoadingMute", &devices->tape_fast_loading_mute);
    read_bool(object, "tapeExpandBlocks", &devices->tape_expand_blocks);
    read_bool(object, "tapeArchiveInfoExpanded", &devices->tape_archive_info_expanded);
    read_bool(object, "autoLoadMedia", &devices->auto_load_media);
    read_bool(object, "kempstonMouse", &devices->kempston_mouse);
    read_bool(object, "mouseMiddleButtonCapture", &devices->mouse_middle_button_capture);
    read_bool(object, "divmmc", &devices->divmmc);
    read_string(cJSON_GetObjectItemCaseSensitive(object, "divmmcRomPath"), devices->divmmc_rom_path, sizeof(devices->divmmc_rom_path));
    read_string(cJSON_GetObjectItemCaseSensitive(object, "divmmcCardPath"), devices->divmmc_card_path, sizeof(devices->divmmc_card_path));
    read_bool(object, "divmmcCardReadOnly", &devices->divmmc_card_read_only);
    read_bool(object, "zxPrinter", &devices->zx_printer);
    read_int(object, "joystick1Type", (int*)&devices->joysticks[0].type, JOYSTICK_TYPE_NONE, JOYSTICK_TYPE_COUNT - 1);
    read_int(object, "joystick2Type", (int*)&devices->joysticks[1].type, JOYSTICK_TYPE_NONE, JOYSTICK_TYPE_COUNT - 1);
    read_string(cJSON_GetObjectItemCaseSensitive(object, "joystick1Path"), devices->joysticks[0].path, sizeof(devices->joysticks[0].path));
    read_string(cJSON_GetObjectItemCaseSensitive(object, "joystick2Path"), devices->joysticks[1].path, sizeof(devices->joysticks[1].path));
    read_int(object, "autofire", (int*)&devices->autofire, SETTINGS_AUTOFIRE_OFF, SETTINGS_AUTOFIRE_COUNT - 1);
}

static void write_devices(cJSON* object, const Settings_Devices* devices)
{
    cJSON_AddBoolToObject(object, "ay-3-8912", devices->ay_3_8912);
    cJSON_AddBoolToObject(object, "betaDisk", devices->beta_disk);
    cJSON_AddBoolToObject(object, "tapeAutoStartStop", devices->tape_auto_start_stop);
    cJSON_AddBoolToObject(object, "tapeFastLoading", devices->tape_fast_loading);
    cJSON_AddBoolToObject(object, "tapeInstantLoading", devices->tape_instant_loading);
    cJSON_AddBoolToObject(object, "tapeFastLoadingMute", devices->tape_fast_loading_mute);
    cJSON_AddBoolToObject(object, "tapeExpandBlocks", devices->tape_expand_blocks);
    cJSON_AddBoolToObject(object, "tapeArchiveInfoExpanded", devices->tape_archive_info_expanded);
    cJSON_AddBoolToObject(object, "autoLoadMedia", devices->auto_load_media);
    cJSON_AddBoolToObject(object, "kempstonMouse", devices->kempston_mouse);
    cJSON_AddBoolToObject(object, "mouseMiddleButtonCapture", devices->mouse_middle_button_capture);
    cJSON_AddBoolToObject(object, "divmmc", devices->divmmc);
    cJSON_AddStringToObject(object, "divmmcRomPath", devices->divmmc_rom_path);
    cJSON_AddStringToObject(object, "divmmcCardPath", devices->divmmc_card_path);
    cJSON_AddBoolToObject(object, "divmmcCardReadOnly", devices->divmmc_card_read_only);
    cJSON_AddBoolToObject(object, "zxPrinter", devices->zx_printer);
    cJSON_AddNumberToObject(object, "joystick1Type", devices->joysticks[0].type);
    cJSON_AddNumberToObject(object, "joystick2Type", devices->joysticks[1].type);
    cJSON_AddStringToObject(object, "joystick1Path", devices->joysticks[0].path);
    cJSON_AddStringToObject(object, "joystick2Path", devices->joysticks[1].path);
    cJSON_AddNumberToObject(object, "autofire", devices->autofire);
}

static void read_sound(const cJSON* object, Settings_Sound* sound)
{
    read_int(object, "beeperVolume", &sound->beeper_volume, 0, 100);
    read_int(object, "ayVolume", &sound->ay_volume, 0, 100);
    read_int(object, "dacVolume", &sound->dac_volume, 0, 100);
    read_int(object, "tapeVolume", &sound->tape_volume, 0, 100);
    read_int(object, "diskDriveVolume", &sound->disk_drive_volume, 0, 100);
    read_int(object, "ayStereoMode", (int*)&sound->ay_stereo_mode, SETTINGS_AY_STEREO_MODE_ACB, SETTINGS_AY_STEREO_MODE_MONO);
    read_bool(object, "turbosound", &sound->turbosound);
    read_int(object, "dac", (int*)&sound->dac, SETTINGS_DAC_OFF, SETTINGS_DAC_SPECDRUM);
    read_int(object, "speaker", (int*)&sound->speaker, SETTINGS_SPEAKER_OFF, SETTINGS_SPEAKER_TV);
}

static void write_sound(cJSON* object, const Settings_Sound* sound)
{
    cJSON_AddNumberToObject(object, "beeperVolume", sound->beeper_volume);
    cJSON_AddNumberToObject(object, "ayVolume", sound->ay_volume);
    cJSON_AddNumberToObject(object, "dacVolume", sound->dac_volume);
    cJSON_AddNumberToObject(object, "tapeVolume", sound->tape_volume);
    cJSON_AddNumberToObject(object, "diskDriveVolume", sound->disk_drive_volume);
    cJSON_AddNumberToObject(object, "ayStereoMode", sound->ay_stereo_mode);
    cJSON_AddBoolToObject(object, "turbosound", sound->turbosound);
    cJSON_AddNumberToObject(object, "dac", sound->dac);
    cJSON_AddNumberToObject(object, "speaker", sound->speaker);
}

static void read_quirks(const cJSON* object, Settings_Quirks* quirks)
{
    read_bool(object, "floatingBus", &quirks->floating_bus);
    read_bool(object, "snow", &quirks->snow);
    read_bool(object, "flashBug", &quirks->flash_bug);
    read_bool(object, "invesBorderSnow", &quirks->inves_border_snow);
    read_bool(object, "ghostKeys", &quirks->ghost_keys);
    read_bool(object, "narrowInk", &quirks->narrow_ink);
    read_bool(object, "earFade", &quirks->ear_fade);
    read_bool(object, "lateTimings", &quirks->late_timings);
}

static void write_quirks(cJSON* object, const Settings_Quirks* quirks)
{
    cJSON_AddBoolToObject(object, "floatingBus", quirks->floating_bus);
    cJSON_AddBoolToObject(object, "snow", quirks->snow);
    cJSON_AddBoolToObject(object, "flashBug", quirks->flash_bug);
    cJSON_AddBoolToObject(object, "invesBorderSnow", quirks->inves_border_snow);
    cJSON_AddBoolToObject(object, "ghostKeys", quirks->ghost_keys);
    cJSON_AddBoolToObject(object, "narrowInk", quirks->narrow_ink);
    cJSON_AddBoolToObject(object, "earFade", quirks->ear_fade);
    cJSON_AddBoolToObject(object, "lateTimings", quirks->late_timings);
}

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
    Settings_current.display.run_ahead = SETTINGS_DEFAULT_DISPLAY_RUN_AHEAD;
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
    Settings_current.devices.autofire = SETTINGS_AUTOFIRE_OFF;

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
    Settings_current.quirks.ear_fade = SETTINGS_DEFAULT_QUIRKS_EAR_FADE;
    Settings_current.quirks.late_timings = SETTINGS_DEFAULT_QUIRKS_LATE_TIMINGS;

    for (int i = 0; i < SHORTCUTS_ACTION_COUNT; i++)
    {
        Settings_current.shortcuts[i] = Shortcuts_get_default(i);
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
            read_windows(windows, &Settings_current.windows);
        }

        const cJSON* hardware = cJSON_GetObjectItemCaseSensitive(root, "hardware");
        if (hardware)
        {
            read_hardware(hardware, &Settings_current.hardware);
        }

        const cJSON* display = cJSON_GetObjectItemCaseSensitive(root, "display");
        if (display)
        {
            read_display(display, &Settings_current.display);
        }

        const cJSON* devices = cJSON_GetObjectItemCaseSensitive(root, "devices");
        if (devices)
        {
            read_devices(devices, &Settings_current.devices);
        }

        const cJSON* sound = cJSON_GetObjectItemCaseSensitive(root, "sound");
        if (sound)
        {
            read_sound(sound, &Settings_current.sound);
        }

        const cJSON* quirks = cJSON_GetObjectItemCaseSensitive(root, "quirks");
        if (quirks)
        {
            read_quirks(quirks, &Settings_current.quirks);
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

    write_windows(cJSON_AddObjectToObject(root, "windows"), &Settings_current.windows);
    write_hardware(cJSON_AddObjectToObject(root, "hardware"), &Settings_current.hardware);
    write_display(cJSON_AddObjectToObject(root, "display"), &Settings_current.display);
    write_devices(cJSON_AddObjectToObject(root, "devices"), &Settings_current.devices);
    write_sound(cJSON_AddObjectToObject(root, "sound"), &Settings_current.sound);
    write_quirks(cJSON_AddObjectToObject(root, "quirks"), &Settings_current.quirks);

    if (Settings_current.game_lookup != SETTINGS_GAME_LOOKUP_ASK)
    {
        cJSON_AddBoolToObject(root, "gameLookup", Settings_current.game_lookup == SETTINGS_GAME_LOOKUP_ON);
    }

    write_shortcuts(cJSON_AddObjectToObject(root, "shortcuts"), Settings_current.shortcuts);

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
