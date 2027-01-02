#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdbool.h>
#include "models.h"
#include "display.h"
#include "joystick.h"
#include "paths.h"
#include "shortcuts.h"

#define SETTINGS_DEFAULT_DISPLAY_HORIZONTAL_BORDER_SIZE 48
#define SETTINGS_DEFAULT_DISPLAY_VERTICAL_BORDER_SIZE   40
#define SETTINGS_DEFAULT_DISPLAY_SHADER_ID              DISPLAY_SHADER_ID_CRT_TV_RF
#define SETTINGS_DEFAULT_DISPLAY_SCANLINES              true
#define SETTINGS_DEFAULT_DISPLAY_ULAPLUS                true
#define SETTINGS_DEFAULT_DISPLAY_JAILBARS               2
#define SETTINGS_DEFAULT_DISPLAY_BUS_NOISE              2
#define SETTINGS_DEFAULT_DISPLAY_POWER_RIPPLE           0
#define SETTINGS_DISPLAY_NOISE_LEVELS                   10      // Jailbars, bus noise and power ripple: 0 (off) to 10
#define SETTINGS_DEFAULT_DISPLAY_GIGASCREEN             SETTINGS_GIGASCREEN_LOW
#define SETTINGS_DEFAULT_DISPLAY_RUN_AHEAD              0       // Frames, 0 is off
#define SETTINGS_DISPLAY_RUN_AHEAD_MAX                  2
#define SETTINGS_DEFAULT_DISPLAY_UI_SCALE               0       // Automatic: the one of the monitor
#define SETTINGS_DISPLAY_UI_SCALE_MIN                   100     // Percent
#define SETTINGS_DISPLAY_UI_SCALE_MAX                   200
#define SETTINGS_DEFAULT_DISPLAY_FULL_SCREEN            true
#define SETTINGS_DEFAULT_DISPLAY_CHECK_REFRESH_RATE     1
#define SETTINGS_DEFAULT_TAPE_AUTO_START_STOP           true
#define SETTINGS_DEFAULT_TAPE_FAST_LOADING              true
#define SETTINGS_DEFAULT_TAPE_INSTANT_LOADING           true
#define SETTINGS_DEFAULT_TAPE_FAST_LOADING_MUTE         false
#define SETTINGS_DEFAULT_TAPE_EXPAND_BLOCKS             false
#define SETTINGS_DEFAULT_SOUND_BEEPER_VOLUME            100
#define SETTINGS_DEFAULT_SOUND_AY_VOLUME                100
#define SETTINGS_DEFAULT_SOUND_DAC_VOLUME               100
#define SETTINGS_DEFAULT_SOUND_TAPE_VOLUME              100
#define SETTINGS_DEFAULT_SOUND_DISK_DRIVE_VOLUME        100
#define SETTINGS_DEFAULT_SOUND_AY_STEREO_MODE           SETTINGS_AY_STEREO_MODE_ACB
#define SETTINGS_DEFAULT_SOUND_TURBOSOUND               false
#define SETTINGS_DEFAULT_SOUND_DAC                      SETTINGS_DAC_OFF
#define SETTINGS_DEFAULT_SOUND_SPEAKER                  SETTINGS_SPEAKER_OFF
#define SETTINGS_DEFAULT_QUIRKS_FLOATING_BUS            true
#define SETTINGS_DEFAULT_QUIRKS_SNOW                    true
#define SETTINGS_DEFAULT_QUIRKS_FLASH_BUG               true
#define SETTINGS_DEFAULT_QUIRKS_INVES_BORDER_SNOW       true
#define SETTINGS_DEFAULT_QUIRKS_GHOST_KEYS              true
#define SETTINGS_DEFAULT_QUIRKS_NARROW_INK              true
#define SETTINGS_DEFAULT_QUIRKS_EAR_FADE                true
#define SETTINGS_DEFAULT_QUIRKS_LATE_TIMINGS            false
#define SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES       20

#define SETTINGS_DEVICE_PATH_SIZE                       1024
#define SETTINGS_CUSTOM_MODELS_MAX                      16
#define SETTINGS_DEFAULT_CUSTOM_MODEL_NAME "Custom model"
#define SETTINGS_NO_CUSTOM_MODEL                        -1

// The values of the file are the ones that Windows gives to them
typedef enum
{
    SETTINGS_WINDOW_STATUS_NORMAL    = 1,
    SETTINGS_WINDOW_STATUS_MAXIMIZED = 3
} Settings_WindowStatus;

typedef enum
{
    SETTINGS_GIGASCREEN_OFF  = 0,
    SETTINGS_GIGASCREEN_LOW  = 1,
    SETTINGS_GIGASCREEN_HIGH = 2
} Settings_Gigascreen;

// Left, center and right channels
typedef enum
{
    SETTINGS_AY_STEREO_MODE_ACB  = 0,
    SETTINGS_AY_STEREO_MODE_ABC  = 1,
    SETTINGS_AY_STEREO_MODE_MONO = 2
} Settings_AyStereoMode;

// The interface that plays samples (dac.h)
typedef enum
{
    SETTINGS_DAC_OFF      = 0,
    SETTINGS_DAC_COVOX    = 1,
    SETTINGS_DAC_SPECDRUM = 2
} Settings_Dac;

typedef enum
{
    SETTINGS_SPEAKER_OFF = 0,
    SETTINGS_SPEAKER_TV  = 1
} Settings_Speaker;

