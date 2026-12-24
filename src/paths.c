#include "paths.h"

#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include "str.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define GZ_EXTENSION        ".gz"
#define GZ_EXTENSION_LENGTH 3

char* Paths_roaming_app_data;
char* Paths_settings;
char* Paths_app;

static const char* APP_FOLDER_NAME = "\\BadZX";
static const char* SETTINGS_FILE_NAME = "\\settings.json";

void Paths_init(void)
{
    char* app_data = Paths_get_known_folder(&FOLDERID_RoamingAppData);

    int app_data_length = (int)strlen(app_data);
    if (app_data_length > 0 && app_data[app_data_length - 1] == '\\')
    {
        app_data_length--;
    }

    Paths_roaming_app_data = string_format("%.*s%s", app_data_length, app_data, APP_FOLDER_NAME);
    Paths_settings = string_format("%s%s", Paths_roaming_app_data, SETTINGS_FILE_NAME);

    char buffer[MAX_PATH + 1];
    const DWORD length = GetCurrentDirectory(MAX_PATH, buffer);
    Paths_app = string_copy_n(buffer, length);

    free(app_data);
}

void Paths_clean_up(void)
{
    free(Paths_roaming_app_data);
    free(Paths_settings);
    free(Paths_app);
}

const char *Paths_get_file_extension(const char *file_name)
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

void Paths_create_folders(const char *path)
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
        if (separator == '\\' || separator == '/')
        {
            folder[i] = '\0';
            DWORD attr = GetFileAttributesA(folder);
            if ((attr == INVALID_FILE_ATTRIBUTES) || !(attr & FILE_ATTRIBUTE_DIRECTORY))
            {
                CreateDirectoryA(folder, NULL);
            }
            folder[i] = separator;
        }
    }

    free(folder);
}

const char* Paths_get_file_name(const char *file_name)
{
    for (int i = (int)strlen(file_name) - 1; i >= 0; i--)
    {
        if (file_name[i] == '\\' || file_name[i] == '/')
        {
            return file_name + i + 1;
        }
    }

    return file_name;
}

char* Paths_get_known_folder(const KNOWNFOLDERID* const id)
{
    PWSTR path;
    SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, NULL, &path);
    char* result = string_wchar_to_cp1252(path);
    CoTaskMemFree(path);
    return result;
}

bool Paths_set_file_extension(char *file_name, const char *extension)
{
    char *dot;
    size_t len;
    size_t extension_len;

    if (!file_name || !extension)
    {
        return false;
    }

    dot = strrchr(file_name, '.');
    if (dot)
    {
        *dot = '\0';
    }

    len = strlen(file_name);

    if (*extension != '.')
    {
        if (len + 1 > MAX_PATH)
        {
            return false;
        }

        file_name[len++] = '.';
        file_name[len] = '\0';
    }

    extension_len = strlen(extension);

    if (len + extension_len > MAX_PATH)
    {
        return false;
    }

    strcat(file_name, (*extension == '.') ? extension + 1 : extension);

    return true;
}

bool Paths_file_exists(const char* path)
{
    const DWORD attributes = GetFileAttributesA(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}
