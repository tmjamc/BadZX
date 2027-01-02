#include "ui_window_open_file.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include "settings.h"
#include "paths.h"
#include "platform.h"
#include "keyboard.h"
#include "code_page.h"
#include "str.h"
#include "jobs.h"
#include "archive.h"
#include "game_lookup.h"
#include "models.h"
#include "ui_text.h"
#include "ui_edit.h"
#include "ui_list.h"
#include "ui_theme.h"
#include "ui_table.h"
#include "ui_button.h"
#include "ui_main.h"
#include "ui_focus.h"
#include "ui_actions.h"
#include "ui_check.h"
#include "ui_dropdown.h"
#include "ui_game_pictures.h"
#include "ui_rect.h"
#include "ui_window_choose_game.h"
#include "ui_window_confirm.h"
#include "ui_window_notification.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define NAME_COLUMN_PADDING 40.0f
#define SIZE_COLUMN_PADDING 20.0f
#define DATE_COLUMN_PADDING 8.0f
#define DEFAULT_WIDTH       800.0f
#define DEFAULT_HEIGHT      560.0f
#define AUTO_LOAD_WIDTH     312.0f // The check and the model
#define CARD_FOLDER_BUTTON_WIDTH 110.0f
#define SIZE_COLUMN_WIDTH   60.0f
#define DATE_COLUMN_WIDTH   107.0f
#define MAX_VOLUMES         26
#define ICON_LENGTH         4 // Icon and space before the file name
#define GAME_PANEL_PADDING  8.0f
#define GAME_PANEL_HEIGHT   (UI_GAME_PICTURE_HEIGHT + GAME_PANEL_PADDING * 2.0f) // Also a normal line and four small ones
#define GAME_CANDIDATES_MAX 4
#define GAME_MODELS_MAX     4
#define GAME_LINE_SIZE      512
#define GAME_SEARCH_DELAY   (PLATFORM_TICKS_PER_SECOND / 4) // What is in the database comes sooner, and the message would blink

#define SIZE_UNIT_COUNT     5
#define SIZE_UNIT_SIZE      1024.0

#define SEARCH_SIZE         256
#define SEARCH_TIMEOUT      PLATFORM_TICKS_PER_SECOND // Characters typed after this time start a new search

#define MESSAGE_ZIP_EMPTY   UI_TEXT_ICON_WARNING " File not opened." UI_TEXT_DETAIL "The .zip has nothing that BadZX can open."

enum
{
    COLUMN_NAME = 0,
    COLUMN_SIZE = 1,
    COLUMN_DATE = 2,
    COLUMN_COUNT
};

typedef struct
{
    int id;
    char path[PATHS_SIZE];
    char previous_path[PATHS_SIZE];
    bool show_hidden;
    bool show_archives;
    uint32_t filter;
    char selected_file[PATHS_SIZE]; // File or folder to select, or empty
    UI_TableRow* rows;
    int count;
    int folder_count;
    const char* zip_folder; // Folder inside the zip being listed, with a final separator, or empty
    char* zip_file;         // First supported file of the zip, in any folder. A .pok only without others
    int zip_file_count;     // Without the .pok files, which come with a game
    int zip_pokes_count;
} Listing;

typedef struct
{
    int count;
    Platform_Volume list[MAX_VOLUMES];
} Volumes;

int UI_window_open_file_selected_model;
char UI_window_open_file_name[UI_EDIT_MAX_LENGTH + 1] = "";

static const char* const SIZE_UNITS[SIZE_UNIT_COUNT] = { "B", "KB", "MB", "GB", "TB" };
static const char* const volumes_icons[PLATFORM_VOLUME_KIND_COUNT] = { UI_TEXT_ICON_CROSS, UI_TEXT_ICON_USB_STICK, UI_TEXT_ICON_HARD_DISK, UI_TEXT_ICON_LINK, UI_TEXT_ICON_CD_DVD, UI_TEXT_ICON_MEMORY };
static const char* const USER_FOLDERS[PLATFORM_USER_FOLDER_COUNT] = { "Home", "Desktop", "Documents", "Downloads", "Pictures", "Music", "Videos" };

// The models for the machines of ZXDB, the best one first. The other machines, as the Timex, have none
static const struct
{
    const char* name;
    Model_Id models[GAME_MODELS_MAX];
}
GAME_MACHINES[] =
{
    { "ZX-Spectrum 16K",         { MODEL_ZX_SPECTRUM_48K_ID, MODEL_ZX_SPECTRUM_16K_ID, MODEL_INVES_SPECTRUM_PLUS_ID } },
    { "ZX-Spectrum 16K/48K",     { MODEL_ZX_SPECTRUM_48K_ID, MODEL_ZX_SPECTRUM_16K_ID, MODEL_INVES_SPECTRUM_PLUS_ID } },
    { "ZX-Spectrum 48K",         { MODEL_ZX_SPECTRUM_48K_ID, MODEL_INVES_SPECTRUM_PLUS_ID } },
    { "ZX-Spectrum 48K/128K",    { MODEL_ZX_SPECTRUM_128K_ID, MODEL_ZX_SPECTRUM_128K_PLUS2_ID, MODEL_ZX_SPECTRUM_128K_PLUS2A_ID, MODEL_ZX_SPECTRUM_128K_PLUS3_ID } },
    { "ZX-Spectrum 128K",        { MODEL_ZX_SPECTRUM_128K_ID, MODEL_ZX_SPECTRUM_128K_PLUS2_ID, MODEL_ZX_SPECTRUM_128K_PLUS2A_ID, MODEL_ZX_SPECTRUM_128K_PLUS3_ID } },
    { "ZX-Spectrum 128 +2",      { MODEL_ZX_SPECTRUM_128K_PLUS2_ID, MODEL_ZX_SPECTRUM_128K_ID } },
    { "ZX-Spectrum 128 +2A/+3",  { MODEL_ZX_SPECTRUM_128K_PLUS2A_ID, MODEL_ZX_SPECTRUM_128K_PLUS3_ID } },
    { "ZX-Spectrum 128 +2B",     { MODEL_ZX_SPECTRUM_128K_PLUS2A_ID, MODEL_ZX_SPECTRUM_128K_PLUS3_ID } },
    { "ZX-Spectrum 128 +3",      { MODEL_ZX_SPECTRUM_128K_PLUS3_ID } },
    { "Pentagon 128",            { MODEL_PENTAGON_128K_ID } },
    { "Scorpion",                { MODEL_SCORPION_256K_ID } }
};

