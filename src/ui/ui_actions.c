#include "ui_actions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compiler.h"
#include "memory.h"
#include "main.h"
#include "jobs.h"
#include "settings.h"
#include "models.h"
#include "str.h"
#include "snapshot.h"
#include "screenshot.h"
#include "rzx.h"
#include "spectrum.h"
#include "wd_1793.h"
#include "u_pd_765_a.h"
#include "divmmc.h"
#include "sd_card.h"
#include "ui_window_card_manager.h"
#include "ui_window_printer.h"
#include "tape.h"
#include "tape_player.h"
#include "tape_saver.h"
#include "file.h"
#include "archive.h"
#include "paths.h"
#include "platform.h"
#include "app.h"
#include "display.h"
#include "ui_main.h"
#include "ui_text.h"
#include "ui_window_context_menu.h"
#include "ui_window_open_file.h"
#include "ui_window_tape_manager.h"
#include "ui_window_disk_manager.h"
#include "ui_window_pokes.h"
#include "pokes.h"
#include "ui_window_settings.h"
#include "ui_settings_model.h"
#include "ui_window_sound_manager.h"
#include "ui_window_rzx_manager.h"
#include "ui_window_debugger.h"
#include "ui_window_memory_search.h"
#include "debugger.h"
#include "memory_search.h"
#include "ui_window_keyboard.h"
#include "ui_window_basic_keys.h"
#include "ui_window_confirm.h"
#include "ui_window_about.h"
#include "ui_window_error.h"
#include "ui_window_notification.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MESSAGE_SNAPSHOT_PATH_TOO_LONG UI_TEXT_ICON_WARNING " Snapshot not saved." UI_TEXT_DETAIL "The path of the file is too long."
#define MESSAGE_RZX_PATH_TOO_LONG      UI_TEXT_ICON_WARNING " Recording not started." UI_TEXT_DETAIL "The path of the file is too long."
#define MESSAGE_RZX_FINISH_PATH_TOO_LONG UI_TEXT_ICON_WARNING " Small copy not saved." UI_TEXT_DETAIL "The path of the file is too long."
#define MESSAGE_RZX_SAVE_PATH_TOO_LONG UI_TEXT_ICON_WARNING " Recording not saved." UI_TEXT_DETAIL "The path of the file is too long."

#define MESSAGE_POKES_PATH_TOO_LONG    UI_TEXT_ICON_WARNING " Pokes not saved." UI_TEXT_DETAIL "The path of the file is too long."
#define MESSAGE_POKES_NOT_SAVED        UI_TEXT_ICON_WARNING " Pokes not saved." UI_TEXT_DETAIL "The file could not be written."
#define MESSAGE_POKES_SAVED            UI_TEXT_ICON_FLASH " Pokes saved."
#define MESSAGE_POKES_SAVED_PART       UI_TEXT_ICON_WARNING " Some pokes not saved." UI_TEXT_DETAIL "A .pok can't hold RAM pages 8 to 15."
#define MESSAGE_POKES_NOT_IN_FORMAT    UI_TEXT_ICON_WARNING " Pokes not saved." UI_TEXT_DETAIL "A .pok can't hold RAM pages 8 to 15."
#define MESSAGE_POKES_NOT_LOADED       UI_TEXT_ICON_WARNING " Pokes not loaded." UI_TEXT_DETAIL "The file is not a readable .pok, or it has no pokes."

#define MESSAGE_TAPE_NOT_CREATED       UI_TEXT_ICON_WARNING " Tape not created." UI_TEXT_DETAIL "The file could not be written."
#define MESSAGE_TAPE_PATH_TOO_LONG     UI_TEXT_ICON_WARNING " Tape not created." UI_TEXT_DETAIL "The path of the file is too long."
#define MESSAGE_TAPE_SAVED             UI_TEXT_ICON_TAPE " Saved to the tape."

