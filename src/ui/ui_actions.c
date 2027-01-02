#include "ui_actions.h"

#include <stdio.h>
#include <stdlib.h>
#include "main.h"
#include "jobs.h"
#include "settings.h"
#include "models.h"
#include "str.h"
#include "screenshot.h"
#include "rzx.h"
#include "spectrum.h"
#include "divmmc.h"
#include "sd_card.h"
#include "ui_window_card_manager.h"
#include "ui_window_printer.h"
#include "paths.h"
#include "platform.h"
#include "app.h"
#include "display.h"
#include "ui_main.h"
#include "ui_text.h"
#include "ui_window_context_menu.h"
#include "ui_window_tape_manager.h"
#include "ui_window_disk_manager.h"
#include "ui_window_settings.h"
#include "ui_settings_model.h"
#include "ui_window_sound_manager.h"
#include "ui_window_rzx_manager.h"
#include "ui_window_debugger.h"
#include "ui_window_memory_search.h"
#include "debugger.h"
#include "ui_window_keyboard.h"
#include "ui_window_basic_keys.h"
#include "ui_window_about.h"
#include "ui_window_error.h"
#include "ui_window_notification.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MANUAL_FILE_NAME       "manual.html" // Next to the exe

#define MESSAGE_KEYS_RZX_PLAYING UI_TEXT_ICON_KEYBOARD " Keyboard not available." UI_TEXT_DETAIL "The recording controls the Spectrum."
#define MESSAGE_MANUAL_MISSING UI_TEXT_ICON_WARNING " Manual not found." UI_TEXT_DETAIL "manual.html must be in the folder of BadZX."
#define MESSAGE_CARD_READ_ONLY UI_TEXT_ICON_WARNING " The SD card is read only." UI_TEXT_DETAIL "Its file is write protected, or in use."
#define MESSAGE_NMI_NOT_AVAILABLE UI_TEXT_ICON_WARNING " No NMI button." UI_TEXT_DETAIL "It's on the DivMMC, which isn't connected."
#define MESSAGE_MAGIC_NOT_IN_RECORDING UI_TEXT_ICON_WARNING " No Magic button." UI_TEXT_DETAIL "An RZX recording can't keep it."
#define MESSAGE_MAGIC_MISSED UI_TEXT_ICON_WARNING " The monitor didn't open." UI_TEXT_DETAIL "It only opens from a program in RAM."
#define MESSAGE_NMI_NOT_STARTED UI_TEXT_ICON_WARNING " The DivMMC hasn't started." UI_TEXT_DETAIL "Reset the Spectrum to start it."
#define MESSAGE_MANUAL_ERROR   UI_TEXT_ICON_WARNING " Manual not opened." UI_TEXT_DETAIL "The system could not open manual.html."

void UI_action_close_context(void)
{
    if (UI_window_find_index(&UI_window_context_menu) != -1)
    {
        UI_window_close(NULL, false);
    }
}

#pragma region Screenshot, pause, reset and NMI
void UI_action_rewind(void)
{
    UI_action_close_context();

    if (!UI_modal_count)
    {
        Main_rewind();
    }
}

void UI_action_screenshot(void)
{
    UI_action_close_context();

    if (!UI_modal_count)
    {
        Screenshot_take();
    }
}

void UI_action_pause_resume(void)
{
    // A modal window has its own pause
    if (UI_modal_count)
    {
        return;
    }

    if (Main_rzx_seeking)
    {
        Main_cancel_rzx_seek();
        return;
    }

    // As its button, so it can also be undone
    if (UI_window_debugger_is_stopped() && !Main_rewinding)
    {
        UI_window_debugger_run(SHORTCUTS_ACTION_DEBUGGER_CONTINUE);
        return;
    }

    // A step that takes long doesn't go on later
    if (!Main_paused && Debugger_has_order())
    {
        Debugger_stop();
    }

    Main_set_paused(!Main_paused);
    if (Main_paused)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_PAUSED, NULL);
    }
}