static char* volumes_paths[MAX_VOLUMES];
static char* volumes_descriptions[MAX_VOLUMES];
static char* user_folders_paths[PLATFORM_USER_FOLDER_COUNT];
static const char* user_folders_descriptions[PLATFORM_USER_FOLDER_COUNT];
static char current_path[PATHS_SIZE] = "";
static int listing_id = 0;
static bool listing_pending = false;
static bool open_single_file = false; // Open the file directly if the pending listing is a zip with only one
static float min_column_name_width = 0.0f;
static float min_column_size_width = 0.0f;
static float min_column_date_width = 0.0f;
static bool show_hidden_files = false;
static uint32_t file_filter;
static int model_choice = 0;
static int user_model_choice = 0;             // The current model, or the last one that the user chose in the dialog
static bool is_model_chosen_for_file = false; // The user chose it with the selected file, so it isn't changed for its game
static UI_OpenFileMode mode = UI_OPEN_FILE_MODE_OPEN;

static uint32_t search_text[SEARCH_SIZE]; // Unicode, in lower case
static int search_length = 0;
static int64_t search_time = 0;

static UI_List volumes_list =
{
    "Volumes", 200.0f, 0.0f, UI_LIST_AUTO_HEIGHT | UI_LIST_KEYS_ONLY_MARK, 0, (const char* const*)volumes_descriptions
};

static UI_List user_folders_list =
{
    "User folders", 200.0f, 0.0f, UI_LIST_AUTO_HEIGHT | UI_LIST_KEYS_ONLY_MARK, 0, user_folders_descriptions
};

static UI_TableColumn files_columns[COLUMN_COUNT] =
{
    {"Name", 400.0f, 0 },
    {"Size", SIZE_COLUMN_WIDTH, UI_TABLE_COLUMN_ALIGN_RIGHT },
    {"Date modified", DATE_COLUMN_WIDTH, UI_TABLE_COLUMN_NO_TRIM}
};

static UI_Table files_table =
{
    0.0f, 0.0f, 0, COLUMN_COUNT, files_columns,
    .selected_row_id = -1, // Empty until the first folder is listed
    .default_focus = true
};

static UI_TableColumn recent_folders_columns[1] =
{
    {"Recent", 0.0f, UI_TABLE_COLUMN_AUTO_WIDTH }
};

static UI_Table recent_folders_table =
{
    200.0f, 0.0f, 0, 1, recent_folders_columns,
    .keys_only_mark = true
};

// Like UI_window_open_file_name, which is the one of the snapshots
static char recording_name[UI_EDIT_MAX_LENGTH + 1] = "";
static char tape_name[UI_EDIT_MAX_LENGTH + 1] = "";
static char beta_disk_name[UI_EDIT_MAX_LENGTH + 1] = "";
static char p3dos_disk_name[UI_EDIT_MAX_LENGTH + 1] = "";
static char pokes_name[UI_EDIT_MAX_LENGTH + 1] = "";
static char suggested_name[UI_EDIT_MAX_LENGTH + 1] = "";

// What is saved with each filter. The last one is for all the others
static const struct
{
    uint32_t filter;
    const char* title;
    char* name;
} SAVE_DIALOGS[] =
{
    { FILE_TYPE_RZX, "Save recording", recording_name },
    { FILE_TYPE_TAP, "New tape", tape_name },
    { FILE_TYPE_TRD, "Save disk", beta_disk_name },
    { FILE_TYPE_DSK, "Save disk", p3dos_disk_name },
    { FILE_TYPE_POK, "Save pokes", pokes_name },
    { 0, "Save snapshot", UI_window_open_file_name }
};

static UI_Edit edit_file_name =
{
    UI_window_open_file_name, 0.0f, 0.0f, 0, -1
};

static char game_row_path[PATHS_SIZE] = ""; // Of the selected row, or empty if it can't have a game
static bool game_zip_pending = false;       // The row is a zip, and its files aren't known yet
static bool game_zip_listing = false;

static int64_t game_ticks = 0;

static void(*on_select_file)(const char*);
static void(*on_open_zip)(const char*);
static bool keep_open = false;

#pragma region Rows of the table
static void free_rows(UI_TableRow* rows, int count)
{
    for (int i = 0; i < count; i++)
    {
        if (rows[i].column_values != NULL)
        {
            for (int j = 0; j < COLUMN_COUNT; j++)
            {
                free(rows[i].column_values[j]);
            }
            free(rows[i].column_values);
        }
    }
    free(rows);
}

// Returns NULL if the filter doesn't have the type of the file
static char* file_icon(const char* name, uint32_t filter)
{
    const uint32_t type = File_type_get(name) & filter;

    if (type & FILE_TYPE_TAPES)
    {
        return UI_TEXT_ICON_TAPE;
    }
    if (type & FILE_TYPE_BETA_DISKS)
    {
        return UI_TEXT_ICON_FLOPPY;
    }
    if (type & FILE_TYPE_DSK)
    {
        return UI_TEXT_ICON_FLOPPY_3_INCH;
    }
    if (type & (FILE_TYPE_SNAPSHOTS | FILE_TYPE_ROM))
    {
        return UI_TEXT_ICON_MEMORY;
    }
    if (type & FILE_TYPE_RZX)
    {
        return UI_TEXT_ICON_PLAY;
    }
    if (type & FILE_TYPE_POK)
    {
        return UI_TEXT_ICON_FLASH;
    }
    if (type & FILE_TYPE_CARD)
    {
        return UI_TEXT_ICON_HARD_DISK;
    }
    return NULL;
}

static char* disk_file_icon(const char* name, bool folder, const Listing* listing)
{
    if (folder)
    {
        return UI_TEXT_ICON_CLOSED_FOLDER;
    }

    const char* ext = Paths_get_file_extension(name);
    if (ext != NULL && _stricmp(ext, "zip") == 0)
    {
        return listing->show_archives ? UI_TEXT_ICON_FOLDER_ZIP : NULL;
    }
    if (ext != NULL && _stricmp(ext, "gz") == 0 && !listing->show_archives)
    {
        return NULL;
    }
    return file_icon(name, listing->filter);
}

// Zips are opened like folders
static bool is_folder(const char* row_name)
{
    return row_name[1] == UI_TEXT_ICON_CLOSED_FOLDER[1] || row_name[1] == UI_TEXT_ICON_FOLDER_ZIP[1];
}

static char* format_size(uint64_t size)
{
    double value = (double)size;
    int unit = 0;
    while (value >= SIZE_UNIT_SIZE && unit < SIZE_UNIT_COUNT - 1)
    {
        value /= SIZE_UNIT_SIZE;
        unit++;
    }

    if (unit == 0)
    {
        return string_format("%u %s", (unsigned)size, SIZE_UNITS[0]);
    }
    return string_format(value < 10.0 ? "%.1f %s" : "%.0f %s", value, SIZE_UNITS[unit]);
}

static float column_width(const UI_TableRow* rows, int count, int column, float padding)
{
    float width = 0.0f;
    for (int i = 0; i < count; i++)
    {
        const char* text = rows[i].column_values != NULL ? rows[i].column_values[column] : NULL;
        const float text_width = text != NULL ? UI_text_width(text) : 0.0f;
        if (width < text_width)
        {
            width = text_width;
        }
    }
    return width + padding;
}