// Repeats the fire button of the joysticks while it's held
typedef enum
{
    SETTINGS_AUTOFIRE_OFF    = 0,
    SETTINGS_AUTOFIRE_SLOW   = 1,
    SETTINGS_AUTOFIRE_MEDIUM = 2,
    SETTINGS_AUTOFIRE_FAST   = 3,
    SETTINGS_AUTOFIRE_COUNT
} Settings_Autofire;

// Position and size of a UI window. open and pinned are only saved for the managers, the height only if it can change.
typedef struct
{
    bool open;
    bool pinned;
    int left;
    int top;
    int width;
    int height;
} Settings_WindowLayout;

typedef struct
{
    bool ui_detached;
    int main_status; // Settings_WindowStatus
    int main_left;
    int main_top;
    int main_width;
    int main_height;
    int ui_status;
    int ui_left;
    int ui_top;
    int ui_width;
    int ui_height;
    bool top_menu_pinned;
    bool rzx_info_expanded;
    Settings_WindowLayout tape_manager;
    Settings_WindowLayout disk_manager;
    Settings_WindowLayout sound_manager;
    Settings_WindowLayout rzx_manager;
    Settings_WindowLayout keyboard;
    Settings_WindowLayout debugger;
    Settings_WindowLayout memory_search;
    Settings_WindowLayout card_manager;
    Settings_WindowLayout printer;
    Settings_WindowLayout open_file;
    char open_file_path[PATHS_SIZE];
    char open_file_recent_paths[SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES][PATHS_SIZE];
} Settings_Windows;

typedef struct
{
    int horizontal_border_size;
    int vertical_border_size;
    Display_ShaderId shader_id;
    bool scanlines; // Only in the CRT shaders
    bool ulaplus;
    int jailbars;
    int bus_noise;
    int power_ripple;
    Settings_Gigascreen gigascreen;
    int run_ahead; // Frames
    int ui_scale; // Percent, automatic below the minimum
    bool full_screen;
    bool check_refresh_rate;
    bool screenshot_raw; // The last options of the window of the screenshots
    bool screenshot_border;
    bool screenshot_disable_gigascreen;
} Settings_Display;

// A known model with changes, made by the user
typedef struct
{
    char name[MODEL_NAME_SIZE];
    Model_Id base_id;
    bool ay_3_8912;
    bool beta_disk;
    char rom_paths[MODEL_ROM_PAGES_MAX][PATHS_SIZE]; // Empty for the pages of the base
} Settings_CustomModel;

typedef struct
{
    Model_Id model_id; // The base of the custom model, if there is one
    int custom_model;  // Index in custom_models, or SETTINGS_NO_CUSTOM_MODEL
    int custom_model_count;
    Settings_CustomModel custom_models[SETTINGS_CUSTOM_MODELS_MAX];
} Settings_Hardware;

typedef struct
{
    Joystick_Type type;
    char path[SETTINGS_DEVICE_PATH_SIZE + 1]; // Of its controller
} Settings_Joystick;

typedef struct
{
    bool ay_3_8912;
    bool beta_disk;
    bool tape_auto_start_stop;
    bool tape_fast_loading;
    bool tape_instant_loading;
    bool tape_fast_loading_mute;
    bool tape_expand_blocks;
    bool tape_archive_info_expanded;
    bool auto_load_media;
    bool kempston_mouse;
    bool mouse_middle_button_capture; // Instead of a click. The Spectrum doesn't receive that button
    bool divmmc;
    char divmmc_rom_path[PATHS_SIZE];
    char divmmc_card_path[PATHS_SIZE]; // Empty for none
    bool divmmc_card_read_only;
    bool zx_printer;
    Settings_Joystick joysticks[JOYSTICK_COUNT];
    Settings_Autofire autofire; // Of both joysticks
} Settings_Devices;

typedef struct
{
    int beeper_volume; // Volumes in percent, 0 to 100
    int ay_volume;
    int dac_volume;
    int tape_volume;
    int disk_drive_volume;
    Settings_AyStereoMode ay_stereo_mode;
    bool turbosound; // Two AY chips, in the models with AY
    Settings_Dac dac;
    Settings_Speaker speaker;
} Settings_Sound;

// Whether the information of the games can be looked for online
typedef enum
{
    SETTINGS_GAME_LOOKUP_ASK, // The user hasn't been asked yet. It isn't saved
    SETTINGS_GAME_LOOKUP_OFF,
    SETTINGS_GAME_LOOKUP_ON
} Settings_GameLookup;

// Behaviour of the real machines that can be turned off. Each one only does something on the models that have it (Model_Info)
typedef struct
{
    bool floating_bus; // The ports without a device return what the ULA (or the gate array of the +2A and +3) reads. Otherwise 0xff
    bool snow;
    bool flash_bug;
    bool inves_border_snow;
    bool ghost_keys;
    bool narrow_ink;
    bool ear_fade;     // Of the speaker bit in the EAR input (has_ear_fade)
    bool late_timings; // Only some machines have them, so it's off by default (Model_LateTimings)
} Settings_Quirks;

typedef struct
{
    Settings_Windows windows;
    Settings_Display display;
    Settings_Hardware hardware;
    Settings_Devices devices;
    Settings_Sound sound;
    Settings_Quirks quirks;
    Settings_GameLookup game_lookup;
    int shortcuts[SHORTCUTS_ACTION_COUNT]; // See shortcuts.h
} Settings;

extern Settings Settings_current;

void Settings_reset_to_defaults(void);
void Settings_init(void);
// Returns false if the file can't be written: it stays as it was
bool Settings_save(void);
void Settings_delete_custom_model(int index); // If it's the one that runs, it goes on running, but it isn't the selected one any more

#endif
