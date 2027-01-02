#include "tape.h"

#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "array.h"
#include "str.h"
#include "tape_player.h"
#include "tape_pulses.h"
#include "tape_csw.h"
#include "tape_pzx.h"
#include "tape_wav.h"
#include "paths.h"
#include "bytes.h"
#include "file.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MAX_FILE_SIZE               (16 * 1024 * 1024)
#define MAX_WAV_FILE_SIZE           (400 * 1024 * 1024) // More than half an hour with the quality of a CD

#define TZX_SIGNATURE               "ZXTape!\x1a"
#define TZX_SIGNATURE_SIZE          8
#define TZX_HEADER_SIZE             10
#define TZX_MAJOR_VERSION           1

#define TAPE_HZ                     3500000
#define MAX_PULSES                  (16 * 1024 * 1024) // Of the CSW recordings and the generalized data of a tape

#define ROM_PILOT_PULSE             2168
#define ROM_PILOT_COUNT_HEADER      8063
#define ROM_PILOT_COUNT_DATA        3223
#define ROM_SYNC1_PULSE             667
#define ROM_SYNC2_PULSE             735
#define ROM_ZERO_PULSE              855
#define ROM_ONE_PULSE               1710
#define ROM_PAUSE_MS                1000

#define FLAG_DATA                   0x80

#define ROM_HEADER_LENGTH           19
#define ROM_HEADER_NAME_OFFSET      2
#define ROM_HEADER_NAME_SIZE        10

#define INDENTATION                 4

#define ARCHIVE_TEXT_COMMENT        0xff

typedef struct
{
    Tape_Block* blocks;
    int count;
    size_t capacity;
} BlockList;

Tape_Block* Tape_blocks = NULL;
int Tape_block_count = 0;
uint8_t* Tape_data = NULL;
char* Tape_file_name = NULL;

static const char* const ROM_HEADER_TYPES[4] = { "Program", "Number array", "Character array", "Bytes" };
static const char* const ARCHIVE_TEXT_LABELS[] = { "Title", "Publisher", "Authors", "Year", "Language", "Type", "Price", "Loader", "Origin" };

static void set_text(char* text_buffer, const uint8_t* text, size_t length)
{
    if (length > TAPE_DESCRIPTION_SIZE - 1)
    {
        length = TAPE_DESCRIPTION_SIZE - 1;
    }

    size_t j = 0;
    for (size_t i = 0; i < length && text[i] != 0x00; i++)
    {
        if (text[i] >= 0x20 && text[i] < 0x7f)
        {
            text_buffer[j++] = (char)text[i];
        }
        else if (text[i] == '\r' || text[i] == '\n' || text[i] == '\t')
        {
            text_buffer[j++] = ' ';
        }
    }

    text_buffer[j] = '\0';
}

// Sets a block's description: indentation spaces, then the formatted text, cut to fit.
static void describe(Tape_Block* block, int indentation, const char* format, ...)
{
    const int spaces = indentation < TAPE_DESCRIPTION_SIZE - 1 ? indentation : TAPE_DESCRIPTION_SIZE - 1;
    memset(block->description, ' ', spaces);

    va_list args;
    va_start(args, format);
    vsnprintf(block->description + spaces, TAPE_DESCRIPTION_SIZE - spaces, format, args);
    va_end(args);
}

static bool holds_rom_header(const Tape_Block* block)
{
    return (block->data_length == ROM_HEADER_LENGTH || block->data_length == ROM_HEADER_LENGTH + 1) && block->data[0] < FLAG_DATA && block->data[1] < 4;
}

// A data block's description: the ROM header it holds ("Bytes: name"), or fallback.
static void describe_data(Tape_Block* block, const char* fallback, int indentation)
{
    const uint8_t* data = block->data;

    if (holds_rom_header(block))
    {
        char name[TAPE_DESCRIPTION_SIZE];
        set_text(name, data + ROM_HEADER_NAME_OFFSET, ROM_HEADER_NAME_SIZE);
        describe(block, indentation, "%s: %s", ROM_HEADER_TYPES[data[1]], name);
    }
    else
    {
        describe(block, indentation, "%s", fallback);
    }
}