// Adds a row sorted by name, folders first. Folders of a zip have no date.
static bool add_row(Listing* listing, const char* icon, const char* name, bool folder, bool hidden, uint64_t size, const time_t* time)
{
    char** values = calloc(COLUMN_COUNT, sizeof(char*));
    char* text = string_format("%s %s", icon, name);
    UI_TableRow* rows = realloc(listing->rows, (listing->count + 1) * sizeof(UI_TableRow));
    if (rows != NULL)
    {
        listing->rows = rows;
    }
    if (values == NULL || text == NULL || rows == NULL)
    {
        free(values);
        free(text);
        return false;
    }

    const int first = folder ? 0 : listing->folder_count;
    int i = folder ? listing->folder_count : listing->count;
    while (i > first && _strcmpi(rows[i - 1].column_values[COLUMN_NAME] + ICON_LENGTH, name) > 0)
    {
        i--;
    }
    memmove(&rows[i + 1], &rows[i], (listing->count - i) * sizeof(UI_TableRow));

    values[COLUMN_NAME] = text;
    values[COLUMN_SIZE] = folder ? string_copy("") : format_size(size);
    values[COLUMN_DATE] = time != NULL ? Platform_format_date(*time) : string_copy("");
    rows[i].dimmed = hidden;
    rows[i].column_values = values;

    listing->count++;
    listing->folder_count += folder;
    return true;
}

static bool add_file(void* data, const char* name, bool folder, bool hidden, uint64_t size, time_t time)
{
    Listing* listing = data;

    const char* icon = !hidden || listing->show_hidden ? disk_file_icon(name, folder, listing) : NULL;
    return icon == NULL || add_row(listing, icon, name, folder, hidden, size, &time);
}

static void add_zip_entry(void* data, const char* name, uint64_t size, time_t time)
{
    Listing* listing = data;

    const char* icon = file_icon(name, listing->filter);
    if (icon == NULL)
    {
        return;
    }

    const bool is_pokes = Paths_has_file_extension(name, "pok");
    if (is_pokes ? listing->zip_pokes_count++ == 0 && listing->zip_file_count == 0 : listing->zip_file_count++ == 0)
    {
        free(listing->zip_file);
        listing->zip_file = string_copy(name);
    }

    const size_t folder_length = strlen(listing->zip_folder);
    if (_strnicmp(name, listing->zip_folder, folder_length) != 0)
    {
        return;
    }
    name += folder_length;

    const char* separator = strchr(name, PATHS_SEPARATOR);
    if (separator == NULL)
    {
        add_row(listing, icon, name, false, false, size, &time);
        return;
    }

    // The file is in a subfolder: add the subfolder, only once
    char* folder = string_copy_n(name, (size_t)(separator - name));
    bool found = folder == NULL;
    for (int i = 0; i < listing->folder_count && !found; i++)
    {
        found = _stricmp(listing->rows[i].column_values[COLUMN_NAME] + ICON_LENGTH, folder) == 0;
    }
    if (!found)
    {
        add_row(listing, UI_TEXT_ICON_CLOSED_FOLDER, folder, true, false, 0, NULL);
    }
    free(folder);
}
#pragma endregion

#pragma region Listing a folder or a zip
static void listing_work(void* data)
{
    Listing* listing = data;

    // With the final separator, the zip itself is also a path inside the zip
    char path[PATHS_SIZE + 1];
    snprintf(path, sizeof(path), "%s" PATHS_SEPARATOR_TEXT, listing->path);

    const char* zip_folder = Archive_get_zip_entry(path);
    if (zip_folder != NULL)
    {
        listing->zip_folder = zip_folder;
        path[zip_folder - path - 1] = '\0';
        Archive_list_zip(path, add_zip_entry, listing);
        listing->zip_folder = NULL;
    }
    else
    {
        Platform_list_folder(listing->path, add_file, listing);
    }

    for (int i = 0; i < listing->count; i++)
    {
        listing->rows[i].id = i;
    }
}

// If the path is a zip or is inside one, changes it to the folder of the zip
static void leave_zip(char* path)
{
    char buffer[PATHS_SIZE + 1];
    snprintf(buffer, sizeof(buffer), "%s" PATHS_SEPARATOR_TEXT, path);

    const char* zip_entry = Archive_get_zip_entry(buffer);
    if (zip_entry != NULL)
    {
        path[zip_entry - buffer - 1] = '\0';
        Paths_remove_last_name(path);
    }
}

static void update_recent_folders(void)
{
    UI_table_clean_up(&recent_folders_table);

    while (recent_folders_table.row_count < SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES && Settings_current.windows.open_file_recent_paths[recent_folders_table.row_count][0])
    {
        recent_folders_table.row_count++;
    }

    if (recent_folders_table.row_count)
    {
        recent_folders_table.selected_row_id = 0;
        recent_folders_table.rows = malloc(recent_folders_table.row_count * sizeof(UI_TableRow));

        for (int i = 0; i < (int)recent_folders_table.row_count; i++)
        {
            recent_folders_table.rows[i].id = i;
            recent_folders_table.rows[i].dimmed = false;

            // The root of a disk has no name
            const char* path = Settings_current.windows.open_file_recent_paths[i];
            const char* file_name = Paths_get_file_name(path);
            recent_folders_table.rows[i].column_values = malloc(sizeof(char*));
            recent_folders_table.rows[i].column_values[0] = string_copy(file_name[0] ? file_name : path);
        }
    }
}

static void select_file(const char* file_name)
{
    // Zips are not added to the recent folders, only the folder that contains them
    char folder[PATHS_SIZE];
    strcpy(folder, current_path);
    leave_zip(folder);

    int i;
    for (i = 0; i < SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES; i++)
    {
        if (Paths_are_equal(folder, Settings_current.windows.open_file_recent_paths[i]))
        {
            break;
        }
    }

    if (i == SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES)
    {
        i--;
    }

    for (int j = i; j > 0; j--)
    {
        strcpy(Settings_current.windows.open_file_recent_paths[j], Settings_current.windows.open_file_recent_paths[j - 1]);
    }

    strcpy(Settings_current.windows.open_file_recent_paths[0], folder);

    UI_window_open_file_selected_model = model_choice;
    keep_open = false;
    on_select_file(file_name);
    if (!keep_open)
    {
        UI_window_close(&UI_window_open_file, true);
    }
    else
    {
        update_recent_folders();
    }
}

static void update_column_widths(const UI_TableRow* rows, int count)
{
    min_column_name_width = column_width(rows, count, COLUMN_NAME, NAME_COLUMN_PADDING);
    min_column_size_width = column_width(rows, count, COLUMN_SIZE, SIZE_COLUMN_PADDING);
    min_column_date_width = column_width(rows, count, COLUMN_DATE, DATE_COLUMN_PADDING);
}

// Then the zip is opened as if it was that file, without showing what it has
static bool has_single_file(const Listing* listing)
{
    return (listing->zip_file_count == 1 || (listing->zip_file_count == 0 && listing->zip_pokes_count == 1)) && listing->zip_file != NULL;
}

