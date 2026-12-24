#ifndef PATHS_H
#define PATHS_H

#include <shlobj.h>
#include <stdbool.h>

extern char* Paths_roaming_app_data;
extern char* Paths_settings;
extern char* Paths_app;

void Paths_init(void);
void Paths_clean_up(void);
const char* Paths_get_file_extension(const char* file_name);
bool Paths_has_file_extension(const char* file_name, const char* extension); // Ignores a final .gz: game.tap.gz is a "tap"
void Paths_create_folders(const char* path);
const char* Paths_get_file_name(const char* file_name); // The part after the last separator, or the whole name if it has none
char* Paths_get_known_folder(const KNOWNFOLDERID* const id);
bool Paths_set_file_extension(char *file_name, const char* extension);
bool Paths_file_exists(const char* path); // A file, not a folder

#endif