#define MESSAGE_DISK_PATH_TOO_LONG     UI_TEXT_ICON_WARNING " Disk not saved." UI_TEXT_DETAIL "The path of the file is too long."
#define MESSAGE_DISK_NOT_CREATED       UI_TEXT_ICON_WARNING " Disk not created." UI_TEXT_DETAIL "The file could not be written."
#define MESSAGE_DISK_NO_MEMORY         UI_TEXT_ICON_WARNING " Disk not created." UI_TEXT_DETAIL "Not enough memory."
#define MESSAGE_DISK_SAVED             UI_TEXT_ICON_FLOPPY " Disk saved."
#define SAVE_WAIT_SECONDS      3   // When it exits. After it, it asks
#define SAVE_END_FRAMES        100 // For blocks without a header. The ROM waits 50 between the header and the data of a SAVE
#define MANUAL_FILE_NAME       "manual.html" // Next to the exe
#define MESSAGE_KEYS_RZX_PLAYING UI_TEXT_ICON_KEYBOARD " Keyboard not available." UI_TEXT_DETAIL "The recording controls the Spectrum."
#define MESSAGE_MANUAL_MISSING UI_TEXT_ICON_WARNING " Manual not found." UI_TEXT_DETAIL "manual.html must be in the folder of BadZX."
#define MESSAGE_CARD_READ_ONLY UI_TEXT_ICON_WARNING " The SD card is read only." UI_TEXT_DETAIL "Its file is write protected, or in use."
#define MESSAGE_NMI_NOT_AVAILABLE UI_TEXT_ICON_WARNING " No NMI button." UI_TEXT_DETAIL "It's on the DivMMC, which isn't connected."
#define MESSAGE_MAGIC_NOT_IN_RECORDING UI_TEXT_ICON_WARNING " No Magic button." UI_TEXT_DETAIL "An RZX recording can't keep it."
#define MESSAGE_MAGIC_MISSED UI_TEXT_ICON_WARNING " The monitor didn't open." UI_TEXT_DETAIL "It only opens from a program in RAM."
#define MESSAGE_NMI_NOT_STARTED UI_TEXT_ICON_WARNING " The DivMMC hasn't started." UI_TEXT_DETAIL "Reset the Spectrum to start it."
#define MESSAGE_MANUAL_ERROR   UI_TEXT_ICON_WARNING " Manual not opened." UI_TEXT_DETAIL "The system could not open manual.html."

// What waits for the answer about the recording in progress
static void(*recording_action)(void);

static bool exit_answered = false; // The recording is the last thing to look at before closing

static void write_recording_and_close(void);
static void update_closing(void);

#pragma region Opening files
// The file chosen in the open dialog, kept while it asks about the recording
static char selected_file[PATHS_SIZE];

static void stop_recording_and_go_on(void)
{
    Rzx_record_stop();
    recording_action();
}

static void load_selected_snapshot(void)
{
    Main_load_snapshot(selected_file);
}

static void play_selected_rzx(void)
{
    Main_play_rzx(selected_file);
}

static void on_select_pokes(const char* file_name)
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    if (!Pokes_load(file_name))
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_POKES_NOT_LOADED);
        return;
    }

    UI_window_pokes_open();
}

static void on_select_file(const char* file_name)
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    const uint16_t type = File_type_get(file_name);

    if (type & FILE_TYPE_TAPES)
    {
        UI_window_tape_manager_open_file(file_name);
    }

    if (type & FILE_TYPE_DSK)
    {
        UI_window_disk_manager_p3dos_insert(0, file_name);
    }

    if (type & FILE_TYPE_BETA_DISKS)
    {
        UI_window_disk_manager_beta_insert(0, file_name);
    }

    if (type & FILE_TYPE_SNAPSHOTS)
    {
        snprintf(selected_file, sizeof(selected_file), "%s", file_name);
        UI_action_ask_recording("Load snapshot", NULL, load_selected_snapshot);
    }

    if (type & FILE_TYPE_RZX)
    {
        snprintf(selected_file, sizeof(selected_file), "%s", file_name);
        UI_action_ask_recording("Play recording", "A recording can't be played while recording.", play_selected_rzx);
    }

    if (type & FILE_TYPE_POK)
    {
        on_select_pokes(file_name);
    }
}

const char* UI_action_recording_end_reason(const Model_Info* model)
{
    if (Rzx_can_record_model(model))
    {
        return NULL;
    }

    return Model_is_custom(model) ? UI_RECORDING_ENDS_CUSTOM : model->id == MODEL_INVES_SPECTRUM_PLUS_ID ? UI_RECORDING_ENDS_INVES : UI_RECORDING_ENDS_DIVMMC;
}

const char* UI_action_choice_recording_end_reason(int choice)
{
    return Model_choice_is_custom(choice) ? UI_RECORDING_ENDS_CUSTOM : UI_action_recording_end_reason(Model_models[choice]);
}

void UI_action_ask_recording(const char* title, const char* end_reason, void(*action)(void))
{
    if (!Rzx_recording)
    {
        action();
        return;
    }

    recording_action = action;

    if (end_reason != NULL)
    {
        char message[256];
        snprintf(message, sizeof(message), UI_TEXT_ICON_WARNING " %s\n      The recording in progress will be stopped and saved.", end_reason);
        UI_window_confirm_show(title, message, "Stop recording", "Cancel", stop_recording_and_go_on);
        return;
    }

    UI_window_confirm_show_choice(title, UI_TEXT_ICON_WARNING " There is a recording in progress.\n      Do you want to continue recording after this, or to stop and save it now?",
        "Continue recording", "Stop recording", "Cancel", action, stop_recording_and_go_on);
}
#pragma endregion

#pragma region Saving files
// The file that waits for the user to confirm that it is replaced, and what saves it
static char replace_path[PATHS_SIZE];
static void(*replace_save)(const char*);

static void replace_file(void)
{
    UI_window_close(&UI_window_open_file, true);
    replace_save(replace_path);
}

// The path chosen in the save dialog plus an extension (it can be empty). Returns false if it's too long, after telling it
static bool make_save_path(char* path, const char* file_name, const char* extension, const char* too_long_message)
{
    const int length = snprintf(path, PATHS_SIZE, "%s%s", file_name, extension);
    if (length < 0 || length >= PATHS_SIZE || !Platform_is_path_length_valid(path))
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, too_long_message);
        return false;
    }

    return true;
}

