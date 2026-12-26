#include "ui_window_open_file.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <shlobj.h>
#include <math.h>
#include "settings.h"
#include "paths.h"
#include "platform.h"
#include "keyboard.h"
#include "code_page.h"
#include "str.h"
#include "jobs.h"
#include "archive.h"
#include "ui_text.h"
#include "ui_edit.h"
#include "ui_list.h"
#include "ui_theme.h"
#include "ui_table.h"
#include "ui_button.h"
#include "ui_main.h"
#include "ui_check.h"
#include "ui_option.h"
#include "ui_window_select_model.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define NAME_COLUMN_PADDING 40.0f
#define SIZE_COLUMN_PADDING 20.0f
#define DATE_COLUMN_PADDING 8.0f
#define SIZE_COLUMN_WIDTH   60.0f
#define DATE_COLUMN_WIDTH   107.0f
#define MAX_VOLUMES         26
#define DRIVES_SIZE         512
#define ICON_LENGTH         4 // Icon and space before the file name
#define UNIX_EPOCH_FILETIME 116444736000000000ULL
#define FILETIME_PER_SECOND 10000000ULL

#define DATE_SIZE           128
#define SIZE_UNIT_COUNT     5
#define SIZE_UNIT_SIZE      1024.0
#define VOLUME_ICON_COUNT   7

#define SEARCH_SIZE         256
#define SEARCH_TIMEOUT      PLATFORM_TICKS_PER_SECOND // Characters typed after this time start a new search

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
    uint16_t filter;
    char selected_file[PATHS_SIZE]; // File or folder to select, or empty
    UI_TableRow* rows;
    int count;
    int folder_count;
    const char* zip_folder; // Folder inside the zip being listed, with a final backslash, or empty
    char* zip_file;         // First supported file of the zip, in any folder
    int zip_file_count;
} Listing;

typedef struct
{
    int count;
    char* descriptions[MAX_VOLUMES];
    char* paths[MAX_VOLUMES];
} Volumes;

static char* volumes_paths[MAX_VOLUMES];
static char* volumes_descriptions[MAX_VOLUMES];
static const char* const SIZE_UNITS[SIZE_UNIT_COUNT] = { "B", "KB", "MB", "GB", "TB" };
static const char* const volumes_icons[VOLUME_ICON_COUNT] = { UI_TEXT_ICON_CROSS, UI_TEXT_ICON_CROSS, UI_TEXT_ICON_USB_STICK, UI_TEXT_ICON_HARD_DISK, UI_TEXT_ICON_LINK, UI_TEXT_ICON_CD_DVD, UI_TEXT_ICON_MEMORY };
static char* user_folders_paths[7];
static const char* const user_folders_descriptions[7] = { "Home", "Desktop", "Documents", "Downloads", "Pictures", "Music", "Videos" };
static char current_path[PATHS_SIZE] = "";
static int listing_id = 0;
static bool listing_pending = false;
static bool open_single_file = false; // Open the file directly if the pending listing is a zip with only one
static float min_column_name_width = 0.0f;
static float min_column_size_width = 0.0f;
static float min_column_date_width = 0.0f;
static bool show_hidden_files = false;
static uint16_t file_filter;
static int model_id_index = 0;
static UI_OpenFileMode mode = UI_OPEN_FILE_MODE_OPEN;

static uint32_t search_text[SEARCH_SIZE]; // Unicode, in lower case
static int search_length = 0;
static int64_t search_time = 0;

static UI_List volumes_list =
{
    "Volumes", 200.0f, 0.0f, UI_LIST_AUTO_HEIGHT, 0, (const char* const*)volumes_descriptions
};

static UI_List user_folders_list =
{
    "User folders", 200.0f, 0.0f, UI_LIST_AUTO_HEIGHT, 7, user_folders_descriptions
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
    .active = true
};

static UI_TableColumn recent_folders_columns[1] =
{
    {"Recent", 0.0f, UI_TABLE_COLUMN_AUTO_WIDTH }
};

static UI_Table recent_folders_table =
{
    200.0f, 0.0f, 0, 1, recent_folders_columns
};

static char recording_name[UI_EDIT_MAX_LENGTH + 1] = ""; // Like UI_window_open_file_name, which is the one of the snapshots

