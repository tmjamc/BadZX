#include "archive.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "bytes.h"
#include "miniz.h"
#include "str.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define ZIP_EXTENSION        ".zip"
#define ZIP_EXTENSION_LENGTH 4
#define ZIP_FLAG_UTF8_NAME   0x0800
#define ZIP_CODE_PAGE        437 // Names without the UTF-8 flag
#define ANSI_CODE_PAGE       1252
#define ENTRY_NAME_SIZE      MZ_ZIP_MAX_ARCHIVE_FILENAME_SIZE

#define GZ_HEADER_SIZE       10
#define GZ_TRAILER_SIZE      8 // CRC-32 and unpacked size
#define GZ_METHOD_DEFLATE    8
#define GZ_FLAG_HEADER_CRC   0x02
#define GZ_FLAG_EXTRA        0x04
#define GZ_FLAG_NAME         0x08
#define GZ_FLAG_COMMENT      0x10

const char* Archive_get_zip_entry(const char* path)
{
    const size_t path_length = strlen(path);

    for (size_t i = ZIP_EXTENSION_LENGTH; i < path_length; i++)
    {
        if ((path[i] != '\\' && path[i] != '/') || _strnicmp(path + i - ZIP_EXTENSION_LENGTH, ZIP_EXTENSION, ZIP_EXTENSION_LENGTH) != 0)
        {
            continue;
        }

        // A real folder can also be called "something.zip"
        char* zip_name = string_copy_n(path, i);
        if (zip_name == NULL)
        {
            return NULL;
        }

        const DWORD attributes = GetFileAttributesA(zip_name);
        free(zip_name);

        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            return path + i + 1;
        }
    }

    return NULL;
}

// Converts the name of an entry to the code page and path separator used by the emulator
static bool get_entry_name(const mz_zip_archive_file_stat* stat, char* name)
{
    wchar_t wide_name[ENTRY_NAME_SIZE];
    const UINT code_page = (stat->m_bit_flag & ZIP_FLAG_UTF8_NAME) != 0 ? CP_UTF8 : ZIP_CODE_PAGE;

    if (MultiByteToWideChar(code_page, 0, stat->m_filename, -1, wide_name, ENTRY_NAME_SIZE) == 0
        || WideCharToMultiByte(ANSI_CODE_PAGE, 0, wide_name, -1, name, ENTRY_NAME_SIZE, NULL, NULL) == 0)
    {
        return false;
    }

    for (char* c = name; *c != '\0'; c++)
    {
        if (*c == '/')
        {
            *c = '\\';
        }
    }

    return true;
}

bool Archive_list_zip(const char* zip_name, Archive_ZipEntryCallback callback, void* data)
{
    // The file is opened here because miniz expects UTF-8 names
    FILE* file = fopen(zip_name, "rb");
    if (file == NULL)
    {
        return false;
    }

    mz_zip_archive zip = { 0 };
    const bool ok = mz_zip_reader_init_cfile(&zip, file, 0, MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY);
    if (ok)
    {
        const mz_uint count = mz_zip_reader_get_num_files(&zip);
        for (mz_uint i = 0; i < count; i++)
        {
            mz_zip_archive_file_stat stat;
            char name[ENTRY_NAME_SIZE];

            if (mz_zip_reader_file_stat(&zip, i, &stat) && !stat.m_is_directory && get_entry_name(&stat, name))
            {
                callback(data, name, stat.m_uncomp_size, stat.m_time);
            }
        }
        mz_zip_reader_end(&zip);
    }

    fclose(file);
    return ok;
}

static bool find_entry(mz_zip_archive* zip, const char* entry, mz_zip_archive_file_stat* stat)
{
    char name[ENTRY_NAME_SIZE];
    const mz_uint count = mz_zip_reader_get_num_files(zip);

    for (mz_uint i = 0; i < count; i++)
    {
        if (mz_zip_reader_file_stat(zip, i, stat) && !stat->m_is_directory && get_entry_name(stat, name) && _stricmp(name, entry) == 0)
        {
            return true;
        }
    }

    return false;
}