// Calls save with the path chosen in the save dialog plus an extension, after asking if the file exists
static void save_file(const char* file_name, const char* extension, const char* too_long_message, void(*save)(const char*))
{
    char path[PATHS_SIZE];
    if (!make_save_path(path, file_name, extension, too_long_message))
    {
        return;
    }

    // Asked over the save dialog, which stays open until the answer
    if (Paths_file_exists(path))
    {
        static char message[PATHS_SIZE + 64];
        strcpy(replace_path, path);
        replace_save = save;
        snprintf(message, sizeof(message), UI_TEXT_ICON_WARNING " %s already exists.\n      Do you want to replace it?", Paths_get_file_name(path));

        UI_window_open_file_keep_open();
        UI_window_confirm_show("Replace file", message, "Replace", "Cancel", replace_file);
        return;
    }

    save(path);
}

static void on_save_snapshot_file(const char* file_name)
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    // .z80 is added to any name that doesn't end in .z80 or .sna: its other dots are part of the name ("dizzy v1.2")
    const char* extension = Paths_get_file_extension(file_name);
    const bool has_extension = extension != NULL && (_stricmp(extension, "z80") == 0 || _stricmp(extension, "sna") == 0);

    save_file(file_name, has_extension ? "" : ".z80", MESSAGE_SNAPSHOT_PATH_TOO_LONG, Main_save_snapshot);
}

static void save_rzx_file(const char* file_name, const char* too_long_message, void(*save)(const char*))
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    const char* extension = Paths_get_file_extension(file_name);
    const bool has_extension = extension != NULL && _stricmp(extension, "rzx") == 0;

    save_file(file_name, has_extension ? "" : ".rzx", too_long_message, save);
}

static void on_record_rzx_file(const char* file_name)
{
    save_rzx_file(file_name, MESSAGE_RZX_PATH_TOO_LONG, Main_record_rzx);
}

static void on_save_rzx_file(const char* file_name)
{
    save_rzx_file(file_name, MESSAGE_RZX_SAVE_PATH_TOO_LONG, Main_save_rzx);
}

static void on_finish_rzx_file(const char* file_name)
{
    // The copy never replaces the recording that it's made from
    char path[PATHS_SIZE];
    snprintf(path, sizeof(path), "%s%s", file_name != NULL ? file_name : "", file_name != NULL && Paths_has_file_extension(file_name, "rzx") ? "" : ".rzx");
    if (Paths_are_equal(path, Main_rzx_path))
    {
        UI_window_open_file_keep_open();
        UI_window_error_show("This is the file of the recording itself.\n      Choose another name for the small copy.");
        return;
    }

    save_rzx_file(file_name, MESSAGE_RZX_FINISH_PATH_TOO_LONG, Main_finish_rzx);
}
#pragma endregion

#pragma region New tapes
static bool tape_not_created = false; // The new tape for what the Spectrum is saving

static void create_tape(const char* file_name)
{
    if (File_write(file_name, "", 0) == FILE_WRITE_OK && UI_window_tape_manager_insert_saved(file_name, 0))
    {
        Tape_saver_set_file(file_name, false);
        return;
    }

    // UI_action_update_tape_saving asks what to do with the blocks
    tape_not_created = Tape_saver_has_blocks();
    if (!tape_not_created)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_TAPE_NOT_CREATED);
    }
}

// What the Spectrum is saving goes to the end of the tape chosen in the save dialog, which is inserted
static void add_to_chosen_tape(void)
{
    UI_window_close(&UI_window_open_file, true);

    if (UI_window_tape_manager_insert_saved(replace_path, 0))
    {
        Tape_saver_set_file(replace_path, false);
        return;
    }

    tape_not_created = true;
}

// A tape with something in it, that can take more blocks
static bool can_add_to_tape(const char* file_name)
{
    if (!Paths_file_exists(file_name) || !Tape_saver_can_write(file_name))
    {
        return false;
    }

    Tape_LoadResult result;
    Tape_Image* image = Tape_read_file(file_name, &result);
    const bool has_blocks = image != NULL && image->block_count > 0;
    Tape_free_image(image);
    return has_blocks;
}

static void on_new_tape_file(const char* file_name)
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    const char* extension = Paths_get_file_extension(file_name);
    const bool has_extension = extension != NULL && _stricmp(extension, "tap") == 0;

    const char* added_extension = has_extension ? "" : ".tap";

    // Without a tape inserted, it can also be one that exists
    char path[PATHS_SIZE];
    if (Tape_saver_has_blocks() && snprintf(path, sizeof(path), "%s%s", file_name, added_extension) < (int)sizeof(path) && can_add_to_tape(path))
    {
        static char message[PATHS_SIZE + 128];
        strcpy(replace_path, path);
        replace_save = create_tape;
        snprintf(message, sizeof(message), UI_TEXT_ICON_TAPE " %s already exists.\n      Do you want to add to the end of the tape, or to replace its contents?", Paths_get_file_name(path));

        UI_window_open_file_keep_open();
        UI_window_confirm_show_choice("Save to tape", message, "Add to the end", "Replace", "Cancel", add_to_chosen_tape, replace_file);
        return;
    }

    save_file(file_name, added_extension, MESSAGE_TAPE_PATH_TOO_LONG, create_tape);
}
#pragma endregion