void UI_action_reset(void)
{
    UI_action_close_context();

    if (!UI_modal_count)
    {
        UI_action_ask_recording("Reset", NULL, Main_reset);
    }
}

void UI_action_nmi(void)
{
    UI_action_close_context();

    if (UI_modal_count)
    {
        return;
    }

    if (Spectrum_has_magic_button())
    {
        Spectrum_press_magic_button();
    }
    else if (Model_current->id == MODEL_SCORPION_256K_ID && Settings_current.devices.beta_disk)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_MAGIC_NOT_IN_RECORDING);
    }
    else if (!DivMMC_connected || Rzx_playing)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_NMI_NOT_AVAILABLE);
    }
    else if (!DivMMC_has_started())
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_NMI_NOT_STARTED);
    }
    else
    {
        DivMMC_press_nmi_button();
    }
}

void UI_action_update_magic_button(void)
{
    if (Spectrum_take_magic_button_missed())
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_MAGIC_MISSED);
    }
}
#pragma endregion

#pragma region DivMMC, ROMs and models
static void show_file_error(const char* first_line, const char* reason, const char* path)
{
    // The name in its own line, as the folder can be wider than the window
    char folder[PATHS_SIZE];
    snprintf(folder, sizeof(folder), "%s", path);
    Paths_remove_last_name(folder);

    char* text = string_format("%s\n%s\n\n%s\n%s", first_line, reason, Paths_get_file_name(path), folder);
    if (text != NULL)
    {
        UI_window_error_show(text);
        free(text);
    }
}

void UI_action_show_rom_file_error(const char* first_line, Model_RomResult result, const char* path)
{
    show_file_error(first_line, result == MODEL_ROM_ERR_SIZE
        ? "This ROM file doesn't have 16K, nor all the ROMs of the model:"
        : "This ROM file can't be read:", path);
}

void UI_action_show_divmmc_error(void)
{
    const Settings_Devices* devices = &Settings_current.devices;
    switch (DivMMC_load_result)
    {
        case DIVMMC_OK:
            UI_action_show_card_read_only();
            break;

        case DIVMMC_ERR_ROM_READ:
            if (devices->divmmc_rom_path[0] != '\0')
            {
                show_file_error("The DivMMC isn't connected.", "This ROM file can't be read:", devices->divmmc_rom_path);
            }
            else
            {
                UI_window_error_show("The DivMMC isn't connected.\nIt needs a ROM file, as the one of esxDOS.");
            }
            break;

        case DIVMMC_ERR_ROM_SIZE:
            show_file_error("The DivMMC isn't connected.", "This ROM file doesn't have 8K:", devices->divmmc_rom_path);
            break;

        case DIVMMC_ERR_CARD:
            show_file_error("The DivMMC has no card.", Platform_is_folder(devices->divmmc_card_path)
                ? "This folder has too many files for a card:"
                : "This image or folder can't be read:", devices->divmmc_card_path);
            break;
    }
}

const char* UI_action_get_card_name(const char* path)
{
    const char* name = Paths_get_file_name(path);
    return name[0] != '\0' ? name : path;
}

void UI_action_show_card_read_only(void)
{
    if (SD_card_is_inserted() && !SD_card_is_folder() && !SD_card_is_writable() && !Settings_current.devices.divmmc_card_read_only)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_CARD_READ_ONLY);
    }
}

void UI_action_set_card_read_only(bool read_only)
{
    Settings_current.devices.divmmc_card_read_only = read_only;
    SD_card_set_read_only(read_only);
    UI_action_show_card_read_only();

    // While it was read only, another program could write to the image. The system of the card still remembers how it was, and would write over
    // that, so it has to start again
    if (SD_card_is_writable())
    {
        if (DivMMC_connected)
        {
            Main_reset();
        }
        else
        {
            DivMMC_reset(); // Its RAM waits for another model. What is running doesn't use it
        }
    }
}

void UI_action_restart_divmmc(void)
{
    DivMMC_load();
    UI_action_show_divmmc_error();
    Main_reset();
}

