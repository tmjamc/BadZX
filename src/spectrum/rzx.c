#include "rzx.h"

#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "file.h"
#include "bytes.h"
#include "miniz.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// RZX input recording, Ramsoft's specification revision 0.13 (https://worldofspectrum.net/RZXformat.html). Every block starts with
// its ID and a length that includes these 5 bytes.

#define RZX_MAX_FILE_SIZE           (16 * 1024 * 1024)
#define RZX_MAX_INPUT_SIZE          (64 * 1024 * 1024) // Unpacked frames of one input block

#define RZX_SIGNATURE               "RZX!"
#define RZX_HEADER_SIZE             10
#define RZX_BLOCK_HEADER_SIZE       5

#define RZX_BLOCK_CREATOR           0x10
#define RZX_BLOCK_SECURITY_INFO     0x20
#define RZX_BLOCK_SECURITY_SIGNATURE 0x21
#define RZX_BLOCK_SNAPSHOT          0x30
#define RZX_BLOCK_INPUT             0x80

#define CREATOR_NAME_OFFSET         5
#define CREATOR_MAJOR_OFFSET        25
#define CREATOR_MINOR_OFFSET        27
#define CREATOR_MIN_SIZE            29

#define SNAPSHOT_FLAGS_OFFSET       5
#define SNAPSHOT_EXTENSION_OFFSET   9
#define SNAPSHOT_EXTENSION_LENGTH   4
#define SNAPSHOT_LENGTH_OFFSET      13
#define SNAPSHOT_DATA_OFFSET        17
#define SNAPSHOT_FLAG_EXTERNAL      0x01
#define SNAPSHOT_FLAG_COMPRESSED    0x02
#define SNAPSHOT_MAX_SIZE           (1024 * 1024)

#define INPUT_FRAME_COUNT_OFFSET    5
#define INPUT_TSTATES_OFFSET        10
#define INPUT_FLAGS_OFFSET          14
#define INPUT_FRAMES_OFFSET         18
#define INPUT_FLAG_PROTECTED        0x01
#define INPUT_FLAG_COMPRESSED       0x02

#define FRAME_HEADER_SIZE           4
#define FRAME_REPEAT                0xffff // IN count of a frame with the same bytes as the previous one

// tinfl_decompress_mem_to_heap with a limit on the unpacked size. Returns NULL on error, or if the data is bigger than max_length.
static uint8_t* inflate_limited(const uint8_t* src, size_t src_length, size_t max_length, size_t* length, Rzx_Result* result)
{
    tinfl_decompressor decompressor;
    tinfl_init(&decompressor);

    uint8_t* buffer = NULL;
    size_t capacity = 0;
    size_t src_offset = 0;
    *length = 0;

    for (;;)
    {
        size_t in_size = src_length - src_offset;
        size_t out_size = capacity - *length;
        const tinfl_status status = tinfl_decompress(&decompressor, src + src_offset, &in_size, buffer, buffer ? buffer + *length : NULL,
            &out_size, TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);

        if (status < 0 || status == TINFL_STATUS_NEEDS_MORE_INPUT)
        {
            *result = RZX_ERR_BAD_DATA;
            break;
        }

        src_offset += in_size;
        *length += out_size;
        if (status == TINFL_STATUS_DONE)
        {
            return buffer;
        }

        if (capacity >= max_length)
        {
            *result = RZX_ERR_TOO_BIG;
            break;
        }

        size_t new_capacity = capacity < 0x10000 ? 0x10000 : capacity * 2;
        if (new_capacity > max_length)
        {
            new_capacity = max_length;
        }

        uint8_t* new_buffer = realloc(buffer, new_capacity);
        if (new_buffer == NULL)
        {
            *result = RZX_ERR_NO_MEMORY;
            break;
        }
        buffer = new_buffer;
        capacity = new_capacity;
    }

    free(buffer);
    *length = 0;
    return NULL;
}