static uint8_t get_bits_mask(uint8_t bits)
{
    return (uint8_t)0x80 >> bits;
}

static void set_rom_timings(Tape_Block* block)
{
    block->pilot_pulse = ROM_PILOT_PULSE;
    block->pilot_count = (block->data_length > 0 && block->data[0] < FLAG_DATA) ? ROM_PILOT_COUNT_HEADER : ROM_PILOT_COUNT_DATA;
    block->sync1_pulse = ROM_SYNC1_PULSE;
    block->sync2_pulse = ROM_SYNC2_PULSE;
    block->zero_pulse = ROM_ZERO_PULSE;
    block->one_pulse = ROM_ONE_PULSE;
    block->used_bits_mask = get_bits_mask(8);
}

static Tape_Block* add_block(BlockList* list)
{
    Tape_Block* blocks = array_reserve(list->blocks, &list->capacity, list->count + 1, sizeof(Tape_Block));
    if (blocks == NULL)
    {
        return NULL;
    }
    list->blocks = blocks;

    Tape_Block* block = &list->blocks[list->count++];
    memset(block, 0, sizeof(Tape_Block));
    return block;
}

static void free_blocks(Tape_Block* blocks, int count)
{
    for (int i = 0; i < count; i++)
    {
        free(blocks[i].pulses);
    }
    free(blocks);
}

static Tape_LoadResult read_file(const char* file_name, uint8_t** buffer, size_t* length)
{
    switch (File_read(file_name, Paths_has_file_extension(file_name, "wav") ? MAX_WAV_FILE_SIZE : MAX_FILE_SIZE, buffer, length))
    {
        case FILE_READ_OK:            return TAPE_LOAD_OK;
        case FILE_READ_ERR_OPEN:      return TAPE_LOAD_ERR_OPEN;
        case FILE_READ_ERR_EMPTY:     return TAPE_LOAD_ERR_EMPTY;
        case FILE_READ_ERR_TOO_BIG:   return TAPE_LOAD_ERR_TOO_BIG;
        case FILE_READ_ERR_NO_MEMORY: return TAPE_LOAD_ERR_NO_MEMORY;
        default:                      return TAPE_LOAD_ERR_READ;
    }
}

static Tape_LoadResult parse_tap(const uint8_t* buffer, size_t length, BlockList* list)
{
    size_t index = 0;

    while (index < length)
    {
        if (length - index < 2)
        {
            return TAPE_LOAD_ERR_TRUNCATED;
        }

        const uint32_t block_length = bytes_read16(buffer + index);
        index += 2;

        if (length - index < block_length)
        {
            return TAPE_LOAD_ERR_TRUNCATED;
        }

        Tape_Block* block = add_block(list);
        if (block == NULL)
        {
            return TAPE_LOAD_ERR_NO_MEMORY;
        }

        block->type = TAPE_BLOCK_STANDARD;
        block->data = buffer + index;
        block->data_length = block_length;
        block->pause_ms = ROM_PAUSE_MS;
        set_rom_timings(block);
        describe_data(block, "Standard Speed Data Block", 0);

        index += block_length;
    }

    return TAPE_LOAD_OK;
}