static File_ReadResult extract_entry(mz_zip_archive* zip, const char* entry, size_t max_length, uint8_t** buffer, size_t* length)
{
    mz_zip_archive_file_stat stat;
    if (!find_entry(zip, entry, &stat))
    {
        return FILE_READ_ERR_OPEN;
    }

    if (stat.m_uncomp_size == 0)
    {
        return FILE_READ_ERR_EMPTY;
    }

    if (stat.m_uncomp_size > max_length)
    {
        return FILE_READ_ERR_TOO_BIG;
    }

    // miniz reports success without writing the buffer if there is no compressed data
    if (!stat.m_is_supported || stat.m_comp_size == 0)
    {
        return FILE_READ_ERR_READ;
    }

    const size_t entry_length = (size_t)stat.m_uncomp_size;
    uint8_t* data = malloc(entry_length);
    if (data == NULL)
    {
        return FILE_READ_ERR_NO_MEMORY;
    }

    // Checks the CRC too
    if (!mz_zip_reader_extract_to_mem(zip, stat.m_file_index, data, entry_length, 0))
    {
        free(data);
        return FILE_READ_ERR_READ;
    }

    *buffer = data;
    *length = entry_length;
    return FILE_READ_OK;
}

File_ReadResult Archive_read_zip_entry(const char* path, const char* entry, size_t max_length, uint8_t** buffer, size_t* length)
{
    *buffer = NULL;
    *length = 0;

    char* zip_name = string_copy_n(path, (size_t)(entry - path) - 1);
    if (zip_name == NULL)
    {
        return FILE_READ_ERR_NO_MEMORY;
    }

    FILE* file = fopen(zip_name, "rb");
    free(zip_name);
    if (file == NULL)
    {
        return FILE_READ_ERR_OPEN;
    }

    File_ReadResult result = FILE_READ_ERR_READ;
    mz_zip_archive zip = { 0 };

    if (mz_zip_reader_init_cfile(&zip, file, 0, MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY))
    {
        result = extract_entry(&zip, entry, max_length, buffer, length);
        mz_zip_reader_end(&zip);
    }

    fclose(file);
    return result;
}

// Returns the offset of the compressed data, or 0 if the header is not valid
static size_t get_gz_data_offset(const uint8_t* data, size_t data_length)
{
    if (data_length < GZ_HEADER_SIZE + GZ_TRAILER_SIZE || data[0] != 0x1f || data[1] != 0x8b || data[2] != GZ_METHOD_DEFLATE)
    {
        return 0;
    }

    const uint8_t flags = data[3];
    const size_t end = data_length - GZ_TRAILER_SIZE;
    size_t offset = GZ_HEADER_SIZE;

    if ((flags & GZ_FLAG_EXTRA) != 0)
    {
        if (end - offset < 2)
        {
            return 0;
        }
        offset += 2 + (size_t)bytes_read16(data + offset);
    }

    // The original name and the comment are zero terminated strings
    const int string_count = ((flags & GZ_FLAG_NAME) != 0) + ((flags & GZ_FLAG_COMMENT) != 0);
    for (int i = 0; i < string_count; i++)
    {
        while (offset < end && data[offset] != 0)
        {
            offset++;
        }
        offset++;
    }

    if ((flags & GZ_FLAG_HEADER_CRC) != 0)
    {
        offset += 2;
    }

    return offset < end ? offset : 0;
}

File_ReadResult Archive_unpack_gz(const uint8_t* data, size_t data_length, size_t max_length, uint8_t** buffer, size_t* length)
{
    *buffer = NULL;
    *length = 0;

    const size_t offset = get_gz_data_offset(data, data_length);
    if (offset == 0)
    {
        return FILE_READ_ERR_READ;
    }

    const uint8_t* trailer = data + data_length - GZ_TRAILER_SIZE;
    const uint32_t crc = bytes_read32(trailer);
    const size_t unpacked_length = bytes_read32(trailer + 4);

    if (unpacked_length == 0)
    {
        return FILE_READ_ERR_EMPTY;
    }

    if (unpacked_length > max_length)
    {
        return FILE_READ_ERR_TOO_BIG;
    }

    uint8_t* unpacked = malloc(unpacked_length);
    if (unpacked == NULL)
    {
        return FILE_READ_ERR_NO_MEMORY;
    }

    if (tinfl_decompress_mem_to_mem(unpacked, unpacked_length, data + offset, data_length - offset - GZ_TRAILER_SIZE, 0) != unpacked_length
        || mz_crc32(MZ_CRC32_INIT, unpacked, unpacked_length) != crc)
    {
        free(unpacked);
        return FILE_READ_ERR_READ;
    }

    *buffer = unpacked;
    *length = unpacked_length;
    return FILE_READ_OK;
}
