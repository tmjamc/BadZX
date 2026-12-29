#ifndef FILE_H
#define FILE_H

#include <stddef.h>
#include <stdint.h>

typedef enum
{
    FILE_READ_OK,
    FILE_READ_ERR_OPEN,
    FILE_READ_ERR_READ,
    FILE_READ_ERR_EMPTY,
    FILE_READ_ERR_TOO_BIG,
    FILE_READ_ERR_NO_MEMORY
} File_ReadResult;

typedef enum
{
    FILE_WRITE_OK,
    FILE_WRITE_ERR_OPEN,
    FILE_WRITE_ERR_WRITE
} File_WriteResult;

// Reads a whole file into a new buffer, which the caller must free. The buffer is NULL if the result isn't FILE_READ_OK.
// Files inside a zip (see archive.h) and .gz files are unpacked. max_length also limits the unpacked size.
File_ReadResult File_read(const char* file_name, size_t max_length, uint8_t** buffer, size_t* length);

// Writes a buffer to a file, replacing it if it exists. Not inside a zip. The old file is only replaced once the new one is complete, so it
// isn't lost if the disk is full or BadZX is closed by force
File_WriteResult File_write(const char* file_name, const void* buffer, size_t length);

// Returns the data of a resource embedded in the executable (see resources.rc), or NULL if it can't be found. The data is
// read-only and stays valid while the program runs, so it must not be freed.
const uint8_t* File_get_resource(int resource_id, const char* type, size_t* size);

#endif