static bool tzx_block_size(uint8_t id, const uint8_t* p, size_t available, size_t* fixed, size_t* variable)
{
    *variable = 0;

    switch (id)
    {
        case TAPE_BLOCK_STANDARD:           *fixed = 4;  break;
        case TAPE_BLOCK_TURBO:              *fixed = 18; break;
        case TAPE_BLOCK_PURE_TONE:          *fixed = 4;  break;
        case TAPE_BLOCK_PULSE_SEQUENCE:     *fixed = 1;  break;
        case TAPE_BLOCK_PURE_DATA:          *fixed = 10; break;
        case TAPE_BLOCK_DIRECT_RECORDING:   *fixed = 8;  break;
        case TAPE_BLOCK_PAUSE:              *fixed = 2;  break;
        case TAPE_BLOCK_GROUP_START:        *fixed = 1;  break;
        case TAPE_BLOCK_GROUP_END:          *fixed = 0;  break;
        case TAPE_BLOCK_JUMP:               *fixed = 2;  break;
        case TAPE_BLOCK_LOOP_START:         *fixed = 2;  break;
        case TAPE_BLOCK_LOOP_END:           *fixed = 0;  break;
        case TAPE_BLOCK_CALL_SEQUENCE:      *fixed = 2;  break;
        case TAPE_BLOCK_RETURN:             *fixed = 0;  break;
        case TAPE_BLOCK_SELECT:             *fixed = 2;  break;
        case TAPE_BLOCK_TEXT:               *fixed = 1;  break;
        case TAPE_BLOCK_MESSAGE:            *fixed = 2;  break;
        case TAPE_BLOCK_ARCHIVE_INFO:       *fixed = 2;  break;
        case TAPE_BLOCK_HARDWARE_TYPE:      *fixed = 1;  break;
        case TAPE_BLOCK_EMULATION_INFO:     *fixed = 8;  break;
        case TAPE_BLOCK_CUSTOM_INFO:        *fixed = 20; break;
        case TAPE_BLOCK_SNAPSHOT:           *fixed = 4;  break;
        case TAPE_BLOCK_GLUE:               *fixed = 9;  break;
        default:                            *fixed = 4;  break;
    }

    if (available < *fixed)
    {
        return false;
    }

    switch (id)
    {
        case TAPE_BLOCK_STANDARD:           *variable = bytes_read16(p + 2);   break;
        case TAPE_BLOCK_TURBO:              *variable = bytes_read24(p + 15);  break;
        case TAPE_BLOCK_PULSE_SEQUENCE:     *variable = p[0] * 2u;             break;
        case TAPE_BLOCK_PURE_DATA:          *variable = bytes_read24(p + 7);   break;
        case TAPE_BLOCK_DIRECT_RECORDING:   *variable = bytes_read24(p + 5);   break;
        case TAPE_BLOCK_GROUP_START:        *variable = p[0];                  break;
        case TAPE_BLOCK_CALL_SEQUENCE:      *variable = bytes_read16(p) * 2u;  break;
        case TAPE_BLOCK_SELECT:             *variable = bytes_read16(p);       break;
        case TAPE_BLOCK_TEXT:               *variable = p[0];                  break;
        case TAPE_BLOCK_MESSAGE:            *variable = p[1];                  break;
        case TAPE_BLOCK_ARCHIVE_INFO:       *variable = bytes_read16(p);       break;
        case TAPE_BLOCK_HARDWARE_TYPE:      *variable = p[0] * 3u;             break;
        case TAPE_BLOCK_CUSTOM_INFO:        *variable = bytes_read32(p + 16);  break;
        case TAPE_BLOCK_SNAPSHOT:           *variable = bytes_read24(p + 1);   break;
        case TAPE_BLOCK_PURE_TONE:
        case TAPE_BLOCK_PAUSE:
        case TAPE_BLOCK_GROUP_END:
        case TAPE_BLOCK_JUMP:
        case TAPE_BLOCK_LOOP_START:
        case TAPE_BLOCK_LOOP_END:
        case TAPE_BLOCK_RETURN:
        case TAPE_BLOCK_EMULATION_INFO:
        case TAPE_BLOCK_GLUE:                                                  break;
        default:                            *variable = bytes_read32(p);       break;
    }

    return true;
}

