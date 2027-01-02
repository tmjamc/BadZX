#include "ui_window_disk_manager.h"

#include <stdio.h>
#include "settings.h"
#include "ui_main.h"
#include "ui_text.h"
#include "ui_rect.h"
#include "ui_theme.h"
#include "ui_button.h"
#include "ui_actions.h"
#include "wd_1793.h"
#include "u_pd_765_a.h"
#include "snapshot.h"
#include "resources.h"
#include "main.h"
#include "ui_window_open_file.h"
#include "ui_window_notification.h"
#include "paths.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MESSAGE_BETA_NOT_LOADED  UI_TEXT_ICON_WARNING " Disk not loaded." UI_TEXT_DETAIL "The file is not a readable TR-DOS disk."
#define MESSAGE_P3DOS_NOT_LOADED UI_TEXT_ICON_WARNING " Disk not loaded." UI_TEXT_DETAIL "The file is not a readable +3 disk."
#define MESSAGE_DISK_ONLY_INSERTED UI_TEXT_ICON_FLOPPY " Disk inserted." UI_TEXT_DETAIL "Auto load doesn't work on custom models."
#define BETA_DRIVE_COUNT  4
#define P3DOS_DRIVE_COUNT 2
#define DRIVE_COUNT       (BETA_DRIVE_COUNT + P3DOS_DRIVE_COUNT)

#define DRIVE_TEXT_PADDING 6.0f
#define FILE_NAME_OFFSET   60.0f
#define CHANGED_MARK_SIZE  8.0f
#define NEW_DISK_NAME      "(New disk)"

// What render_drive needs to know of a disk
typedef struct
{
    const char* name; // NULL if there isn't one
    bool can_save;    // It has changes, or no file yet
    bool modified;
} DiskState;

// The Beta disk interface or the one of the +3
typedef struct
{
    const char* title;
    uint16_t file_types;
    const char* message_not_loaded;
    bool(*is_enabled)(void); // The model has it
    DiskState(*get_disk)(int drive);
    bool(*insert)(int drive, const char* file_name);
    void(*eject)(int drive);
    void(*auto_load)(void);
    void(*new_disk)(int drive);
    void(*save)(int drive);
    void(*ask_changes)(const char* title, int drive, void(*action)(void));
} DiskInterface;

typedef struct
{
    const DiskInterface* disk_interface;
    int index; // In its interface
    UI_Button open;
    UI_Button new_disk;
    UI_Button save;
    UI_Button eject;
} Drive;

static DiskState get_disk_state(bool inserted, const char* path, bool modified)
{
    if (!inserted)
    {
        return (DiskState){ NULL, false, false };
    }

    return (DiskState){ path != NULL ? Paths_get_file_name(path) : NEW_DISK_NAME, modified || path == NULL, modified };
}

static bool is_beta_enabled(void)
{
    return Model_current->beta_disk;
}

static DiskState get_beta_disk(int drive)
{
    const WD_Disk* disk = WD_disks[drive];
    return get_disk_state(disk != NULL, disk != NULL ? disk->path : NULL, disk != NULL && disk->modified);
}

// The model chosen in the open dialog with the last disk
static Model_Id selected_model;

static void beta_auto_load(void)
{
    if (Snapshot_z80_apply_beta_disk_boot(0, selected_model))
    {
        Main_run_new_machine();
    }
}

static bool is_p3dos_enabled(void)
{
    return Model_current->id == MODEL_ZX_SPECTRUM_128K_PLUS3_ID;
}

static DiskState get_p3dos_disk(int drive)
{
    const UPD_Disk* disk = UPD_disks[drive];
    return get_disk_state(disk != NULL, disk != NULL ? disk->path : NULL, disk != NULL && disk->modified);
}

static void p3dos_auto_load(void)
{
    if (Snapshot_z80_apply_resource(IDR_SNAPSHOT_128K_P3_LOAD_DSK, NULL))
    {
        Main_run_new_machine();
    }
}

static const DiskInterface beta =
{
    .title = "Beta disk interface",
    .file_types = FILE_TYPE_BETA_DISKS,
    .message_not_loaded = MESSAGE_BETA_NOT_LOADED,
    .is_enabled = is_beta_enabled,
    .get_disk = get_beta_disk,
    .insert = WD_insert_disk,
    .eject = WD_eject_disk,
    .auto_load = beta_auto_load,
    .new_disk = UI_action_new_beta_disk,
    .save = UI_action_save_beta_disk,
    .ask_changes = UI_action_ask_beta_disk_changes
};