static void listing_done(void* data, bool completed)
{
    Listing* listing = data;

    if (completed && listing->id == listing_id && open_single_file && has_single_file(listing))
    {
        // Stay in the folder of the zip, whose files are still in the table
        open_single_file = false;
        strcpy(current_path, listing->previous_path);
        update_column_widths(files_table.rows, files_table.row_count);
        listing_pending = false;

        char* file_name = Paths_join(listing->path, listing->zip_file);
        if (file_name != NULL)
        {
            select_file(file_name);
            free(file_name);
        }
        free_rows(listing->rows, listing->count);
    }
    else if (completed && listing->id == listing_id)
    {
        open_single_file = false;
        update_column_widths(listing->rows, listing->count);

        int selected_row_index = -1;
        if (listing->selected_file[0])
        {
            for (int i = 0; i < listing->count; i++)
            {
                if (Paths_are_equal(listing->rows[i].column_values[0] + ICON_LENGTH, listing->selected_file))
                {
                    selected_row_index = i;
                    break;
                }
            }
        }

        UI_table_clean_up(&files_table);
        files_table.rows = listing->rows;
        files_table.row_count = listing->count;
        UI_table_select_row(&files_table, selected_row_index);

        listing_pending = false;
    }
    else
    {
        free_rows(listing->rows, listing->count);
    }

    free(listing->zip_file);
    free(listing);
}

// Files can't be saved in a zip, and the image of a card is used directly from its file, so it can't be compressed
static bool can_use_archives(void)
{
    return mode == UI_OPEN_FILE_MODE_OPEN && file_filter != FILE_TYPE_CARD;
}

static void get_files(const char* path, const char* selected_file)
{
    char new_path[PATHS_SIZE];
    snprintf(new_path, sizeof(new_path), "%s", path);

    // The last used folder can be inside a zip
    if (!can_use_archives())
    {
        leave_zip(new_path);
    }

    if (Paths_are_equal(current_path, new_path))
    {
        return;
    }

    Listing* listing = calloc(1, sizeof(Listing));
    if (listing == NULL)
    {
        return;
    }

    open_single_file = false;
    search_length = 0;
    strcpy(listing->previous_path, current_path);
    snprintf(listing->selected_file, sizeof(listing->selected_file), "%s", selected_file != NULL ? selected_file : ""); // It can be part of current_path
    strcpy(current_path, new_path);
    min_column_name_width = 0.0f;
    min_column_size_width = 0.0f;
    min_column_date_width = 0.0f;

    listing->id = ++listing_id;
    strcpy(listing->path, current_path);
    listing->show_hidden = show_hidden_files;
    listing->show_archives = can_use_archives();
    listing->filter = file_filter;
    listing_pending = true;

    Jobs_run(listing_work, listing_done, listing);
}
#pragma endregion

#pragma region Volumes and folders of the user
static void volumes_work(void* data)
{
    Volumes* volumes = data;
    volumes->count = Platform_get_volumes(volumes->list, MAX_VOLUMES);
}

static void volumes_clean_up(void)
{
    for (int i = 0; i < volumes_list.count; i++)
    {
        free(volumes_descriptions[i]);
        free(volumes_paths[i]);
    }

    volumes_list.count = 0;
}

static void volumes_done(void* data, bool completed)
{
    Volumes* volumes = data;

    if (completed)
    {
        volumes_clean_up();
        volumes_list.count = (uint16_t)volumes->count;
    }

    for (int i = 0; i < volumes->count; i++)
    {
        const Platform_Volume* volume = &volumes->list[i];
        if (completed)
        {
            volumes_descriptions[i] = string_format("%s %s", volumes_icons[volume->kind], volume->name);
            volumes_paths[i] = volume->path;
        }
        else
        {
            free(volume->path);
        }
        free(volume->name);
    }

    free(volumes);
}

static void volumes_list_click(void)
{
    if (volumes_list.selected_index >= 0 && volumes_list.selected_index < volumes_list.count)
    {
        get_files(volumes_paths[volumes_list.selected_index], NULL);
    }
}

static void home_folders_list_click(void)
{
    get_files(user_folders_paths[user_folders_list.selected_index], NULL);
}
#pragma endregion

#pragma region Buttons and boxes
static void button_parent_click(void)
{
    char buffer[PATHS_SIZE + 1];
    strcpy(buffer, current_path);
    Paths_remove_last_name(buffer);

    // Select the folder we come from. Not when saving, because the save button enters the selected folder
    get_files(buffer, mode == UI_OPEN_FILE_MODE_OPEN ? Paths_get_file_name(current_path) : NULL);
}

static void button_refresh_click(void)
{
    const char* selected_file = files_table.selected_row_id >= 0 && files_table.selected_row_id < files_table.row_count ? files_table.rows[files_table.selected_row_id].column_values[0] + ICON_LENGTH : NULL;

    char buffer[PATHS_SIZE + 1];
    strcpy(buffer, current_path);
    current_path[0] = '\0';
    get_files(buffer, selected_file);
}

static void show_hidden_files_click(void)
{
    show_hidden_files = !show_hidden_files;
    button_refresh_click();
}

static void auto_load_media_click(void)
{
    Settings_current.devices.auto_load_media = !Settings_current.devices.auto_load_media;
}

static void button_ok_click(void)
{
    UI_OpenFileMode result_mode = mode;

    const int row = files_table.selected_row_id;
    if (mode == UI_OPEN_FILE_MODE_SAVE && row >= 0 && row < files_table.row_count && is_folder(files_table.rows[row].column_values[0]))
    {
        result_mode = UI_OPEN_FILE_MODE_OPEN;
    }

    // While a folder is being listed, the rows are still those of the previous one
    if (result_mode == UI_OPEN_FILE_MODE_OPEN && (listing_pending || row < 0 || row >= files_table.row_count || files_table.rows[row].column_values == NULL || files_table.rows[row].column_values[0] == NULL))
    {
        return;
    }

    if (result_mode == UI_OPEN_FILE_MODE_SAVE && (edit_file_name.text == NULL || !edit_file_name.text[0]))
    {
        return;
    }

    const char* name = (result_mode == UI_OPEN_FILE_MODE_OPEN) ? files_table.rows[row].column_values[0] : edit_file_name.text;
    char* path = Paths_join(current_path, name + (result_mode == UI_OPEN_FILE_MODE_OPEN ? ICON_LENGTH : 0));
    if (path == NULL)
    {
        return;
    }

    if (result_mode == UI_OPEN_FILE_MODE_OPEN && is_folder(name))
    {
        get_files(path, NULL);
        open_single_file = mode == UI_OPEN_FILE_MODE_OPEN;
    }
    else
    {
        select_file(path);
    }

    free(path);
}