static UI_Edit edit_file_name =
{
    UI_window_open_file_name, 0.0f, 0.0f, 0, -1
};

static void(*on_select_file)(const char*);
static bool keep_open = false;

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

static char* file_icon(const char* name, uint16_t filter)
{
    if ((filter & UI_FILE_FILTER_TAPE) && (Paths_has_file_extension(name, "tzx") || Paths_has_file_extension(name, "tap")))
    {
        return UI_TEXT_ICON_TAPE;
    }
    if ((filter & UI_FILE_FILTER_FLOPPY_BETA) && (Paths_has_file_extension(name, "trd") || Paths_has_file_extension(name, "scl")))
    {
        return UI_TEXT_ICON_FLOPPY;
    }
    if ((filter & UI_FILE_FILTER_FLOPPY_P3DOS) && Paths_has_file_extension(name, "dsk"))
    {
        return UI_TEXT_ICON_FLOPPY_3_INCH;
    }
    if ((filter & UI_FILE_FILTER_SNAPSHOT_Z80) && Paths_has_file_extension(name, "z80"))
    {
        return UI_TEXT_ICON_MEMORY;
    }
    if ((filter & UI_FILE_FILTER_SNAPSHOT_SNA) && Paths_has_file_extension(name, "sna"))
    {
        return UI_TEXT_ICON_MEMORY;
    }
    if ((filter & UI_FILE_FILTER_SNAPSHOT_SZX) && Paths_has_file_extension(name, "szx"))
    {
        return UI_TEXT_ICON_MEMORY;
    }
    if ((filter & UI_FILE_FILTER_SNAPSHOT_SP) && Paths_has_file_extension(name, "sp"))
    {
        return UI_TEXT_ICON_MEMORY;
    }
    if ((filter & UI_FILE_FILTER_SNAPSHOT_SEM) && Paths_has_file_extension(name, "sem"))
    {
        return UI_TEXT_ICON_MEMORY;
    }
    if ((filter & UI_FILE_FILTER_RZX) && Paths_has_file_extension(name, "rzx"))
    {
        return UI_TEXT_ICON_PLAY;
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

static char* format_date(const FILETIME* time)
{
    SYSTEMTIME utc;
    SYSTEMTIME local;
    if (!FileTimeToSystemTime(time, &utc) || !SystemTimeToTzSpecificLocalTime(NULL, &utc, &local))
    {
        return string_copy("");
    }

    wchar_t text[DATE_SIZE];
    int length = GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &local, NULL, text, DATE_SIZE);
    length = length > 0 ? length - 1 : 0;
    text[length++] = L' ';
    if (!GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &local, NULL, text + length, DATE_SIZE - length))
    {
        text[length] = L'\0';
    }
    return Code_page_wide_to_utf8(text);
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
static bool add_row(Listing* listing, const char* icon, const char* name, bool folder, bool hidden, uint64_t size, const FILETIME* time)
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
    values[COLUMN_DATE] = time != NULL ? format_date(time) : string_copy("");
    rows[i].dimmed = hidden;
    rows[i].column_values = values;

    listing->count++;
    listing->folder_count += folder;
    return true;
}

static void list_folder(Listing* listing)
{
    char pattern[PATHS_SIZE + 2];
    snprintf(pattern, sizeof(pattern), "%s\\*", listing->path);

    wchar_t* wide_pattern = Code_page_utf8_to_wide(pattern);
    if (wide_pattern == NULL)
    {
        return;
    }

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wide_pattern, &fd);
    free(wide_pattern);
    if (h == INVALID_HANDLE_VALUE)
    {
        return;
    }

    do
    {
        const bool hidden = (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..") || (!listing->show_hidden && hidden))
        {
            continue;
        }

        char* name = Code_page_wide_to_utf8(fd.cFileName);
        if (name == NULL)
        {
            break;
        }

        const bool folder = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        const char* icon = disk_file_icon(name, folder, listing);
        const bool added = icon == NULL || add_row(listing, icon, name, folder, hidden, ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow, &fd.ftLastWriteTime);
        free(name);
        if (!added)
        {
            break;
        }
    }
    while (FindNextFileW(h, &fd));

    FindClose(h);
}