#pragma region Saving disks
// Before losing modified disks: the ones to ask about, a bit each (the Beta drives first), and what waits for the answers
#define BETA_DRIVE_COUNT  4
#define P3DOS_DRIVE_COUNT 2
#define ALL_DISKS         ((1 << (BETA_DRIVE_COUNT + P3DOS_DRIVE_COUNT)) - 1)

static int asked_disks;
static const char* lose_disks_title;
static void(*lose_disks_action)(void);
static bool saving_asked_disk = false; // The save in progress comes from the question
static bool asked_disk_saved = false;

// The disk being saved or created, and what to do with the file chosen for it
static bool saves_beta_disk;
static int saved_drive;
static void(*disk_file_action)(const char*);

static void ask_file_to_save_disk(void);
static void ask_next_disk(void);

static bool write_disk(const char* path)
{
    if (saves_beta_disk ? WD_save_disk(saved_drive, path) : UPD_save_disk(saved_drive, path))
    {
        return true;
    }

    UI_window_confirm_show("Disk not saved", UI_TEXT_ICON_WARNING " The disk file could not be written.\n      The disk is still inserted with its changes. Do you want to save it to another file?", "Save as", "Cancel", ask_file_to_save_disk);
    return false;
}

static void save_disk(const char* path)
{
    if (write_disk(path))
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_DISK_SAVED);
        asked_disk_saved = saving_asked_disk; // UI_action_update_disks goes on when the save dialog is closed
    }
}

static void on_disk_file(const char* file_name)
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    const char* disk_extension = saves_beta_disk ? ".trd" : ".dsk";
    const char* extension = Paths_get_file_extension(file_name);
    const bool has_extension = extension != NULL && _stricmp(extension, disk_extension + 1) == 0;

    save_file(file_name, has_extension ? "" : disk_extension, MESSAGE_DISK_PATH_TOO_LONG, disk_file_action);
}

static void ask_disk_file(void(*action)(const char*))
{
    disk_file_action = action;
    UI_window_open_file_open(UI_OPEN_FILE_MODE_SAVE, saves_beta_disk ? FILE_TYPE_TRD : FILE_TYPE_DSK, on_disk_file);
}

static void ask_file_to_save_disk(void)
{
    ask_disk_file(save_disk);
}

static void save_or_ask(const char* path)
{
    // Packed files can't be written: neither inside a zip nor .gz
    const char* extension = path != NULL ? Paths_get_file_extension(path) : NULL;
    if (path == NULL || Archive_get_zip_entry(path) != NULL || (extension != NULL && _stricmp(extension, "gz") == 0))
    {
        ask_file_to_save_disk();
        return;
    }

    save_disk(path);
}

static bool is_disk_modified(int disk)
{
    if (disk < BETA_DRIVE_COUNT)
    {
        return WD_disks[disk] != NULL && WD_disks[disk]->modified;
    }

    const UPD_Disk* p3dos_disk = UPD_disks[disk - BETA_DRIVE_COUNT];
    return p3dos_disk != NULL && p3dos_disk->modified;
}

static int find_asked_disk(void)
{
    for (int i = 0; i < BETA_DRIVE_COUNT + P3DOS_DRIVE_COUNT; i++)
    {
        if ((asked_disks & (1 << i)) && is_disk_modified(i))
        {
            return i;
        }
    }
    return -1;
}

static void save_asked_disk(void)
{
    const int disk = find_asked_disk();
    if (disk == -1)
    {
        ask_next_disk();
        return;
    }

    saves_beta_disk = disk < BETA_DRIVE_COUNT;
    saved_drive = saves_beta_disk ? disk : disk - BETA_DRIVE_COUNT;
    saving_asked_disk = true;
    save_or_ask(saves_beta_disk ? WD_disks[saved_drive]->path : UPD_disks[saved_drive]->path);
}

static void discard_asked_disk(void)
{
    const int disk = find_asked_disk();
    if (disk != -1)
    {
        asked_disks &= ~(1 << disk);
    }
    ask_next_disk();
}

// One question for each modified disk, then the action. Cancel leaves everything as it is, but the disks already saved
static void ask_next_disk(void)
{
    const int disk = find_asked_disk();
    if (disk == -1)
    {
        lose_disks_action();
        return;
    }

    const bool beta = disk < BETA_DRIVE_COUNT;
    const int drive = beta ? disk : disk - BETA_DRIVE_COUNT;
    const char* path = beta ? WD_disks[drive]->path : UPD_disks[drive]->path;

    static char message[PATHS_SIZE + 192];
    snprintf(message, sizeof(message), UI_TEXT_ICON_WARNING " The disk in drive %c of the %s has changes that are not saved:\n      %s\n      Do you want to save them?",
        'A' + drive, beta ? "Beta disk interface" : "+3", path != NULL ? Paths_get_file_name(path) : "(New disk)");
    UI_window_confirm_show_choice(lose_disks_title, message, "Save", "Don't save", "Cancel", save_asked_disk, discard_asked_disk);
}

