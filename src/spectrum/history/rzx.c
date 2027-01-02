#include "rzx.h"

#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "app_version.h"
#include "file.h"
#include "array.h"
#include "bytes.h"
#include "miniz.h"
#include "z80.h"
#include "ula.h"
#include "models.h"
#include "memory.h"
#include "divmmc.h"
#include "spectrum.h"
#include "str.h"
#include "platform.h"
#include "machine_state.h"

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

// A frame of this many fetches or fewer is an interrupt that came again in the same frame: after an EI it waits for the next instruction,
// as the specification suggests; a longer frame takes it at once (Fuse does the same)
#define RETRIGGER_FETCHES           4
#define RZX_VERSION_MAJOR           0
#define RZX_VERSION_MINOR           13
#define CREATOR_NAME                "BadZX"
#define SNAPSHOT_EXTENSION          "z80"

// The creator block can have data of the program that made the file: what each input block is, in their order
#define BLOCK_TYPES_SIGNATURE       "BZX1"
#define BLOCK_TYPES_SIGNATURE_LENGTH 4
#define BLOCK_START                 'S'
#define BLOCK_BREAK                 'R'
#define BLOCK_BOOKMARK              'B'
#define BLOCK_TAKE_OVER             'F'
#define BLOCK_UNKNOWN               'U' // A bookmark that may not go on from the block before it: from a file without marks
#define BLOCK_STATE                 'T' // It isn't a bookmark, only a state of the block before it
#define NO_GENERATION               (-1)
#define FRAMES_PER_SECOND           50
#define NEAR_STATE_FRAMES           (1 * FRAMES_PER_SECOND)     // Between the states saved less than a minute away from the playback
#define NEAR_STATES_DISTANCE        (60 * FRAMES_PER_SECOND)
#define FAR_STATE_FRAMES            (10 * FRAMES_PER_SECOND)    // And between the others, twice each time there are too many
#define SAVED_STATES_MAX            640                         // About 85 MB
#define RESTORED_FRAMES_MIN         6                           // Run after a state, so that the picture is whole (the ones around a cut can be short)
#define PICTURES_MAX                (5 * 3600)                  // Five hours, about 120 MB
#define PACK_FLAGS                  ((int)TDEFL_WRITE_ZLIB_HEADER | (int)TDEFL_DEFAULT_MAX_PROBES) // zlib, the default level

struct Rzx_Packed
{
    int references; // Only changed on the emulation thread: a save in progress has its own
    size_t length;
    uint8_t* data;
};

// The machine and the playback at the start of a frame, to go back to it
typedef struct
{
    uint32_t frame;                 // Rzx_frames_played
    int block_index;
    uint32_t frame_index;
    int64_t interrupt_distance;     // From ULA_tacts to next_interrupt_tacts
    bool interrupt_after_instruction;
    bool jumped;                    // Saved after a jump: without it, going back a little would run all that was jumped over
    Machine_State* machine;         // NULL if it comes from the file and hasn't been played: the snapshot then, without MEMPTR, the flash...
    Snapshot_Z80* snapshot;
    uint32_t tstates;
    Rzx_Packed* packed;             // To write it, or NULL
} SavedState;

// What was after the point where a recording went on, to bring it back
typedef struct
{
    int block_index;            // The block with that point
    uint32_t frame_index;       // Its last frame before that point
    Rzx_Frame frame;            // As it was, whole
    uint32_t frame_count;       // Of the block
    Rzx_Block* blocks;          // The ones after it
    int block_count;
    SavedState* states;
    int state_count;
    uint8_t** pictures;
    uint32_t picture_start;
    uint32_t picture_count;
} Tail;

// What has been read of a file, before the blocks that need it
typedef struct
{
    Snapshot_Z80* snapshot;         // For the next input block
    const uint8_t* snapshot_block;
    const uint8_t* types;           // Of the input blocks, in the files of BadZX
    size_t type_count;
    size_t input_count;
} Reader;

Rzx_Info Rzx_info;

bool Rzx_playing = false;
uint32_t Rzx_frame_fetches;
bool Rzx_interrupt_after_instruction = false;
uint32_t Rzx_frames_played;
uint32_t Rzx_frames_total;
Rzx_PlaybackEnd Rzx_playback_end = RZX_PLAYBACK_NONE;
bool Rzx_playback_stays_open = false;
bool Rzx_playback_at_end = false;
uint32_t Rzx_desync_ins_read;
uint32_t Rzx_desync_ins_recorded;

int Rzx_pictures_version = 0;

bool Rzx_recording = false;
bool Rzx_record_block_pending = false;
bool Rzx_record_bookmark_pending = false;
bool Rzx_take_over_pending = false;
uint32_t Rzx_frames_recorded;
Rzx_Result Rzx_record_stop_reason = RZX_OK;
Rzx_Result Rzx_record_write_result = RZX_OK;
bool Rzx_record_unsaved = false;

bool Rzx_reviewing = false;
bool Rzx_review_modified = false;
bool Rzx_record_ended = false;

bool Rzx_cut_undone = false;
uint32_t Rzx_cut_frame;

static Rzx_Recording* current;  // The one that plays or is being recorded
static Rzx_Recording* unsaved;  // The last one recorded, if it could not be written
static int next_bookmark_id;

// Where the playback is in it. The recording always goes on at its end, and they are the ones of its last saved state
static int block_index;
static uint32_t frame_index;
static uint32_t in_index;
static int64_t next_interrupt_tacts; // ULA_tacts of the interrupt that the ULA would give next

static SavedState saved_states[SAVED_STATES_MAX + 1]; // In the order of their frames
static int saved_state_count = 0;
static uint32_t far_state_frames = FAR_STATE_FRAMES;

static Tail cut;
static bool has_cut = false;

static uint8_t* pictures[PICTURES_MAX]; // Of each second, of the one that plays or is being recorded

static char* record_file_name;          // Of the recording in progress, or of the one that is being reviewed
static bool record_file_written = false;
static char* take_over_file_name;       // The record_file_name of the recording that takes over the playback. NULL: the same
static int record_signal_frame;         // ULA_current_frame of the last interrupt signal that ended a frame
static uint32_t record_frame_offset;    // Where the INs of the current frame start in the block's data

static Rzx_Packed* pack_snapshot(const Snapshot_Z80* snapshot);
static Rzx_Result close_recording(bool write);

static void release_packed(Rzx_Packed* packed)
{
    if (packed != NULL && --packed->references == 0)
    {
        free(packed->data);
        free(packed);
    }
}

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
    release_packed(block->packed);
    Snapshot_z80_free(block->snapshot);
    free(block->frames);
    free(block->data);
}

static void free_blocks(Rzx_Block* blocks, int count)
{
    for (int i = 0; i < count; i++)
    {
        free_block(&blocks[i]);
    }
}

// Make room for more frames and INs in a block. They return false without memory
static bool reserve_frames(Rzx_Block* block, uint32_t count)
{
    Rzx_Frame* frames = array_reserve(block->frames, &block->frame_capacity, (size_t)block->frame_count + count, sizeof(Rzx_Frame));
    if (frames == NULL)
    {
        return false;
    }
    block->frames = frames;
    return true;
}

static bool reserve_data(Rzx_Block* block, uint32_t length)
{
    uint8_t* data = array_reserve(block->data, &block->data_capacity, (size_t)block->data_length + length, 1);
    if (data == NULL)
    {
        return false;
    }
    block->data = data;
    return true;
}