// The selected folder, or the one that is shown if none is. The caller frees it
static char* get_card_folder(void)
{
    const int row = files_table.selected_row_id;
    const char* name = !listing_pending && row >= 0 && row < files_table.row_count ? files_table.rows[row].column_values[COLUMN_NAME] : NULL;

    return name != NULL && name[1] == UI_TEXT_ICON_CLOSED_FOLDER[1] ? Paths_join(current_path, name + ICON_LENGTH) : string_copy(current_path);
}

static void button_card_folder_click(void)
{
    char* path = get_card_folder();
    if (path != NULL)
    {
        select_file(path);
        free(path);
    }
}

static void render_card_folder_button(const UI_Window* window, float x, float y)
{
    static char tooltip[PATHS_SIZE + 40];

    char* path = get_card_folder();
    if (UI_button_render(window, &(UI_Button){ .text = "Use this folder", .width = CARD_FOLDER_BUTTON_WIDTH, .height = UI_theme_current->BUTTON_HEIGHT,
        .flags = (uint16_t)(UI_BUTTON_TEXT_CENTER | (path != NULL && path[0] != '\0' ? 0 : UI_BUTTON_DISABLED)), .click = button_card_folder_click }, &x, &y) && path != NULL)
    {
        snprintf(tooltip, sizeof(tooltip), "Use \"%s\" as the card, read only", UI_action_get_card_name(path));
        UI_set_tooltip(tooltip);
    }
    free(path);
}

static void button_cancel_click(void)
{
    UI_window_close(&UI_window_open_file, true);
}
#pragma endregion

#pragma region Panel of the game
// The files that are chosen from another window, which aren't games
static bool is_part_filter(uint32_t filter)
{
    return filter == FILE_TYPE_ROM || filter == FILE_TYPE_POK || filter == FILE_TYPE_CARD;
}

// The dialog has the panel with the information of the game
static bool shows_game(void)
{
    return mode == UI_OPEN_FILE_MODE_OPEN && !is_part_filter(file_filter);
}

static void game_zip_done(void* data, bool completed)
{
    Listing* listing = data;

    game_zip_listing = false;
    if (completed && game_zip_pending && strcmp(listing->path, game_row_path) == 0)
    {
        game_zip_pending = false;
        char* file_name = has_single_file(listing) ? Paths_join(listing->path, listing->zip_file) : NULL;
        Game_lookup_select(file_name);
        free(file_name);
    }

    free_rows(listing->rows, listing->count);
    free(listing->zip_file);
    free(listing);
}

// Follows the selected row. A zip has a game if it has only one file
static void update_game(void)
{
    // The zip that is being opened keeps its game and the model for it, as its only file can be loaded next
    if (listing_pending && open_single_file)
    {
        return;
    }

    const int row = files_table.selected_row_id;
    const char* name = !listing_pending && row >= 0 && row < files_table.row_count ? files_table.rows[row].column_values[COLUMN_NAME] : NULL;
    const bool is_zip = name != NULL && name[1] == UI_TEXT_ICON_FOLDER_ZIP[1];

    char* path = name != NULL && (is_zip || !is_folder(name)) ? Paths_join(current_path, name + ICON_LENGTH) : NULL;
    if (strcmp(path != NULL ? path : "", game_row_path) != 0)
    {
        snprintf(game_row_path, sizeof(game_row_path), "%s", path != NULL ? path : "");
        game_zip_pending = is_zip;
        game_ticks = Platform_get_ticks();
        is_model_chosen_for_file = false;
        Game_lookup_select(is_zip ? NULL : path);
    }
    free(path);

    // One at a time: with an arrow key held, the zips that are passed over aren't read
    if (game_zip_pending && !game_zip_listing)
    {
        Listing* listing = calloc(1, sizeof(Listing));
        if (listing != NULL)
        {
            strcpy(listing->path, game_row_path);
            listing->filter = file_filter;
            game_zip_listing = true;
            Jobs_run(listing_work, game_zip_done, listing);
        }
    }
}

static void accept_game_lookup(void)
{
    Settings_current.game_lookup = SETTINGS_GAME_LOOKUP_ON;
}

// Closing the question is also an answer: it isn't asked again
static void ask_game_lookup(void)
{
    Settings_current.game_lookup = SETTINGS_GAME_LOOKUP_OFF;

    UI_window_confirm_show("Information about your games",
        "BadZX can show the title, the authors and the screens of the game\n"
        "that you select in this window. They come from ZXInfo (zxinfo.dk), a free\n"
        "website with the data of ZXDB, and are kept on this computer.\n"
        "\n"
        "ZXInfo receives a code calculated from the contents of the file and,\n"
        "if it doesn't know it, the name of the file. As any website, it also\n"
        "sees your IP address. Your files are never sent.\n"
        "\n"
        "Do you want BadZX to look for your games online? You can change it\n"
        "later in the Online page of the settings.",
        "Look online", "No", accept_game_lookup);
}

static void render_game_line(const char* text, const char* font, float x, float* y, float width, const float* color)
{
    if (text[0])
    {
        UI_text_set_font(font); // Rendering a text restores the normal one
        const float line_height = UI_text_line_height();
        UI_text_render_trim(text, x, *y, color, width);
        UI_text_set_font(UI_TEXT_FONT_NORMAL);
        *y += line_height;
    }
}

static void write_game_line(char line[GAME_LINE_SIZE], const char* text, int year)
{
    if (year > 0)
    {
        snprintf(line, GAME_LINE_SIZE, "%s%s%d", text, text[0] ? ", " : "", year);
    }
    else
    {
        snprintf(line, GAME_LINE_SIZE, "%s", text);
    }
}

// At the bottom, beside the last two lines
static void render_game_button(const UI_Window* window, const char* tooltip, float right_x, float panel_y)
{
    float x = right_x - UI_theme_current->TOOL_BUTTON_SIZE;
    float y = panel_y + GAME_PANEL_HEIGHT - GAME_PANEL_PADDING - UI_theme_current->TOOL_BUTTON_SIZE;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_EDIT, .flags = UI_SMALL_BUTTON, .click = UI_window_choose_game_open }, tooltip, &x, &y);
}