static void ask_disk_changes(const char* title, int disks, void(*action)(void))
{
    asked_disks = disks;
    lose_disks_title = title;
    lose_disks_action = action;
    asked_disk_saved = false;
    saving_asked_disk = false;
    ask_next_disk();
}

void UI_action_save_beta_disk(int drive)
{
    if (WD_disks[drive] != NULL)
    {
        saves_beta_disk = true;
        saved_drive = drive;
        saving_asked_disk = false;
        save_or_ask(WD_disks[drive]->path);
    }
}

void UI_action_save_p3dos_disk(int drive)
{
    if (UPD_disks[drive] != NULL)
    {
        saves_beta_disk = false;
        saved_drive = drive;
        saving_asked_disk = false;
        save_or_ask(UPD_disks[drive]->path);
    }
}

void UI_action_ask_beta_disk_changes(const char* title, int drive, void(*action)(void))
{
    ask_disk_changes(title, 1 << drive, action);
}

void UI_action_ask_p3dos_disk_changes(const char* title, int drive, void(*action)(void))
{
    ask_disk_changes(title, 1 << (BETA_DRIVE_COUNT + drive), action);
}
#pragma endregion

#pragma region New disks
static char new_disk_path[PATHS_SIZE];

static void insert_new_disk(void)
{
    saving_asked_disk = false;

    // Tried first, so the disk in the drive stays if the file can't be written
    if (File_write(new_disk_path, "", 0) != FILE_WRITE_OK)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_DISK_NOT_CREATED);
        return;
    }

    if (!(saves_beta_disk ? WD_insert_empty_disk(saved_drive) : UPD_insert_empty_disk(saved_drive)))
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_DISK_NO_MEMORY);
        return;
    }

    write_disk(new_disk_path);
}

static void replace_disk(void)
{
    // The old disk may have just been saved to the file chosen for the new one
    if (saving_asked_disk && Paths_file_exists(new_disk_path))
    {
        static char message[PATHS_SIZE + 128];
        snprintf(message, sizeof(message), UI_TEXT_ICON_WARNING " %s already exists.\n      Do you want to replace it with an empty disk?", Paths_get_file_name(new_disk_path));
        UI_window_confirm_show("New disk", message, "Replace", "Cancel", insert_new_disk);
        return;
    }

    insert_new_disk();
}

// It asks about the disk in the drive once the name is chosen: with the UI detached, the Spectrum can write to it until then
static void create_disk(const char* path)
{
    strcpy(new_disk_path, path);
    ask_disk_changes("New disk", 1 << (saves_beta_disk ? saved_drive : BETA_DRIVE_COUNT + saved_drive), replace_disk);
}

// The last recording, or the one that is being reviewed, has something that no file has
static bool is_recording_unsaved(void)
{
    return Rzx_record_unsaved || (Rzx_reviewing && Rzx_review_modified);
}

void UI_action_new_beta_disk(int drive)
{
    saves_beta_disk = true;
    saved_drive = drive;
    saving_asked_disk = false;
    ask_disk_file(create_disk);
}

void UI_action_new_p3dos_disk(int drive)
{
    saves_beta_disk = false;
    saved_drive = drive;
    saving_asked_disk = false;
    ask_disk_file(create_disk);
}

void UI_action_update_disks(void)
{
    if (asked_disk_saved && !UI_modal_count)
    {
        asked_disk_saved = false;
        ask_next_disk();
    }

    // Once the windows of the other questions are closed, as they release their pause
    if (exit_answered && !UI_modal_count)
    {
        exit_answered = false;
        write_recording_and_close();
    }
    update_closing();

    bool modified = false;
    for (int i = 0; i < BETA_DRIVE_COUNT + P3DOS_DRIVE_COUNT; i++)
    {
        modified |= is_disk_modified(i);
    }
    App_set_ask_before_close(modified || Tape_saver_has_blocks() || Rzx_recording || is_recording_unsaved() || Jobs_is_saving());

    if (App_take_close_question())
    {
        // As with ESC: the question can need the save dialog, which doesn't open over another window
        while (UI_modal_count)
        {
            UI_window_close(NULL, true);
        }
        UI_action_quit();
    }
}
#pragma endregion

#pragma region Opening and saving: the actions
typedef struct
{
    char path[PATHS_SIZE];
    char* text;
    bool has_all; // The values
    bool written;
} PokesJob;

static inline void close_context(void)
{
    if (UI_window_find_index(&UI_window_context_menu) != -1)
    {
        UI_window_close(NULL, false);
    }
}

