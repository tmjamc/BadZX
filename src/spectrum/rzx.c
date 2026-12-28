#include "rzx.h"

#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "file.h"
#include "bytes.h"
#include "miniz.h"
#include "z80.h"
#include "ula.h"
#include "models.h"
#include "memory.h"
#include "spectrum.h"
#include "str.h"
#include "settings.h"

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

// A frame of this many fetches or fewer is an interrupt that came again in the same frame: after an EI it waits for the next instruction,
// as the specification suggests; a longer frame takes it at once (Fuse does the same)
#define RETRIGGER_FETCHES           4
#define RZX_VERSION_MAJOR           0
#define RZX_VERSION_MINOR           13
#define CREATOR_NAME                "BadZX"
#define CREATOR_MAJOR               0   // The version of BadZX that writes the file
#define CREATOR_MINOR               6
#define SNAPSHOT_EXTENSION          "z80"
#define RECORD_MIN_CAPACITY         4096
#define FRAMES_PER_SECOND           50
#define AUTOMATIC_BOOKMARK_FRAMES   (5 * FRAMES_PER_SECOND)
#define PACK_FLAGS                  ((int)TDEFL_WRITE_ZLIB_HEADER | (int)TDEFL_DEFAULT_MAX_PROBES) // zlib, the default level

Rzx_Info Rzx_info;

bool Rzx_playing = false;
uint32_t Rzx_frame_fetches;
bool Rzx_interrupt_after_instruction = false;
uint32_t Rzx_frames_played;
uint32_t Rzx_frames_total;
Rzx_PlaybackEnd Rzx_playback_end = RZX_PLAYBACK_NONE;
uint32_t Rzx_desync_ins_read;
uint32_t Rzx_desync_ins_recorded;

static Rzx_Recording* playback;
static Rzx_Bookmark* playback_bookmarks; // Their ids follow the order of the blocks
static int playback_bookmark_count;
static int playback_first_id;            // The id of its first block
static int block_index;
static uint32_t frame_index;
static uint32_t in_index;
static int64_t next_interrupt_tacts; // ULA_tacts of the interrupt that the ULA would give next

// A block being recorded
typedef struct
{
    int id;
    Rzx_BookmarkType type;
    uint32_t start_frame;       // The frames recorded before it
    const Model_Info* model;
    Z80_Registers registers;    // With MEMPTR and Q, which the snapshot doesn't have
    uint8_t* snapshot;          // The .z80 of the state at its start. NULL in some blocks of other emulators, which go on from the one before
    size_t snapshot_length;
    uint32_t tstates;
    uint32_t frame_count;
    size_t frame_capacity;
    Rzx_Frame* frames;
    uint8_t* data;              // The IN bytes of its frames
    uint32_t data_length;
    size_t data_capacity;
} RecordBlock;

bool Rzx_recording = false;
bool Rzx_record_block_pending = false;
bool Rzx_record_bookmark_pending = false;
bool Rzx_record_automatic_pending = false;
bool Rzx_take_over_pending = false;
uint32_t Rzx_frames_recorded;
Rzx_Result Rzx_record_stop_reason = RZX_OK;
Rzx_Result Rzx_record_write_result = RZX_OK;
bool Rzx_record_unsaved = false;

static char* record_file_name;
static char* take_over_file_name;       // The record_file_name of the recording that takes over the playback
static RecordBlock* record_blocks;
static int record_block_count;
static int next_bookmark_id;
static int record_signal_frame;         // ULA_current_frame of the last interrupt signal that ended a frame
static uint32_t record_frame_offset;    // Where the INs of the current frame start in the block's data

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
                recording->creator_major = bytes_read16(block + CREATOR_MAJOR_OFFSET);
                recording->creator_minor = bytes_read16(block + CREATOR_MINOR_OFFSET);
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

#pragma endregion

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