static Rzx_Result read_snapshot(const uint8_t* block, uint32_t block_length, Snapshot_Z80** snapshot)
{
    if (block_length < SNAPSHOT_DATA_OFFSET)
    {
        return RZX_ERR_BAD_DATA;
    }

    const uint32_t flags = bytes_read32(block + SNAPSHOT_FLAGS_OFFSET);
    if (flags & SNAPSHOT_FLAG_EXTERNAL)
    {
        return RZX_ERR_EXTERNAL_SNAPSHOT;
    }

    char extension[SNAPSHOT_EXTENSION_LENGTH + 1] = { 0 };
    memcpy(extension, block + SNAPSHOT_EXTENSION_OFFSET, SNAPSHOT_EXTENSION_LENGTH);

    const uint8_t* data = block + SNAPSHOT_DATA_OFFSET;
    size_t length = block_length - SNAPSHOT_DATA_OFFSET;
    uint8_t* unpacked = NULL;

    if (flags & SNAPSHOT_FLAG_COMPRESSED)
    {
        const uint32_t unpacked_length = bytes_read32(block + SNAPSHOT_LENGTH_OFFSET);
        if (unpacked_length == 0 || unpacked_length > SNAPSHOT_MAX_SIZE)
        {
            return RZX_ERR_BAD_DATA;
        }

        unpacked = malloc(unpacked_length);
        if (unpacked == NULL)
        {
            return RZX_ERR_NO_MEMORY;
        }

        if (tinfl_decompress_mem_to_mem(unpacked, unpacked_length, data, length, TINFL_FLAG_PARSE_ZLIB_HEADER) != unpacked_length)
        {
            free(unpacked);
            return RZX_ERR_BAD_DATA;
        }

        data = unpacked;
        length = unpacked_length;
    }

    Snapshot_Z80Result snapshot_result;
    Snapshot_Z80* s = Snapshot_read_from_buffer(data, length, extension, &snapshot_result);
    free(unpacked);

    if (s == NULL)
    {
        return snapshot_result == SNAPSHOT_Z80_ERR_NO_MEMORY ? RZX_ERR_NO_MEMORY : RZX_ERR_SNAPSHOT;
    }

    // A snapshot followed by another one before any input is replaced by it
    Snapshot_z80_free(*snapshot);
    *snapshot = s;
    return RZX_OK;
}

static Rzx_Result read_frames(Rzx_InputBlock* input, size_t length)
{
    input->frames = malloc(input->frame_count * sizeof(Rzx_Frame));
    if (input->frames == NULL)
    {
        return RZX_ERR_NO_MEMORY;
    }

    size_t offset = 0;
    for (uint32_t i = 0; i < input->frame_count; i++)
    {
        if (length - offset < FRAME_HEADER_SIZE)
        {
            return RZX_ERR_BAD_DATA;
        }

        Rzx_Frame* frame = &input->frames[i];
        frame->fetch_count = (uint16_t)bytes_read16(input->data + offset);
        frame->in_count = (uint16_t)bytes_read16(input->data + offset + 2);
        offset += FRAME_HEADER_SIZE;

        if (frame->in_count == FRAME_REPEAT)
        {
            // The bytes of the previous frame of the block (each block has its own data)
            if (i == 0)
            {
                return RZX_ERR_BAD_DATA;
            }

            const Rzx_Frame* previous = &input->frames[i - 1];
            frame->in_count = previous->in_count;
            frame->in_offset = previous->in_offset;
        }
        else
        {
            if (length - offset < frame->in_count)
            {
                return RZX_ERR_BAD_DATA;
            }

            frame->in_offset = (uint32_t)offset;
            offset += frame->in_count;
        }

    }

    return RZX_OK;
}

static Rzx_Result read_input(const uint8_t* block, uint32_t block_length, Rzx_InputBlock* input)
{
    if (block_length < INPUT_FRAMES_OFFSET)
    {
        return RZX_ERR_BAD_DATA;
    }

    const uint32_t flags = bytes_read32(block + INPUT_FLAGS_OFFSET);
    if (flags & INPUT_FLAG_PROTECTED)
    {
        return RZX_ERR_ENCRYPTED;
    }

    input->frame_count = bytes_read32(block + INPUT_FRAME_COUNT_OFFSET);
    input->tstates = bytes_read32(block + INPUT_TSTATES_OFFSET);

    const uint8_t* data = block + INPUT_FRAMES_OFFSET;
    size_t length = block_length - INPUT_FRAMES_OFFSET;

    // Each frame takes at least its 4 bytes
    if (input->frame_count > RZX_MAX_INPUT_SIZE / FRAME_HEADER_SIZE)
    {
        return RZX_ERR_TOO_BIG;
    }

    if (flags & INPUT_FLAG_COMPRESSED)
    {
        Rzx_Result result = RZX_OK;
        input->data = inflate_limited(data, length, RZX_MAX_INPUT_SIZE, &length, &result);
        if (input->data == NULL)
        {
            return result;
        }
    }
    else
    {
        input->data = malloc(length ? length : 1);
        if (input->data == NULL)
        {
            return RZX_ERR_NO_MEMORY;
        }
        memcpy(input->data, data, length);
    }

    return read_frames(input, length);
}