static void save_pokes_work(void* data)
{
    PokesJob* job = data;
    job->written = File_write(job->path, job->text, strlen(job->text)) == FILE_WRITE_OK;
}

static void save_pokes_done(void* data, bool completed)
{
    PokesJob* job = data;
    if (completed)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, !job->written ? MESSAGE_POKES_NOT_SAVED : job->has_all ? MESSAGE_POKES_SAVED : MESSAGE_POKES_SAVED_PART);
        if (!job->written)
        {
            UI_action_save_failed();
        }
    }
    free(job->text);
    free(job);
}

static void save_pokes(const char* file_name)
{
    PokesJob* job = calloc(1, sizeof(PokesJob));
    char* text = Memory_search_make_pokes();
    if (job == NULL || text == NULL)
    {
        free(job);
        free(text);
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_POKES_NOT_SAVED);
        return;
    }

    snprintf(job->path, sizeof(job->path), "%s", file_name);
    job->text = text;
    job->has_all = Memory_search_get_poke_count() == Memory_search_value_count;
    Jobs_run_save(save_pokes_work, save_pokes_done, job);
}

static void on_save_pokes_file(const char* file_name)
{
    if (file_name != NULL && file_name[0])
    {
        save_file(file_name, Paths_has_file_extension(file_name, "pok") ? "" : ".pok", MESSAGE_POKES_PATH_TOO_LONG, save_pokes);
    }
}

static void open_record_dialog(void)
{
    UI_window_open_file_open(UI_OPEN_FILE_MODE_SAVE, FILE_TYPE_RZX, on_record_rzx_file);
}

void UI_action_open_media(void)
{
    close_context();
    UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, FILE_TYPE_TAPES | FILE_TYPE_BETA_DISKS | FILE_TYPE_DSK | FILE_TYPE_SNAPSHOTS | FILE_TYPE_RZX | FILE_TYPE_POK, on_select_file);
}

void UI_action_open_pokes(void)
{
    UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, FILE_TYPE_POK, on_select_pokes);
}

void UI_action_save_pokes(void)
{
    if (Memory_search_get_poke_count() == 0)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_POKES_NOT_IN_FORMAT);
        return;
    }

    UI_window_open_file_open(UI_OPEN_FILE_MODE_SAVE, FILE_TYPE_POK, on_save_pokes_file);
}

void UI_action_pokes(void)
{
    close_context();

    if (UI_modal_count)
    {
        return;
    }

    UI_window_pokes_open();
}
#pragma endregion

#pragma region RZX recordings
// Asks for the file first: the recording starts when it's accepted. A recording that goes on keeps its file, unless it's already written
void UI_action_record_rzx(void)
{
    close_context();

    if (Rzx_reviewing && !Rzx_review_has_file())
    {
        Main_record_rzx(NULL);
        return;
    }

    if (Rzx_record_unsaved)
    {
        UI_window_confirm_show("Record", UI_TEXT_ICON_WARNING " The last recording is not saved.\n      Do you want to discard it and start another one?", "Discard", "Cancel", open_record_dialog);
        return;
    }

    open_record_dialog();
}

void UI_action_save_rzx(void)
{
    close_context();
    UI_window_open_file_open(UI_OPEN_FILE_MODE_SAVE, FILE_TYPE_RZX, on_save_rzx_file);
}

void UI_action_finish_rzx(void)
{
    close_context();

    if (!Rzx_playing)
    {
        return;
    }

    static const char ADDED[] = " finished.rzx";
    char name[UI_EDIT_MAX_LENGTH + 1];
    const char* extension = Paths_get_file_extension(Main_rzx_name);
    const int length = (int)strlen(Main_rzx_name) - (extension != NULL ? (int)strlen(extension) + 1 : 0);
    snprintf(name, sizeof(name), "%.*s%s", max(min(length, UI_EDIT_MAX_LENGTH - (int)sizeof(ADDED)), 0), Main_rzx_name, ADDED);

    UI_window_open_file_open(UI_OPEN_FILE_MODE_SAVE, FILE_TYPE_RZX, on_finish_rzx_file);
    UI_window_open_file_suggest_name("Save small copy", name);
}

void UI_action_stop_rzx(void)
{
    close_context();
    Main_stop_rzx();
}
#pragma endregion

#pragma region Screenshot, pause, reset and NMI
void UI_action_save_media(void)
{
    close_context();
    UI_window_open_file_open(UI_OPEN_FILE_MODE_SAVE, FILE_TYPE_Z80 | FILE_TYPE_SNA, on_save_snapshot_file);
}

void UI_action_rewind(void)
{
    close_context();

    if (!UI_modal_count)
    {
        Main_rewind();
    }
}

void UI_action_screenshot(void)
{
    close_context();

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
    close_context();

    if (!UI_modal_count)
    {
        UI_action_ask_recording("Reset", NULL, Main_reset);
    }
}

void UI_action_nmi(void)
{
    close_context();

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
    close_context();
    UI_window_settings_open(&UI_settings_model);
}
#pragma endregion

