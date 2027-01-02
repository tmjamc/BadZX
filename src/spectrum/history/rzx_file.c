#include "rzx_internal.h"

#include <stdlib.h>
#include <string.h>
#include "app_version.h"
#include "file.h"
#include "array.h"
#include "bytes.h"
#include "miniz.h"
#include "models.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// RZX input recording, Ramsoft's specification revision 0.13 (https://worldofspectrum.net/RZXformat.html). Every block starts with
// its ID and a length that includes these 5 bytes.

#define RZX_MAX_FILE_SIZE           (128 * 1024 * 1024)
#define RZX_MAX_INPUT_SIZE          (256 * 1024 * 1024) // Unpacked frames of one input block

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

// The creator block can have data of the program that made the file. In the ones of BadZX, the BLOCK_* of each input block, in their order
#define BLOCK_TYPES_SIGNATURE       "BZX1"
#define BLOCK_TYPES_SIGNATURE_LENGTH 4

#define RZX_VERSION_MAJOR           0
#define RZX_VERSION_MINOR           13
#define PACK_FLAGS                  ((int)TDEFL_WRITE_ZLIB_HEADER | (int)TDEFL_DEFAULT_MAX_PROBES) // zlib, the default level

// What has been read of a file, before the blocks that need it
typedef struct
{
    Snapshot_Z80* snapshot;         // For the next input block
    const uint8_t* snapshot_block;
    const uint8_t* types;           // Of the input blocks, in the files of BadZX
    size_t type_count;
    size_t input_count;
} Reader;

static Rzx_Packed* new_packed(const uint8_t* data, size_t length)
{
    Rzx_Packed* packed = malloc(sizeof(Rzx_Packed));
    uint8_t* copy = malloc(length);
    if (packed == NULL || copy == NULL)
    {
        free(packed);
        free(copy);
        return NULL;
    }

    memcpy(copy, data, length);
    *packed = (Rzx_Packed){ 1, length, copy };
    return packed;
}

static void free_block(Rzx_Block* block)
{
    Rzx_release_packed(block->packed);
    Snapshot_z80_free(block->snapshot);
    free(block->frames);
    free(block->data);
}

static void free_state(Rzx_State* state)
{
    Snapshot_z80_free(state->snapshot);
    Rzx_release_packed(state->packed);
}

void Rzx_release_packed(Rzx_Packed* packed)
{
    if (packed != NULL && --packed->references == 0)
    {
        free(packed->data);
        free(packed);
    }
}

void Rzx_free_blocks(Rzx_Block* blocks, int count)
{
    for (int i = 0; i < count; i++)
    {
        free_block(&blocks[i]);
    }
}

bool Rzx_reserve_frames(Rzx_Block* block, uint32_t count)
{
    Rzx_Frame* frames = array_reserve(block->frames, &block->frame_capacity, (size_t)block->frame_count + count, sizeof(Rzx_Frame));
    if (frames == NULL)
    {
        return false;
    }
    block->frames = frames;
    return true;
}

bool Rzx_reserve_data(Rzx_Block* block, uint32_t length)
{
    uint8_t* data = array_reserve(block->data, &block->data_capacity, (size_t)block->data_length + length, 1);
    if (data == NULL)
    {
        return false;
    }
    block->data = data;
    return true;
}

void Rzx_free(Rzx_Recording* recording)
{
    if (recording == NULL)
    {
        return;
    }

    Rzx_free_blocks(recording->blocks, recording->block_count);

    for (int i = 0; i < recording->state_count; i++)
    {
        free_state(&recording->states[i]);
    }

    free(recording->blocks);
    free(recording->states);
    free(recording);
}

#pragma region Reading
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

    // A 48K snapshot stays in the Inves when it's the current model, but the recording was made on a 48K: the Inves would desync
    if (s->model->id == MODEL_INVES_SPECTRUM_PLUS_ID)
    {
        s->model = Model_get_info(MODEL_ZX_SPECTRUM_48K_ID);
    }

    // A snapshot followed by another one before any input is replaced by it
    Snapshot_z80_free(*snapshot);
    *snapshot = s;
    return RZX_OK;
}

