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
#define MESSAGE_DISK_ONLY_INSERTED UI_TEXT_ICON_FLOPPY " Disk inserted." UI_TEXT_DETAIL "Auto load doesn't work on custom models."
#define BETA_DRIVE_COUNT  4
#define P3DOS_DRIVE_COUNT 2

#define DRIVE_TEXT_PADDING 6.0f
#define FILE_NAME_OFFSET   60.0f
#define CHANGED_MARK_SIZE  8.0f
#define NEW_DISK_NAME      "(New disk)"

#define MESSAGE_P3DOS_NOT_LOADED UI_TEXT_ICON_WARNING " Disk not loaded." UI_TEXT_DETAIL "The file is not a readable +3 disk."

// What render_drive needs to know of a disk
typedef struct
{
    const char* name; // NULL if there isn't one
    bool can_save;    // It has changes, or no file yet
    bool modified;
} DiskState;

typedef struct
{
    UI_Button open;
    UI_Button new_disk;
    UI_Button save;
    UI_Button eject;
} DriveButtons;

static void button_beta_open_click(void);
static void button_beta_new_click(void);
static void button_beta_save_click(void);
static void button_beta_eject_click(void);
static void button_p3dos_open_click(void);
static void button_p3dos_new_click(void);
static void button_p3dos_save_click(void);
static void button_p3dos_eject_click(void);

#define BETA_BUTTONS                                                             \
    {                                                                            \
        { .text = UI_TEXT_ICON_FOLDER_OPEN, .click = button_beta_open_click },   \
        { .text = UI_TEXT_ICON_NEW, .click = button_beta_new_click },            \
        { .text = UI_TEXT_ICON_SAVE, .click = button_beta_save_click },          \
        { .text = UI_TEXT_ICON_EJECT, .click = button_beta_eject_click }         \
    }

#define P3DOS_BUTTONS                                                            \
    {                                                                            \
        { .text = UI_TEXT_ICON_FOLDER_OPEN, .click = button_p3dos_open_click },  \
        { .text = UI_TEXT_ICON_NEW, .click = button_p3dos_new_click },           \
        { .text = UI_TEXT_ICON_SAVE, .click = button_p3dos_save_click },         \
        { .text = UI_TEXT_ICON_EJECT, .click = button_p3dos_eject_click }        \
    }

static DriveButtons beta_buttons[BETA_DRIVE_COUNT] = { BETA_BUTTONS, BETA_BUTTONS, BETA_BUTTONS, BETA_BUTTONS };
static DriveButtons p3dos_buttons[P3DOS_DRIVE_COUNT] = { P3DOS_BUTTONS, P3DOS_BUTTONS };

// The drive and the file of the action that waits for the question about the changes of a disk
static int asked_drive;
static char asked_file[PATHS_SIZE];

static void on_select_beta_file(const char* file_name)
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    UI_window_disk_manager_beta_insert(UI_window_disk_manager_drive, file_name);
}

static void on_select_p3dos_file(const char* file_name)
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    UI_window_disk_manager_p3dos_insert(UI_window_disk_manager_drive, file_name);
}

// Returns the drive of the button that was clicked, or -1
static int find_drive(const DriveButtons* buttons, int count)
{
    for (int i = 0; i < count; i++)
    {
        const void* sender = UI_hover_sender;
        if (sender == &buttons[i].open || sender == &buttons[i].new_disk || sender == &buttons[i].save || sender == &buttons[i].eject)
        {
            return i;
        }
    }
    return -1;
}

static void button_beta_open_click(void)
{
    UI_window_disk_manager_drive = find_drive(beta_buttons, BETA_DRIVE_COUNT);
    if (UI_window_disk_manager_drive == -1)
    {
        return;
    }

    UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, UI_FILE_FILTER_FLOPPY_BETA, on_select_beta_file);
}

static void new_beta_disk(void)
{
    UI_action_new_beta_disk(asked_drive);
}

static void button_beta_new_click(void)
{
    const int drive = find_drive(beta_buttons, BETA_DRIVE_COUNT);
    if (drive != -1)
    {
        asked_drive = drive;
        UI_action_ask_beta_disk_changes("New disk", drive, new_beta_disk);
    }
}

static void button_beta_save_click(void)
{
    const int drive = find_drive(beta_buttons, BETA_DRIVE_COUNT);
    if (drive != -1)
    {
        UI_action_save_beta_disk(drive);
    }
}

static void eject_beta_disk(void)
{
    WD_eject_disk(asked_drive);
}

static void button_beta_eject_click(void)
{
    const int drive = find_drive(beta_buttons, BETA_DRIVE_COUNT);
    if (drive != -1)
    {
        asked_drive = drive;
        UI_action_ask_beta_disk_changes("Eject disk", drive, eject_beta_disk);
    }
}

static void button_p3dos_open_click(void)
{
    UI_window_disk_manager_drive = find_drive(p3dos_buttons, P3DOS_DRIVE_COUNT);
    if (UI_window_disk_manager_drive == -1)
    {
        return;
    }

    UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, UI_FILE_FILTER_FLOPPY_P3DOS, on_select_p3dos_file);
}

static void new_p3dos_disk(void)
{
    UI_action_new_p3dos_disk(asked_drive);
}

static void button_p3dos_new_click(void)
{
    const int drive = find_drive(p3dos_buttons, P3DOS_DRIVE_COUNT);
    if (drive != -1)
    {
        asked_drive = drive;
        UI_action_ask_p3dos_disk_changes("New disk", drive, new_p3dos_disk);
    }
}

static void button_p3dos_save_click(void)
{
    const int drive = find_drive(p3dos_buttons, P3DOS_DRIVE_COUNT);
    if (drive != -1)
    {
        UI_action_save_p3dos_disk(drive);
    }
}