static Rzx_Result parse(const uint8_t* buffer, size_t length, Rzx_Recording* recording)
{
    if (length < RZX_HEADER_SIZE || memcmp(buffer, RZX_SIGNATURE, 4) != 0)
    {
        return RZX_ERR_BAD_HEADER;
    }

    Snapshot_Z80* snapshot = NULL;
    Rzx_Result result = RZX_OK;
    size_t offset = RZX_HEADER_SIZE;

    while (offset < length && result == RZX_OK)
    {
        if (length - offset < RZX_BLOCK_HEADER_SIZE)
        {
            result = RZX_ERR_BAD_DATA;
            break;
        }

        const uint8_t* block = buffer + offset;
        const uint32_t block_length = bytes_read32(block + 1);
        if (block_length < RZX_BLOCK_HEADER_SIZE || block_length > length - offset)
        {
            result = RZX_ERR_BAD_DATA;
            break;
        }

        switch (block[0])
        {
            case RZX_BLOCK_CREATOR:
                if (block_length < CREATOR_MIN_SIZE)
                {
                    result = RZX_ERR_BAD_DATA;
                    break;
                }
                memcpy(recording->creator, block + CREATOR_NAME_OFFSET, RZX_CREATOR_LENGTH);
                recording->creator[RZX_CREATOR_LENGTH] = '\0';
                recording->creator_major = (uint16_t)bytes_read16(block + CREATOR_MAJOR_OFFSET);
                recording->creator_minor = (uint16_t)bytes_read16(block + CREATOR_MINOR_OFFSET);
                break;

            case RZX_BLOCK_SNAPSHOT:
                result = read_snapshot(block, block_length, &snapshot);
                break;

            case RZX_BLOCK_INPUT:
            {
                Rzx_InputBlock* blocks = realloc(recording->blocks, (recording->block_count + 1) * sizeof(Rzx_InputBlock));
                if (blocks == NULL)
                {
                    result = RZX_ERR_NO_MEMORY;
                    break;
                }
                recording->blocks = blocks;

                Rzx_InputBlock* input = &blocks[recording->block_count++];
                memset(input, 0, sizeof(Rzx_InputBlock));
                input->snapshot = snapshot;
                snapshot = NULL;

                result = read_input(block, block_length, input);
                break;
            }

            // The signature isn't checked: the file plays the same
            case RZX_BLOCK_SECURITY_INFO:
            case RZX_BLOCK_SECURITY_SIGNATURE:
            default:
                break;
        }

        offset += block_length;
    }

    // A snapshot after the last input block (some emulators save one when the recording stops) isn't needed
    Snapshot_z80_free(snapshot);

    if (result == RZX_OK && recording->block_count == 0)
    {
        result = RZX_ERR_NO_INPUT;
    }

    return result;
}

Rzx_Recording* Rzx_read_from_file(const char* file_name, Rzx_Result* result)
{
    uint8_t* buffer = NULL;
    size_t length = 0;

    switch (File_read(file_name, RZX_MAX_FILE_SIZE, &buffer, &length))
    {
        case FILE_READ_OK:            break;
        case FILE_READ_ERR_OPEN:      *result = RZX_ERR_OPEN; return NULL;
        case FILE_READ_ERR_TOO_BIG:   *result = RZX_ERR_TOO_BIG; return NULL;
        case FILE_READ_ERR_NO_MEMORY: *result = RZX_ERR_NO_MEMORY; return NULL;
        default:                      *result = RZX_ERR_READ; return NULL;
    }

    Rzx_Recording* recording = calloc(1, sizeof(Rzx_Recording));
    if (recording == NULL)
    {
        free(buffer);
        *result = RZX_ERR_NO_MEMORY;
        return NULL;
    }

    *result = parse(buffer, length, recording);
    free(buffer);

    if (*result != RZX_OK)
    {
        Rzx_free(recording);
        return NULL;
    }

    return recording;
}

void Rzx_free(Rzx_Recording* recording)
{
    if (recording == NULL)
    {
        return;
    }

    for (int i = 0; i < recording->block_count; i++)
    {
        Snapshot_z80_free(recording->blocks[i].snapshot);
        free(recording->blocks[i].frames);
        free(recording->blocks[i].data);
    }

    free(recording->blocks);
    free(recording);
}