static Rzx_Result read_frames(Rzx_Block* input, size_t length)
{
    // Before asking for memory, as a damaged file can have any count
    if (input->frame_count > length / FRAME_HEADER_SIZE)
    {
        return RZX_ERR_BAD_DATA;
    }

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
        frame->fetch_count = bytes_read16(input->data + offset);
        frame->in_count = bytes_read16(input->data + offset + 2);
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

static Rzx_Result read_input(const uint8_t* block, uint32_t block_length, Rzx_Block* input)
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

    input->data_length = (uint32_t)length;
    input->data_capacity = length;
    input->frame_capacity = input->frame_count;
    return read_frames(input, length);
}

// Joins the last block, a saved state (BLOCK_STATE), to the one before it, which goes on in it
static Rzx_Result join_state_block(Rzx_Recording* recording, const uint8_t* packed, uint32_t packed_length)
{
    Rzx_Block* block = &recording->blocks[recording->block_count - 1];
    Rzx_Block* previous = block - 1;

    // Only in a damaged file: the state would be after the last frame
    if (block->frame_count == 0)
    {
        free_block(block);
        recording->block_count--;
        return RZX_OK;
    }

    if (block->data_length > UINT32_MAX - previous->data_length)
    {
        return RZX_ERR_TOO_BIG;
    }

    if (!Rzx_reserve_frames(previous, block->frame_count) || !Rzx_reserve_data(previous, block->data_length))
    {
        return RZX_ERR_NO_MEMORY;
    }

    // Too many: one of each two is enough
    if (recording->state_count == SAVED_STATES_MAX)
    {
        for (int i = 0; i < recording->state_count; i++)
        {
            if (i % 2 == 0)
            {
                free_state(&recording->states[i]);
            }
            else
            {
                recording->states[i / 2] = recording->states[i];
            }
        }
        recording->state_count /= 2;
    }

    Rzx_State* states = realloc(recording->states, (recording->state_count + 1) * sizeof(Rzx_State));
    if (states == NULL)
    {
        return RZX_ERR_NO_MEMORY;
    }
    recording->states = states;

    uint32_t frame = previous->frame_count;
    for (int i = 0; i < recording->block_count - 2; i++)
    {
        frame += recording->blocks[i].frame_count;
    }
    states[recording->state_count++] = (Rzx_State){ frame, recording->block_count - 2, previous->frame_count, block->tstates, block->snapshot, new_packed(packed, packed_length) };
    block->snapshot = NULL;

    for (uint32_t i = 0; i < block->frame_count; i++)
    {
        Rzx_Frame* added = &previous->frames[previous->frame_count++];
        *added = block->frames[i];
        added->in_offset += previous->data_length;
    }

    if (block->data_length > 0)
    {
        memcpy(previous->data + previous->data_length, block->data, block->data_length);
        previous->data_length += block->data_length;
    }

    free_block(block);
    recording->block_count--;
    return RZX_OK;
}

static Rzx_Result read_creator(const uint8_t* block, uint32_t block_length, Rzx_Recording* recording, Reader* reader)
{
    if (block_length < CREATOR_MIN_SIZE)
    {
        return RZX_ERR_BAD_DATA;
    }
    memcpy(recording->creator, block + CREATOR_NAME_OFFSET, RZX_CREATOR_LENGTH);
    recording->creator[RZX_CREATOR_LENGTH] = '\0';
    recording->creator_major = bytes_read16(block + CREATOR_MAJOR_OFFSET);
    recording->creator_minor = bytes_read16(block + CREATOR_MINOR_OFFSET);

    if (block_length > CREATOR_MIN_SIZE + BLOCK_TYPES_SIGNATURE_LENGTH && strcmp(recording->creator, CREATOR_NAME) == 0 &&
        memcmp(block + CREATOR_MIN_SIZE, BLOCK_TYPES_SIGNATURE, BLOCK_TYPES_SIGNATURE_LENGTH) == 0)
    {
        reader->types = block + CREATOR_MIN_SIZE + BLOCK_TYPES_SIGNATURE_LENGTH;
        reader->type_count = block_length - CREATOR_MIN_SIZE - BLOCK_TYPES_SIGNATURE_LENGTH;
    }

    return RZX_OK;
}