#pragma region Saving to tape
// The window that asks about what the Spectrum is saving. If it closes without a tape to write, the user doesn't want to save it
static const UI_Window* save_tape_question = NULL;
static char question_tape[PATHS_SIZE]; // The tape it asks about
static bool question_tape_changed = false; // The answer was about a tape that isn't inserted any more: it asks again
static bool replace_saved_tape = false;
static bool save_written = false; // Something was written since the last answer
static bool closing = false;
static bool closing_waits = false;   // For the files that are being saved
static int64_t closing_tick;

static void ask_new_tape(void)
{
    UI_action_new_tape();

    // It doesn't open over another modal window: it's tried again in the next frame
    save_tape_question = UI_window_find_index(&UI_window_open_file) != -1 ? &UI_window_open_file : NULL;
}

static void write_to_inserted_tape(bool replace)
{
    // Another tape can have finished loading while it asked
    if (Tape_file_name == NULL || strcmp(Tape_file_name, question_tape) != 0)
    {
        question_tape_changed = true;
        return;
    }

    Tape_saver_set_file(Tape_file_name, replace);
    replace_saved_tape = replace;
}

static void add_to_inserted_tape(void)
{
    write_to_inserted_tape(false);
}

static void replace_inserted_tape(void)
{
    write_to_inserted_tape(true);
}

static void ask_save_tape(void)
{
    if (Tape_file_name == NULL)
    {
        ask_new_tape();
        return;
    }

    static char message[PATHS_SIZE + 160];
    const char* name = Paths_get_file_name(Tape_file_name);
    snprintf(question_tape, sizeof(question_tape), "%s", Tape_file_name);

    if (!Tape_saver_can_write(Tape_file_name))
    {
        snprintf(message, sizeof(message), UI_TEXT_ICON_WARNING " The Spectrum is saving, but %s can't be changed.\n      Do you want to create a new tape? It takes the place of the inserted one.", name);
        UI_window_confirm_show("Save to tape", message, "New tape", "Cancel", ask_new_tape);
    }
    else if (Tape_block_count == 0)
    {
        add_to_inserted_tape(); // Nothing to lose
        return;
    }
    else
    {
        snprintf(message, sizeof(message), UI_TEXT_ICON_TAPE " The Spectrum is saving to %s.\n      Do you want to add to the end of the tape, or to replace its contents?", name);
        UI_window_confirm_show_choice("Save to tape", message, "Add to the end", "Replace", "Cancel", add_to_inserted_tape, replace_inserted_tape);
    }

    save_tape_question = &UI_window_confirm;
}

static void ask_save_tape_again(void)
{
    UI_window_confirm_show("Tape not saved", UI_TEXT_ICON_WARNING " The tape file could not be written.\n      What the Spectrum has saved is kept for now. Do you want to save it to a new tape?", "New tape", "Discard", ask_new_tape);
    save_tape_question = &UI_window_confirm;
}

// The inserted tape shows the new blocks. It stays where it was, or before them if it was at its end, so they can be loaded at once
static void show_saved_blocks(void)
{
    if (Tape_file_name == NULL)
    {
        return;
    }

    const bool at_end = Tape_player_block_index >= Tape_player_block_count;
    const int block_index = replace_saved_tape ? 0 : at_end ? Tape_block_count : Tape_player_blocks[Tape_player_block_index].block_index;
    replace_saved_tape = false;

    UI_window_tape_manager_insert_saved(Tape_file_name, block_index);
}

// The answer is only for one SAVE, a header and its data, or for the blocks without a header that follow each other
static void forget_finished_save(void)
{
    static int idle_frames = 0;

    if (Tape_saver_has_blocks())
    {
        idle_frames = 0;
    }
    else if (!Main_paused)
    {
        idle_frames++;
    }

    if (idle_frames > SAVE_END_FRAMES || (save_written && Tape_saver_is_header_first()))
    {
        Tape_saver_set_file("", false);
        idle_frames = 0;
    }

    if (!Tape_saver_file_name[0])
    {
        save_written = false;
    }
}

// Opens the manager, shows it if the UI is hidden and it isn't pinned, or closes it
static void toggle_manager(UI_Window* window, void(*open)(void))
{
    close_context();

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

void UI_action_new_tape(void)
{
    UI_window_open_file_open(UI_OPEN_FILE_MODE_SAVE, FILE_TYPE_TAP, on_new_tape_file);
}

void UI_action_update_tape_saving(void)
{
    forget_finished_save();

    if (save_tape_question != NULL)
    {
        if (UI_window_find_index(save_tape_question) != -1)
        {
            return;
        }

        save_tape_question = NULL;
        if (!Tape_saver_file_name[0] && !tape_not_created && !question_tape_changed)
        {
            Tape_saver_discard();
        }
        question_tape_changed = false;
    }

    // With the UI in its own window the Spectrum goes on while another window waits for an answer. After saving a disk of a question, the next one comes first
    if (UI_modal_count || asked_disk_saved || exit_answered || closing)
    {
        return;
    }

    if (tape_not_created)
    {
        tape_not_created = false;
        ask_save_tape_again();
        return;
    }

    if (Tape_saver_has_blocks() && !Tape_saver_file_name[0])
    {
        ask_save_tape();
        return;
    }

    switch (Tape_saver_write())
    {
        case TAPE_SAVER_HEADER_SAVED:
            save_written = true;
            show_saved_blocks();
            break;

        case TAPE_SAVER_SAVED:
            save_written = true;
            show_saved_blocks();
            UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_TAPE_SAVED);
            break;

        case TAPE_SAVER_ERR_WRITE:
            show_saved_blocks(); // Some can be in the file
            ask_save_tape_again();
            break;

        default:
            break;
    }
}
#pragma endregion

