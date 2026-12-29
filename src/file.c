#include "file.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "archive.h"
#include "compiler.h"
#include "paths.h"
#include "platform.h"
#include "str.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define TEMPORARY_FILES_MAX 4

static File_ReadResult read_file(const char* file_name, size_t max_length, uint8_t** buffer, size_t* length)
{
    *buffer = NULL;
    *length = 0;

    FILE* file = Platform_open_file(file_name, "rb");
    if (file == NULL)
    {
        return FILE_READ_ERR_OPEN;
    }

    File_ReadResult result = FILE_READ_OK;
    long file_length = 0;

    if (fseek(file, 0, SEEK_END) != 0 || (file_length = ftell(file)) < 0 || fseek(file, 0, SEEK_SET) != 0)
    {
        result = FILE_READ_ERR_READ;
    }
    else if (file_length == 0)
    {
        result = FILE_READ_ERR_EMPTY;
    }
    else if ((size_t)file_length > max_length)
    {
        result = FILE_READ_ERR_TOO_BIG;
    }
    else if ((*buffer = malloc((size_t)file_length)) == NULL)
    {
        result = FILE_READ_ERR_NO_MEMORY;
    }
    else if (fread(*buffer, 1, (size_t)file_length, file) != (size_t)file_length)
    {
        free(*buffer);
        *buffer = NULL;
        result = FILE_READ_ERR_READ;
    }
    else
    {
        *length = (size_t)file_length;
    }

    fclose(file);
    return result;
}

const uint8_t* File_get_resource(int resource_id, const char* type, size_t* size)
{
    return Platform_get_resource(resource_id, type, size);
}

File_ReadResult File_read(const char* file_name, size_t max_length, uint8_t** buffer, size_t* length)
{
    const char* zip_entry = Archive_get_zip_entry(file_name);
    const File_ReadResult result = zip_entry != NULL
        ? Archive_read_zip_entry(file_name, zip_entry, max_length, buffer, length)
        : read_file(file_name, max_length, buffer, length);

    const char* extension = Paths_get_file_extension(file_name);
    if (result != FILE_READ_OK || extension == NULL || _stricmp(extension, "gz") != 0)
    {
        return result;
    }

    uint8_t* packed = *buffer;
    const size_t packed_length = *length;
    const File_ReadResult unpack_result = Archive_unpack_gz(packed, packed_length, max_length, buffer, length);
    free(packed);
    return unpack_result;
}

static File_WriteResult write_file(FILE* file, const void* buffer, size_t length, bool flush)
{
    const bool written = fwrite(buffer, 1, length, file) == length && (!flush || Platform_flush_file(file));

    // The last bytes are written when the file is closed
    const bool closed = fclose(file) == 0;

    return written && closed ? FILE_WRITE_OK : FILE_WRITE_ERR_WRITE;
}

// Creates a file next to another one, with a name that no other file has. Returns NULL if it can't. The caller frees the name
static FILE* create_temporary_file(const char* file_name, char** temporary_name)
{
    // More than one only if BadZX was closed by force while it wrote, or if two of them write the same file
    for (int i = 1; i <= TEMPORARY_FILES_MAX; i++)
    {
        *temporary_name = string_format("%s.%d.tmp", file_name, i);
        FILE* file = *temporary_name != NULL ? Platform_open_file(*temporary_name, "wbx") : NULL;
        if (file != NULL)
        {
            return file;
        }

        free(*temporary_name);
        *temporary_name = NULL;
    }

    return NULL;
}

File_WriteResult File_write(const char* file_name, const void* buffer, size_t length)
{
    char* temporary_name;
    FILE* file = create_temporary_file(file_name, &temporary_name);
    if (file != NULL)
    {
        const File_WriteResult result = write_file(file, buffer, length, true);
        const bool replaced = result == FILE_WRITE_OK && Platform_replace_file(file_name, temporary_name);
        if (!replaced)
        {
            Platform_delete_file(temporary_name);
        }

        free(temporary_name);
        if (replaced || result != FILE_WRITE_OK)
        {
            return result;
        }
    }

    // Over the old one, if there can't be another file in the folder or it can't take its place
    file = Platform_open_file(file_name, "wb");
    return file != NULL ? write_file(file, buffer, length, false) : FILE_WRITE_ERR_OPEN;
}