static Rzx_Result add_input_block(const uint8_t* block, uint32_t block_length, Rzx_Recording* recording, Reader* reader)
{
    Rzx_Block* blocks = realloc(recording->blocks, (recording->block_count + 1) * sizeof(Rzx_Block));
    if (blocks == NULL)
    {
        return RZX_ERR_NO_MEMORY;
    }
    recording->blocks = blocks;

    Rzx_Block* input = &blocks[recording->block_count++];
    memset(input, 0, sizeof(Rzx_Block));
    input->snapshot = reader->snapshot;
    reader->snapshot = NULL;

    const Rzx_Result result = read_input(block, block_length, input);

    const uint8_t type = reader->input_count < reader->type_count ? reader->types[reader->input_count] : BLOCK_UNKNOWN;
    reader->input_count++;
    input->type = type == BLOCK_BREAK ? RZX_BOOKMARK_BREAK : type == BLOCK_TAKE_OVER ? RZX_BOOKMARK_TAKE_OVER : RZX_BOOKMARK_MANUAL;
    input->continues = (type == BLOCK_BOOKMARK || type == BLOCK_TAKE_OVER) && recording->block_count > 1;
    if (result == RZX_OK && type == BLOCK_STATE && input->snapshot != NULL && recording->block_count > 1)
    {
        return join_state_block(recording, reader->snapshot_block, bytes_read32(reader->snapshot_block + 1));
    }

    return result;
}

static Rzx_Result parse(const uint8_t* buffer, size_t length, Rzx_Recording* recording)
{
    if (length < RZX_HEADER_SIZE || memcmp(buffer, RZX_SIGNATURE, 4) != 0)
    {
        return RZX_ERR_BAD_HEADER;
    }

    Reader reader = { 0 };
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
                result = read_creator(block, block_length, recording, &reader);
                break;

            case RZX_BLOCK_SNAPSHOT:
                result = read_snapshot(block, block_length, &reader.snapshot);
                reader.snapshot_block = block;
                break;

            case RZX_BLOCK_INPUT:
                result = add_input_block(block, block_length, recording, &reader);
                break;

            // The signature isn't checked: the file plays the same
            case RZX_BLOCK_SECURITY_INFO:
            case RZX_BLOCK_SECURITY_SIGNATURE:
            default:
                break;
        }

        offset += block_length;
    }

    // A snapshot after the last input block (some emulators save one when the recording stops) isn't needed
    Snapshot_z80_free(reader.snapshot);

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
#pragma endregion

#pragma region Writing
typedef struct
{
    uint8_t* data;
    size_t length;
    size_t capacity;
    bool failed;
} Output;

static uint8_t* output_reserve(Output* output, size_t length)
{
    uint8_t* data = output->failed ? NULL : array_reserve(output->data, &output->capacity, output->length + length, 1);
    if (data == NULL)
    {
        output->failed = true;
        return NULL;
    }
    output->data = data;

    uint8_t* p = output->data + output->length;
    output->length += length;
    return p;
}

static void output_bytes(Output* output, const void* bytes, size_t length)
{
    uint8_t* p = output_reserve(output, length);
    if (p != NULL)
    {
        memcpy(p, bytes, length);
    }
}

static void output16(Output* output, uint32_t value)
{
    uint8_t* p = output_reserve(output, 2);
    if (p != NULL)
    {
        bytes_write16(p, value);
    }
}

static void output32(Output* output, uint32_t value)
{
    uint8_t* p = output_reserve(output, 4);
    if (p != NULL)
    {
        bytes_write32(p, value);
    }
}

// A snapshot or input block with its packed data (zlib)
static void output_packed_block(Output* output, uint8_t id, const uint8_t* header, size_t header_length, const uint8_t* data, size_t length)
{
    size_t packed_length = 0;
    void* packed = tdefl_compress_mem_to_heap(data, length, &packed_length, PACK_FLAGS);
    if (packed == NULL)
    {
        output->failed = true;
        return;
    }

    output_bytes(output, &id, 1);
    output32(output, (uint32_t)(RZX_BLOCK_HEADER_SIZE + header_length + packed_length));
    output_bytes(output, header, header_length);
    output_bytes(output, packed, packed_length);
    mz_free(packed);
}

static void output_snapshot(Output* output, const Snapshot_Z80* snapshot)
{
    size_t length = 0;
    uint8_t* z80 = Snapshot_z80_write_to_buffer(snapshot, &length);
    if (z80 == NULL)
    {
        output->failed = true;
        return;
    }

    uint8_t header[SNAPSHOT_DATA_OFFSET - RZX_BLOCK_HEADER_SIZE] = { 0 };
    bytes_write32(header + SNAPSHOT_FLAGS_OFFSET - RZX_BLOCK_HEADER_SIZE, SNAPSHOT_FLAG_COMPRESSED);
    memcpy(header + SNAPSHOT_EXTENSION_OFFSET - RZX_BLOCK_HEADER_SIZE, SNAPSHOT_EXTENSION, sizeof(SNAPSHOT_EXTENSION));
    bytes_write32(header + SNAPSHOT_LENGTH_OFFSET - RZX_BLOCK_HEADER_SIZE, (uint32_t)length);
    output_packed_block(output, RZX_BLOCK_SNAPSHOT, header, sizeof(header), z80, length);
    free(z80);
}

