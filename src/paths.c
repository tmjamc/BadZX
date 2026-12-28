#include "paths.h"

#include <stdlib.h>
#include <string.h>
#include "str.h"
#include "platform.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define GZ_EXTENSION        ".gz"
#define GZ_EXTENSION_LENGTH 3

// Of the root: C:\ or /
#ifdef _WIN32
#define ROOT_SEPARATOR_INDEX 2
#else
#define ROOT_SEPARATOR_INDEX 0
#endif

char* Paths_roaming_app_data;
char* Paths_settings;
char* Paths_quick_save;

static const char* APP_FOLDER_NAME = PATHS_SEPARATOR_TEXT "BadZX";
static const char* SETTINGS_FILE_NAME = PATHS_SEPARATOR_TEXT "settings.json";
static const char* QUICK_SAVE_FILE_NAME = PATHS_SEPARATOR_TEXT "quick_save.z80";

void Paths_init(void)
{
    char* app_data = Platform_get_app_data_folder();

    int app_data_length = (int)strlen(app_data);
    if (app_data_length > 0 && app_data[app_data_length - 1] == PATHS_SEPARATOR)
    {
        app_data_length--;
    }

    Paths_roaming_app_data = string_format("%.*s%s", app_data_length, app_data, APP_FOLDER_NAME);
    Paths_settings = string_format("%s%s", Paths_roaming_app_data, SETTINGS_FILE_NAME);
    Paths_quick_save = string_format("%s%s", Paths_roaming_app_data, QUICK_SAVE_FILE_NAME);

    free(app_data);
}

void Paths_clean_up(void)
{
    free(Paths_roaming_app_data);
    free(Paths_settings);
    free(Paths_quick_save);
}

const char* Paths_get_file_extension(const char* file_name)
{
    for (int i = (int)strlen(file_name) - 1; i > 0; i--)
    {
        if (file_name[i] == '.')
        {
            return file_name + i + 1;
        }
    }

    return NULL;
}

bool Paths_has_file_extension(const char* file_name, const char* extension)
{
    const size_t extension_length = strlen(extension);
    size_t length = strlen(file_name);

    if (length > GZ_EXTENSION_LENGTH && _stricmp(file_name + length - GZ_EXTENSION_LENGTH, GZ_EXTENSION) == 0)
    {
        length -= GZ_EXTENSION_LENGTH;
    }

    return length > extension_length + 1
        && file_name[length - extension_length - 1] == '.'
        && _strnicmp(file_name + length - extension_length, extension, extension_length) == 0;
}

void Paths_create_folders(const char* path)
{
    // One copy of the path, cut at each separator in turn
    char* folder = string_copy(path);
    if (folder == NULL)
    {
        return;
    }

    for (size_t i = 0; folder[i] != '\0'; i++)
    {
        const char separator = folder[i];
        if (Paths_is_separator(separator))
        {
            folder[i] = '\0';
            Platform_create_folder(folder);
            folder[i] = separator;
        }
    }

    free(folder);
}

const char* Paths_get_file_name(const char* file_name)
{
    for (int i = (int)strlen(file_name) - 1; i >= 0; i--)
    {
        if (Paths_is_separator(file_name[i]))
        {
            return file_name + i + 1;
        }
    }

    return file_name;
}

bool Paths_is_separator(char c)
{
    // The other one can be part of a name outside Windows
#ifdef _WIN32
    return c == '\\' || c == '/';
#else
    return c == '/';
#endif
}

bool Paths_are_equal(const char* path, const char* other_path)
{
#ifdef _WIN32
    return _stricmp(path, other_path) == 0;
#else
    return strcmp(path, other_path) == 0;
#endif
}

char* Paths_join(const char* folder, const char* name)
{
    const size_t length = strlen(folder);
    const bool has_separator = length > 0 && Paths_is_separator(folder[length - 1]);
    return string_format("%s%s%s", folder, has_separator ? "" : PATHS_SEPARATOR_TEXT, name);
}

void Paths_remove_last_name(char* path)
{
    for (int i = (int)strlen(path) - 1; i >= ROOT_SEPARATOR_INDEX; i--)
    {
        if (Paths_is_separator(path[i]))
        {
            path[i == ROOT_SEPARATOR_INDEX ? i + 1 : i] = '\0';
            break;
        }
    }
}

bool Paths_file_exists(const char* path)
{
    return Platform_is_file(path);
}
