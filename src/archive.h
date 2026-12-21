#ifndef ARCHIVE_H
#define ARCHIVE_H

#include <stddef.h>
#include <stdint.h>
#include "file.h"

// Files inside a zip have virtual paths, as if the zip was a folder: C:\games\pack.zip\folder\game.tap
// Returns the part of the path inside the zip (folder\game.tap), or NULL if the path isn't inside a zip.
const char* Archive_get_zip_entry(const char* path);

// Same rules as File_read. The entry is the pointer returned by Archive_get_zip_entry for that path.
File_ReadResult Archive_read_zip_entry(const char* path, const char* entry, size_t max_length, uint8_t** buffer, size_t* length);
File_ReadResult Archive_unpack_gz(const uint8_t* data, size_t data_length, size_t max_length, uint8_t** buffer, size_t* length);

#endif