static const DiskInterface p3dos =
{
    .title = "+3 dos interface",
    .file_types = FILE_TYPE_DSK,
    .message_not_loaded = MESSAGE_P3DOS_NOT_LOADED,
    .is_enabled = is_p3dos_enabled,
    .get_disk = get_p3dos_disk,
    .insert = UPD_insert_disk,
    .eject = UPD_eject_disk,
    .auto_load = p3dos_auto_load,
    .new_disk = UI_action_new_p3dos_disk,
    .save = UI_action_save_p3dos_disk,
    .ask_changes = UI_action_ask_p3dos_disk_changes
};

static void button_open_click(void);
static void button_new_click(void);
static void button_save_click(void);
static void button_eject_click(void);

#define DRIVE(disk_interface, index)                                      \
    {                                                                     \
        disk_interface, index,                                            \
        { .text = UI_TEXT_ICON_FOLDER_OPEN, .click = button_open_click }, \
        { .text = UI_TEXT_ICON_NEW, .click = button_new_click },          \
        { .text = UI_TEXT_ICON_SAVE, .click = button_save_click },        \
        { .text = UI_TEXT_ICON_EJECT, .click = button_eject_click }       \
    }

// The ones of the Beta disk interface first
static Drive drives[DRIVE_COUNT] = { DRIVE(&beta, 0), DRIVE(&beta, 1), DRIVE(&beta, 2), DRIVE(&beta, 3), DRIVE(&p3dos, 0), DRIVE(&p3dos, 1) };

// The drive that waits for the file of the open dialog
static const Drive* opened_drive;

// The drive and the file of the action that waits for the question about the changes of a disk
static const Drive* asked_drive;
static char asked_file[PATHS_SIZE];

// The snapshots of the auto loads are of the Pentagon, the Scorpion and the +3. A custom model with the drive stays, and the user starts the disk
static void auto_load(const DiskInterface* disk_interface)
{
    if (Model_is_custom(Model_current) && disk_interface->is_enabled())
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_DISK_ONLY_INSERTED);
        return;
    }

    UI_action_ask_recording("Load disk", NULL, disk_interface->auto_load);
}

static void insert_asked_disk(void)
{
    const DiskInterface* disk_interface = asked_drive->disk_interface;
    if (!disk_interface->insert(asked_drive->index, asked_file))
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, disk_interface->message_not_loaded);
        return;
    }

    if (asked_drive->index == 0 && Settings_current.devices.auto_load_media)
    {
        auto_load(disk_interface);
    }
}

static void insert_disk(const Drive* drive, const char* file_name)
{
    asked_drive = drive;
    selected_model = Model_choice_id(UI_window_open_file_selected_model);
    snprintf(asked_file, sizeof(asked_file), "%s", file_name);
    drive->disk_interface->ask_changes("Open disk", drive->index, insert_asked_disk);
}

static void on_select_file(const char* file_name)
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    insert_disk(opened_drive, file_name);
}

// Returns the drive of the button that was clicked, or NULL
static const Drive* find_drive(void)
{
    const void* sender = UI_hover_sender;
    for (int i = 0; i < DRIVE_COUNT; i++)
    {
        const Drive* drive = &drives[i];
        if (sender == &drive->open || sender == &drive->new_disk || sender == &drive->save || sender == &drive->eject)
        {
            return drive;
        }
    }
    return NULL;
}

static void button_open_click(void)
{
    const Drive* drive = find_drive();
    if (drive != NULL)
    {
        opened_drive = drive;
        UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, drive->disk_interface->file_types, on_select_file);
    }
}

static void button_new_click(void)
{
    const Drive* drive = find_drive();
    if (drive != NULL)
    {
        drive->disk_interface->new_disk(drive->index);
    }
}

static void button_save_click(void)
{
    const Drive* drive = find_drive();
    if (drive != NULL)
    {
        drive->disk_interface->save(drive->index);
    }
}

static void eject_asked_disk(void)
{
    asked_drive->disk_interface->eject(asked_drive->index);
}

static void button_eject_click(void)
{
    const Drive* drive = find_drive();
    if (drive != NULL)
    {
        asked_drive = drive;
        drive->disk_interface->ask_changes("Eject disk", drive->index, eject_asked_disk);
    }
}