static void render_candidates(const Game_Lookup* lookup, float x, float y, float width)
{
    char line[GAME_LINE_SIZE];
    const int count = min(lookup->candidate_count, GAME_CANDIDATES_MAX);

    snprintf(line, sizeof(line), "It can be one of %d games:", lookup->candidate_count);
    render_game_line(lookup->candidate_count == 1 ? "It can be this game:" : line, UI_TEXT_FONT_NORMAL, x, &y, width, UI_theme_current->CONTROLS_TEXT_COLOR);

    for (int i = 0; i < count; i++)
    {
        char publisher[GAME_LINE_SIZE];
        const Game_Info* game = &lookup->candidates[i];
        write_game_line(publisher, game->publisher, game->year);
        snprintf(line, sizeof(line), "%s%s%s%s", game->title, publisher[0] ? " (" : "", publisher, publisher[0] ? ")" : "");
        render_game_line(line, UI_TEXT_FONT_SMALL, x, &y, width, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    }
}

// The model for the auto load of a tape or a Beta disk: the one of the user if it's right for the game, otherwise the best one for it
static int get_model_for_game(const Game_Lookup* lookup)
{
    const uint32_t type = File_type_get(Game_lookup_get_path());
    if (!(type & (FILE_TYPE_TAPES | FILE_TYPE_BETA_DISKS)) || lookup->state != GAME_LOOKUP_FOUND)
    {
        return user_model_choice;
    }

    for (int i = 0; i < (int)(sizeof(GAME_MACHINES) / sizeof(GAME_MACHINES[0])); i++)
    {
        const Model_Id* models = GAME_MACHINES[i].models;
        if (strcmp(lookup->game.machine, GAME_MACHINES[i].name) != 0)
        {
            continue;
        }

        // A disk with a game of another model only chooses between the ones with TR-DOS
        if ((type & FILE_TYPE_BETA_DISKS) && !Model_get_info(models[0])->beta_disk)
        {
            break;
        }

        for (int j = 0; j < GAME_MODELS_MAX && models[j] != 0; j++)
        {
            if (models[j] == Model_choice_id(user_model_choice))
            {
                return user_model_choice;
            }
        }

        for (int choice = 0; choice < MODEL_COUNT; choice++)
        {
            if (Model_choice_id(choice) == models[0])
            {
                return choice;
            }
        }
    }

    return user_model_choice;
}

static void render_game(UI_Window* window, float x, float y, float width)
{
    update_game();
    Game_lookup_online = Settings_current.game_lookup == SETTINGS_GAME_LOOKUP_ON;
    const Game_Lookup* lookup = Game_lookup_update();
    if (!is_model_chosen_for_file)
    {
        model_choice = get_model_for_game(lookup);
    }

    UI_rect_render(x, y, width, GAME_PANEL_HEIGHT, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_theme_current->LIST_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);

    const float panel_y = y;
    x += GAME_PANEL_PADDING;
    y += GAME_PANEL_PADDING;
    width -= GAME_PANEL_PADDING * 2.0f;

    const float* dim_color = UI_theme_current->CONTROLS_DIM_TEXT_COLOR;
    const Game_Info* game = &lookup->game;
    char line[GAME_LINE_SIZE];

    switch (lookup->state)
    {
        case GAME_LOOKUP_SEARCHING:
            if (Platform_get_ticks() - game_ticks >= GAME_SEARCH_DELAY)
            {
                render_game_line("Looking for the game...", UI_TEXT_FONT_NORMAL, x, &y, width, dim_color);
            }
            break;

        case GAME_LOOKUP_FOUND:
            width -= UI_game_pictures_render(lookup, x + width, y);
            render_game_line(game->title, UI_TEXT_FONT_NORMAL, x, &y, width, UI_theme_current->CONTROLS_TEXT_COLOR);
            write_game_line(line, game->publisher, game->year);
            render_game_line(line, UI_TEXT_FONT_SMALL, x, &y, width, dim_color);
            render_game_line(game->authors, UI_TEXT_FONT_SMALL, x, &y, width, dim_color);
            if (Game_lookup_online)
            {
                render_game_button(window, "Change the game", x + width, panel_y);
                width -= UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
            }
            render_game_line(game->genre, UI_TEXT_FONT_SMALL, x, &y, width, dim_color);
            render_game_line(game->machine, UI_TEXT_FONT_SMALL, x, &y, width, dim_color);
            break;

        case GAME_LOOKUP_SEVERAL:
            render_game_button(window, "Choose the game", x + width, panel_y);
            render_candidates(lookup, x, y, width - UI_theme_current->TOOL_BUTTON_SIZE - UI_theme_current->CONTROLS_MARGIN);
            break;

        case GAME_LOOKUP_NOT_FOUND:
            render_game_line("There is no game for this file.", UI_TEXT_FONT_NORMAL, x, &y, width, dim_color);
            if (Game_lookup_online)
            {
                render_game_button(window, "Choose the game", x + width, panel_y);
            }
            break;

        case GAME_LOOKUP_NOT_ONLINE:
            render_game_line("There is no information about this file on your computer.", UI_TEXT_FONT_NORMAL, x, &y, width, dim_color);
            y += GAME_PANEL_PADDING;
            UI_button_render(window, &(UI_Button){ "Look online...", 120.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, ask_game_lookup }, &x, &y);
            break;

        case GAME_LOOKUP_NO_ANSWER:
            render_game_line("ZXInfo can't be reached now. Refresh the folder to try again.", UI_TEXT_FONT_NORMAL, x, &y, width, dim_color);
            break;

        default:
            break;
    }
}

static void select_model(int choice)
{
    model_choice = choice;
    user_model_choice = choice;
    is_model_chosen_for_file = true;
}

static void select_previous_model(void)
{
    select_model((model_choice > 0 ? model_choice : Model_choice_count()) - 1);
}

static void select_next_model(void)
{
    select_model((model_choice + 1) % Model_choice_count());
}
#pragma endregion

#pragma region Drawing
// Returns the x after them
static float render_folders(UI_Window* window, float x, float y)
{
    // Narrower in a small dialog, as the buttons, to leave room for the auto load options
    const float lists_width = min(window->width - 540.0f, 200.0f);
    volumes_list.width = lists_width;
    user_folders_list.width = lists_width;
    recent_folders_table.width = lists_width;

    UI_list_render(window, &volumes_list, &x, &y);

    y += UI_theme_current->CONTROLS_MARGIN;
    UI_list_render(window, &user_folders_list, &x, &y);

    const float right_x = x + volumes_list.width + UI_theme_current->CONTROLS_MARGIN;

    if (recent_folders_table.row_clicked_count)
    {
        get_files(Settings_current.windows.open_file_recent_paths[recent_folders_table.selected_row_id], NULL);
    }
    recent_folders_table.row_clicked_count = 0;

    y += UI_theme_current->CONTROLS_MARGIN;
    recent_folders_table.height = window->height + window->y - y - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - UI_theme_current->BUTTON_HEIGHT;
    UI_table_render(window, &recent_folders_table, &x, &y);

    return right_x;
}

// Returns the y of their bottom, with the panel of the game
static float render_files(UI_Window* window, float left_x, float top_y)
{
    files_table.width = window->width - volumes_list.width - UI_theme_current->CONTROLS_MARGIN - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f;

    float x = left_x;
    float y = top_y;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_ENTER_UP, .flags = UI_SMALL_BUTTON, .click = button_parent_click }, "Go to parent folder", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_REFRESH, .flags = UI_SMALL_BUTTON, .click = button_refresh_click }, "Refresh", &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_text_render_trim(current_path, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR, left_x + files_table.width - x);

    x = left_x;
    y = top_y + UI_theme_current->CONTROLS_MARGIN + UI_theme_current->TOOL_BUTTON_SIZE;
    files_table.height = window->height - UI_theme_current->WINDOW_TITLE_BAR_HEIGHT - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f - UI_theme_current->CONTROLS_MARGIN * 2.0f - UI_theme_current->TOOL_BUTTON_SIZE - UI_theme_current->BUTTON_HEIGHT;
    const float table_bottom = y + files_table.height;
    if (shows_game())
    {
        files_table.height -= GAME_PANEL_HEIGHT + UI_theme_current->CONTROLS_MARGIN;
    }
    files_table.columns[COLUMN_SIZE].width = min_column_size_width > SIZE_COLUMN_WIDTH ? min_column_size_width : SIZE_COLUMN_WIDTH;
    files_table.columns[COLUMN_DATE].width = min_column_date_width > DATE_COLUMN_WIDTH ? min_column_date_width : DATE_COLUMN_WIDTH;
    files_table.columns[COLUMN_NAME].width = files_table.width - UI_theme_current->LIST_ROW_LEFT_PADDING * 2.0f - 2.0f - files_table.columns[COLUMN_SIZE].width - files_table.columns[COLUMN_DATE].width;
    if (files_table.columns[COLUMN_NAME].width < min_column_name_width)
    {
        files_table.columns[COLUMN_NAME].width = min_column_name_width;
    }
    files_table.loading = listing_pending;
    UI_table_render(window, &files_table, &x, &y);

    if (shows_game())
    {
        render_game(window, left_x, table_bottom - GAME_PANEL_HEIGHT, files_table.width);
    }

    return table_bottom;
}