static void fill_tzx_block(Tape_Block* block, uint8_t id, const uint8_t* p, const uint8_t* v, uint32_t variable, int indentation)
{
    char text[TAPE_DESCRIPTION_SIZE];

    block->type = (Tape_BlockType)id;

    switch (id)
    {
        case TAPE_BLOCK_STANDARD:
            block->pause_ms = bytes_read16(p);
            block->data = v;
            block->data_length = variable;
            set_rom_timings(block);
            describe_data(block, "Standard Speed Data Block", indentation);
            break;

        case TAPE_BLOCK_TURBO:
            block->pilot_pulse = bytes_read16(p);
            block->sync1_pulse = bytes_read16(p + 2);
            block->sync2_pulse = bytes_read16(p + 4);
            block->zero_pulse = bytes_read16(p + 6);
            block->one_pulse = bytes_read16(p + 8);
            block->pilot_count = bytes_read16(p + 10);
            block->used_bits_mask = get_bits_mask(p[12]);
            block->pause_ms = bytes_read16(p + 13);
            block->data = v;
            block->data_length = variable;
            describe_data(block, "Turbo Speed Data Block", indentation);
            break;

        case TAPE_BLOCK_PURE_TONE:
            block->pilot_pulse = bytes_read16(p);
            block->pilot_count = bytes_read16(p + 2);
            describe(block, indentation, "Pure tone: %u pulses", block->pilot_count);
            break;

        case TAPE_BLOCK_PULSE_SEQUENCE:
            block->value = p[0];
            block->data = v;
            block->data_length = variable;
            describe(block, indentation, "Pulse sequence: %d pulses", block->value);
            break;

        case TAPE_BLOCK_PURE_DATA:
            block->zero_pulse = bytes_read16(p);
            block->one_pulse = bytes_read16(p + 2);
            block->used_bits_mask = get_bits_mask(p[4]);
            block->pause_ms = bytes_read16(p + 5);
            block->data = v;
            block->data_length = variable;
            describe_data(block, "Pure Data Block", indentation);
            break;

        case TAPE_BLOCK_DIRECT_RECORDING:
            block->value = bytes_read16(p);
            block->pause_ms = bytes_read16(p + 2);
            block->used_bits_mask = get_bits_mask(p[4]);
            block->data = v;
            block->data_length = variable;
            describe(block, indentation, "Direct recording: %d s", (int)((int64_t)variable * 8 * block->value / TAPE_HZ));
            break;

        case TAPE_BLOCK_CSW_RECORDING:
        case TAPE_BLOCK_GENERALIZED_DATA:
            block->pause_ms = variable >= 2 ? bytes_read16(v) : 0;
            block->data = v;
            block->data_length = variable;
            describe(block, indentation, "Generalized data");
            break;

        case TAPE_BLOCK_PAUSE:
            block->pause_ms = bytes_read16(p);
            if (block->pause_ms)
            {
                describe(block, indentation, "Pause: %u ms", block->pause_ms);
            }
            else
            {
                describe(block, indentation, "Stop the tape");
            }
            break;

        case TAPE_BLOCK_GROUP_START:
            set_text(text, v, variable);
            describe(block, indentation, "%s", text[0] ? text : "Group");
            break;

        case TAPE_BLOCK_JUMP:
            block->value = (int16_t)bytes_read16(p);
            describe(block, indentation, "Jump: %+d blocks", block->value);
            break;

        case TAPE_BLOCK_LOOP_START:
            block->value = bytes_read16(p);
            describe(block, indentation, "Loop: %d times", block->value);
            break;

        case TAPE_BLOCK_CALL_SEQUENCE:
            block->value = bytes_read16(p);
            block->data = v;
            block->data_length = variable;
            describe(block, indentation, "Call sequence: %d calls", block->value);
            break;

        case TAPE_BLOCK_SELECT:
        case TAPE_BLOCK_ARCHIVE_INFO:
        case TAPE_BLOCK_HARDWARE_TYPE:
        case TAPE_BLOCK_CUSTOM_INFO:
            block->data = v;
            block->data_length = variable;
            describe(block, indentation, id == TAPE_BLOCK_SELECT ? "Select block" : id == TAPE_BLOCK_ARCHIVE_INFO ? "Archive info" : id == TAPE_BLOCK_HARDWARE_TYPE ? "Hardware type" : "Custom info");
            break;

        case TAPE_BLOCK_SET_LEVEL:
            block->value = variable >= 1 ? v[0] : 0;
            describe(block, indentation, "Set signal level: %s", block->value ? "high" : "low");
            break;

        case TAPE_BLOCK_TEXT:
            set_text(text, v, variable);
            describe(block, indentation, "%s", text);
            break;

        case TAPE_BLOCK_MESSAGE:
            block->value = p[0];
            set_text(text, v, variable);
            describe(block, indentation, "%s", text);
            break;

        case TAPE_BLOCK_GROUP_END:  describe(block, indentation, "Group end");           break;
        case TAPE_BLOCK_LOOP_END:   describe(block, indentation, "Loop end");            break;
        case TAPE_BLOCK_RETURN:     describe(block, indentation, "Return");              break;
        case TAPE_BLOCK_STOP_48K:   describe(block, indentation, "Stop the tape (48K)"); break;
        case TAPE_BLOCK_GLUE:       describe(block, indentation, "Glue");                break;

        default:
            describe(block, indentation, "Unsupported block 0x%02x", id);
            break;
    }
}

