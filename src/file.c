#include "file.h"

#include <stdio.h>
#include <stdlib.h>

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

File_ReadResult File_read(const char* file_name, size_t max_length, uint8_t** buffer, size_t* length)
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