static void render_bottom_row(UI_Window* window, float left_x, float y)
{
    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    UI_check_render(window, &(UI_Check){ "Show hidden files", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, show_hidden_files, show_hidden_files_click }, &x, &y);

    const float button_width = min((window->width - (left_x - window->x) - AUTO_LOAD_WIDTH - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN * 2.0f) / 2.0f, 100.0f);
    const float buttons_x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - button_width * 2.0f;

    if (shows_game())
    {
        x = left_x;
        const uint16_t auto_load_flags = (file_filter & (FILE_TYPE_TAPES | FILE_TYPE_BETA_DISKS | FILE_TYPE_DSK)) ? 0 : UI_CHECK_DISABLED;
        UI_check_render(window, &(UI_Check){ "Auto load media", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, auto_load_flags, Settings_current.devices.auto_load_media, auto_load_media_click }, &x, &y);

        x += 120.0f;
        y -= 2.0f;
        const uint16_t model_flags = (uint16_t)(Settings_current.devices.auto_load_media ? 0 : UI_DROPDOWN_DISABLED);
        UI_dropdown_render(window, &(UI_Dropdown){ buttons_x - left_x - 160.0f, model_flags, Model_choice_count(), model_choice, Model_choice_name, select_model }, &x, &y);
        y += 2.0f;
    }
    else if (mode == UI_OPEN_FILE_MODE_SAVE)
    {
        x = left_x;
        y -= 2.0f;
        edit_file_name.width = buttons_x - left_x - UI_theme_current->CONTROLS_MARGIN;
        edit_file_name.height = UI_theme_current->BUTTON_HEIGHT;
        UI_edit_render(window, &edit_file_name, &x, &y);
        y += 2.0f;
    }
    else if (file_filter == FILE_TYPE_CARD)
    {
        render_card_folder_button(window, left_x, y - 2.0f);
    }

    UI_button_row_render(window, (UI_Button[])
    {
        { .text = mode == UI_OPEN_FILE_MODE_OPEN ? "Open file" : "Save file", .width = button_width, .click = button_ok_click },
        { .text = "Cancel", .width = button_width, .click = button_cancel_click }
    }, 2, buttons_x, y - 2.0f);
}

static void process_clicked_file(void)
{
    if (mode == UI_OPEN_FILE_MODE_SAVE && files_table.row_clicked_count == 1)
    {
        files_table.row_clicked_count = 0;
        const char* name = files_table.rows[files_table.selected_row_id].column_values[0];
        if (!is_folder(name))
        {
            Code_page_copy_utf8(edit_file_name.text, UI_EDIT_MAX_LENGTH + 1, files_table.rows[files_table.selected_row_id].column_values[0] + ICON_LENGTH);
            edit_file_name.offset_x = 0.0f;
            edit_file_name.caret_position = (int)strlen(edit_file_name.text);
        }
    }

    if (files_table.row_clicked_count == 2)
    {
        files_table.row_clicked_count = 0;
        button_ok_click();
    }
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    // The name being edited is for a file, not for the selected folder, that the save button would open
    if (mode == UI_OPEN_FILE_MODE_SAVE && UI_active_editor == &edit_file_name)
    {
        files_table.selected_row_id = -1;
        files_table.row_clicked_count = 0;
    }

    const float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float files_x = render_folders(window, x, y);
    const float files_bottom = render_files(window, files_x, y);
    render_bottom_row(window, files_x, files_bottom + UI_theme_current->CONTROLS_MARGIN + 2.0f);
    process_clicked_file();
}
#pragma endregion

#pragma region Keyboard
static void on_key(uint8_t key)
{
    if (key == KEYBOARD_KEY_BACKSPACE)
    {
        button_parent_click();
    }

    // The model for the auto load, without opening its list
    if (shows_game() && Settings_current.devices.auto_load_media)
    {
        if (key == KEYBOARD_KEY_LEFT)
        {
            select_previous_model();
        }
        else if (key == KEYBOARD_KEY_RIGHT)
        {
            select_next_model();
        }
    }
}

// The text must be in lower case
static bool starts_with(const char* name, const uint32_t* text, int length)
{
    for (int i = 0; i < length; i++)
    {
        uint32_t character;
        name += Code_page_read_utf8(name, &character);
        if (Platform_lower_case(character) != text[i])
        {
            return false;
        }
    }

    return true;
}

// Goes to the next file or folder that starts with the typed text, like the Windows Explorer
static void search_file(uint32_t c)
{
    const int64_t time = Platform_get_ticks();
    if (time - search_time > SEARCH_TIMEOUT)
    {
        search_length = 0;
    }
    search_time = time;

    if (listing_pending || files_table.row_count == 0 || search_length == SEARCH_SIZE)
    {
        return;
    }

    search_text[search_length++] = Platform_lower_case(c);

    // Repeating a character goes through all the names that start with it
    bool repeated = true;
    for (int i = 1; i < search_length; i++)
    {
        repeated = repeated && search_text[i] == search_text[0];
    }

    const int length = repeated ? 1 : search_length;
    const int first_row = files_table.selected_row_id + (repeated ? 1 : 0);

    for (int i = 0; i < files_table.row_count; i++)
    {
        const int row = (max(first_row, 0) + i) % files_table.row_count;
        if (starts_with(files_table.rows[row].column_values[COLUMN_NAME] + ICON_LENGTH, search_text, length))
        {
            UI_table_go_to_row(&files_table, row);
            return;
        }
    }
}