static void add_info_model(const Model_Info* model)
{
    for (int i = 0; i < Rzx_info.model_count; i++)
    {
        if (Rzx_info.models[i] == model)
        {
            return;
        }
    }

    if (Rzx_info.model_count < MODEL_COUNT)
    {
        Rzx_info.models[Rzx_info.model_count++] = model;
    }
}

// The T-state of the frame, counted from the interrupt
static uint32_t current_tstate(void)
{
    return (uint32_t)((ULA_current_tact - Model_current->interrupt_tact + Model_current->tacts_per_frame) % Model_current->tacts_per_frame);
}

static void set_tstate(uint32_t tstate)
{
    ULA_set_current_tact((int)((tstate + (uint32_t)Model_current->interrupt_tact) % (uint32_t)Model_current->tacts_per_frame));
}

// The CPU as Snapshot_z80_apply leaves it: a .z80 doesn't keep MEMPTR and Q, and its loader halts the CPU at a HALT
static void set_cpu_state(const Snapshot_Z80* snapshot)
{
    Z80_registers = snapshot->registers;
    Z80_set_halted(Memory_read(Z80_registers.pc.w) == Z80_OPCODE_HALT);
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

static void free_state(Rzx_State* state)
{
    Snapshot_z80_free(state->snapshot);
    release_packed(state->packed);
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

    if (!reserve_frames(previous, block->frame_count) || !reserve_data(previous, block->data_length))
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

#pragma region Pictures
// Frees the pictures from that second on
static void truncate_pictures(uint32_t second)
{
    for (uint32_t i = second; i < PICTURES_MAX; i++)
    {
        free(pictures[i]);
        pictures[i] = NULL;
    }

    Rzx_pictures_version++;
}

// At the start of each frame
static void save_picture(uint32_t frame)
{
    const uint32_t second = frame / RZX_PICTURE_FRAMES;
    if (frame % RZX_PICTURE_FRAMES != 0 || second >= PICTURES_MAX || pictures[second] != NULL)
    {
        return;
    }

    pictures[second] = malloc(RZX_PICTURE_SIZE);
    if (pictures[second] != NULL)
    {
        memcpy(pictures[second], Memory_screen, RZX_PICTURE_SIZE);
    }
}

const uint8_t* Rzx_get_picture(uint32_t second)
{
    return second < PICTURES_MAX ? pictures[second] : NULL;
}
#pragma endregion

#pragma region Bookmarks
// The blocks without a snapshot aren't bookmarks. Returns the count of blocks at the end.
static int find_bookmark_block(int index)
{
    int block = 0;
    while (block < current->block_count && (current->blocks[block].snapshot == NULL || index-- > 0))
    {
        block++;
    }

    return block;
}

int Rzx_bookmark_count(void)
{
    int count = 0;
    for (int i = 0; current != NULL && i < current->block_count; i++)
    {
        count += current->blocks[i].snapshot != NULL;
    }

    return count;
}

Rzx_Bookmark Rzx_get_bookmark(int index)
{
    const Rzx_Block* block = &current->blocks[find_bookmark_block(index)];
    return (Rzx_Bookmark){ block->id, block->type, block->start_frame };
}
#pragma endregion

#pragma region Playback
static void update_info(uint32_t frame_count)
{
    Rzx_info = (Rzx_Info){ .creator_major = current->creator_major, .creator_minor = current->creator_minor, .block_count = current->block_count, .frame_count = frame_count };

    // Any program can have written the name: without control characters, nor the spaces that some fill it with
    int length = 0;
    for (int i = 0; i < RZX_CREATOR_LENGTH && current->creator[i] != '\0'; i++)
    {
        Rzx_info.creator[i] = (uint8_t)current->creator[i] < ' ' ? ' ' : current->creator[i];
        length = Rzx_info.creator[i] != ' ' ? i + 1 : length;
    }
    Rzx_info.creator[length] = '\0';

    for (int i = 0; i < current->block_count; i++)
    {
        add_info_model(current->blocks[i].model);
    }
}

// The interrupt after the current T-state, at the interrupt_tact of this frame or the next
static void set_next_interrupt(void)
{
    const int64_t frame_start = ULA_tacts - ULA_current_tact;
    next_interrupt_tacts = frame_start + Model_current->interrupt_tact;
    if (ULA_current_tact >= Model_current->interrupt_tact)
    {
        next_interrupt_tacts += Model_current->tacts_per_frame;
    }
}

static const Rzx_Frame* current_frame(void)
{
    return &current->blocks[block_index].frames[frame_index];
}

static void start_frame(void)
{
    Rzx_frame_fetches = current_frame()->fetch_count;
    Z80_fetch_count = 0;
    in_index = 0;
}

// Whether the machine is already in the state of the block, as at the bookmarks of a recording. MEMPTR and Q aren't compared: the
// snapshot doesn't have them. Bit 7 of R is in r7; the one of r is only the carry of the count.
static bool is_block_state(const Rzx_Block* block)
{
    const Snapshot_Z80* snapshot = block->snapshot;
    if (snapshot->model != Model_current || Memory_beta_disk_rom_enabled || Z80_has_pending_state() || current_tstate() != block->tstates)
    {
        return false;
    }

    Snapshot_Z80* state = Snapshot_z80_capture();
    if (state == NULL)
    {
        return false;
    }

    const Z80_Registers* a = &state->registers;
    const Z80_Registers* b = &snapshot->registers;
    const bool same = a->af.w == b->af.w && a->bc.w == b->bc.w && a->de.w == b->de.w && a->hl.w == b->hl.w &&
                      a->af_.w == b->af_.w && a->bc_.w == b->bc_.w && a->de_.w == b->de_.w && a->hl_.w == b->hl_.w &&
                      a->ix.w == b->ix.w && a->iy.w == b->iy.w && a->sp.w == b->sp.w && a->pc.w == b->pc.w &&
                      a->i == b->i && ((a->r ^ b->r) & 0x7f) == 0 && a->r7 == b->r7 && a->iff1 == b->iff1 && a->iff2 == b->iff2 && a->im == b->im &&
                      state->border == snapshot->border &&
                      state->port_7ffd_value == snapshot->port_7ffd_value && state->port_1ffd_value == snapshot->port_1ffd_value &&
                      (!Model_current->ay_3_8912 || (state->ay_selected_register == snapshot->ay_selected_register &&
                          memcmp(state->ay_registers_values, snapshot->ay_registers_values, sizeof(state->ay_registers_values)) == 0)) &&
                      memcmp(state->ram, snapshot->ram, (size_t)snapshot->model->ram_pages_count * SNAPSHOT_BANK_SIZE) == 0;

    Snapshot_z80_free(state);
    return same;
}

// Applies the snapshot of the block (if any) and sets the T-state it starts at
static void start_block(void)
{
    const Rzx_Block* block = &current->blocks[block_index];
    if (block->snapshot != NULL)
    {
        // Applying a snapshot cuts the picture and the sound of the frame, so nothing is applied if the block goes on from the current
        // state (which also has the MEMPTR and Q of the recording)
        if (block_index > 0 && is_block_state(block))
        {
            block->snapshot->registers = Z80_registers; // To jump back to it, or record from it, with the same MEMPTR and Q
            set_next_interrupt();
            frame_index = 0;
            return;
        }

        Snapshot_z80_apply(block->snapshot);
    }

    set_tstate(block->tstates);
    set_next_interrupt();
    frame_index = 0;
}

static void free_saved_state(SavedState* state)
{
    Machine_state_free(state->machine);
    Snapshot_z80_free(state->snapshot);
    release_packed(state->packed);
}

static void free_saved_states(SavedState* states, int count)
{
    for (int i = 0; i < count; i++)
    {
        free_saved_state(&states[i]);
    }
}

static void clear_saved_states(void)
{
    free_saved_states(saved_states, saved_state_count);
    saved_state_count = 0;
    far_state_frames = FAR_STATE_FRAMES;
}

// The last saved state that isn't after the frame, or -1
static int find_saved_state(uint32_t frame)
{
    int first = 0;
    int end = saved_state_count;
    while (first < end)
    {
        const int middle = (first + end) / 2;
        if (saved_states[middle].frame > frame)
        {
            end = middle;
        }
        else
        {
            first = middle + 1;
        }
    }

    return first - 1;
}

// Frees the states after the frame
static void truncate_saved_states(uint32_t frame)
{
    while (saved_state_count > 0 && saved_states[saved_state_count - 1].frame > frame)
    {
        free_saved_state(&saved_states[--saved_state_count]);
    }
}

static bool is_far_state(const SavedState* state)
{
    return state->frame % far_state_frames == 0 || (state->jumped && far_state_frames == FAR_STATE_FRAMES);
}

// Leaves all the states around the playback, and some of the others
static void prune_saved_states(void)
{
    int count = 0;
    for (int i = 0; i < saved_state_count; i++)
    {
        const uint32_t frame = saved_states[i].frame;
        const uint32_t distance = frame > Rzx_frames_played ? frame - Rzx_frames_played : Rzx_frames_played - frame;
        if (is_far_state(&saved_states[i]) || distance <= NEAR_STATES_DISTANCE)
        {
            saved_states[count++] = saved_states[i];
        }
        else
        {
            free_saved_state(&saved_states[i]);
        }
    }

    saved_state_count = count;
}

// At the start of each frame. Without memory there is one state less
static void save_state(bool jumped)
{
    if (Rzx_frames_played % NEAR_STATE_FRAMES != 0 && !jumped)
    {
        return;
    }

    const int previous = find_saved_state(Rzx_frames_played);
    const bool exists = previous >= 0 && saved_states[previous].frame == Rzx_frames_played;
    if (exists && saved_states[previous].machine != NULL)
    {
        return;
    }

    Machine_State* machine = Machine_state_capture();
    if (machine == NULL)
    {
        return;
    }

    const SavedState state = { Rzx_frames_played, block_index, frame_index, next_interrupt_tacts - ULA_tacts, Rzx_interrupt_after_instruction, jumped, machine, NULL, current_tstate(), exists ? saved_states[previous].packed : NULL };
    if (exists)
    {
        // The one of the file, now exact
        Snapshot_z80_free(saved_states[previous].snapshot);
        saved_states[previous] = state;
        return;
    }

    memmove(&saved_states[previous + 2], &saved_states[previous + 1], (saved_state_count - previous - 1) * sizeof(SavedState));
    saved_states[previous + 1] = state;
    saved_state_count++;

    prune_saved_states();
    while (saved_state_count > SAVED_STATES_MAX)
    {
        far_state_frames *= 2;
        prune_saved_states();
    }
}

// Skips the blocks without frames. Returns false at the end of the recording.
static bool find_frame(void)
{
    while (frame_index >= current->blocks[block_index].frame_count)
    {
        if (++block_index >= current->block_count)
        {
            return false;
        }
        start_block();
    }

    return true;
}

// The states of the file, with the pictures of their screens
static void add_file_states(void)
{
    for (int i = 0; i < current->state_count; i++)
    {
        const Rzx_State* state = &current->states[i];
        const uint32_t second = state->frame / RZX_PICTURE_FRAMES;
        if (state->frame % RZX_PICTURE_FRAMES == 0 && second < PICTURES_MAX && pictures[second] == NULL)
        {
            pictures[second] = malloc(RZX_PICTURE_SIZE);
            if (pictures[second] != NULL)
            {
                memcpy(pictures[second], Snapshot_get_screen(state->snapshot), RZX_PICTURE_SIZE);
            }
        }

        saved_states[saved_state_count++] = (SavedState){ .frame = state->frame, .block_index = state->block_index, .frame_index = state->frame_index, .snapshot = state->snapshot,
            .tstates = state->tstates, .packed = state->packed };
    }

    // They aren't of the recording any more
    free(current->states);
    current->states = NULL;
    current->state_count = 0;
}

// What the file doesn't tell about its blocks
static void complete_blocks(void)
{
    const Model_Info* model = Model_current;
    uint32_t frame = 0;
    for (int i = 0; i < current->block_count; i++)
    {
        Rzx_Block* block = &current->blocks[i];
        if (block->snapshot != NULL)
        {
            model = block->snapshot->model;
        }

        block->id = next_bookmark_id++;
        block->type = i == 0 ? RZX_BOOKMARK_START : block->type;
        block->start_frame = frame;
        block->model = model; // Without a snapshot it goes on in the machine of the one before
        frame += block->frame_count;
    }
    Rzx_frames_total = frame;
}

// Starts the block of block_index. Returns false if there are no frames from there: the playback has ended
static bool start_playback_at_block(void)
{
    Rzx_interrupt_after_instruction = false;
    Rzx_playback_at_end = false;

    start_block();
    if (!find_frame())
    {
        Rzx_playback_stop(RZX_PLAYBACK_FINISHED);
        return false;
    }

    start_frame();
    return true;
}

// The recording stays open
static void end_playback(Rzx_PlaybackEnd end)
{
    Rzx_cancel_take_over();
    Rzx_playing = false;
    Rzx_reviewing = false;
    Rzx_playback_at_end = false;
    Rzx_interrupt_after_instruction = false;
    Rzx_playback_end = end;
}

static void desync(uint32_t ins_read)
{
    Rzx_desync_ins_read = ins_read;
    Rzx_desync_ins_recorded = current_frame()->in_count;
    Rzx_playback_stop(RZX_PLAYBACK_DESYNC);
}

static void take_interrupt(void)
{
    set_next_interrupt();

    if (Z80_is_interrupt_delayed_by_ei() && Rzx_frame_fetches <= RETRIGGER_FETCHES)
    {
        Rzx_interrupt_after_instruction = true;
    }
    else
    {
        Z80_request_interrupt_after_ei();
    }
}

static void end_playback_frame(void)
{
    if (in_index != current_frame()->in_count)
    {
        desync(in_index);
        return;
    }

    if (Rzx_playback_stays_open && Rzx_frames_played + 1 >= Rzx_frames_total)
    {
        Rzx_cancel_take_over();
        Rzx_playback_at_end = true;
        return;
    }

    Rzx_frames_played++;
    frame_index++;

    // A new block starts with its own snapshot and T-state. Its first interrupt comes at once if it starts in the interrupt signal (the
    // snapshots that other emulators insert at the end of a frame); BadZX starts its blocks outside it, where there's none.
    const int previous_block = block_index;
    if (!find_frame())
    {
        Rzx_playback_stop(RZX_PLAYBACK_FINISHED);
        return;
    }

    start_frame();

    if (block_index != previous_block && Spectrum_interrupt_signal_tacts_left() == 0)
    {
        return;
    }

    // The recording ends the frame by its count of fetches. If that comes before the ULA reaches the interrupt, the clock runs without
    // the CPU up to it; if it comes later, the interrupt is late.
    if (block_index == previous_block)
    {
        const int64_t wait = next_interrupt_tacts - ULA_tacts;
        if (wait > 0)
        {
            ULA_advance_tacts((int)wait);
        }
    }

    take_interrupt();
}

// Goes on playing from the start of a block, with its snapshot. Without frames from there, the playback ends
static void jump_to_block(int number)
{
    block_index = number;
    Rzx_frames_played = current->blocks[block_index].start_frame;
    if (!start_playback_at_block())
    {
        return;
    }

    // As when the playback reaches the block: only the first one doesn't take an interrupt when it starts in the signal
    if (block_index > 0 && Spectrum_interrupt_signal_tacts_left() > 0)
    {
        take_interrupt();
    }

    save_state(true);
    save_picture(Rzx_frames_played);
}

// The last block with frames and a snapshot that doesn't start after the frame, or -1
static int find_snapshot_block(uint32_t frame)
{
    int number = current->block_count - 1;
    while (number >= 0 && (current->blocks[number].start_frame > frame || current->blocks[number].snapshot == NULL || current->blocks[number].frame_count == 0))
    {
        number--;
    }

    return number;
}

// The frame from where a seek would run: the one of the saved state (or -1), or the current one if it's closer
static uint32_t get_seek_start(int state_index, bool ahead)
{
    const uint32_t start = state_index >= 0 ? saved_states[state_index].frame : 0;
    return ahead ? max(start, Rzx_frames_played) : start;
}

void Rzx_playback_start(Rzx_Recording* recording)
{
    Rzx_playback_stop(RZX_PLAYBACK_STOPPED);
    Rzx_record_stop();

    current = recording;
    block_index = 0;
    Rzx_frames_played = 0;
    complete_blocks();
    update_info(Rzx_frames_total);
    Rzx_playback_end = RZX_PLAYBACK_NONE;

    if (!start_playback_at_block())
    {
        return;
    }

    Rzx_playing = true;
    add_file_states();
    save_state(false);
    save_picture(0);
}

void Rzx_cancel_take_over(void)
{
    free(take_over_file_name);
    take_over_file_name = NULL;
    Rzx_take_over_pending = false;
}

void Rzx_playback_stop(Rzx_PlaybackEnd end)
{
    if (current == NULL || Rzx_recording)
    {
        return;
    }

    const bool write = Rzx_reviewing && Rzx_review_modified;
    end_playback(end);

    const Rzx_Result result = close_recording(write);
    if (write)
    {
        Rzx_record_stop_reason = RZX_OK;
        Rzx_record_write_result = result;
        Rzx_record_ended = true;
    }
}

bool Rzx_playback_in(uint8_t* value)
{
    const Rzx_Frame* frame = current_frame();
    if (in_index >= frame->in_count)
    {
        desync(in_index + 1);
        return false;
    }

    *value = current->blocks[block_index].data[frame->in_offset + in_index++];
    return true;
}

void Rzx_playback_frame_end(void)
{
    end_playback_frame();

    if (Rzx_playing && !Rzx_playback_at_end)
    {
        save_state(false);
        save_picture(Rzx_frames_played);
    }
}

bool Rzx_playback_restore(uint32_t frame)
{
    const uint32_t last_start = frame > RESTORED_FRAMES_MIN ? frame - RESTORED_FRAMES_MIN : 0;
    const uint32_t far_frames = far_state_frames + RESTORED_FRAMES_MIN;
    const bool ahead = Rzx_frames_played <= frame && !Rzx_playback_at_end;
    int index = find_saved_state(last_start);

    // The recordings of other emulators and the old ones have no states. Without one close, the snapshot of a block can be closer, or a
    // state too close to have the whole picture. Better than running minutes
    if (frame - get_seek_start(index, ahead) > far_frames)
    {
        index = find_saved_state(frame);

        int number = find_snapshot_block(last_start);
        if (number < 0 || frame - current->blocks[number].start_frame > far_frames)
        {
            number = find_snapshot_block(frame);
        }

        if (number >= 0 && current->blocks[number].start_frame > get_seek_start(index, ahead))
        {
            jump_to_block(number);
            return true;
        }
    }

    if (index < 0 || (ahead && saved_states[index].frame <= Rzx_frames_played))
    {
        return ahead;
    }

    // The states of the file aren't exact: it doesn't jump to one if it's as fast to run what is left
    const SavedState* state = &saved_states[index];
    if (ahead && state->machine == NULL && frame - Rzx_frames_played <= FAR_STATE_FRAMES)
    {
        return true;
    }

    Rzx_playback_at_end = false;
    if (state->machine != NULL)
    {
        Machine_state_apply(state->machine);
        next_interrupt_tacts = ULA_tacts + state->interrupt_distance;
    }
    else
    {
        // Its interrupt is already taken
        Snapshot_z80_apply(state->snapshot);
        set_tstate(state->tstates);
        set_next_interrupt();
    }
    block_index = state->block_index;
    frame_index = state->frame_index;
    Rzx_frames_played = state->frame;
    Rzx_interrupt_after_instruction = state->interrupt_after_instruction;
    start_frame();
    return true;
}

bool Rzx_is_second_ready(uint32_t second)
{
    const uint32_t frame = second * RZX_PICTURE_FRAMES;
    const int index = find_saved_state(frame);
    return Rzx_get_picture(second) != NULL || (index >= 0 && frame - saved_states[index].frame < FAR_STATE_FRAMES);
}

void Rzx_playback_jump(int index)
{
    if (!Rzx_playing || index < 0 || index >= Rzx_bookmark_count())
    {
        return;
    }

    jump_to_block(find_bookmark_block(index));
}
#pragma endregion

#pragma region Cut
static void free_tail(Tail* tail)
{
    free_blocks(tail->blocks, tail->block_count);

    free_saved_states(tail->states, tail->state_count);

    for (uint32_t i = 0; i < tail->picture_count; i++)
    {
        free(tail->pictures[i]);
    }

    free(tail->blocks);
    free(tail->states);
    free(tail->pictures);
    *tail = (Tail){ 0 };
}

static void free_cut(void)
{
    free_tail(&cut);
    has_cut = false;
    Rzx_cut_undone = false;
}

// Moves what is after a frame of a block out of the recording. Returns false without memory, and nothing changes
static bool take_tail(Tail* tail, int number, uint32_t last_frame_index)
{
    Rzx_Block* block = &current->blocks[number];
    const uint32_t frame = block->start_frame + last_frame_index;
    const int first_state = find_saved_state(frame) + 1;
    const uint32_t picture_start = min(frame / RZX_PICTURE_FRAMES + 1, PICTURES_MAX);
    uint32_t picture_end = PICTURES_MAX;
    while (picture_end > picture_start && pictures[picture_end - 1] == NULL)
    {
        picture_end--;
    }

    *tail = (Tail){ .block_index = number, .frame_index = last_frame_index, .frame = block->frames[last_frame_index],
        .frame_count = block->frame_count, .picture_start = picture_start };

    // One more, as they can be empty
    tail->blocks = malloc((current->block_count - number) * sizeof(Rzx_Block));
    tail->states = malloc((saved_state_count - first_state + 1) * sizeof(SavedState));
    tail->pictures = malloc((picture_end - picture_start + 1) * sizeof(uint8_t*));
    if (tail->blocks == NULL || tail->states == NULL || tail->pictures == NULL)
    {
        free_tail(tail);
        return false;
    }

    tail->block_count = current->block_count - number - 1;
    memcpy(tail->blocks, block + 1, tail->block_count * sizeof(Rzx_Block));
    current->block_count = number + 1;
    block->frame_count = last_frame_index + 1;

    // The far ones are enough to come back
    for (int i = first_state; i < saved_state_count; i++)
    {
        if (is_far_state(&saved_states[i]))
        {
            tail->states[tail->state_count++] = saved_states[i];
        }
        else
        {
            free_saved_state(&saved_states[i]);
        }
    }
    saved_state_count = first_state;

    tail->picture_count = picture_end - picture_start;
    memcpy(tail->pictures, &pictures[picture_start], tail->picture_count * sizeof(uint8_t*));
    memset(&pictures[picture_start], 0, tail->picture_count * sizeof(uint8_t*));
    Rzx_pictures_version++;
    return true;
}

// The opposite of take_tail, at the end of the recording, which has room for its blocks
static void put_tail(Tail* tail)
{
    const int number = current->block_count - 1;
    Rzx_Block* block = &current->blocks[number];
    block->frames[tail->frame_index] = tail->frame;
    block->frame_count = tail->frame_count;

    memcpy(block + 1, tail->blocks, tail->block_count * sizeof(Rzx_Block));
    current->block_count += tail->block_count;
    for (int i = number + 1; i < current->block_count; i++)
    {
        current->blocks[i].start_frame = current->blocks[i - 1].start_frame + current->blocks[i - 1].frame_count;
    }

    for (int i = 0; i < tail->state_count && saved_state_count < SAVED_STATES_MAX; i++)
    {
        saved_states[saved_state_count++] = tail->states[i];
        tail->states[i] = (SavedState){ 0 }; // What has been moved isn't freed
    }

    memcpy(&pictures[tail->picture_start], tail->pictures, tail->picture_count * sizeof(uint8_t*));
    Rzx_pictures_version++;

    tail->block_count = 0;
    tail->picture_count = 0;
    free_tail(tail);
}

bool Rzx_can_undo_cut(void)
{
    return has_cut && !Rzx_take_over_pending;
}
#pragma endregion

#pragma region Recording
static Rzx_Block* current_record_block(void)
{
    return &current->blocks[current->block_count - 1];
}

// Frees the blocks after the first count ones
static void truncate_blocks(int count)
{
    free_blocks(&current->blocks[count], current->block_count - count);
    current->block_count = count;
}

static void stop_recording_by_core(Rzx_Result reason)
{
    Rzx_record_stop();
    Rzx_record_stop_reason = reason;
}

// Ends the current frame with the fetches and INs since the last one
static bool end_record_frame(void)
{
    Rzx_Block* block = current_record_block();
    if (!reserve_frames(block, 1))
    {
        return false;
    }

    // A frame never lasts more than one of the ULA, so both counts fit in 16 bits
    Rzx_Frame* frame = &block->frames[block->frame_count++];
    frame->fetch_count = (uint16_t)Z80_fetch_count;
    frame->in_count = (uint16_t)(block->data_length - record_frame_offset);
    frame->in_offset = record_frame_offset;

    record_frame_offset = block->data_length;
    Z80_fetch_count = 0;
    Rzx_frames_recorded++;
    Rzx_info.frame_count = Rzx_frames_recorded;
    return true;
}

// The recording goes on from the start of its last block, outside the interrupt signal: after the one of this frame, or before it
static void start_record_block(void)
{
    record_frame_offset = 0;
    Z80_fetch_count = 0;
    record_signal_frame = ULA_current_tact >= Model_current->interrupt_tact ? ULA_current_frame : ULA_current_frame - 1;
    Rzx_record_block_pending = false;
    Rzx_record_bookmark_pending = false;
}

// The current state as the file will keep it. Returns NULL and why if it can't
static Snapshot_Z80* capture_file_snapshot(Rzx_Result* result)
{
    Snapshot_Z80* captured = Snapshot_z80_capture();
    size_t length = 0;
    uint8_t* z80 = captured != NULL ? Snapshot_z80_write_to_buffer(captured, &length) : NULL;
    Snapshot_z80_free(captured);
    if (z80 == NULL)
    {
        *result = RZX_ERR_NO_MEMORY;
        return NULL;
    }

    Snapshot_Z80Result snapshot_result;
    Snapshot_Z80* snapshot = Snapshot_read_from_buffer(z80, length, SNAPSHOT_EXTENSION, &snapshot_result);
    free(z80);
    *result = snapshot != NULL ? RZX_OK : snapshot_result == SNAPSHOT_Z80_ERR_NO_MEMORY ? RZX_ERR_NO_MEMORY : RZX_ERR_SNAPSHOT;
    return snapshot;
}

// At the start of a frame of the recording, as the playback will have it
static void save_record_state(bool jumped)
{
    block_index = current->block_count - 1;
    frame_index = current_record_block()->frame_count;
    Rzx_frames_played = Rzx_frames_recorded;
    save_state(jumped);
}

// Starts a block with a snapshot of the current state. A bookmark doesn't change the machine: the playback goes on through it.
static Rzx_Result begin_record_block(Rzx_BookmarkType type)
{
    Rzx_Result result;
    Snapshot_Z80* snapshot = capture_file_snapshot(&result);
    if (snapshot == NULL)
    {
        return result;
    }

    Rzx_Block* blocks = realloc(current->blocks, (current->block_count + 1) * sizeof(Rzx_Block));
    if (blocks == NULL)
    {
        Snapshot_z80_free(snapshot);
        return RZX_ERR_NO_MEMORY;
    }

    if (type == RZX_BOOKMARK_START || type == RZX_BOOKMARK_BREAK)
    {
        // The machine goes on from the state that the playback starts from
        set_cpu_state(snapshot);
    }
    snapshot->registers = Z80_registers; // With MEMPTR and Q, which the file doesn't keep

    current->blocks = blocks;
    Rzx_Block* block = &blocks[current->block_count++];
    memset(block, 0, sizeof(Rzx_Block));
    block->id = next_bookmark_id++;
    block->type = type;
    block->continues = type == RZX_BOOKMARK_MANUAL || type == RZX_BOOKMARK_TAKE_OVER;
    block->start_frame = Rzx_frames_recorded;
    block->model = Model_current;
    block->snapshot = snapshot;
    block->tstates = current_tstate();

    if (type == RZX_BOOKMARK_START || type == RZX_BOOKMARK_BREAK)
    {
        set_next_interrupt();
        save_record_state(true);
    }

    Rzx_info.block_count = current->block_count;
    add_info_model(Model_current);

    start_record_block();
    save_picture(Rzx_frames_recorded);
    return RZX_OK;
}

static void set_creator(void)
{
    strcpy(current->creator, CREATOR_NAME);
    current->creator_major = APP_VERSION_MAJOR;
    current->creator_minor = APP_VERSION_MINOR;
}

// Whether a .z80 has all of it, as the file needs
static bool is_storable(const SavedState* state)
{
    if (state->frame_index == 0 || state->frame % far_state_frames != 0)
    {
        return false; // The block has its own snapshot, or it's only here for a while
    }

    if (state->machine == NULL)
    {
        return true;
    }

    const Machine_State* machine = state->machine;
    return !machine->snapshot->trdos_paged && !machine->z80.interrupt_just_enabled && !machine->z80.retry_opcode && !machine->ay.second_chip_used &&
           !state->interrupt_after_instruction && !machine->ula.plus_mode;
}

static bool pack_state(SavedState* state)
{
    if (state->packed == NULL && is_storable(state))
    {
        state->packed = pack_snapshot(state->machine != NULL ? state->machine->snapshot : state->snapshot);
        return true;
    }

    return false;
}

// It takes a few milliseconds, so one per frame at most
static void pack_next_state(void)
{
    for (int i = saved_state_count - 1; i >= 0; i--)
    {
        if (pack_state(&saved_states[i]))
        {
            return;
        }
    }
}

// Leaves the playback at the end of the recording, to go to any frame from there
static void set_playback_at_end(void)
{
    block_index = current->block_count - 1;
    frame_index = current->blocks[block_index].frame_count - 1;
    Rzx_frames_total = current->blocks[block_index].start_frame + current->blocks[block_index].frame_count;
    Rzx_frames_played = Rzx_frames_total - 1;
    Rzx_frames_recorded = Rzx_frames_total;
    Rzx_playback_at_end = true;
    Rzx_interrupt_after_instruction = false;
    update_info(Rzx_frames_total);
}

bool Rzx_can_record_model(const Model_Info* model)
{
    return !Model_is_custom(model) && model->id != MODEL_INVES_SPECTRUM_PLUS_ID && !DivMMC_is_for_model(model);
}

Rzx_Result Rzx_record_start(const char* file_name)
{
    if (!Rzx_can_record_model(Model_current))
    {
        return RZX_ERR_UNSUPPORTED_MODEL;
    }

    if (Rzx_playing)
    {
        char* name = file_name != NULL ? string_copy(file_name) : NULL;
        if (file_name != NULL && name == NULL)
        {
            return RZX_ERR_NO_MEMORY;
        }

        free(take_over_file_name);
        take_over_file_name = name;
        Rzx_take_over_pending = true;
        return RZX_OK;
    }

    Rzx_record_stop();

    current = calloc(1, sizeof(Rzx_Recording));
    record_file_name = string_copy(file_name);
    if (current == NULL || record_file_name == NULL)
    {
        Rzx_free(current);
        current = NULL;
        free(record_file_name);
        record_file_name = NULL;
        return RZX_ERR_NO_MEMORY;
    }

    Rzx_record_discard();

    record_file_written = false;
    Rzx_recording = true;
    Rzx_record_block_pending = true;
    Rzx_record_bookmark_pending = false;
    Rzx_frames_recorded = 0;
    set_creator();
    update_info(0);
    Rzx_record_stop_reason = RZX_OK;
    return RZX_OK;
}

bool Rzx_take_over(void)
{
    // Not with an interrupt still to be taken: the recording would not have it
    if (Z80_has_pending_state() || Rzx_interrupt_after_instruction || Memory_beta_disk_rom_enabled || ULA_tacts >= next_interrupt_tacts)
    {
        return false;
    }

    // What is after this point is kept until the next time, but at the end, where there's nothing: then the one before can still be undone
    if (block_index < current->block_count - 1 || frame_index + RZX_END_FRAMES < current->blocks[block_index].frame_count)
    {
        free_cut();
        has_cut = take_tail(&cut, block_index, frame_index);
    }

    // What was played, with the current frame cut here
    truncate_blocks(block_index + 1);
    truncate_pictures(Rzx_frames_played / RZX_PICTURE_FRAMES + 1);
    truncate_saved_states(Rzx_frames_played);
    Rzx_Block* last = current_record_block();
    last->frame_count = frame_index + 1;
    last->frames[frame_index].fetch_count = (uint16_t)Z80_fetch_count;
    last->frames[frame_index].in_count = (uint16_t)in_index;

    Rzx_record_discard();
    if (take_over_file_name != NULL)
    {
        free(record_file_name);
        record_file_name = take_over_file_name;
        take_over_file_name = NULL;
        record_file_written = false;
    }
    Rzx_frames_recorded = Rzx_frames_played + 1;
    set_creator();
    update_info(Rzx_frames_recorded);
    end_playback(RZX_PLAYBACK_TAKEN_OVER);

    Rzx_recording = true;
    Rzx_record_stop_reason = RZX_OK;

    const Rzx_Result result = begin_record_block(RZX_BOOKMARK_TAKE_OVER);
    if (result != RZX_OK)
    {
        stop_recording_by_core(result);
    }

    return true;
}

void Rzx_record_start_block(void)
{
    const bool bookmark = Rzx_record_bookmark_pending;

    // The .z80 doesn't have the TR-DOS ROM, so a bookmark waits until it's not paged
    if (Z80_has_pending_state() || (bookmark && Memory_beta_disk_rom_enabled))
    {
        return;
    }

    // The frame until the bookmark: the rest of it goes to the new block
    if (bookmark && !end_record_frame())
    {
        stop_recording_by_core(RZX_ERR_NO_MEMORY);
        return;
    }

    const Rzx_BookmarkType type = bookmark ? RZX_BOOKMARK_MANUAL : RZX_BOOKMARK_START;
    const Rzx_Result result = begin_record_block(type);
    if (result != RZX_OK)
    {
        stop_recording_by_core(result);
    }
}

void Rzx_record_in(uint8_t value)
{
    if (Rzx_record_block_pending)
    {
        return;
    }

    Rzx_Block* block = current_record_block();
    if (!reserve_data(block, 1))
    {
        stop_recording_by_core(RZX_ERR_NO_MEMORY);
        return;
    }

    block->data[block->data_length++] = value;
}

bool Rzx_record_interrupt_signal(void)
{
    if (Rzx_record_block_pending || record_signal_frame == ULA_current_frame)
    {
        return false;
    }

    record_signal_frame = ULA_current_frame;
    if (!end_record_frame())
    {
        stop_recording_by_core(RZX_ERR_NO_MEMORY);
        return false;
    }

    set_next_interrupt();
    Z80_request_interrupt_after_ei();
    save_record_state(false);
    save_picture(Rzx_frames_recorded);

    pack_next_state();
    return true;
}

void Rzx_record_break(void)
{
    if (!Rzx_recording || Rzx_record_block_pending)
    {
        return;
    }

    // The frame until the break: its fetches and INs are the ones before the reset or the load
    if (!end_record_frame())
    {
        stop_recording_by_core(RZX_ERR_NO_MEMORY);
        return;
    }

    if (!Rzx_can_record_model(Model_current))
    {
        stop_recording_by_core(RZX_ERR_UNSUPPORTED_MODEL);
        return;
    }

    // The new block starts outside the interrupt signal, so the clock runs past it (an interrupt there isn't taken)
    const int tacts = Spectrum_interrupt_signal_tacts_left();
    if (tacts > 0)
    {
        ULA_advance_tacts(tacts);
    }

    const Rzx_Result result = begin_record_block(RZX_BOOKMARK_BREAK);
    if (result != RZX_OK)
    {
        stop_recording_by_core(result);
    }
}

void Rzx_record_bookmark(void)
{
    if (Rzx_recording && !Rzx_record_block_pending)
    {
        Rzx_record_bookmark_pending = true;
    }
}

bool Rzx_record_review(void)
{
    if (!Rzx_recording || current->block_count == 0)
    {
        return false;
    }

    // The frame until now, unless it has just started
    Rzx_Block* block = current_record_block();
    if (Z80_fetch_count > 0 || block->data_length > record_frame_offset)
    {
        (void)end_record_frame();
    }

    if (block->frame_count == 0)
    {
        if (current->block_count == 1)
        {
            return false;
        }
        truncate_blocks(current->block_count - 1);
    }

    Rzx_recording = false;
    Rzx_record_block_pending = false;
    Rzx_record_bookmark_pending = false;
    Rzx_record_stop_reason = RZX_OK;

    Rzx_playing = true;
    Rzx_reviewing = true;
    Rzx_review_modified = true;
    Rzx_playback_end = RZX_PLAYBACK_NONE;
    set_playback_at_end();
    return true;
}

bool Rzx_review_has_file(void)
{
    return record_file_written;
}

bool Rzx_undo_cut(void)
{
    if (!Rzx_can_undo_cut() || (Rzx_recording && !Rzx_record_review()) || !Rzx_reviewing)
    {
        return false;
    }

    const int number = cut.block_index;
    const int count = max(number + 1 + cut.block_count, current->block_count);
    Rzx_Block* blocks = realloc(current->blocks, count * sizeof(Rzx_Block));
    if (blocks == NULL)
    {
        return false;
    }
    current->blocks = blocks;

    Tail tail;
    if (!take_tail(&tail, number, cut.frame_index))
    {
        return false;
    }

    put_tail(&cut);
    cut = tail;
    Rzx_cut_undone = !Rzx_cut_undone;
    Rzx_review_modified = true;
    Rzx_cut_frame = blocks[number].start_frame + cut.frame_index;

    // The machine is the one of what is no longer there
    set_playback_at_end();
    (void)Rzx_playback_restore(Rzx_cut_frame);
    return true;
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

// An input block of the file, with its snapshot
typedef struct
{
    uint8_t type;
    Rzx_Packed* snapshot;   // Or NULL
    uint32_t tstates;
    const Rzx_Frame* frames;
    uint32_t frame_count;
    const uint8_t* data;
} SavePart;

struct Rzx_Save
{
    SavePart* parts;
    int part_count;
    void** copies;          // Of what the recording goes on changing
    int copy_count;
    char* file_name;
    int generation;         // Or NO_GENERATION: a small copy, always written
    size_t length;          // Of the file
    Rzx_Result result;
};

static Platform_Lock write_lock = PLATFORM_LOCK_INIT;
static int write_generation = 0; // It changes when the recording is written or closed: an older save must not replace it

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

static Rzx_Packed* pack_snapshot(const Snapshot_Z80* snapshot)
{
    Output output = { 0 };
    output_snapshot(&output, snapshot);
    Rzx_Packed* packed = output.failed ? NULL : new_packed(output.data, output.length);
    free(output.data);
    return packed;
}

// The frames as the file keeps them: a frame with the same INs as the previous one only has its header. Returns their size before packing them
static size_t output_input(Output* output, const SavePart* part)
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

static void free_save(Rzx_Save* save)
{
    for (int i = 0; i < save->part_count; i++)
    {
        release_packed(save->parts[i].snapshot);
    }

    for (int i = 0; i < save->copy_count; i++)
    {
        free(save->copies[i]);
    }

    free(save->parts);
    free(save->copies);
    free(save->file_name);
    free(save);
}

static const void* copy_for_save(Rzx_Save* save, const void* data, size_t length)
{
    void* copy = malloc(length > 0 ? length : 1);
    if (copy != NULL && length > 0)
    {
        memcpy(copy, data, length);
    }

    save->copies[save->copy_count++] = copy;
    return copy;
}

static uint8_t get_block_type(const Rzx_Block* block)
{
    switch (block->type)
    {
        case RZX_BOOKMARK_START:     return BLOCK_START;
        case RZX_BOOKMARK_BREAK:     return BLOCK_BREAK;
        case RZX_BOOKMARK_TAKE_OVER: return BLOCK_TAKE_OVER;
        default:                     return block->continues ? BLOCK_BOOKMARK : BLOCK_UNKNOWN;
    }
}

static void add_save_part(Rzx_Save* save, uint8_t type, Rzx_Packed* snapshot, uint32_t tstates, const Rzx_Frame* frames, const uint8_t* data)
{
    if (snapshot != NULL)
    {
        snapshot->references++;
    }

    save->parts[save->part_count++] = (SavePart){ type, snapshot, tstates, frames, 0, data };
}

// What the file will have, with a copy of the frames if the recording goes on meanwhile. The states are the saved ones, only of the current
// recording. Returns NULL without memory
static Rzx_Save* prepare_save(Rzx_Recording* recording, const char* file_name, bool with_states, bool copy)
{
    Rzx_Save* save = calloc(1, sizeof(Rzx_Save));
    if (save == NULL)
    {
        return NULL;
    }

    save->file_name = string_copy(file_name);
    save->parts = malloc((recording->block_count + saved_state_count) * sizeof(SavePart));
    save->copies = malloc(recording->block_count * 2 * sizeof(void*));
    bool failed = save->file_name == NULL || save->parts == NULL || save->copies == NULL;

    int state = 0;
    for (int i = 0; i < recording->block_count && !failed; i++)
    {
        Rzx_Block* block = &recording->blocks[i];
        if (block->snapshot != NULL && block->packed == NULL)
        {
            block->packed = pack_snapshot(block->snapshot);
            failed |= block->packed == NULL;
        }

        const Rzx_Frame* frames = copy ? copy_for_save(save, block->frames, block->frame_count * sizeof(Rzx_Frame)) : block->frames;
        const uint8_t* data = copy ? copy_for_save(save, block->data, block->data_length) : block->data;
        failed |= copy && (frames == NULL || data == NULL);

        uint32_t start = 0;
        add_save_part(save, get_block_type(block), block->packed, block->tstates, frames, data);
        for (; with_states && state < saved_state_count && saved_states[state].block_index <= i; state++)
        {
            const SavedState* saved = &saved_states[state];
            if (saved->packed == NULL || saved->block_index < i || saved->frame_index <= start || saved->frame_index >= block->frame_count || !is_storable(saved))
            {
                continue;
            }

            save->parts[save->part_count - 1].frame_count = saved->frame_index - start;
            start = saved->frame_index;
            add_save_part(save, BLOCK_STATE, saved->packed, saved->tstates, frames + start, data);
        }
        save->parts[save->part_count - 1].frame_count = block->frame_count - start;
    }

    if (failed)
    {
        free_save(save);
        return NULL;
    }

    save->generation = write_generation;
    return save;
}

static void write_save(Rzx_Save* save)
{
    Output output = { 0 };
    output_bytes(&output, RZX_SIGNATURE, 4);
    output_bytes(&output, (uint8_t[]){ RZX_VERSION_MAJOR, RZX_VERSION_MINOR }, 2);
    output32(&output, 0);
    output_creator(&output, save);

    bool too_big = false;
    for (int i = 0; i < save->part_count; i++)
    {
        if (save->parts[i].snapshot != NULL)
        {
            output_bytes(&output, save->parts[i].snapshot->data, save->parts[i].snapshot->length);
        }
        too_big |= output_input(&output, &save->parts[i]) > RZX_MAX_INPUT_SIZE;
    }

    save->length = output.length;
    save->result = RZX_OK;
    if (output.failed)
    {
        save->result = RZX_ERR_NO_MEMORY;
    }
    else if (save->generation == NO_GENERATION && (too_big || output.length > RZX_MAX_FILE_SIZE))
    {
        // It couldn't be opened. A recording is written anyway, as there's nothing else of it
        save->result = RZX_ERR_TOO_BIG;
    }
    else
    {
        Platform_lock(&write_lock);
        if ((save->generation == write_generation || save->generation == NO_GENERATION) && File_write(save->file_name, output.data, output.length) != FILE_WRITE_OK)
        {
            save->result = RZX_ERR_WRITE;
        }
        Platform_unlock(&write_lock);
    }

    free(output.data);
}

static Rzx_Result write_recording(Rzx_Recording* recording, const char* file_name, bool with_states)
{
    // An older save that has not been written yet does nothing from now on
    Platform_lock(&write_lock);
    write_generation++;
    Platform_unlock(&write_lock);

    for (int i = 0; with_states && i < saved_state_count; i++)
    {
        (void)pack_state(&saved_states[i]);
    }

    Rzx_Save* save = prepare_save(recording, file_name, with_states, false);
    if (save == NULL)
    {
        return RZX_ERR_NO_MEMORY;
    }

    write_save(save);
    const Rzx_Result result = save->result;
    free_save(save);
    return result;
}

// Joins the blocks from first to end, which go on one from another, in a new part. The last frame of a block and the first one of the next
// were a single one, cut by the bookmark
static bool add_joined_part(Rzx_Save* save, int first, int end)
{
    size_t frame_count = 0;
    size_t length = 0;
    for (int i = first; i < end; i++)
    {
        const Rzx_Block* block = &current->blocks[i];
        frame_count += block->frame_count;
        length += block->data_length;
        if (i > first && block->frame_count > 0)
        {
            const Rzx_Block* previous = block - 1;
            length += (size_t)block->frames[0].in_count + (previous->frame_count > 1 ? previous->frames[previous->frame_count - 1].in_count : UINT16_MAX);
        }
    }

    Rzx_Frame* frames = malloc((frame_count + 1) * sizeof(Rzx_Frame));
    uint8_t* data = malloc(length + 1);
    save->copies[save->copy_count++] = frames;
    save->copies[save->copy_count++] = data;
    if (frames == NULL || data == NULL || length > UINT32_MAX)
    {
        return false;
    }

    uint32_t count = 0;
    uint32_t used = 0;
    for (int i = first; i < end; i++)
    {
        const Rzx_Block* block = &current->blocks[i];
        const uint32_t start = used;
        if (block->data_length > 0)
        {
            memcpy(data + used, block->data, block->data_length);
            used += block->data_length;
        }

        for (uint32_t j = 0; j < block->frame_count; j++)
        {
            Rzx_Frame frame = block->frames[j];
            frame.in_offset += start;
            if (i > first && j == 0)
            {
                // Its INs may not be together, or be the ones of another frame too, so they are copied
                Rzx_Frame* cut_frame = &frames[count - 1];
                memmove(data + used, data + cut_frame->in_offset, cut_frame->in_count);
                memmove(data + used + cut_frame->in_count, data + frame.in_offset, frame.in_count);
                cut_frame->in_offset = used;
                cut_frame->in_count = (uint16_t)(cut_frame->in_count + frame.in_count);
                cut_frame->fetch_count = (uint16_t)(cut_frame->fetch_count + frame.fetch_count);
                used += cut_frame->in_count;
                continue;
            }

            frames[count++] = frame;
        }
    }

    const Rzx_Block* block = &current->blocks[first];
    add_save_part(save, get_block_type(block), block->packed, block->tstates, frames, data);
    save->parts[save->part_count - 1].frame_count = count;
    return true;
}

static Rzx_Result write_unsaved(const char* file_name, bool with_states)
{
    Rzx_record_write_result = write_recording(unsaved, file_name, with_states);
    if (Rzx_record_write_result == RZX_OK)
    {
        Rzx_record_discard();
    }

    return Rzx_record_write_result;
}

// Frees the current recording and all that goes with it. If it can't be written, it's kept as unsaved
static Rzx_Result close_recording(bool write)
{
    Rzx_Result result = RZX_ERR_NO_INPUT;
    if (write && current->block_count > 0)
    {
        Rzx_record_discard();
        unsaved = current;
        current = NULL;
        Rzx_record_unsaved = true;
        result = write_unsaved(record_file_name, true);
    }

    Rzx_free(current);
    current = NULL;
    free(record_file_name);
    record_file_name = NULL;
    free_cut();
    clear_saved_states();
    truncate_pictures(0);
    return result;
}

Rzx_Save* Rzx_autosave_prepare(void)
{
    if ((!Rzx_recording && !(Rzx_reviewing && Rzx_review_modified)) || record_file_written || current->block_count == 0)
    {
        return NULL;
    }

    return prepare_save(current, record_file_name, true, true);
}

Rzx_Save* Rzx_finish_prepare(const char* file_name)
{
    if (!Rzx_playing)
    {
        return NULL;
    }

    Rzx_Save* save = calloc(1, sizeof(Rzx_Save));
    if (save == NULL)
    {
        return NULL;
    }

    save->generation = NO_GENERATION;
    save->file_name = string_copy(file_name);
    save->parts = malloc(current->block_count * sizeof(SavePart));
    save->copies = malloc(current->block_count * 2 * sizeof(void*));
    bool failed = save->file_name == NULL || save->parts == NULL || save->copies == NULL;

    for (int i = 0; i < current->block_count && !failed;)
    {
        Rzx_Block* block = &current->blocks[i];
        if (block->snapshot != NULL && block->packed == NULL)
        {
            block->packed = pack_snapshot(block->snapshot);
            failed = block->packed == NULL;
        }

        int end = i + 1;
        while (block->frame_count > 0 && end < current->block_count && current->blocks[end].continues)
        {
            end++;
        }

        failed = failed || !add_joined_part(save, i, end);
        i = end;
    }

    if (failed)
    {
        free_save(save);
        return NULL;
    }

    return save;
}

void Rzx_save_write(Rzx_Save* save)
{
    write_save(save);
}

Rzx_Result Rzx_save_end(Rzx_Save* save, size_t* length)
{
    const Rzx_Result result = save->result;
    if (length != NULL)
    {
        *length = save->length;
    }

    free_save(save);
    return result;
}

void Rzx_record_discard(void)
{
    Rzx_free(unsaved);
    unsaved = NULL;
    Rzx_record_unsaved = false;
}

Rzx_Result Rzx_record_save(const char* file_name)
{
    if (unsaved == NULL && Rzx_reviewing)
    {
        char* name = string_copy(file_name);
        if (name == NULL)
        {
            Rzx_record_write_result = RZX_ERR_NO_MEMORY;
            return Rzx_record_write_result;
        }

        Rzx_record_write_result = write_recording(current, name, true);
        if (Rzx_record_write_result != RZX_OK)
        {
            free(name);
            return Rzx_record_write_result;
        }

        free(record_file_name);
        record_file_name = name;
        record_file_written = true;
        Rzx_review_modified = false;
        return RZX_OK;
    }

    if (unsaved == NULL)
    {
        return RZX_ERR_NO_INPUT;
    }

    return write_unsaved(file_name, false); // Its states were freed when it ended
}

Rzx_Result Rzx_review_save(void)
{
    const Rzx_Result result = Rzx_record_save(record_file_name);
    Rzx_record_ended = true;
    return result;
}

Rzx_Result Rzx_record_stop(void)
{
    if (!Rzx_recording)
    {
        return RZX_OK;
    }

    Rzx_recording = false;
    Rzx_record_block_pending = false;
    Rzx_record_bookmark_pending = false;
    Rzx_record_stop_reason = RZX_OK;

    // The frame until now (without memory, the file ends at the one before)
    if (current->block_count > 0)
    {
        (void)end_record_frame();
    }

    Rzx_record_write_result = close_recording(true);
    Rzx_record_ended = true;
    return Rzx_record_write_result;
}
#pragma endregion

void Rzx_free(Rzx_Recording* recording)
{
    if (recording == NULL)
    {
        return;
    }

    free_blocks(recording->blocks, recording->block_count);

    for (int i = 0; i < recording->state_count; i++)
    {
        free_state(&recording->states[i]);
    }

    free(recording->blocks);
    free(recording->states);
    free(recording);
}