// The frames as the file keeps them: a frame with the same INs as the previous one only has its header. Returns their size before packing them
static size_t output_input(Output* output, const Rzx_SavePart* part)
{
    Output frames = { 0 };
    for (uint32_t i = 0; i < part->frame_count; i++)
    {
        const Rzx_Frame* frame = &part->frames[i];
        const Rzx_Frame* previous = i > 0 ? &part->frames[i - 1] : NULL;
        const bool repeat = previous != NULL && frame->in_count > 0 && frame->in_count == previous->in_count &&
                            memcmp(part->data + frame->in_offset, part->data + previous->in_offset, frame->in_count) == 0;

        output16(&frames, frame->fetch_count);
        output16(&frames, repeat ? FRAME_REPEAT : frame->in_count);
        if (!repeat && frame->in_count > 0)
        {
            output_bytes(&frames, part->data + frame->in_offset, frame->in_count);
        }
    }

    if (frames.failed)
    {
        output->failed = true;
    }
    else
    {
        uint8_t header[INPUT_FRAMES_OFFSET - RZX_BLOCK_HEADER_SIZE] = { 0 };
        bytes_write32(header + INPUT_FRAME_COUNT_OFFSET - RZX_BLOCK_HEADER_SIZE, part->frame_count);
        bytes_write32(header + INPUT_TSTATES_OFFSET - RZX_BLOCK_HEADER_SIZE, part->tstates);
        bytes_write32(header + INPUT_FLAGS_OFFSET - RZX_BLOCK_HEADER_SIZE, INPUT_FLAG_COMPRESSED);
        output_packed_block(output, RZX_BLOCK_INPUT, header, sizeof(header), frames.data, frames.length);
    }

    free(frames.data);
    return frames.length;
}

static void output_creator(Output* output, const Rzx_Save* save)
{
    output_bytes(output, (uint8_t[]){ RZX_BLOCK_CREATOR }, 1);
    output32(output, CREATOR_MIN_SIZE + BLOCK_TYPES_SIGNATURE_LENGTH + (uint32_t)save->part_count);
    char name[RZX_CREATOR_LENGTH] = CREATOR_NAME;
    output_bytes(output, name, RZX_CREATOR_LENGTH);
    output16(output, APP_VERSION_MAJOR);
    output16(output, APP_VERSION_MINOR);
    output_bytes(output, BLOCK_TYPES_SIGNATURE, BLOCK_TYPES_SIGNATURE_LENGTH);
    for (int i = 0; i < save->part_count; i++)
    {
        output_bytes(output, &save->parts[i].type, 1);
    }
}

Rzx_Packed* Rzx_pack_snapshot(const Snapshot_Z80* snapshot)
{
    Output output = { 0 };
    output_snapshot(&output, snapshot);
    Rzx_Packed* packed = output.failed ? NULL : new_packed(output.data, output.length);
    free(output.data);
    return packed;
}

uint8_t* Rzx_save_to_buffer(const Rzx_Save* save, size_t* length, bool* too_big)
{
    Output output = { 0 };
    output_bytes(&output, RZX_SIGNATURE, 4);
    output_bytes(&output, (uint8_t[]){ RZX_VERSION_MAJOR, RZX_VERSION_MINOR }, 2);
    output32(&output, 0);
    output_creator(&output, save);

    *too_big = false;
    for (int i = 0; i < save->part_count; i++)
    {
        if (save->parts[i].snapshot != NULL)
        {
            output_bytes(&output, save->parts[i].snapshot->data, save->parts[i].snapshot->length);
        }
        *too_big |= output_input(&output, &save->parts[i]) > RZX_MAX_INPUT_SIZE;
    }

    *length = output.length;
    *too_big |= output.length > RZX_MAX_FILE_SIZE;
    if (output.failed)
    {
        free(output.data);
        return NULL;
    }

    return output.data;
}
#pragma endregion