static void eject_p3dos_disk(void)
{
    UPD_eject_disk(asked_drive);
}

static void button_p3dos_eject_click(void)
{
    const int drive = find_drive(p3dos_buttons, P3DOS_DRIVE_COUNT);
    if (drive != -1)
    {
        asked_drive = drive;
        UI_action_ask_p3dos_disk_changes("Eject disk", drive, eject_p3dos_disk);
    }
}

static DiskState get_disk_state(bool inserted, const char* path, bool modified)
{
    if (!inserted)
    {
        return (DiskState){ NULL, false, false };
    }

    return (DiskState){ path != NULL ? Paths_get_file_name(path) : NEW_DISK_NAME, modified || path == NULL, modified };
}

static void render_button(UI_Window* window, UI_Button* button, const char* tooltip, bool enabled, float* x, float* y)
{
    button->flags = UI_SMALL_BUTTON | (enabled ? 0 : UI_BUTTON_DISABLED);
    UI_tool_button_render(window, button, tooltip, x, y);
    *x += UI_theme_current->TOOL_BUTTON_MARGIN;
}

// Renders the buttons, the drive letter, the file name of the disk and the mark of its changes
static void render_drive(UI_Window* window, DriveButtons* buttons, int drive, DiskState disk, bool enabled, float x, float* y)
{
    const float* text_color = enabled ? UI_theme_current->CONTROLS_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR;

    // A disk can be saved also after changing to a model without its drive
    render_button(window, &buttons->open, "Open disk file", enabled, &x, y);
    render_button(window, &buttons->new_disk, "New disk file", enabled, &x, y);
    render_button(window, &buttons->save, "Save the changes of the disk", disk.can_save, &x, y);
    render_button(window, &buttons->eject, "Eject disk", enabled && disk.name != NULL, &x, y);

    char buffer[16];
    snprintf(buffer, sizeof(buffer), UI_TEXT_FONT_SMALL "Drive %c", drive + 'A');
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

    const bool beta_enabled = Model_current->beta_disk;

    UI_text_render("Beta disk interface", x, y, beta_enabled ? UI_theme_current->CONTROLS_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    y += UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN;

    for (int i = 0; i < BETA_DRIVE_COUNT; i++)
    {
        const WD_Disk* disk = WD_disks[i];
        render_drive(window, &beta_buttons[i], i, get_disk_state(disk != NULL, disk != NULL ? disk->path : NULL, disk != NULL && disk->modified), beta_enabled, x, &y);
    }

    const bool p3dos_enabled = Model_current->id == MODEL_ZX_SPECTRUM_128K_PLUS3_ID;

    y += UI_theme_current->CONTROLS_MARGIN;
    UI_text_render("+3 dos interface", x, y, p3dos_enabled ? UI_theme_current->CONTROLS_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    y += UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN;

    for (int i = 0; i < P3DOS_DRIVE_COUNT; i++)
    {
        const UPD_Disk* disk = UPD_disks[i];
        render_drive(window, &p3dos_buttons[i], i, get_disk_state(disk != NULL, disk != NULL ? disk->path : NULL, disk != NULL && disk->modified), p3dos_enabled, x, &y);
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

int UI_window_disk_manager_drive = -1;

void UI_window_disk_manager_open(void)
{
    if (!UI_window_restore_layout(&UI_window_disk_manager, &Settings_current.windows.disk_manager))
    {
        UI_window_disk_manager.x = UI_viewport_width - UI_window_disk_manager.width - 10.0f;
        UI_window_disk_manager.y = 10.0f;
    }

    UI_window_open(&UI_window_disk_manager);
}

// The snapshots of the auto loads are of the Pentagon and the +3. A custom model with the drive stays, and the user starts the disk
static void auto_load(bool has_drive, void(*load)(void))
{
    if (Model_is_custom(Model_current) && has_drive)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_DISK_ONLY_INSERTED);
        return;
    }

    UI_action_ask_recording("Load disk", NULL, load);
}

static void beta_auto_load(void)
{
    if (Snapshot_z80_apply_beta_disk_boot(0))
    {
        Main_set_paused(false);
    }
}

static void p3dos_auto_load(void)
{
    if (Snapshot_z80_apply_resource(IDR_SNAPSHOT_128K_P3_LOAD_DSK, NULL))
    {
        Main_set_paused(false);
    }
}

static void insert_beta_disk(void)
{
    if (!WD_insert_disk(asked_drive, asked_file))
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_BETA_NOT_LOADED);
        return;
    }

    if (asked_drive == 0 && Settings_current.devices.auto_load_media)
    {
        auto_load(Model_current->beta_disk, beta_auto_load);
    }
}

void UI_window_disk_manager_beta_insert(int drive, const char* file_name)
{
    asked_drive = drive;
    snprintf(asked_file, sizeof(asked_file), "%s", file_name);
    UI_action_ask_beta_disk_changes("Open disk", drive, insert_beta_disk);
}

static void insert_p3dos_disk(void)
{
    if (!UPD_insert_disk(asked_drive, asked_file))
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_P3DOS_NOT_LOADED);
        return;
    }

    if (asked_drive == 0 && Settings_current.devices.auto_load_media)
    {
        auto_load(Model_current->id == MODEL_ZX_SPECTRUM_128K_PLUS3_ID, p3dos_auto_load);
    }
}

void UI_window_disk_manager_p3dos_insert(int drive, const char* file_name)
{
    asked_drive = drive;
    snprintf(asked_file, sizeof(asked_file), "%s", file_name);
    UI_action_ask_p3dos_disk_changes("Open disk", drive, insert_p3dos_disk);
}
