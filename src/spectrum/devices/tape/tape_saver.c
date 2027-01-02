#include "tape_saver.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compiler.h"
#include "z80.h"
#include "ula.h"
#include "io.h"
#include "memory.h"
#include "models.h"
#include "rzx.h"
#include "rewind.h"
#include "paths.h"
#include "archive.h"
#include "bytes.h"
#include "platform.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SIGNATURE_SIZE       8
#define WAV_SIGNATURE        "RIFF"
#define PZX_SIGNATURE        "PZXT"
#define CSW_SIGNATURE        "Comp"
#define OTHER_SIGNATURE_SIZE 4
#define TZX_HEADER           "ZXTape!\x1a\x01\x14" // Version 1.20
#define TZX_HEADER_SIZE      10
#define TZX_STANDARD_BLOCK   0x10
#define TZX_BLOCK_START_SIZE 3 // Type and pause
#define PAUSE_MS             1000

#define LENGTH_SIZE          2
#define FLAG_SIZE            1
#define PARITY_SIZE          1
#define HEADER_FLAG          0x00
#define HEADER_SIZE          17
#define HEADER_LENGTH_OFFSET 11

// SA-BYTES counts with DE down from the length plus the flag, and ends when D is 0xff: from this length it only saves the flag
#define FLAG_ONLY_LENGTH     0xff00

#define PORT_FE_MIC          0x08
#define SAMPLE_LEVEL         3000 // The one of the tapes that load

// The state at the end of SA-BYTES, after the last bit
#define END_PORT             0x0efe
#define END_PORT_DATA        0x0e
#define END_AF               0x0051 // INC A of 0xff, with the carry of the key BREAK, not pressed
#define END_AF_              0x0dba // Of the last pulse of the pilot tone
#define END_BC               0x000e

// As it's written in the file: its length, the flag, the bytes and the parity
typedef struct
{
    uint8_t* data;
    size_t size;
} Block;

char Tape_saver_file_name[PATHS_SIZE] = "";
bool Tape_saver_is_saving = false;

static bool replace_file = false;
static bool is_tzx = false;               // The format of the file
static Block current_block = { NULL, 0 }; // The one being saved
static Block* blocks = NULL;              // The finished ones
static int block_count = 0;
static int skipped_data_length = -1;      // The one of the data whose header was discarded, or -1

static bool is_header(const Block* block)
{
    return block->size == LENGTH_SIZE + FLAG_SIZE + HEADER_SIZE + PARITY_SIZE && block->data[LENGTH_SIZE] == HEADER_FLAG;
}

static void free_current_block(void)
{
    free(current_block.data);
    current_block = (Block){ NULL, 0 };
}

static void free_first_blocks(int count)
{
    if (count == 0)
    {
        return;
    }

    for (int i = 0; i < count; i++)
    {
        free(blocks[i].data);
    }

    block_count -= count;
    memmove(blocks, blocks + count, block_count * sizeof(Block));

    if (block_count == 0)
    {
        free(blocks);
        blocks = NULL;
    }
}

// The first bytes of a file, which must be long enough
static bool starts_with(FILE* file, const char* text, size_t length)
{
    char start[SIGNATURE_SIZE];
    return fseek(file, 0, SEEK_SET) == 0 && fread(start, 1, length, file) == length && memcmp(start, text, length) == 0;
}

// The block, after what a .tzx needs before it
static bool write_data(FILE* file, const Block* block, bool new_file)
{
    if (is_tzx)
    {
        if (new_file && fwrite(TZX_HEADER, 1, TZX_HEADER_SIZE, file) != TZX_HEADER_SIZE)
        {
            return false;
        }

        uint8_t start[TZX_BLOCK_START_SIZE] = { TZX_STANDARD_BLOCK };
        bytes_write16(start + 1, PAUSE_MS);
        if (fwrite(start, 1, sizeof(start), file) != sizeof(start))
        {
            return false;
        }
    }

    return fwrite(block->data, 1, block->size, file) == block->size;
}

static bool write_block(const Block* block)
{
    FILE* file = Platform_open_file(Tape_saver_file_name, replace_file ? "wb" : "ab");
    if (file == NULL)
    {
        return false;
    }

    const long start = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    const bool written = start >= 0 && write_data(file, block, replace_file);
    replace_file = false;

    // The last bytes are written when the file is closed
    const bool closed = fclose(file) == 0;
    if (written && closed)
    {
        return true;
    }

    // A part of a block at its end would make the whole tape unreadable
    if (start >= 0)
    {
        Platform_truncate_file(Tape_saver_file_name, start);
    }
    return false;
}

void Tape_saver_start_block(void)
{
    // The frames that are only drawn leave no trace
    if (Rewind_previewing)
    {
        return;
    }

    free_current_block();
    Tape_saver_is_saving = true;

    // What a recording saves was already saved when it was recorded
    if (Rzx_playing)
    {
        return;
    }

    const uint8_t flag = Z80_registers.af.b.h;
    const uint16_t start = Z80_registers.ix.w;
    const uint16_t length = Z80_registers.de.w;

    const bool skipped = flag != HEADER_FLAG && length == skipped_data_length;
    skipped_data_length = -1;
    if (skipped)
    {
        return;
    }

    const bool flag_only = length >= FLAG_ONLY_LENGTH;
    const size_t block_length = flag_only ? FLAG_SIZE : (size_t)(FLAG_SIZE + length + PARITY_SIZE);

    uint8_t* data = malloc(LENGTH_SIZE + block_length);
    if (data == NULL)
    {
        return;
    }

    bytes_write16(data, (uint32_t)block_length);
    data[LENGTH_SIZE] = flag;

    if (!flag_only)
    {
        uint8_t* bytes = data + LENGTH_SIZE + FLAG_SIZE;
        uint8_t parity = flag;
        for (int i = 0; i < length; i++)
        {
            bytes[i] = Memory_read((uint16_t)(start + i));
            parity ^= bytes[i];
        }
        bytes[length] = parity;
    }

    current_block = (Block){ data, LENGTH_SIZE + block_length };
}