static void render_button(UI_Window* window, UI_Button* button, const char* tooltip, bool enabled, float* x, float* y)
{
    button->flags = UI_SMALL_BUTTON | (enabled ? 0 : UI_BUTTON_DISABLED);
    UI_tool_button_render(window, button, tooltip, x, y);
    *x += UI_theme_current->TOOL_BUTTON_MARGIN;
}

// Renders the buttons, the drive letter, the file name of the disk and the mark of its changes
static void render_drive(UI_Window* window, Drive* drive, bool enabled, float x, float* y)
{
    const DiskState disk = drive->disk_interface->get_disk(drive->index);
    const float* text_color = enabled ? UI_theme_current->CONTROLS_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR;

    // A disk can be saved also after changing to a model without its drive
    render_button(window, &drive->open, "Open disk file", enabled, &x, y);
    render_button(window, &drive->new_disk, "New disk file", enabled, &x, y);
    render_button(window, &drive->save, "Save the changes of the disk", disk.can_save, &x, y);
    render_button(window, &drive->eject, "Eject disk", enabled && disk.name != NULL, &x, y);

    char buffer[16];
    snprintf(buffer, sizeof(buffer), UI_TEXT_FONT_SMALL "Drive %c", drive->index + 'A');
    // The drive letter and the file name share a box that ends at the padding of the window
    const float box_width = window->width - x + window->x - UI_theme_current->WINDOW_CLIENT_PADDING;
    UI_rect_render(x, *y, box_width, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);
    UI_rect_fill(x + UI_theme_current->CONTROLS_BORDER_WIDTH, *y + UI_theme_current->CONTROLS_BORDER_WIDTH, 52.0f, UI_theme_current->TOOL_BUTTON_SIZE - UI_theme_current->CONTROLS_BORDER_WIDTH * 2.0f, 0.0f, UI_theme_current->CONTROLS_BORDER_COLOR);
    UI_text_render(buffer, x + DRIVE_TEXT_PADDING, *y, text_color);

    float name_width = box_width - FILE_NAME_OFFSET - DRIVE_TEXT_PADDING;
    if (disk.modified)
    {
        const float mark_x = x + box_width - DRIVE_TEXT_PADDING - CHANGED_MARK_SIZE;
        UI_rect_fill(mark_x, *y + (UI_theme_current->TOOL_BUTTON_SIZE - CHANGED_MARK_SIZE) / 2.0f, CHANGED_MARK_SIZE, CHANGED_MARK_SIZE, CHANGED_MARK_SIZE / 2.0f, UI_theme_current->LIST_SELECTED_MARK_COLOR);
        name_width -= CHANGED_MARK_SIZE + DRIVE_TEXT_PADDING;
    }
    UI_text_render_trim(disk.name == NULL ? "(Empty)" : disk.name, x + FILE_NAME_OFFSET, *y, text_color, name_width);

    *y += UI_theme_current->CONTROLS_MARGIN + UI_theme_current->TOOL_BUTTON_SIZE;
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    const float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    for (int i = 0; i < DRIVE_COUNT; i++)
    {
        const DiskInterface* disk_interface = drives[i].disk_interface;
        const bool enabled = disk_interface->is_enabled();

        if (drives[i].index == 0)
        {
            y += i > 0 ? UI_theme_current->CONTROLS_MARGIN : 0.0f;
            UI_text_render(disk_interface->title, x, y, enabled ? UI_theme_current->CONTROLS_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
            y += UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN;
        }

        render_drive(window, &drives[i], enabled, x, &y);
    }
}

static void on_close(void)
{
    UI_window_save_layout(&UI_window_disk_manager, &Settings_current.windows.disk_manager);
}

UI_Window UI_window_disk_manager =
{
    "Disk manager", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    420.0f, 318.0f, 800.0f, 318.0f
};

void UI_window_disk_manager_open(void)
{
    if (!UI_window_restore_layout(&UI_window_disk_manager, &Settings_current.windows.disk_manager))
    {
        UI_window_disk_manager.x = UI_viewport_width - UI_window_disk_manager.width - 10.0f;
        UI_window_disk_manager.y = 10.0f;
    }

    UI_window_open(&UI_window_disk_manager);
}

void UI_window_disk_manager_beta_insert(int drive, const char* file_name)
{
    insert_disk(&drives[drive], file_name);
}

void UI_window_disk_manager_p3dos_insert(int drive, const char* file_name)
{
    insert_disk(&drives[BETA_DRIVE_COUNT + drive], file_name);
}