static void add_zip_entry(void* data, const char* name, uint64_t size, time_t time)
{
    Listing* listing = data;

    const char* icon = file_icon(name, listing->filter);
    if (icon == NULL)
    {
        return;
    }

    if (listing->zip_file_count++ == 0)
    {
        listing->zip_file = string_copy(name);
    }

    const size_t folder_length = strlen(listing->zip_folder);
    if (_strnicmp(name, listing->zip_folder, folder_length) != 0)
    {
        return;
    }
    name += folder_length;

    const char* separator = strchr(name, '\\');
    if (separator == NULL)
    {
        const uint64_t ticks = (uint64_t)time * FILETIME_PER_SECOND + UNIX_EPOCH_FILETIME;
        const FILETIME file_time = { (DWORD)ticks, (DWORD)(ticks >> 32) };
        add_row(listing, icon, name, false, false, size, &file_time);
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

static void listing_work(void* data)
{
    Listing* listing = data;

    // With the final backslash, the zip itself is also a path inside the zip
    char path[PATHS_SIZE + 1];
    snprintf(path, sizeof(path), "%s\\", listing->path);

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
        list_folder(listing);
    }

    for (int i = 0; i < listing->count; i++)
    {
        listing->rows[i].id = i;
    }
}

static void remove_last_folder(char* path)
{
    for (int i = (int)strlen(path) - 1; i > 0; i--)
    {
        if (path[i] == '\\')
        {
            path[i == 2 ? 3 : i] = '\0';
            break;
        }
    }
}

// If the path is a zip or is inside one, changes it to the folder of the zip
static void leave_zip(char* path)
{
    char buffer[PATHS_SIZE + 1];
    snprintf(buffer, sizeof(buffer), "%s\\", path);

    const char* zip_entry = Archive_get_zip_entry(buffer);
    if (zip_entry != NULL)
    {
        path[zip_entry - buffer - 1] = '\0';
        remove_last_folder(path);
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
        if (_strcmpi(folder, Settings_current.windows.open_file_recent_paths[i]) == 0)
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

    UI_window_open_file_selected_model_id = Model_models[model_id_index]->id;
    keep_open = false;
    on_select_file(file_name);
    if (!keep_open)
    {
        UI_window_close(&UI_window_open_file, true);
    }
}

static void update_column_widths(const UI_TableRow* rows, int count)
{
    min_column_name_width = column_width(rows, count, COLUMN_NAME, NAME_COLUMN_PADDING);
    min_column_size_width = column_width(rows, count, COLUMN_SIZE, SIZE_COLUMN_PADDING);
    min_column_date_width = column_width(rows, count, COLUMN_DATE, DATE_COLUMN_PADDING);
}

static void listing_done(void* data, bool completed)
{
    Listing* listing = data;

    if (completed && listing->id == listing_id && open_single_file && listing->zip_file_count == 1 && listing->zip_file != NULL)
    {
        // Stay in the folder of the zip, whose files are still in the table
        open_single_file = false;
        strcpy(current_path, listing->previous_path);
        update_column_widths(files_table.rows, files_table.row_count);
        listing_pending = false;

        char* file_name = string_format("%s\\%s", listing->path, listing->zip_file);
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
                if (_strcmpi(listing->rows[i].column_values[0] + ICON_LENGTH, listing->selected_file) == 0)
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

static void get_files(const char* path, const char* selected_file)
{
    char new_path[PATHS_SIZE];
    snprintf(new_path, sizeof(new_path), "%s", path);

    // Files can't be saved in a zip, but the last used folder can be inside one
    if (mode == UI_OPEN_FILE_MODE_SAVE)
    {
        leave_zip(new_path);
    }

    if (_stricmp(current_path, new_path) == 0)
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
    listing->show_archives = mode == UI_OPEN_FILE_MODE_OPEN;
    listing->filter = file_filter;
    listing_pending = true;

    Jobs_run(listing_work, listing_done, listing);
}

static void volumes_work(void* data)
{
    Volumes* volumes = data;

    wchar_t drives[DRIVES_SIZE];
    const DWORD length = GetLogicalDriveStringsW(DRIVES_SIZE, drives);
    if (length == 0 || length > DRIVES_SIZE)
    {
        return;
    }

    const UINT old_mode = SetErrorMode(SEM_FAILCRITICALERRORS);

    for (const wchar_t* p = drives; *p && volumes->count < MAX_VOLUMES; p += wcslen(p) + 1)
    {
        wchar_t label[MAX_PATH] = L"";
        GetVolumeInformationW(p, label, MAX_PATH, NULL, NULL, NULL, NULL, 0);
        char* name = Code_page_wide_to_utf8(label);

        const UINT type = GetDriveTypeW(p);
        volumes->descriptions[volumes->count] = string_format("%s %s (%c%c)", volumes_icons[type < VOLUME_ICON_COUNT ? type : 0], name != NULL && name[0] ? name : "Local Disk", (char)p[0], (char)p[1]);
        volumes->paths[volumes->count] = Code_page_wide_to_utf8(p);
        free(name);
        volumes->count++;
    }

    SetErrorMode(old_mode);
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
        for (int i = 0; i < volumes->count; i++)
        {
            volumes_descriptions[i] = volumes->descriptions[i];
            volumes_paths[i] = volumes->paths[i];
        }
        volumes_list.count = (uint16_t)volumes->count;
    }
    else
    {
        for (int i = 0; i < volumes->count; i++)
        {
            free(volumes->descriptions[i]);
            free(volumes->paths[i]);
        }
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

static void button_parent_click(void)
{
    char buffer[PATHS_SIZE + 1];
    strcpy(buffer, current_path);
    remove_last_folder(buffer);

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
    if (mode == UI_OPEN_FILE_MODE_SAVE && row >= 0 && is_folder(files_table.rows[row].column_values[0]))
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
    char* path = string_format(current_path[strlen(current_path) - 1] == '\\' ? "%s%s" : "%s\\%s", current_path, name + (result_mode == UI_OPEN_FILE_MODE_OPEN ? ICON_LENGTH : 0));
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

static void button_cancel_click(void)
{
    UI_window_close(&UI_window_open_file, true);
}

static void button_model_dec_click(void)
{
    if (--model_id_index < 0)
    {
        model_id_index = MODEL_COUNT - 1;
    }
}

static void button_model_inc_click(void)
{
    if (++model_id_index >= MODEL_COUNT)
    {
        model_id_index = 0;
    }
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    float top_y = y;

    UI_list_render(window, &volumes_list, &x, &y);

    y += UI_theme_current->CONTROLS_MARGIN;
    UI_list_render(window, &user_folders_list, &x, &y);

    float left_x = x + volumes_list.width + UI_theme_current->CONTROLS_MARGIN;

    if (recent_folders_table.row_clicked_count)
    {
        get_files(Settings_current.windows.open_file_recent_paths[recent_folders_table.selected_row_id], NULL);
    }
    recent_folders_table.selected_row_id = -1;
    recent_folders_table.row_clicked_count = 0;

    y += UI_theme_current->CONTROLS_MARGIN;
    recent_folders_table.height = window->height + window->y - y - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - UI_theme_current->BUTTON_HEIGHT;
    UI_table_render(window, &recent_folders_table, &x, &y);

    x = left_x;
    y = top_y + UI_theme_current->CONTROLS_MARGIN + UI_theme_current->TOOL_BUTTON_SIZE;
    files_table.width = window->width - volumes_list.width - UI_theme_current->CONTROLS_MARGIN - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f;
    files_table.height = window->height - UI_theme_current->WINDOW_TITLE_BAR_HEIGHT - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f - UI_theme_current->CONTROLS_MARGIN * 2.0f - UI_theme_current->TOOL_BUTTON_SIZE - UI_theme_current->BUTTON_HEIGHT;
    files_table.columns[COLUMN_SIZE].width = min_column_size_width > SIZE_COLUMN_WIDTH ? min_column_size_width : SIZE_COLUMN_WIDTH;
    files_table.columns[COLUMN_DATE].width = min_column_date_width > DATE_COLUMN_WIDTH ? min_column_date_width : DATE_COLUMN_WIDTH;
    files_table.columns[COLUMN_NAME].width = files_table.width - UI_theme_current->LIST_ROW_LEFT_PADDING * 2.0f - 2.0f - files_table.columns[COLUMN_SIZE].width - files_table.columns[COLUMN_DATE].width;
    if (files_table.columns[COLUMN_NAME].width < min_column_name_width)
    {
        files_table.columns[COLUMN_NAME].width = min_column_name_width;
    }
    files_table.loading = listing_pending;
    UI_table_render(window, &files_table, &x, &y);

    x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    y = top_y + UI_theme_current->CONTROLS_MARGIN * 2.0f + UI_theme_current->TOOL_BUTTON_SIZE + files_table.height + 2.0f;
    UI_check_render(window, &(UI_Check){ "Show hidden files", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, show_hidden_files, show_hidden_files_click }, &x, &y);

    if (mode == UI_OPEN_FILE_MODE_OPEN)
    {
        x = left_x;
        const uint16_t auto_load_flags = (file_filter & (UI_FILE_FILTER_TAPE | UI_FILE_FILTER_FLOPPY_BETA | UI_FILE_FILTER_FLOPPY_P3DOS)) ? 0 : UI_CHECK_DISABLED;
        UI_check_render(window, &(UI_Check){ "Auto load media", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, auto_load_flags, Settings_current.devices.auto_load_media, auto_load_media_click }, &x, &y);

        char buffer[64];
        snprintf(buffer, 63, UI_TEXT_FONT_SMALL " %s", Model_models[model_id_index]->name);

        x += 120.0f;
        UI_option_render(window, &(UI_Option){ buffer, 112.0f, Settings_current.devices.auto_load_media ? 0 : UI_OPTION_DISABLED, button_model_dec_click, button_model_inc_click }, &x, &y);
    }
    else
    {
        x = left_x;
        y -= 2.0f;
        edit_file_name.width = window->width - 456.0f;
        edit_file_name.height = UI_theme_current->BUTTON_HEIGHT;
        UI_edit_render(window, &edit_file_name, &x, &y);
        y += 2.0f;
    }

    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - 200.0f;
    y -= 2.0f;
    UI_button_render(window, &(UI_Button){ mode == UI_OPEN_FILE_MODE_OPEN ? "Open file" : "Save file", 100.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_ok_click }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Cancel", 100.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_cancel_click }, &x, &y);

    x = left_x;
    y = top_y;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_ENTER_UP, .flags = UI_SMALL_BUTTON, .click = button_parent_click }, "Go to parent folder", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_REFRESH, .flags = UI_SMALL_BUTTON, .click = button_refresh_click }, "Refresh", &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_text_render_trim(current_path, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR, left_x + files_table.width - x);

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

static void on_key(uint8_t key)
{
    if (key == KEYBOARD_KEY_BACKSPACE)
    {
        button_parent_click();
    }

    // The model for the auto load, like its buttons
    if (mode == UI_OPEN_FILE_MODE_OPEN && Settings_current.devices.auto_load_media)
    {
        if (key == KEYBOARD_KEY_LEFT)
        {
            button_model_dec_click();
        }
        else if (key == KEYBOARD_KEY_RIGHT)
        {
            button_model_inc_click();
        }
    }
}

// The functions of the C library only change the case of the ASCII letters
static uint32_t lower_case(uint32_t c)
{
    return c < 0x10000 ? (uint32_t)(uintptr_t)CharLowerW((LPWSTR)(uintptr_t)c) : c;
}

// The text must be in lower case
static bool starts_with(const char* name, const uint32_t* text, int length)
{
    for (int i = 0; i < length; i++)
    {
        uint32_t character;
        name += Code_page_read_utf8(name, &character);
        if (lower_case(character) != text[i])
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

    search_text[search_length++] = lower_case(c);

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

static void on_close(void)
{
    open_single_file = false;
    UI_window_save_layout(&UI_window_open_file, &Settings_current.windows.open_file);
    strcpy(Settings_current.windows.open_file_path, current_path);
}

static char* get_known_folder(const KNOWNFOLDERID* id)
{
    PWSTR path;
    SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, NULL, &path);
    char* result = Code_page_wide_to_utf8(path);
    CoTaskMemFree(path);
    return result;
}

static void user_folders_clean_up(void)
{
    for (int i = 0; i < 7; i++)
    {
        free(user_folders_paths[i]);
        user_folders_paths[i] = NULL;
    }
}

Model_Id UI_window_open_file_selected_model_id;
char UI_window_open_file_name[UI_EDIT_MAX_LENGTH + 1] = "";

UI_Window UI_window_open_file =
{
    NULL, 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED,
    render, on_close,
    800.0f, 560.0f, 0.0f, 0.0f,
    button_ok_click, on_key, on_char
};

void UI_window_open_file_open(UI_OpenFileMode file_mode, uint16_t filter, void(*callback)(const char*))
{
    if (UI_modal_count)
    {
        return;
    }

    if (file_mode == UI_OPEN_FILE_MODE_OPEN)
    {
        UI_window_open_file.title = filter == UI_FILE_FILTER_TAPE ? "Open tape file" : (filter == UI_FILE_FILTER_RZX ? "Open recording" : "Open media");
    }
    else
    {
        UI_window_open_file.title = filter == UI_FILE_FILTER_RZX ? "Save recording" : "Save snapshot";

        char* name = filter == UI_FILE_FILTER_RZX ? recording_name : UI_window_open_file_name;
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

    for (int i = 0; i < MODEL_COUNT; i++)
    {
        if (Model_models[i]->id == Model_current->id)
        {
            model_id_index = i;
            break;
        }
    }

    on_select_file = callback;
    file_filter = filter;

    if (!UI_window_restore_layout(&UI_window_open_file, &Settings_current.windows.open_file))
    {
        UI_window_open_file.x = UI_viewport_width * 0.2f;
        UI_window_open_file.y = UI_viewport_height * 0.1f;
        UI_window_open_file.width = UI_viewport_width * 0.6f;
        UI_window_open_file.height = UI_viewport_height * 0.8f;
    }

    Volumes* volumes = calloc(1, sizeof(Volumes));
    if (volumes != NULL)
    {
        Jobs_run(volumes_work, volumes_done, volumes);
    }

    user_folders_clean_up();
    user_folders_paths[0] = get_known_folder(&FOLDERID_Profile);
    user_folders_paths[1] = get_known_folder(&FOLDERID_Desktop);
    user_folders_paths[2] = get_known_folder(&FOLDERID_Documents);
    user_folders_paths[3] = get_known_folder(&FOLDERID_Downloads);
    user_folders_paths[4] = get_known_folder(&FOLDERID_Pictures);
    user_folders_paths[5] = get_known_folder(&FOLDERID_Music);
    user_folders_paths[6] = get_known_folder(&FOLDERID_Videos);

    UI_table_clean_up(&recent_folders_table);

    recent_folders_table.row_count = 0;
    while (recent_folders_table.row_count < SETTINGS_DEFAULT_OPEN_FILE_RECENT_ENTRIES && Settings_current.windows.open_file_recent_paths[recent_folders_table.row_count][0])
    {
        recent_folders_table.row_count++;
    }

    if (recent_folders_table.row_count)
    {
        recent_folders_table.rows = malloc(recent_folders_table.row_count * sizeof(UI_TableRow));

        for (int i = 0; i < (int)recent_folders_table.row_count; i++)
        {
            recent_folders_table.rows[i].id = i;
            recent_folders_table.rows[i].dimmed = false;

            const char* file_name = Paths_get_file_name(Settings_current.windows.open_file_recent_paths[i]);
            recent_folders_table.rows[i].column_values = malloc(sizeof(char*));
            recent_folders_table.rows[i].column_values[0] = string_copy(file_name);
        }
    }

    if (!current_path[0])
    {
        get_files(Settings_current.windows.open_file_path[0] ? Settings_current.windows.open_file_path : user_folders_paths[0], NULL);
    }
    else
    {
        // The files can have changed since the last time, for example after saving a snapshot
        button_refresh_click();
    }

    volumes_list.click = volumes_list_click;
    user_folders_list.click = home_folders_list_click;

    UI_window_open(&UI_window_open_file);
}

void UI_window_open_file_clean_up(void)
{
    volumes_clean_up();
    user_folders_clean_up();
    UI_table_clean_up(&files_table);
    UI_table_clean_up(&recent_folders_table);
}

void UI_window_open_file_keep_open(void)
{
    keep_open = true;
}