// The pulses of a CSW recording or of generalized data, taken from the ones that the tape can still have
static Tape_LoadResult read_pulses(Tape_Block* block, int indentation, uint32_t* pulses_left)
{
    const bool is_csw = block->type == TAPE_BLOCK_CSW_RECORDING;

    Tape_Pulses pulses;
    switch (is_csw ? Tape_pulses_read_csw(block->data, block->data_length, *pulses_left, &pulses)
                   : Tape_pulses_read_generalized(block->data, block->data_length, *pulses_left, &pulses))
    {
        case TAPE_PULSES_OK:            break;
        case TAPE_PULSES_ERR_TOO_MANY:  return TAPE_LOAD_ERR_TOO_BIG;
        case TAPE_PULSES_ERR_NO_MEMORY: return TAPE_LOAD_ERR_NO_MEMORY;
        default:                        return TAPE_LOAD_ERR_TRUNCATED;
    }

    block->pulses = pulses.items;
    block->pulse_count = pulses.count;
    block->value = (int)(pulses.tacts / (TAPE_HZ / 1000));
    *pulses_left -= pulses.count;

    if (is_csw)
    {
        describe(block, indentation, "CSW recording: %d s", block->value / 1000);
    }
    return TAPE_LOAD_OK;
}

static Tape_LoadResult parse_tzx(const uint8_t* buffer, size_t length, BlockList* list)
{
    if (length < TZX_HEADER_SIZE || buffer[TZX_SIGNATURE_SIZE] != TZX_MAJOR_VERSION)
    {
        return TAPE_LOAD_ERR_BAD_HEADER;
    }

    int indentation = 0;
    uint32_t pulses_left = MAX_PULSES;
    size_t index = TZX_HEADER_SIZE;
    while (index < length)
    {
        const uint8_t id = buffer[index++];
        const uint8_t* p = buffer + index;

        size_t fixed;
        size_t variable;

        if (!tzx_block_size(id, p, length - index, &fixed, &variable) || length - index - fixed < variable)
        {
            return TAPE_LOAD_ERR_TRUNCATED;
        }

        Tape_Block* block = add_block(list);
        if (block == NULL)
        {
            return TAPE_LOAD_ERR_NO_MEMORY;
        }

        if ((id == TAPE_BLOCK_GROUP_END || id == TAPE_BLOCK_LOOP_END) && indentation >= INDENTATION)
        {
            indentation -= INDENTATION;
        }

        fill_tzx_block(block, id, p, p + fixed, (uint32_t)variable, indentation);

        if (id == TAPE_BLOCK_CSW_RECORDING || id == TAPE_BLOCK_GENERALIZED_DATA)
        {
            const Tape_LoadResult result = read_pulses(block, indentation, &pulses_left);
            if (result != TAPE_LOAD_OK)
            {
                return result;
            }
        }

        if (id == TAPE_BLOCK_GROUP_START || id == TAPE_BLOCK_LOOP_START)
        {
            indentation += INDENTATION;
        }

        index += fixed + variable;
    }

    return TAPE_LOAD_OK;
}