#pragma region Playback
static void set_playback_info(void)
{
    Rzx_info = (Rzx_Info){ .creator_major = playback->creator_major, .creator_minor = playback->creator_minor, .block_count = playback->block_count, .frame_count = Rzx_frames_total };

    // Any program can have written the name: without control characters, nor the spaces that some fill it with
    int length = 0;
    for (int i = 0; i < RZX_CREATOR_LENGTH && playback->creator[i] != '\0'; i++)
    {
        Rzx_info.creator[i] = (uint8_t)playback->creator[i] < ' ' ? ' ' : playback->creator[i];
        length = Rzx_info.creator[i] != ' ' ? i + 1 : length;
    }
    Rzx_info.creator[length] = '\0';

    // A block without a snapshot goes on in the machine of the one before
    for (int i = 0; i < playback->block_count; i++)
    {
        if (playback->blocks[i].snapshot != NULL)
        {
            add_info_model(playback->blocks[i].snapshot->model);
        }
        else if (i == 0)
        {
            add_info_model(Model_current);
        }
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
    return &playback->blocks[block_index].frames[frame_index];
}

static void start_frame(void)
{
    Rzx_frame_fetches = current_frame()->fetch_count;
    Z80_fetch_count = 0;
    in_index = 0;
}

// Whether the machine is already in the state of the block, as at the bookmarks of a recording. MEMPTR and Q aren't compared: the
// snapshot doesn't have them. Bit 7 of R is in r7; the one of r is only the carry of the count.
static bool is_block_state(const Rzx_InputBlock* block)
{
    const Snapshot_Z80* snapshot = block->snapshot;
    if (snapshot->model != Model_current || Memory_beta_disk_rom_enabled || Z80_has_pending_state() || current_tstate() != block->tstates)
    {
        return false;
    }

    Snapshot_Z80* current = Snapshot_z80_capture();
    if (current == NULL)
    {
        return false;
    }

    const Z80_Registers* a = &current->registers;
    const Z80_Registers* b = &snapshot->registers;
    const bool same = a->af.w == b->af.w && a->bc.w == b->bc.w && a->de.w == b->de.w && a->hl.w == b->hl.w &&
                      a->af_.w == b->af_.w && a->bc_.w == b->bc_.w && a->de_.w == b->de_.w && a->hl_.w == b->hl_.w &&
                      a->ix.w == b->ix.w && a->iy.w == b->iy.w && a->sp.w == b->sp.w && a->pc.w == b->pc.w &&
                      a->i == b->i && ((a->r ^ b->r) & 0x7f) == 0 && a->r7 == b->r7 && a->iff1 == b->iff1 && a->iff2 == b->iff2 && a->im == b->im &&
                      current->border == snapshot->border &&
                      current->port_7ffd_value == snapshot->port_7ffd_value && current->port_1ffd_value == snapshot->port_1ffd_value &&
                      (!Model_current->ay_3_8912 || (current->ay_selected_register == snapshot->ay_selected_register &&
                          memcmp(current->ay_registers_values, snapshot->ay_registers_values, sizeof(current->ay_registers_values)) == 0)) &&
                      memcmp(current->ram, snapshot->ram, sizeof(current->ram)) == 0;

    Snapshot_z80_free(current);
    return same;
}

// Applies the snapshot of the block (if any) and sets the T-state it starts at
static void start_block(void)
{
    const Rzx_InputBlock* block = &playback->blocks[block_index];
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

// Skips the blocks without frames. Returns false at the end of the recording.
static bool find_frame(void)
{
    while (frame_index >= playback->blocks[block_index].frame_count)
    {
        if (++block_index >= playback->block_count)
        {
            return false;
        }
        start_block();
    }

    return true;
}

// Without memory the recording plays without bookmarks
static void list_playback_bookmarks(void)
{
    playback_first_id = next_bookmark_id;
    next_bookmark_id += playback->block_count;
    playback_bookmark_count = 0;
    playback_bookmarks = calloc(playback->block_count, sizeof(Rzx_Bookmark));
    if (playback_bookmarks == NULL)
    {
        return;
    }

    uint32_t frame = 0;
    for (int i = 0; i < playback->block_count; i++)
    {
        if (playback->blocks[i].snapshot != NULL)
        {
            playback_bookmarks[playback_bookmark_count++] = (Rzx_Bookmark){ playback_first_id + i, i == 0 ? RZX_BOOKMARK_START : RZX_BOOKMARK_MANUAL, frame };
        }
        frame += playback->blocks[i].frame_count;
    }
}

void Rzx_playback_start(Rzx_Recording* recording)
{
    Rzx_playback_stop(RZX_PLAYBACK_STOPPED);
    Rzx_record_stop();

    playback = recording;
    block_index = 0;
    Rzx_frames_played = 0;
    Rzx_frames_total = 0;
    for (int i = 0; i < recording->block_count; i++)
    {
        Rzx_frames_total += recording->blocks[i].frame_count;
    }

    set_playback_info();
    list_playback_bookmarks();
    Rzx_playback_end = RZX_PLAYBACK_NONE;
    Rzx_interrupt_after_instruction = false;

    start_block();
    if (!find_frame())
    {
        Rzx_playback_stop(RZX_PLAYBACK_FINISHED);
        return;
    }

    start_frame();
    Rzx_playing = true;
}

void Rzx_playback_stop(Rzx_PlaybackEnd end)
{
    if (playback == NULL)
    {
        return;
    }

    Rzx_free(playback);
    playback = NULL;
    free(playback_bookmarks);
    playback_bookmarks = NULL;
    playback_bookmark_count = 0;
    free(take_over_file_name);
    take_over_file_name = NULL;
    Rzx_take_over_pending = false;
    Rzx_playing = false;
    Rzx_interrupt_after_instruction = false;
    Rzx_playback_end = end;
}

static void desync(uint32_t ins_read)
{
    Rzx_desync_ins_read = ins_read;
    Rzx_desync_ins_recorded = current_frame()->in_count;
    Rzx_playback_stop(RZX_PLAYBACK_DESYNC);
}

bool Rzx_playback_in(uint8_t* value)
{
    const Rzx_Frame* frame = current_frame();
    if (in_index >= frame->in_count)
    {
        desync(in_index + 1);
        return false;
    }

    *value = playback->blocks[block_index].data[frame->in_offset + in_index++];
    return true;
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

void Rzx_playback_frame_end(void)
{
    if (in_index != current_frame()->in_count)
    {
        desync(in_index);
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

void Rzx_playback_jump(int index)
{
    if (!Rzx_playing || index < 0 || index >= playback_bookmark_count)
    {
        return;
    }

    block_index = playback_bookmarks[index].id - playback_first_id;
    Rzx_frames_played = playback_bookmarks[index].frame;
    Rzx_interrupt_after_instruction = false;

    start_block();
    if (!find_frame())
    {
        Rzx_playback_stop(RZX_PLAYBACK_FINISHED);
        return;
    }

    start_frame();

    // As when the playback reaches the block: only the first one doesn't take an interrupt when it starts in the signal
    if (block_index > 0 && Spectrum_interrupt_signal_tacts_left() > 0)
    {
        take_interrupt();
    }
}

int Rzx_playback_bookmark(void)
{
    int index = playback_bookmark_count - 1;
    while (index >= 0 && playback_bookmarks[index].frame > Rzx_frames_played)
    {
        index--;
    }

    return index;
}
#pragma endregion

#pragma region Recording
static RecordBlock* current_record_block(void)
{
    return &record_blocks[record_block_count - 1];
}

// Makes room for count items. Returns false without memory.
static bool reserve(void** buffer, size_t* capacity, size_t count, size_t item_size)
{
    if (count <= *capacity)
    {
        return true;
    }

    size_t new_capacity = *capacity < RECORD_MIN_CAPACITY ? RECORD_MIN_CAPACITY : *capacity;
    while (new_capacity < count)
    {
        new_capacity *= 2;
    }

    void* new_buffer = realloc(*buffer, new_capacity * item_size);
    if (new_buffer == NULL)
    {
        return false;
    }

    *buffer = new_buffer;
    *capacity = new_capacity;
    return true;
}

static void free_record_block(RecordBlock* block)
{
    free(block->snapshot);
    free(block->frames);
    free(block->data);
}

// Frees the blocks after the first count ones
static void truncate_record_blocks(int count)
{
    for (int i = count; i < record_block_count; i++)
    {
        free_record_block(&record_blocks[i]);
    }

    record_block_count = count;
}

static void free_record_blocks(void)
{
    truncate_record_blocks(0);
    free(record_blocks);
    record_blocks = NULL;
}

static void stop_recording_by_core(Rzx_Result reason)
{
    Rzx_record_stop();
    Rzx_record_stop_reason = reason;
}

// Ends the current frame with the fetches and INs since the last one
static bool end_record_frame(void)
{
    RecordBlock* block = current_record_block();
    if (!reserve((void**)&block->frames, &block->frame_capacity, block->frame_count + 1, sizeof(Rzx_Frame)))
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
    Rzx_record_automatic_pending = false;
}

// Starts a block with a snapshot of the current state. A bookmark doesn't change the machine: the playback goes on through it.
static Rzx_Result begin_record_block(Rzx_BookmarkType type)
{
    Snapshot_Z80* captured = Snapshot_z80_capture();
    if (captured == NULL)
    {
        return RZX_ERR_NO_MEMORY;
    }

    size_t length = 0;
    uint8_t* z80 = Snapshot_z80_write_to_buffer(captured, &length);
    Snapshot_z80_free(captured);
    if (z80 == NULL)
    {
        return RZX_ERR_NO_MEMORY;
    }

    if (type == RZX_BOOKMARK_START || type == RZX_BOOKMARK_BREAK)
    {
        // The machine goes on from the state that the playback starts from
        Snapshot_Z80Result snapshot_result;
        Snapshot_Z80* loaded = Snapshot_read_from_buffer(z80, length, SNAPSHOT_EXTENSION, &snapshot_result);
        if (loaded == NULL)
        {
            free(z80);
            return snapshot_result == SNAPSHOT_Z80_ERR_NO_MEMORY ? RZX_ERR_NO_MEMORY : RZX_ERR_SNAPSHOT;
        }

        set_cpu_state(loaded);
        Snapshot_z80_free(loaded);
    }

    RecordBlock* blocks = realloc(record_blocks, (record_block_count + 1) * sizeof(RecordBlock));
    if (blocks == NULL)
    {
        free(z80);
        return RZX_ERR_NO_MEMORY;
    }

    record_blocks = blocks;
    RecordBlock* block = &blocks[record_block_count++];
    memset(block, 0, sizeof(RecordBlock));
    block->id = next_bookmark_id++;
    block->type = type;
    block->registers = Z80_registers;
    block->start_frame = Rzx_frames_recorded;
    block->model = Model_current;
    block->snapshot = z80;
    block->snapshot_length = length;
    block->tstates = current_tstate();

    Rzx_info.block_count = record_block_count;
    add_info_model(Model_current);

    start_record_block();
    return RZX_OK;
}

bool Rzx_can_record_model(const Model_Info* model)
{
    return !Model_is_custom(model) && model->id != MODEL_INVES_SPECTRUM_PLUS_ID;
}

Rzx_Result Rzx_record_start(const char* file_name)
{
    if (!Rzx_can_record_model(Model_current))
    {
        return RZX_ERR_UNSUPPORTED_MODEL;
    }

    if (Rzx_playing)
    {
        char* name = string_copy(file_name);
        if (name == NULL)
        {
            return RZX_ERR_NO_MEMORY;
        }

        free(take_over_file_name);
        take_over_file_name = name;
        Rzx_take_over_pending = true;
        return RZX_OK;
    }

    Rzx_record_stop();

    record_file_name = string_copy(file_name);
    if (record_file_name == NULL)
    {
        return RZX_ERR_NO_MEMORY;
    }

    Rzx_record_discard();

    Rzx_recording = true;
    Rzx_record_block_pending = true;
    Rzx_record_bookmark_pending = false;
    Rzx_record_automatic_pending = false;
    Rzx_frames_recorded = 0;
    Rzx_info = (Rzx_Info){ .creator = CREATOR_NAME, .creator_major = CREATOR_MAJOR, .creator_minor = CREATOR_MINOR };
    Rzx_record_stop_reason = RZX_OK;
    return RZX_OK;
}

static void update_record_info(void)
{
    Rzx_info = (Rzx_Info){ .creator = CREATOR_NAME, .creator_major = CREATOR_MAJOR, .creator_minor = CREATOR_MINOR, .block_count = record_block_count, .frame_count = Rzx_frames_recorded };
    for (int i = 0; i < record_block_count; i++)
    {
        add_info_model(record_blocks[i].model);
    }
}

// The blocks played until now as recorded ones, with the current frame cut here. They take the frames and the data of the playback.
static RecordBlock* take_playback_blocks(void)
{
    const int count = block_index + 1;
    RecordBlock* blocks = calloc(count, sizeof(RecordBlock));
    if (blocks == NULL)
    {
        return NULL;
    }

    const Model_Info* model = Model_current;
    uint32_t frame = 0;
    for (int i = 0; i < count; i++)
    {
        const Rzx_InputBlock* source = &playback->blocks[i];
        RecordBlock* block = &blocks[i];
        if (source->snapshot != NULL)
        {
            model = source->snapshot->model;
            block->registers = source->snapshot->registers;
            block->snapshot = Snapshot_z80_write_to_buffer(source->snapshot, &block->snapshot_length);
            if (block->snapshot == NULL)
            {
                for (int j = 0; j < i; j++)
                {
                    free(blocks[j].snapshot);
                }
                free(blocks);
                return NULL;
            }
        }

        block->id = playback_first_id + i;
        block->type = i == 0 ? RZX_BOOKMARK_START : RZX_BOOKMARK_MANUAL;
        block->start_frame = frame;
        block->model = model;
        block->tstates = source->tstates;
        block->frame_count = source->frame_count;
        frame += source->frame_count;
    }

    // The INs of these blocks are where their frames say. Nothing is added to them, unless the recording goes back to one, which empties it
    for (int i = 0; i < count; i++)
    {
        blocks[i].frames = playback->blocks[i].frames;
        blocks[i].frame_capacity = blocks[i].frame_count;
        blocks[i].data = playback->blocks[i].data;
        playback->blocks[i].frames = NULL;
        playback->blocks[i].data = NULL;
    }

    RecordBlock* last = &blocks[count - 1];
    last->frame_count = frame_index + 1;
    last->frames[frame_index].fetch_count = (uint16_t)Z80_fetch_count;
    last->frames[frame_index].in_count = (uint16_t)in_index;
    return blocks;
}

bool Rzx_take_over(void)
{
    // Not with an interrupt still to be taken: the recording would not have it
    if (Z80_has_pending_state() || Rzx_interrupt_after_instruction || Memory_beta_disk_rom_enabled || ULA_tacts >= next_interrupt_tacts)
    {
        return false;
    }

    RecordBlock* blocks = take_playback_blocks();
    if (blocks == NULL)
    {
        Rzx_playback_stop(RZX_PLAYBACK_STOPPED);
        return true;
    }

    Rzx_record_discard();
    record_blocks = blocks;
    record_block_count = block_index + 1;
    record_file_name = take_over_file_name;
    take_over_file_name = NULL;
    Rzx_frames_recorded = Rzx_frames_played + 1;
    update_record_info();
    Rzx_playback_stop(RZX_PLAYBACK_TAKEN_OVER);

    Rzx_recording = true;
    Rzx_record_stop_reason = RZX_OK;

    const Rzx_Result result = begin_record_block(RZX_BOOKMARK_TAKE_OVER);
    if (result != RZX_OK)
    {
        stop_recording_by_core(result);
    }

    return true;
}

// Joins a block to the one before it, which it goes on from: the bookmark between them is lost. The last frame of the first one and the
// first of the second were a single one, cut by the bookmark. Without memory nothing changes.
static void join_record_block(int index)
{
    RecordBlock* previous = &record_blocks[index - 1];
    RecordBlock* block = &record_blocks[index];
    if (!reserve((void**)&previous->frames, &previous->frame_capacity, previous->frame_count + block->frame_count, sizeof(Rzx_Frame)) ||
        !reserve((void**)&previous->data, &previous->data_capacity, previous->data_length + block->data_length, 1))
    {
        return;
    }

    Rzx_Frame* cut = &previous->frames[previous->frame_count - 1];
    cut->fetch_count = (uint16_t)(cut->fetch_count + block->frames[0].fetch_count);
    cut->in_count = (uint16_t)(cut->in_count + block->frames[0].in_count);

    for (uint32_t i = 1; i < block->frame_count; i++)
    {
        Rzx_Frame* frame = &previous->frames[previous->frame_count++];
        *frame = block->frames[i];
        frame->in_offset += previous->data_length;
    }

    if (block->data_length > 0)
    {
        memcpy(previous->data + previous->data_length, block->data, block->data_length);
        previous->data_length += block->data_length;
    }

    free_record_block(block);
    record_block_count--;
    memmove(block, block + 1, (record_block_count - index) * sizeof(RecordBlock));

    for (int i = index; i < record_block_count; i++)
    {
        record_blocks[i].start_frame--;
    }

    Rzx_frames_recorded--;
    Rzx_info.frame_count = Rzx_frames_recorded;
    Rzx_info.block_count = record_block_count;
}

// Removes the automatic bookmarks that are too close to the one before for their age, so there are fewer the older they are: 15 seconds
// apart from 15 seconds back, a minute apart from one minute back and 5 minutes apart from 5 minutes back (the same steps as Fuse)
static void prune_automatic_bookmarks(void)
{
    static const uint32_t STEPS[] = { 300 * FRAMES_PER_SECOND, 60 * FRAMES_PER_SECOND, 15 * FRAMES_PER_SECOND };

    int previous = -1;
    for (int i = 0; i < record_block_count - 1; i++)
    {
        if (record_blocks[i].type != RZX_BOOKMARK_AUTOMATIC)
        {
            continue;
        }

        const uint32_t age = Rzx_frames_recorded - record_blocks[i].start_frame;
        uint32_t distance = 0;
        for (int j = 0; j < (int)(sizeof(STEPS) / sizeof(STEPS[0])) && distance == 0; j++)
        {
            distance = age >= STEPS[j] ? STEPS[j] : 0;
        }

        if (previous >= 0 && record_blocks[i].start_frame - record_blocks[previous].start_frame < distance)
        {
            const int count = record_block_count;
            join_record_block(i);
            if (record_block_count < count)
            {
                i--;
            }
            continue;
        }

        previous = i;
    }
}

void Rzx_record_start_block(void)
{
    const bool bookmark = Rzx_record_bookmark_pending || Rzx_record_automatic_pending;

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

    const Rzx_BookmarkType type = Rzx_record_bookmark_pending ? RZX_BOOKMARK_MANUAL : bookmark ? RZX_BOOKMARK_AUTOMATIC : RZX_BOOKMARK_START;
    const Rzx_Result result = begin_record_block(type);
    if (result != RZX_OK)
    {
        stop_recording_by_core(result);
        return;
    }

    if (type == RZX_BOOKMARK_AUTOMATIC)
    {
        prune_automatic_bookmarks();
    }
}

void Rzx_record_in(uint8_t value)
{
    if (Rzx_record_block_pending)
    {
        return;
    }

    RecordBlock* block = current_record_block();
    if (!reserve((void**)&block->data, &block->data_capacity, block->data_length + 1, 1))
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

    if (Settings_current.devices.rzx_automatic_bookmarks && Rzx_frames_recorded - current_record_block()->start_frame >= AUTOMATIC_BOOKMARK_FRAMES)
    {
        Rzx_record_automatic_pending = true;
    }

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

// The block of a bookmark of the recording in progress: the blocks without a snapshot aren't bookmarks. Returns the count of blocks at the end.
static int find_bookmark_block(int index)
{
    int block = 0;
    while (block < record_block_count && (record_blocks[block].snapshot == NULL || index-- > 0))
    {
        block++;
    }

    return block;
}

int Rzx_bookmark_count(void)
{
    if (!Rzx_recording)
    {
        return playback_bookmark_count;
    }

    int count = 0;
    for (int i = 0; i < record_block_count; i++)
    {
        count += record_blocks[i].snapshot != NULL;
    }

    return count;
}

Rzx_Bookmark Rzx_get_bookmark(int index)
{
    if (!Rzx_recording)
    {
        return playback_bookmarks[index];
    }

    const RecordBlock* block = &record_blocks[find_bookmark_block(index)];
    return (Rzx_Bookmark){ block->id, block->type, block->start_frame };
}

bool Rzx_record_rollback(int index)
{
    if (!Rzx_recording || index < 0 || index >= Rzx_bookmark_count())
    {
        return false;
    }

    const int block_number = find_bookmark_block(index);
    RecordBlock* block = &record_blocks[block_number];
    Snapshot_Z80Result snapshot_result;
    Snapshot_Z80* snapshot = Snapshot_read_from_buffer(block->snapshot, block->snapshot_length, SNAPSHOT_EXTENSION, &snapshot_result);
    if (snapshot == NULL)
    {
        return false;
    }

    truncate_record_blocks(block_number + 1);
    block->frame_count = 0;
    block->data_length = 0;

    // While a block is pending, applying the snapshot doesn't start another one
    Rzx_record_block_pending = true;
    Snapshot_z80_apply(snapshot);
    Snapshot_z80_free(snapshot);
    Z80_registers = block->registers;
    set_tstate(block->tstates);
    start_record_block();

    // A block of another emulator can start in the interrupt signal: the playback takes the interrupt there, but in the first block
    if (block_number > 0 && Spectrum_interrupt_signal_tacts_left() > 0)
    {
        Z80_request_interrupt_after_ei();
    }

    Rzx_frames_recorded = block->start_frame;
    update_record_info();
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

static uint8_t* output_reserve(Output* output, size_t length)
{
    if (output->failed || !reserve((void**)&output->data, &output->capacity, output->length + length, 1))
    {
        output->failed = true;
        return NULL;
    }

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

static void output_creator(Output* output)
{
    output_bytes(output, (uint8_t[]){ RZX_BLOCK_CREATOR }, 1);
    output32(output, CREATOR_MIN_SIZE);
    char name[RZX_CREATOR_LENGTH] = CREATOR_NAME;
    output_bytes(output, name, RZX_CREATOR_LENGTH);
    output16(output, CREATOR_MAJOR);
    output16(output, CREATOR_MINOR);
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

static void output_snapshot(Output* output, const RecordBlock* block)
{
    uint8_t header[SNAPSHOT_DATA_OFFSET - RZX_BLOCK_HEADER_SIZE] = { 0 };
    bytes_write32(header + SNAPSHOT_FLAGS_OFFSET - RZX_BLOCK_HEADER_SIZE, SNAPSHOT_FLAG_COMPRESSED);
    memcpy(header + SNAPSHOT_EXTENSION_OFFSET - RZX_BLOCK_HEADER_SIZE, SNAPSHOT_EXTENSION, sizeof(SNAPSHOT_EXTENSION));
    bytes_write32(header + SNAPSHOT_LENGTH_OFFSET - RZX_BLOCK_HEADER_SIZE, (uint32_t)block->snapshot_length);
    output_packed_block(output, RZX_BLOCK_SNAPSHOT, header, sizeof(header), block->snapshot, block->snapshot_length);
}

// The frames of a block as the file keeps them: a frame with the same INs as the previous one only has its header
static void output_input(Output* output, const RecordBlock* block)
{
    Output frames = { 0 };
    for (uint32_t i = 0; i < block->frame_count; i++)
    {
        const Rzx_Frame* frame = &block->frames[i];
        const Rzx_Frame* previous = i > 0 ? &block->frames[i - 1] : NULL;
        const bool repeat = previous != NULL && frame->in_count > 0 && frame->in_count == previous->in_count &&
                            memcmp(block->data + frame->in_offset, block->data + previous->in_offset, frame->in_count) == 0;

        output16(&frames, frame->fetch_count);
        output16(&frames, repeat ? FRAME_REPEAT : frame->in_count);
        if (!repeat)
        {
            output_bytes(&frames, block->data + frame->in_offset, frame->in_count);
        }
    }

    if (frames.failed)
    {
        output->failed = true;
    }
    else
    {
        uint8_t header[INPUT_FRAMES_OFFSET - RZX_BLOCK_HEADER_SIZE] = { 0 };
        bytes_write32(header + INPUT_FRAME_COUNT_OFFSET - RZX_BLOCK_HEADER_SIZE, block->frame_count);
        bytes_write32(header + INPUT_TSTATES_OFFSET - RZX_BLOCK_HEADER_SIZE, block->tstates);
        bytes_write32(header + INPUT_FLAGS_OFFSET - RZX_BLOCK_HEADER_SIZE, INPUT_FLAG_COMPRESSED);
        output_packed_block(output, RZX_BLOCK_INPUT, header, sizeof(header), frames.data, frames.length);
    }

    free(frames.data);
}

static Rzx_Result write_recording(const char* file_name)
{
    Output output = { 0 };
    output_bytes(&output, RZX_SIGNATURE, 4);
    output_bytes(&output, (uint8_t[]){ RZX_VERSION_MAJOR, RZX_VERSION_MINOR }, 2);
    output32(&output, 0);
    output_creator(&output);

    for (int i = 0; i < record_block_count; i++)
    {
        if (record_blocks[i].snapshot != NULL)
        {
            output_snapshot(&output, &record_blocks[i]);
        }
        output_input(&output, &record_blocks[i]);
    }

    Rzx_Result result = RZX_OK;
    if (output.failed)
    {
        result = RZX_ERR_NO_MEMORY;
    }
    else if (File_write(file_name, output.data, output.length) != FILE_WRITE_OK)
    {
        result = RZX_ERR_WRITE;
    }

    free(output.data);
    return result;
}

void Rzx_record_discard(void)
{
    free_record_blocks();
    Rzx_record_unsaved = false;
}

Rzx_Result Rzx_record_save(const char* file_name)
{
    if (!Rzx_record_unsaved)
    {
        return RZX_ERR_NO_INPUT;
    }

    Rzx_record_write_result = write_recording(file_name);
    if (Rzx_record_write_result == RZX_OK)
    {
        Rzx_record_discard();
    }

    return Rzx_record_write_result;
}

Rzx_Result Rzx_record_stop(void)
{
    if (!Rzx_recording)
    {
        return RZX_OK;
    }

    Rzx_recording = false;
    Rzx_record_stop_reason = RZX_OK;

    Rzx_Result result = RZX_ERR_NO_INPUT;
    if (record_block_count > 0)
    {
        // The frame until now (without memory, the file ends at the one before)
        (void)end_record_frame();
        Rzx_record_unsaved = true;
        result = Rzx_record_save(record_file_name);
    }

    free(record_file_name);
    record_file_name = NULL;
    Rzx_record_block_pending = false;
    Rzx_record_bookmark_pending = false;
    Rzx_record_automatic_pending = false;
    Rzx_record_write_result = result;
    return result;
}
#pragma endregion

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