void UI_action_show_rom_error(void)
{
    const Settings_CustomModel* model = &Settings_current.hardware.custom_models[Model_rom_error.custom_model];

    char first_line[MODEL_NAME_SIZE + 40];
    snprintf(first_line, sizeof(first_line), "The model \"%s\" can't be started.", model->name);
    UI_action_show_rom_file_error(first_line, Model_rom_error.result, model->rom_paths[Model_rom_error.page]);
}

bool UI_action_change_model(int choice)
{
    if (!Model_set_choice(choice))
    {
        UI_action_show_rom_error();
        return false;
    }

    Main_reset();
    return true;
}

void UI_action_select_model(void)
{
    UI_action_close_context();
    UI_window_settings_open(&UI_settings_model);
}
#pragma endregion

#pragma region Windows and display
// Opens the manager, shows it if the UI is hidden and it isn't pinned, or closes it
static void toggle_manager(UI_Window* window, void(*open)(void))
{
    UI_action_close_context();

    if (UI_modal_count)
    {
        return;
    }

    if (UI_window_find_index(window) == -1)
    {
        open();
    }
    else if ((~window->flags & UI_WINDOW_PINNED) && UI_visibility_factor < 1.0f)
    {
        UI_window_open(window);
    }
    else
    {
        UI_window_close(window, true);
    }
}

void UI_action_tape_manager(void)
{
    toggle_manager(&UI_window_tape_manager, UI_window_tape_manager_open);
}

void UI_action_disk_manager(void)
{
    toggle_manager(&UI_window_disk_manager, UI_window_disk_manager_open);
}

void UI_action_sound_manager(void)
{
    toggle_manager(&UI_window_sound_manager, UI_window_sound_manager_open);
}

void UI_action_rzx_manager(void)
{
    toggle_manager(&UI_window_rzx_manager, UI_window_rzx_manager_open);
}

// Opening it stops the emulation, and while it runs the same key stops it again. Then it closes it
void UI_action_debugger(void)
{
    UI_action_close_context();

    if (UI_modal_count)
    {
        return;
    }

    if (UI_window_find_index(&UI_window_debugger) == -1)
    {
        UI_window_debugger_open();
        Main_stop_in_debugger();
    }
    else if (Main_paused)
    {
        UI_window_close(&UI_window_debugger, true);
    }
    else
    {
        UI_window_debugger_show();
        Main_stop_in_debugger();
    }
}

void UI_action_card_manager(void)
{
    toggle_manager(&UI_window_card_manager, UI_window_card_manager_open);
}

void UI_action_printer(void)
{
    toggle_manager(&UI_window_printer, UI_window_printer_open);
}

void UI_action_memory_search(void)
{
    toggle_manager(&UI_window_memory_search, UI_window_memory_search_open);
}

void UI_action_keyboard(void)
{
    toggle_manager(&UI_window_keyboard, UI_window_keyboard_open);
}

void UI_action_basic_keys(void)
{
    if (UI_window_find_index(&UI_window_basic_keys) != -1)
    {
        UI_window_close(&UI_window_basic_keys, true);
        return;
    }

    if (Rzx_playing)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_KEYS_RZX_PLAYING);
        return;
    }

    UI_window_basic_keys_open();
}

void UI_action_toggle_full_screen(void)
{
    UI_action_close_context();
    Display_set_full_screen(!Settings_current.display.full_screen);
}

void UI_action_toggle_detach_ui(void)
{
    UI_action_close_context();
    if (!UI_modal_count)
    {
        App_toggle_detach_ui();
    }
}

void UI_action_change_giga_screen(void)
{
    UI_action_close_context();
    Settings_current.display.gigascreen++;
    if (Settings_current.display.gigascreen > SETTINGS_GIGASCREEN_HIGH)
    {
        Settings_current.display.gigascreen = SETTINGS_GIGASCREEN_OFF;
    }
}

void UI_action_settings(void)
{
    UI_action_close_context();
    UI_window_settings_open(NULL);
}
#pragma endregion

