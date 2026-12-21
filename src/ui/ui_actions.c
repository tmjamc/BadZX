#include "ui_actions.h"

#include <windows.h>
#include "memory.h"
#include "main.h"
#include "settings.h"
#include "snapshot.h"
#include "wd_1793.h"
#include "u_pd_765_a.h"
#include "paths.h"
#include "win_app.h"
#include "ui_main.h"
#include "ui_window_context_menu.h"
#include "ui_window_open_file.h"
#include "ui_window_tape_manager.h"
#include "ui_window_disk_manager.h"
#include "ui_window_select_model.h"
#include "ui_window_display_settings.h"
#include "ui_window_joystick_settings.h"
#include "ui_window_sound_manager.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static void on_select_file(const char* file_name)
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    if (Paths_has_file_extension(file_name, "tzx") || Paths_has_file_extension(file_name, "tap"))
    {
        UI_window_tape_manager_open_file(file_name);
    }

    if (Paths_has_file_extension(file_name, "dsk"))
    {
        UI_window_disk_manager_p3dos_insert(0, file_name);
    }

    if (Paths_has_file_extension(file_name, "trd") || Paths_has_file_extension(file_name, "scl"))
    {
        UI_window_disk_manager_beta_insert(0, file_name);
    }

    if (Paths_has_file_extension(file_name, "z80") || Paths_has_file_extension(file_name, "sna"))
    {
        Main_load_snapshot(file_name);
    }
}

static void on_save_snapshot_file(const char* file_name)
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    char path[MAX_PATH + 1];
    if (strlen(file_name) >= sizeof(path))
    {
        return;
    }

    strcpy(path, file_name);
    if (!Paths_set_file_extension(path, "z80"))
    {
        return;
    }

    Main_save_snapshot(path);
}

static inline void close_context(void)
{
    if (UI_window_find_index(&UI_window_context_menu) != -1)
    {
        UI_window_close(NULL, false);
    }
}

void UI_action_open_media(void)
{
    close_context();
    UI_window_open_file_open(OPEN, UI_FILE_FILTER_TAPE | UI_FILE_FILTER_FLOPPY_BETA | UI_FILE_FILTER_FLOPPY_P3DOS | UI_FILE_FILTER_SNAPSHOT_Z80 | UI_FILE_FILTER_SNAPSHOT_SNA, on_select_file);
}

void UI_action_save_media(void)
{
    close_context();
    UI_window_open_file_open(SAVE, UI_FILE_FILTER_SNAPSHOT_Z80, on_save_snapshot_file);
}

void UI_action_reset(void)
{
    close_context();
    Main_reset();
}

void UI_action_select_model(void)
{
    close_context();
    UI_window_select_model_open();
}

void UI_action_tape_manager(void)
{
    close_context();

    if (UI_modal_count)
    {
        return;
    }

    if (UI_window_find_index(&UI_window_tape_manager) == -1 || (!Settings_current.windows.tape_manager_pinned && UI_visibility_factor < 1.0f))
    {
        UI_window_tape_manager_open();
    }
    else
    {
        UI_window_close(&UI_window_tape_manager, true);
    }
}

void UI_action_disk_manager(void)
{
    close_context();

    if (UI_modal_count)
    {
        return;
    }

    if (UI_window_find_index(&UI_window_disk_manager) == -1 || (!Settings_current.windows.disk_manager_pinned && UI_visibility_factor < 1.0f))
    {
        UI_window_disk_manager_open();
    }
    else
    {
        UI_window_close(&UI_window_disk_manager, true);
    }
}

void UI_action_sound_manager(void)
{
    close_context();

    if (UI_modal_count)
    {
        return;
    }

    if (UI_window_find_index(&UI_window_sound_manager) == -1 || (!Settings_current.windows.sound_manager_pinned && UI_visibility_factor < 1.0f))
    {
        UI_window_sound_manager_open();
    }
    else
    {
        UI_window_close(&UI_window_sound_manager, true);
    }
}

void UI_action_toggle_full_screen(void)
{
    close_context();
    Display_set_full_screen(!Settings_current.display.full_screen);
}

void UI_action_toggle_detach_ui(void)
{
    close_context();
    WinApp_toggle_detach_ui();
}

void UI_action_change_giga_screen(void)
{
    close_context();
    Settings_current.display.gigascreen++;
    if (Settings_current.display.gigascreen > SETTINGS_GIGASCREEN_HIGH)
    {
        Settings_current.display.gigascreen = SETTINGS_GIGASCREEN_OFF;
    }
}

void UI_action_display_settings(void)
{
    close_context();
    UI_window_display_settings_open();
}

void UI_action_joystick_settings(void)
{
    close_context();
    UI_window_joystick_settings_open();
}

void UI_action_quit(void)
{
    close_context();
    PostMessage(WinApp_main_window, WM_CLOSE, 0, 0);
}
