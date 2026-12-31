#ifndef TAPE_H
#define TAPE_H

#include <stdint.h>
#include <stdbool.h>

#define TAPE_DESCRIPTION_SIZE 64

typedef enum
{
    TAPE_BLOCK_STANDARD         = 0x10,
    TAPE_BLOCK_TURBO            = 0x11,
    TAPE_BLOCK_PURE_TONE        = 0x12,
    TAPE_BLOCK_PULSE_SEQUENCE   = 0x13,
    TAPE_BLOCK_PURE_DATA        = 0x14,
    TAPE_BLOCK_DIRECT_RECORDING = 0x15,
    TAPE_BLOCK_C64_ROM          = 0x16,
    TAPE_BLOCK_C64_TURBO        = 0x17,
    TAPE_BLOCK_CSW_RECORDING    = 0x18,
    TAPE_BLOCK_GENERALIZED_DATA = 0x19,
    TAPE_BLOCK_PAUSE            = 0x20,
    TAPE_BLOCK_GROUP_START      = 0x21,
    TAPE_BLOCK_GROUP_END        = 0x22,
    TAPE_BLOCK_JUMP             = 0x23,
    TAPE_BLOCK_LOOP_START       = 0x24,
    TAPE_BLOCK_LOOP_END         = 0x25,
    TAPE_BLOCK_CALL_SEQUENCE    = 0x26,
    TAPE_BLOCK_RETURN           = 0x27,
    TAPE_BLOCK_SELECT           = 0x28,
    TAPE_BLOCK_STOP_48K         = 0x2a,
    TAPE_BLOCK_SET_LEVEL        = 0x2b,
    TAPE_BLOCK_TEXT             = 0x30,
    TAPE_BLOCK_MESSAGE          = 0x31,
    TAPE_BLOCK_ARCHIVE_INFO     = 0x32,
    TAPE_BLOCK_HARDWARE_TYPE    = 0x33,
    TAPE_BLOCK_EMULATION_INFO   = 0x34,
    TAPE_BLOCK_CUSTOM_INFO      = 0x35,
    TAPE_BLOCK_SNAPSHOT         = 0x40,
    TAPE_BLOCK_GLUE             = 0x5a
} Tape_BlockType;

typedef struct
{
    Tape_BlockType type;
    uint16_t pilot_pulse;
    uint16_t pilot_count;
    uint16_t sync1_pulse;
    uint16_t sync2_pulse;
    uint16_t zero_pulse;
    uint16_t one_pulse;
    uint8_t used_bits_mask;
    uint16_t pause_ms;
    int value;
    const uint8_t* data;
    uint32_t data_length;
    uint32_t* pulses; // Only of the CSW recordings and the generalized data (tape_pulses.h)
    uint32_t pulse_count;
    char description[TAPE_DESCRIPTION_SIZE];
} Tape_Block;

// The texts of an archive info block, with their lines separated by '\n'
#define TAPE_ARCHIVE_TEXT_MAX  16
#define TAPE_ARCHIVE_TEXT_SIZE 256

typedef struct
{
    const char* label;
    char text[TAPE_ARCHIVE_TEXT_SIZE];
} Tape_ArchiveText;

typedef enum
{
    TAPE_LOAD_OK,
    TAPE_LOAD_ERR_OPEN,
    TAPE_LOAD_ERR_READ,
    TAPE_LOAD_ERR_NO_MEMORY,
    TAPE_LOAD_ERR_TOO_BIG,
    TAPE_LOAD_ERR_EMPTY,
    TAPE_LOAD_ERR_BAD_HEADER,
    TAPE_LOAD_ERR_TRUNCATED,
    TAPE_LOAD_ERR_WAV_FORMAT
} Tape_LoadResult;

typedef struct
{
    Tape_Block* blocks;
    int block_count;
    uint8_t* data;
    char* file_name;
} Tape_Image;

extern Tape_Block* Tape_blocks;
extern int Tape_block_count;
extern uint8_t* Tape_data;
extern char* Tape_file_name;

Tape_Image* Tape_read_file(const char* file_name, Tape_LoadResult* result);
void Tape_free_image(Tape_Image* image);
void Tape_insert(Tape_Image* image);
void Tape_eject(void);
void Tape_clean_up(void);
bool Tape_block_is_rom_loader_header(const Tape_Block* block);
bool Tape_block_is_rom_loader_data(const Tape_Block* block);
bool Tape_block_loads_bytes(const Tape_Block* block);
int Tape_read_archive_info(const Tape_Block* block, Tape_ArchiveText* texts, int max_count);

#endif