static Tape_LoadResult get_wav_load_result(Tape_WavResult result)
{
    switch (result)
    {
        case TAPE_WAV_OK:            return TAPE_LOAD_OK;
        case TAPE_WAV_ERR_HEADER:    return TAPE_LOAD_ERR_BAD_HEADER;
        case TAPE_WAV_ERR_NO_MEMORY: return TAPE_LOAD_ERR_NO_MEMORY;
        default:                     return TAPE_LOAD_ERR_WAV_FORMAT;
    }
}

static Tape_LoadResult get_pzx_load_result(Tape_PzxResult result)
{
    switch (result)
    {
        case TAPE_PZX_OK:            return TAPE_LOAD_OK;
        case TAPE_PZX_ERR_HEADER:    return TAPE_LOAD_ERR_BAD_HEADER;
        case TAPE_PZX_ERR_TOO_BIG:   return TAPE_LOAD_ERR_TOO_BIG;
        case TAPE_PZX_ERR_NO_MEMORY: return TAPE_LOAD_ERR_NO_MEMORY;
        default:                     return TAPE_LOAD_ERR_TRUNCATED;
    }
}

static Tape_LoadResult get_csw_load_result(Tape_CswResult result)
{
    switch (result)
    {
        case TAPE_CSW_OK:            return TAPE_LOAD_OK;
        case TAPE_CSW_ERR_HEADER:    return TAPE_LOAD_ERR_BAD_HEADER;
        case TAPE_CSW_ERR_EMPTY:     return TAPE_LOAD_ERR_EMPTY;
        case TAPE_CSW_ERR_TOO_BIG:   return TAPE_LOAD_ERR_TOO_BIG;
        case TAPE_CSW_ERR_NO_MEMORY: return TAPE_LOAD_ERR_NO_MEMORY;
        default:                     return TAPE_LOAD_ERR_TRUNCATED;
    }
}

// Replaces a .wav, a .pzx or a .csw by the .tzx made from it. The others stay as they are
static Tape_LoadResult convert_to_tzx(uint8_t** buffer, size_t* length)
{
    uint8_t* tzx = NULL;
    size_t tzx_length = 0;

    Tape_LoadResult result = TAPE_LOAD_OK;
    if (Tape_wav_is_wav(*buffer, *length))
    {
        result = get_wav_load_result(Tape_wav_to_tzx(*buffer, *length, &tzx, &tzx_length));
    }
    else if (Tape_pzx_is_pzx(*buffer, *length))
    {
        result = get_pzx_load_result(Tape_pzx_to_tzx(*buffer, *length, &tzx, &tzx_length));
    }
    else if (Tape_csw_is_csw(*buffer, *length))
    {
        result = get_csw_load_result(Tape_csw_to_tzx(*buffer, *length, &tzx, &tzx_length));
    }

    if (tzx != NULL)
    {
        free(*buffer);
        *buffer = tzx;
        *length = tzx_length;
    }
    return result;
}

Tape_Image* Tape_read_file(const char* file_name, Tape_LoadResult* result)
{
    uint8_t* buffer = NULL;
    size_t length = 0;

    *result = read_file(file_name, &buffer, &length);

    // A new tape, still without blocks
    const bool is_new = *result == TAPE_LOAD_ERR_EMPTY && Paths_has_file_extension(file_name, "tap");
    if (*result != TAPE_LOAD_OK && !is_new)
    {
        return NULL;
    }

    if (!is_new)
    {
        *result = convert_to_tzx(&buffer, &length);
        if (*result != TAPE_LOAD_OK)
        {
            free(buffer);
            return NULL;
        }
    }

    BlockList list = { NULL, 0, 0 };

    if (length >= TZX_SIGNATURE_SIZE && memcmp(buffer, TZX_SIGNATURE, TZX_SIGNATURE_SIZE) == 0)
    {
        *result = parse_tzx(buffer, length, &list);
    }
    else
    {
        *result = parse_tap(buffer, length, &list);
    }

    if (*result == TAPE_LOAD_OK && list.count == 0 && !is_new)
    {
        *result = TAPE_LOAD_ERR_EMPTY;
    }

    // The image keeps its own copy of the file name
    Tape_Image* image = *result == TAPE_LOAD_OK ? malloc(sizeof(Tape_Image)) : NULL;
    char* name = image != NULL ? string_copy(file_name) : NULL;
    if (*result == TAPE_LOAD_OK && name == NULL)
    {
        *result = TAPE_LOAD_ERR_NO_MEMORY;
    }

    if (*result != TAPE_LOAD_OK)
    {
        free(image);
        free_blocks(list.blocks, list.count);
        free(buffer);
        return NULL;
    }

    image->blocks = list.blocks;
    image->block_count = list.count;
    image->data = buffer;
    image->file_name = name;
    return image;
}