static void on_char(uint32_t c)
{
    // Control characters: RETURN, BACKSPACE, Ctrl + letter...
    if (c < ' ' || c == 127)
    {
        return;
    }

    if (mode == UI_OPEN_FILE_MODE_OPEN)
    {
        // Then RETURN opens the file found, not the control with the focus
        UI_focus_reset(&UI_window_open_file);
        search_file(c);
        return;
    }

    // The typed text replaces the file name. Without a selected row, RETURN saves the file even if it was a folder
    files_table.selected_row_id = -1;
    files_table.row_clicked_count = 0;
    UI_active_editor = &edit_file_name;
    UI_edit_select_all(&edit_file_name);
    UI_edit_char_event(&edit_file_name, c, true, false, false, false);
}
#pragma endregion

#pragma region Opening and closing the dialog
static void on_close(void)
{
    open_single_file = false;
    game_row_path[0] = '\0';
    game_zip_pending = false;
    Game_lookup_select(NULL);
    UI_window_save_layout(&UI_window_open_file, &Settings_current.windows.open_file);
    strcpy(Settings_current.windows.open_file_path, current_path);
}

static void user_folders_clean_up(void)
{
    for (int i = 0; i < user_folders_list.count; i++)
    {
        free(user_folders_paths[i]);
    }

    user_folders_list.count = 0;
}

UI_Window UI_window_open_file =
{
    NULL, 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED,
    render, on_close,
    700.0f, 540.0f, 0.0f, 0.0f, // It fits in the smallest main window
    button_ok_click, on_key, on_char
};

void UI_window_open_file_suggest_name(const char* title, const char* name)
{
    if (on_select_file == NULL || mode != UI_OPEN_FILE_MODE_SAVE)
    {
        return;
    }

    snprintf(suggested_name, sizeof(suggested_name), "%s", name);
    UI_window_open_file.title = title;
    edit_file_name.text = suggested_name;
    edit_file_name.caret_position = -1;
    edit_file_name.has_undo = false;
}

void UI_window_open_file_open(UI_OpenFileMode file_mode, uint32_t filter, void(*callback)(const char*))
{
    if (UI_modal_count && !is_part_filter(filter))
    {
        return;
    }

    if (file_mode == UI_OPEN_FILE_MODE_OPEN)
    {
        UI_window_open_file.title = filter == FILE_TYPE_TAPES ? "Open tape file" : (filter == FILE_TYPE_RZX ? "Open recording" : (filter == FILE_TYPE_ROM ? "Open ROM file" : (filter == FILE_TYPE_POK ? "Open pokes" : (filter == FILE_TYPE_CARD ? "Open card" : "Open media"))));
    }
    else
    {
        int dialog = 0;
        while (SAVE_DIALOGS[dialog].filter != 0 && SAVE_DIALOGS[dialog].filter != filter)
        {
            dialog++;
        }

        UI_window_open_file.title = SAVE_DIALOGS[dialog].title;

        char* name = SAVE_DIALOGS[dialog].name;
        if (edit_file_name.text != name)
        {
            // The caret and the undo are of the other name
            edit_file_name.text = name;
            edit_file_name.caret_position = -1;
            edit_file_name.has_undo = false;
        }
    }

    mode = file_mode;
    search_length = 0;

    // A click that was not used before the dialog was closed: its row may not exist any more
    files_table.row_clicked_count = 0;
    recent_folders_table.row_clicked_count = 0;

    model_choice = Model_current_choice();
    user_model_choice = model_choice;
    is_model_chosen_for_file = false;

    on_select_file = callback;
    file_filter = filter;

    if (!UI_window_restore_layout(&UI_window_open_file, &Settings_current.windows.open_file))
    {
        // At least DEFAULT_WIDTH x DEFAULT_HEIGHT, or what fits in a smaller main window
        UI_window_open_file.width = max(min(max(UI_viewport_width * 0.6f, DEFAULT_WIDTH), UI_viewport_width), UI_window_open_file.min_width);
        UI_window_open_file.height = max(min(max(UI_viewport_height * 0.8f, DEFAULT_HEIGHT), UI_viewport_height), UI_window_open_file.min_height);
        UI_window_open_file.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    }

    Volumes* volumes = calloc(1, sizeof(Volumes));
    if (volumes != NULL)
    {
        Jobs_run(volumes_work, volumes_done, volumes);
    }

    user_folders_clean_up();
    for (int i = 0; i < PLATFORM_USER_FOLDER_COUNT; i++)
    {
        char* path = Platform_get_user_folder((Platform_UserFolder)i);
        if (path != NULL)
        {
            user_folders_descriptions[user_folders_list.count] = USER_FOLDERS[i];
            user_folders_paths[user_folders_list.count++] = path;
        }
    }

    update_recent_folders();

    if (!current_path[0])
    {
        get_files(Settings_current.windows.open_file_path[0] ? Settings_current.windows.open_file_path : (user_folders_list.count > 0 ? user_folders_paths[0] : ""), NULL);
    }
    else
    {
        // The files can have changed since the last time, for example after saving a snapshot
        button_refresh_click();
    }

    volumes_list.selected_index = 0;
    user_folders_list.selected_index = 0;
    volumes_list.click = volumes_list_click;
    user_folders_list.click = home_folders_list_click;

    UI_window_open(&UI_window_open_file);

    if (shows_game() && Settings_current.game_lookup == SETTINGS_GAME_LOOKUP_ASK)
    {
        ask_game_lookup();
    }
}

static void open_zip_done(void* data, bool completed)
{
    Listing* listing = data;

    // Another window can have opened meanwhile
    if (completed && !UI_modal_count)
    {
        char* file_name = has_single_file(listing) ? Paths_join(listing->path, listing->zip_file) : NULL;
        if (file_name != NULL)
        {
            UI_window_open_file_selected_model = Model_current_choice();
            on_open_zip(file_name);
            free(file_name);
        }
        else if (listing->count > 0)
        {
            UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, listing->filter, on_open_zip);
            get_files(listing->path, NULL);
        }
        else
        {
            UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_ZIP_EMPTY);
        }
    }

    free_rows(listing->rows, listing->count);
    free(listing->zip_file);
    free(listing);
}

void UI_window_open_file_open_zip(const char* path, uint32_t filter, void(*callback)(const char*))
{
    Listing* listing = calloc(1, sizeof(Listing));
    if (listing == NULL)
    {
        return;
    }

    snprintf(listing->path, sizeof(listing->path), "%s", path);
    listing->filter = filter;
    on_open_zip = callback;
    Jobs_run(listing_work, open_zip_done, listing);
}

void UI_window_open_file_clean_up(void)
{
    volumes_clean_up();
    user_folders_clean_up();
    UI_table_clean_up(&files_table);
    UI_table_clean_up(&recent_folders_table);
    UI_game_pictures_clean_up();
}

void UI_window_open_file_keep_open(void)
{
    keep_open = true;
}
#pragma endregion
