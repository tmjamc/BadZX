#include "file.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "archive.h"
#include "compiler.h"
#include "paths.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static File_ReadResult read_file(const char* file_name, size_t max_length, uint8_t** buffer, size_t* length)
{
    *buffer = NULL;
    *length = 0;

    FILE* file = fopen(file_name, "rb");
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
    *size = 0;

    const HMODULE module = GetModuleHandleA(NULL);
    const HRSRC resource = FindResourceA(module, MAKEINTRESOURCEA(resource_id), type);
    const HGLOBAL loaded = resource != NULL ? LoadResource(module, resource) : NULL;
    const uint8_t* data = loaded != NULL ? LockResource(loaded) : NULL;

    if (data != NULL)
    {
        *size = SizeofResource(module, resource);
    }

    return data;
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

File_WriteResult File_write(const char* file_name, const void* buffer, size_t length)
{
    FILE* file = fopen(file_name, "wb");
    if (file == NULL)
    {
        return FILE_WRITE_ERR_OPEN;
    }

    const bool written = fwrite(buffer, 1, length, file) == length;

    // The last bytes are written when the file is closed
    const bool closed = fclose(file) == 0;

    return written && closed ? FILE_WRITE_OK : FILE_WRITE_ERR_WRITE;
}