void Tape_free_image(Tape_Image* image)
{
    if (image != NULL)
    {
        free_blocks(image->blocks, image->block_count);
        free(image->data);
        free(image->file_name);
        free(image);
    }
}

void Tape_insert(Tape_Image* image)
{
    Tape_eject();

    Tape_blocks = image->blocks;
    Tape_block_count = image->block_count;
    Tape_data = image->data;
    Tape_file_name = image->file_name;
    free(image);

    Tape_player_build_block_list();
}

void Tape_eject(void)
{
    free_blocks(Tape_blocks, Tape_block_count);
    free(Tape_data);
    free(Tape_file_name);
    Tape_blocks = NULL;
    Tape_block_count = 0;
    Tape_data = NULL;
    Tape_file_name = NULL;
    Tape_player_clean_up();
}

void Tape_clean_up(void)
{
    Tape_eject();
}

bool Tape_block_is_rom_loader_header(const Tape_Block* block)
{
    return (block->type == TAPE_BLOCK_STANDARD || block->type == TAPE_BLOCK_TURBO) && holds_rom_header(block);
}

bool Tape_block_is_rom_loader_data(const Tape_Block* block)
{
    return (block->type == TAPE_BLOCK_STANDARD || block->type == TAPE_BLOCK_TURBO) && block->data_length >= 2 && block->data[0] >= FLAG_DATA;
}

bool Tape_block_loads_bytes(const Tape_Block* block)
{
    return (block->type == TAPE_BLOCK_STANDARD || block->type == TAPE_BLOCK_TURBO) || block->type == TAPE_BLOCK_PURE_DATA;
}

int Tape_read_archive_info(const Tape_Block* block, Tape_ArchiveText* texts, int max_count)
{
    if (block->type != TAPE_BLOCK_ARCHIVE_INFO || block->data_length < 1)
    {
        return 0;
    }

    // A count, then an id, a length and the text of each one
    const uint8_t* p = block->data;
    const uint8_t* end = block->data + block->data_length;
    const int count = *p++;

    int read = 0;
    for (int i = 0; i < count && read < max_count && end - p >= 2; i++)
    {
        const uint8_t id = p[0];
        size_t length = p[1];
        p += 2;
        if (length > (size_t)(end - p))
        {
            length = (size_t)(end - p);
        }

        Tape_ArchiveText* entry = &texts[read++];
        entry->label = id < sizeof(ARCHIVE_TEXT_LABELS) / sizeof(ARCHIVE_TEXT_LABELS[0]) ? ARCHIVE_TEXT_LABELS[id] : id == ARCHIVE_TEXT_COMMENT ? "Comments" : "Info";

        // Line breaks are CR, sometimes followed by LF
        size_t j = 0;
        for (size_t k = 0; k < length && j < TAPE_ARCHIVE_TEXT_SIZE - 1; k++)
        {
            if (p[k] >= 0x20 && p[k] < 0x7f)
            {
                entry->text[j++] = (char)p[k];
            }
            else if (p[k] == '\r' || (p[k] == '\n' && (k == 0 || p[k - 1] != '\r')))
            {
                entry->text[j++] = '\n';
            }
        }
        while (j > 0 && entry->text[j - 1] == '\n')
        {
            j--;
        }
        entry->text[j] = '\0';

        p += length;
    }

    return read;
}