void Tape_saver_end_block(void)
{
    Tape_saver_is_saving = false;

    if (current_block.data == NULL)
    {
        return;
    }

    Block* new_blocks = realloc(blocks, (block_count + 1) * sizeof(Block));
    if (new_blocks == NULL)
    {
        free_current_block();
        return;
    }

    blocks = new_blocks;
    blocks[block_count++] = current_block;
    current_block = (Block){ NULL, 0 };
}

void Tape_saver_cancel_block(void)
{
    Tape_saver_is_saving = false;
    skipped_data_length = -1;
    free_current_block();
}

// The registers are the ones that the CPU has there after saving the block (but R)
void Tape_saver_save_instantly(void)
{
    const uint16_t length = Z80_registers.de.w;
    const uint8_t flag = Z80_registers.af.b.h;

    Tape_saver_start_block();
    Tape_saver_end_block();

    if (length < FLAG_ONLY_LENGTH)
    {
        Z80_registers.ix.w += (uint16_t)(length + 1);
        Z80_registers.de.w = 0xffff;
        Z80_registers.hl.w = 0;
    }
    else
    {
        Z80_registers.hl.w = (uint16_t)(flag << 8);
    }

    Z80_registers.af.w = END_AF;
    Z80_registers.af_.w = END_AF_;
    Z80_registers.bc.w = END_BC;
    Z80_registers.iff1 = false;
    Z80_registers.iff2 = false;
    Z80_registers.pc.w = TAPE_SAVER_END_ADDRESS;

    // The colour of the border and the level of the MIC output
    IO_write(END_PORT, END_PORT_DATA);
}

// The MIC output is too weak for the speaker of the models but the Inves, where the beeper has it
int16_t Tape_saver_get_sample(void)
{
    return Model_current->id != MODEL_INVES_SPECTRUM_PLUS_ID && (ULA_port_data & PORT_FE_MIC) ? SAMPLE_LEVEL : 0;
}

bool Tape_saver_has_blocks(void)
{
    return block_count > 0 || current_block.data != NULL;
}

bool Tape_saver_is_header_first(void)
{
    const Block* first = block_count > 0 ? &blocks[0] : &current_block;
    return first->data != NULL && is_header(first);
}

void Tape_saver_discard(void)
{
    const Block* last = current_block.data != NULL ? &current_block : (block_count > 0 ? &blocks[block_count - 1] : NULL);
    if (last != NULL && is_header(last))
    {
        skipped_data_length = bytes_read16(last->data + LENGTH_SIZE + FLAG_SIZE + HEADER_LENGTH_OFFSET);
    }

    free_current_block();
    free_first_blocks(block_count);
}

bool Tape_saver_can_write(const char* file_name)
{
    // The whole extension: a .tap.gz is packed
    const char* extension = Paths_get_file_extension(file_name);
    if (extension == NULL || (_stricmp(extension, "tap") != 0 && _stricmp(extension, "tzx") != 0) || Archive_get_zip_entry(file_name) != NULL)
    {
        return false;
    }

    // Opened for writing, but nothing changes
    FILE* file = Platform_open_file(file_name, "r+b");
    if (file == NULL)
    {
        return false;
    }

    // The format of a tape is the one of its contents, not of its name
    const bool is_other = starts_with(file, WAV_SIGNATURE, OTHER_SIGNATURE_SIZE) || starts_with(file, PZX_SIGNATURE, OTHER_SIGNATURE_SIZE) ||
                          starts_with(file, CSW_SIGNATURE, OTHER_SIGNATURE_SIZE);
    fclose(file);
    return !is_other;
}

void Tape_saver_set_file(const char* file_name, bool replace)
{
    snprintf(Tape_saver_file_name, sizeof(Tape_saver_file_name), "%s", file_name);
    replace_file = replace;
    is_tzx = false;

    if (replace)
    {
        is_tzx = Paths_has_file_extension(file_name, "tzx");
        return;
    }

    FILE* file = file_name[0] ? Platform_open_file(file_name, "rb") : NULL;
    if (file != NULL)
    {
        is_tzx = starts_with(file, TZX_HEADER, SIGNATURE_SIZE);
        fclose(file);
    }
}

Tape_SaverResult Tape_saver_write(void)
{
    if (!Tape_saver_file_name[0] || block_count == 0)
    {
        return TAPE_SAVER_NOTHING;
    }

    Tape_SaverResult result = TAPE_SAVER_NOTHING;
    while (block_count > 0)
    {
        if (!write_block(&blocks[0]))
        {
            Tape_saver_file_name[0] = '\0';
            return TAPE_SAVER_ERR_WRITE;
        }

        result = is_header(&blocks[0]) ? TAPE_SAVER_HEADER_SAVED : TAPE_SAVER_SAVED;
        free_first_blocks(1);
    }

    return result;
}

void Tape_saver_clean_up(void)
{
    Tape_saver_cancel_block();
    free_first_blocks(block_count);
}