#pragma region Windows and display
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
    close_context();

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
    close_context();
    Display_set_full_screen(!Settings_current.display.full_screen);
}

void UI_action_toggle_detach_ui(void)
{
    close_context();
    if (!UI_modal_count)
    {
        App_toggle_detach_ui();
    }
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

void UI_action_settings(void)
{
    close_context();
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

    close_context();
    Jobs_run(help_work, help_done, &message);
}

void UI_action_about(void)
{
    close_context();
    UI_window_about_open();
}
#pragma endregion

#pragma region Closing BadZX
static void close_app_now(void)
{
    closing = true;
    App_close();
}

// It closes in update_closing, once the files that are being saved are written: later nobody could tell that one failed
static void close_app(void)
{
    if (!closing_waits)
    {
        closing = true;
        closing_waits = true;
        closing_tick = Platform_get_ticks();
    }
}

static void update_closing(void)
{
    if (!closing_waits)
    {
        return;
    }

    if (!Jobs_is_saving())
    {
        closing_waits = false;
        close_app_now();
    }
    else if (Platform_get_ticks() - closing_tick > (int64_t)PLATFORM_TICKS_PER_SECOND * SAVE_WAIT_SECONDS)
    {
        closing_waits = false;
        closing = false;
        UI_window_confirm_show("Exit emulator", UI_TEXT_ICON_WARNING " A file is still being saved.\n      If you exit now, it can be lost.", "Exit", "Cancel", close_app_now);
    }
}

// If it can't be written there either, BadZX stays open and Main_save_rzx asks for another name
static void save_recording_and_close(const char* file_name)
{
    Main_save_rzx(file_name);
    if (!is_recording_unsaved())
    {
        close_app();
    }
}

static void on_save_last_rzx_file(const char* file_name)
{
    save_rzx_file(file_name, MESSAGE_RZX_SAVE_PATH_TOO_LONG, save_recording_and_close);
}

static void ask_last_rzx_file(void)
{
    UI_window_open_file_open(UI_OPEN_FILE_MODE_SAVE, FILE_TYPE_RZX, on_save_last_rzx_file);
}

// The recording is written here and not when the emulator ends, as then it's too late to ask for another file
static void write_recording_and_close(void)
{
    if (Rzx_recording && Rzx_record_review())
    {
        Main_set_paused(true);
    }

    if (Rzx_reviewing && Rzx_review_modified)
    {
        (void)Rzx_review_save();
        Rzx_record_ended = false; // The question below tells it
    }

    if (is_recording_unsaved())
    {
        UI_window_confirm_show_choice("Exit emulator", UI_TEXT_ICON_WARNING " The file of the last recording could not be written.\n      If you exit now, the recording will be lost. Do you want to save it with another name?",
            "Save as", "Don't save", "Cancel", ask_last_rzx_file, close_app);
        return;
    }

    close_app();
}

static void on_exit_answered(void)
{
    exit_answered = true;
}

static void ask_disks_and_close(void)
{
    ask_disk_changes("Exit emulator", ALL_DISKS, on_exit_answered);
}

void UI_action_save_failed(void)
{
    if (closing_waits)
    {
        closing_waits = false;
        closing = false;
        UI_window_error_show("A file could not be saved, so BadZX is still open.\n      You can save it again, or exit without it.");
    }
}

void UI_action_quit(void)
{
    close_context();

    // If the question about the tape was open, this one takes its place. It comes back if the user cancels
    save_tape_question = NULL;
    question_tape_changed = false;

    if (Tape_saver_has_blocks())
    {
        UI_window_confirm_show("Exit emulator", UI_TEXT_ICON_WARNING " What the Spectrum is saving to tape is not in a file yet.\n      If you exit now, it will be lost.", "Exit", "Cancel", ask_disks_and_close);
        return;
    }

    ask_disks_and_close();
}
#pragma endregion

#pragma region Running an action by its shortcut
void UI_action_run(Shortcuts_Action action)
{
    static void(* const actions[SHORTCUTS_ACTION_COUNT])(void) =
    {
        [SHORTCUTS_ACTION_OPEN_MEDIA]    = UI_action_open_media,
        [SHORTCUTS_ACTION_SAVE_SNAPSHOT] = UI_action_save_media,
        [SHORTCUTS_ACTION_REWIND]        = UI_action_rewind, // main.c looks at whether it's still held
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
