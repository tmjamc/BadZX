#ifndef PATHS_H
#define PATHS_H

#include <stdbool.h>

// Between the folders of a path
#ifdef _WIN32
#define PATHS_SEPARATOR      '\\'
#define PATHS_SEPARATOR_TEXT "\\"
#else
#define PATHS_SEPARATOR      '/'
#define PATHS_SEPARATOR_TEXT "/"
#endif

// Bytes, with the final zero. The paths are UTF-8, and the ones inside a zip can be longer than the ones of the system
#define PATHS_SIZE 2048

extern char* Paths_roaming_app_data;
extern char* Paths_settings;
extern char* Paths_quick_save;

void Paths_init(void);
void Paths_clean_up(void);
const char* Paths_get_file_extension(const char* file_name);
bool Paths_has_file_extension(const char* file_name, const char* extension); // Ignores a final .gz: game.tap.gz is a "tap"
void Paths_create_folders(const char* path);
const char* Paths_get_file_name(const char* file_name); // The part after the last separator, or the whole name if it has none
bool Paths_is_separator(char c);
bool Paths_are_equal(const char* path, const char* other_path); // Only Windows ignores the case
char* Paths_join(const char* folder, const char* name); // The caller frees it
void Paths_remove_last_name(char* path); // Leaves the folder that contains it. The root of a disk doesn't change
bool Paths_file_exists(const char* path); // A file, not a folder

#endif