#pragma region Help
// Returns the message of the error, or NULL
static const char* open_manual(void)
{
    char* folder = Platform_get_program_folder();
    char* path = folder != NULL ? Paths_join(folder, MANUAL_FILE_NAME) : NULL;
    free(folder);

    const char* message = NULL;
    if (path == NULL || !Platform_is_file(path))
    {
        message = MESSAGE_MANUAL_MISSING;
    }
    else if (!Platform_open_in_browser(path))
    {
        message = MESSAGE_MANUAL_ERROR;
    }

    free(path);
    return message;
}

static void help_work(void* data)
{
    *(const char**)data = open_manual();
}

static void help_done(void* data, bool completed)
{
    const char* message = *(const char**)data;

    if (!completed)
    {
        return;
    }

    if (message != NULL)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, message);
        return;
    }

    Main_set_paused(true); // The browser is over the emulator now
    UI_window_notification_notify(UI_NOTIFICATION_TYPE_PAUSED, NULL);
}

// In a job, because the system can take a while to start the browser
void UI_action_help(void)
{
    static const char* message;

    UI_action_close_context();
    Jobs_run(help_work, help_done, &message);
}

void UI_action_about(void)
{
    UI_action_close_context();
    UI_window_about_open();
}
#pragma endregion

#pragma region Running an action by its shortcut
void UI_action_run(Shortcuts_Action action)
{
    static void(* const actions[SHORTCUTS_ACTION_COUNT])(void) =
    {
        [SHORTCUTS_ACTION_OPEN_MEDIA]    = UI_action_open_media,
        [SHORTCUTS_ACTION_SAVE_SNAPSHOT] = UI_action_save_media,
        [SHORTCUTS_ACTION_REWIND]        = UI_action_rewind, // main_rzx.c looks at whether it's still held
        [SHORTCUTS_ACTION_SCREENSHOT]    = UI_action_screenshot,
        [SHORTCUTS_ACTION_RESET]         = UI_action_reset,
        [SHORTCUTS_ACTION_NMI]           = UI_action_nmi,
        [SHORTCUTS_ACTION_SELECT_MODEL]  = UI_action_select_model,
        [SHORTCUTS_ACTION_PAUSE]         = UI_action_pause_resume,
        [SHORTCUTS_ACTION_FAST_FORWARD]  = NULL, // main.c looks at whether it's held
        [SHORTCUTS_ACTION_BASIC_KEYS]    = UI_action_basic_keys,
        [SHORTCUTS_ACTION_FULL_SCREEN]   = UI_action_toggle_full_screen,
        [SHORTCUTS_ACTION_TAPE_MANAGER]  = UI_action_tape_manager,
        [SHORTCUTS_ACTION_DISK_MANAGER]  = UI_action_disk_manager,
        [SHORTCUTS_ACTION_SOUND_MANAGER] = UI_action_sound_manager,
        [SHORTCUTS_ACTION_RZX_MANAGER]   = UI_action_rzx_manager,
        [SHORTCUTS_ACTION_KEYBOARD]      = UI_action_keyboard,
        [SHORTCUTS_ACTION_POKES]         = UI_action_pokes,
        [SHORTCUTS_ACTION_DEBUGGER]      = UI_action_debugger,
        [SHORTCUTS_ACTION_DETACH_UI]     = UI_action_toggle_detach_ui,
        [SHORTCUTS_ACTION_GIGASCREEN]    = UI_action_change_giga_screen,
        [SHORTCUTS_ACTION_SETTINGS]      = UI_action_settings,
        [SHORTCUTS_ACTION_HELP]          = UI_action_help
    };

    if (action >= SHORTCUTS_ACTION_RZX_PLAY && action <= SHORTCUTS_ACTION_RZX_FINISH)
    {
        UI_window_rzx_manager_run(action);
    }
    else if (action >= SHORTCUTS_ACTION_DEBUGGER_STEP_INTO && action <= SHORTCUTS_ACTION_DEBUGGER_CONTINUE)
    {
        UI_window_debugger_run(action);
    }
    else if (actions[action] != NULL)
    {
        actions[action]();
    }
}
#pragma endregion
