#include "sd_card.h"

#include <stdio.h>
#include <string.h>
#include "folder_card.h"
#include "platform.h"
#include "paths.h"
#include "rewind.h"
#include "ula.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define NO_DATA                     0xff // The bus without anything to say

#define COMMAND_START_MASK          0xc0
#define COMMAND_START               0x40
#define COMMAND_NUMBER_MASK         0x3f

// The commands of the specification ("SPI mode"). The application ones come after an APP_COMMAND
#define COMMAND_GO_IDLE             0
#define COMMAND_SEND_OP_COND        1
#define COMMAND_SEND_IF_COND        8
#define COMMAND_SEND_CSD            9
#define COMMAND_SEND_CID            10
#define COMMAND_STOP_TRANSMISSION   12
#define COMMAND_SEND_STATUS         13
#define COMMAND_SET_BLOCK_LENGTH    16
#define COMMAND_READ_BLOCK          17
#define COMMAND_READ_BLOCKS         18
#define COMMAND_WRITE_BLOCK         24
#define COMMAND_WRITE_BLOCKS        25
#define COMMAND_APP_COMMAND         55
#define COMMAND_READ_OCR            58
#define COMMAND_CRC_ON_OFF          59
#define APP_COMMAND_SEND_OP_COND    41

#define STATUS_IDLE                 0x01
#define STATUS_ILLEGAL_COMMAND      0x04
#define STATUS_PARAMETER_ERROR      0x40

#define TOKEN_BLOCK                 0xfe
#define TOKEN_WRITE_BLOCKS          0xfc
#define TOKEN_STOP_WRITING          0xfd
#define TOKEN_READ_ERROR            0x01
#define DATA_ACCEPTED               0x05
#define DATA_WRITE_ERROR            0x0d
#define BUSY                        0x00

// The second byte of the status
#define WRITE_ERROR_FAILED          0x04
#define WRITE_ERROR_PROTECTED       0x20
#define WRITE_ERROR_OUT_OF_RANGE    0x80

#define OCR_POWERED_UP              0x80
#define OCR_HIGH_CAPACITY           0x40
#define VOLTAGE_ACCEPTED            0x01

#define CRC_SIZE                    2
#define REGISTER_SIZE               16
#define CSD_UNIT_SECTORS            1024 // The size of a card of high capacity is a count of 512K
#define CSD_UNITS_MAX               0x400000
#define CSD_WRITE_PROTECTED         0x10

#define LIGHT_FRAMES                5

static const uint8_t CID[REGISTER_SIZE - 1] = { 0x00, 'B', 'Z', 'B', 'a', 'd', 'Z', 'X', 0x10, 0x00, 0x00, 0x00, 0x01, 0x01, 0xa1 };

static FILE* file = NULL;
static char path[PATHS_SIZE];
static bool is_folder = false; // Instead of the file
static bool writable = false;
static uint32_t sector_count = 0;
static SD_Card_State card;
static int active_frame = -LIGHT_FRAMES;

static uint8_t get_crc7(const uint8_t* data, int length)
{
    uint8_t crc = 0;
    for (int i = 0; i < length; i++)
    {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
        {
            crc = (uint8_t)((crc & 0x80) ? (crc << 1) ^ (0x09 << 1) : crc << 1);
        }
    }

    return crc | 1; // With the bit that ends it
}

static uint16_t get_crc16(const uint8_t* data, int length)
{
    uint16_t crc = 0;
    for (int i = 0; i < length; i++)
    {
        crc ^= (uint16_t)(data[i] << 8);
        for (int bit = 0; bit < 8; bit++)
        {
            crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
        }
    }

    return crc;
}

static bool read_sector(uint32_t sector, uint8_t* data)
{
    if (is_folder)
    {
        return sector < sector_count && Folder_card_read_sector(sector, data);
    }

    return sector < sector_count && Platform_seek_file(file, (int64_t)sector * SD_CARD_SECTOR_SIZE) && fread(data, 1, SD_CARD_SECTOR_SIZE, file) == SD_CARD_SECTOR_SIZE;
}

// Returns 0, or the bit of the error
static uint8_t write_sector(uint32_t sector, const uint8_t* data)
{
    if (!writable)
    {
        return WRITE_ERROR_PROTECTED;
    }

    if (sector >= sector_count)
    {
        return WRITE_ERROR_OUT_OF_RANGE;
    }

    // The frames that only draw a state of the rewind are going to be forgotten
    if (Rewind_previewing)
    {
        return 0;
    }

    Rewind_clear();
    return Platform_seek_file(file, (int64_t)sector * SD_CARD_SECTOR_SIZE) && fwrite(data, 1, SD_CARD_SECTOR_SIZE, file) == SD_CARD_SECTOR_SIZE ? 0 : WRITE_ERROR_FAILED;
}

static void put(uint8_t data)
{
    card.reply[card.reply_length++] = data;
}

// The data are already in their place, after the token
static void put_block_end(int length)
{
    const uint16_t crc = get_crc16(card.reply + card.reply_length, length);
    card.reply_length += length;
    put((uint8_t)(crc >> 8));
    put((uint8_t)crc);
}

static void put_sector(uint32_t sector)
{
    active_frame = ULA_current_frame;
    put(NO_DATA);

    if (!read_sector(sector, card.reply + card.reply_length + 1))
    {
        put(TOKEN_READ_ERROR);
        card.reading_blocks = false;
        return;
    }

    put(TOKEN_BLOCK);
    put_block_end(SD_CARD_SECTOR_SIZE);
}

// The registers have their own CRC in the last byte
static void put_register(const uint8_t data[REGISTER_SIZE - 1])
{
    put(NO_DATA);
    put(TOKEN_BLOCK);
    memcpy(card.reply + card.reply_length, data, REGISTER_SIZE - 1);
    card.reply[card.reply_length + REGISTER_SIZE - 1] = get_crc7(data, REGISTER_SIZE - 1);
    put_block_end(REGISTER_SIZE);
}

static void put_csd(void)
{
    uint32_t units = sector_count / CSD_UNIT_SECTORS;
    units = units == 0 ? 0 : units > CSD_UNITS_MAX ? CSD_UNITS_MAX - 1 : units - 1;

    // Version 2, 25 MHz and blocks of 512 bytes
    const uint8_t csd[REGISTER_SIZE - 1] =
    {
        0x40, 0x0e, 0x00, 0x32, 0x5b, 0x59, 0x00, (uint8_t)(units >> 16), (uint8_t)(units >> 8), (uint8_t)units, 0x7f, 0x80, 0x0a, 0x40, writable ? 0x00 : CSD_WRITE_PROTECTED
    };
    put_register(csd);
}

static uint8_t get_status(void)
{
    return card.idle ? STATUS_IDLE : 0;
}

static bool is_idle_command(int number)
{
    switch (number)
    {
        case COMMAND_GO_IDLE:
        case COMMAND_SEND_OP_COND:
        case COMMAND_SEND_IF_COND:
        case COMMAND_APP_COMMAND:
        case COMMAND_READ_OCR:
        case COMMAND_CRC_ON_OFF:
            return true;
    }

    return false;
}

static void run_command(void)
{
    const int number = card.command[0] & COMMAND_NUMBER_MASK;
    const uint32_t argument = ((uint32_t)card.command[1] << 24) | ((uint32_t)card.command[2] << 16) | ((uint32_t)card.command[3] << 8) | card.command[4];
    const bool application_command = card.application_command;

    card.application_command = false;
    card.reading_blocks = false;
    card.receiving_blocks = false;
    card.write_tokens_left = 0;
    card.write_bytes_left = 0;
    card.reply_index = 0;
    card.reply_length = 0;
    put(NO_DATA); // The card needs at least a byte to answer

    if (application_command && number == APP_COMMAND_SEND_OP_COND)
    {
        card.idle = false;
        put(get_status());
        return;
    }

    if (card.idle && !is_idle_command(number))
    {
        put(STATUS_IDLE | STATUS_ILLEGAL_COMMAND);
        return;
    }

    switch (number)
    {
        case COMMAND_GO_IDLE:
            card.idle = true;
            put(get_status());
            break;

        case COMMAND_SEND_OP_COND:
            card.idle = false;
            put(get_status());
            break;

        case COMMAND_SEND_IF_COND:
            put(get_status());
            put(0);
            put(0);
            put(VOLTAGE_ACCEPTED);
            put((uint8_t)argument);
            break;

        case COMMAND_SEND_CSD:
            put(get_status());
            put_csd();
            break;

        case COMMAND_SEND_CID:
            put(get_status());
            put_register(CID);
            break;

        case COMMAND_SEND_STATUS:
            put(get_status());
            put(card.write_error);
            card.write_error = 0;
            break;

        case COMMAND_STOP_TRANSMISSION:
        case COMMAND_SET_BLOCK_LENGTH: // Always 512 bytes in a card of high capacity
        case COMMAND_CRC_ON_OFF:
            put(get_status());
            break;

        case COMMAND_READ_BLOCK:
        case COMMAND_READ_BLOCKS:
            if (argument >= sector_count)
            {
                put(STATUS_PARAMETER_ERROR);
                break;
            }
            put(get_status());
            card.reading_blocks = number == COMMAND_READ_BLOCKS;
            card.next_sector = argument + 1;
            put_sector(argument);
            break;

        case COMMAND_WRITE_BLOCK:
        case COMMAND_WRITE_BLOCKS:
            if (argument >= sector_count)
            {
                put(STATUS_PARAMETER_ERROR);
                break;
            }
            put(get_status());
            card.next_sector = argument;
            card.write_error = 0;
            card.receiving_blocks = number == COMMAND_WRITE_BLOCKS;
            card.write_tokens_left = 1;
            break;

        case COMMAND_APP_COMMAND:
            card.application_command = true;
            put(get_status());
            break;

        case COMMAND_READ_OCR:
            put(get_status());
            put(card.idle ? 0 : OCR_POWERED_UP | OCR_HIGH_CAPACITY);
            put(0xff);
            put(0x80);
            put(0x00);
            break;

        default:
            put(get_status() | STATUS_ILLEGAL_COMMAND);
            break;
    }
}

static void start_reply(void)
{
    card.reply_index = 0;
    card.reply_length = 0;
}

// The CRC isn't checked, as in any card until the computer asks for it
static void finish_block(void)
{
    active_frame = ULA_current_frame;

    const uint8_t error = write_sector(card.next_sector++, card.block);
    card.write_error |= error;

    start_reply();
    put(error == 0 ? DATA_ACCEPTED : DATA_WRITE_ERROR);
    put(BUSY);
    card.write_tokens_left = card.receiving_blocks ? 1 : 0;
}

// Returns true if the byte is of a block to write
static bool receive_block(uint8_t data)
{
    if (card.write_bytes_left > 0)
    {
        const int index = SD_CARD_SECTOR_SIZE + CRC_SIZE - card.write_bytes_left;
        if (index < SD_CARD_SECTOR_SIZE)
        {
            card.block[index] = data;
        }

        if (--card.write_bytes_left == 0)
        {
            finish_block();
        }
        return true;
    }

    if (card.write_tokens_left == 0 || card.command_length > 0)
    {
        return false;
    }

    if (data == (card.receiving_blocks ? TOKEN_WRITE_BLOCKS : TOKEN_BLOCK))
    {
        card.write_bytes_left = SD_CARD_SECTOR_SIZE + CRC_SIZE;
        return true;
    }

    if (card.receiving_blocks && data == TOKEN_STOP_WRITING)
    {
        card.write_tokens_left = 0;
        card.receiving_blocks = false;
        start_reply();
        put(NO_DATA);
        put(BUSY);
        return true;
    }

    return false;
}

static void close_file(void)
{
    Folder_card_close();
    is_folder = false;
    if (file != NULL)
    {
        fclose(file);
        file = NULL;
    }
    writable = false;
    sector_count = 0;
}

static bool open_file(bool read_only)
{
    close_file();

    if (Platform_is_folder(path))
    {
        sector_count = Folder_card_open(path);
        is_folder = sector_count != 0;
        return is_folder;
    }

    file = read_only ? NULL : Platform_open_file_to_change(path);
    writable = file != NULL;
    if (file == NULL)
    {
        file = Platform_open_file(path, "rb");
    }

    if (file == NULL)
    {
        return false;
    }

    // Each sector goes to the system at once: nothing is lost if BadZX ends, and what another program sees is right
    setvbuf(file, NULL, _IONBF, 0);

    const int64_t count = Platform_get_file_length(file) / SD_CARD_SECTOR_SIZE;
    sector_count = count > UINT32_MAX ? UINT32_MAX : count < 0 ? 0 : (uint32_t)count;

    uint8_t data[SD_CARD_SECTOR_SIZE];
    if (!read_sector(0, data))
    {
        close_file();
        return false;
    }

    return true;
}

bool SD_card_insert(const char* file_name, bool read_only)
{
    SD_card_eject();
    snprintf(path, sizeof(path), "%s", file_name);
    SD_card_reset();
    return open_file(read_only);
}

void SD_card_eject(void)
{
    if (SD_card_is_inserted())
    {
        Rewind_clear(); // Its states are of a program that had this card
    }
    close_file();
}

bool SD_card_is_inserted(void)
{
    return file != NULL || is_folder;
}

bool SD_card_is_folder(void)
{
    return is_folder;
}

void SD_card_set_read_only(bool read_only)
{
    if (file != NULL)
    {
        open_file(read_only);
        if (writable)
        {
            Rewind_clear(); // In its states, the program remembers the image as it was
        }
    }
}

bool SD_card_is_writable(void)
{
    return writable;
}

uint32_t SD_card_get_sector_count(void)
{
    return sector_count;
}

bool SD_card_is_active(void)
{
    const int frames = ULA_current_frame - active_frame;
    return SD_card_is_inserted() && frames >= 0 && frames < LIGHT_FRAMES;
}

void SD_card_reset(void)
{
    card = (SD_Card_State){ .idle = true };
}

void SD_card_deselect(void)
{
    SD_Card_State state = { .idle = card.idle, .application_command = card.application_command, .write_error = card.write_error };
    if (card.receiving_blocks && card.write_bytes_left == 0) // Between two blocks
    {
        state.receiving_blocks = true;
        state.write_tokens_left = 1;
        state.next_sector = card.next_sector;
    }
    card = state;
}

uint8_t SD_card_transfer(uint8_t data)
{
    if (!SD_card_is_inserted())
    {
        return NO_DATA;
    }

    if (card.reply_index == card.reply_length && card.reading_blocks)
    {
        card.reply_index = 0;
        card.reply_length = 0;
        put_sector(card.next_sector++);
    }

    // What the card says can't depend on the byte that is coming at the same time
    const uint8_t reply = card.reply_index < card.reply_length ? card.reply[card.reply_index++] : NO_DATA;

    if (receive_block(data) || (card.command_length == 0 && (data & COMMAND_START_MASK) != COMMAND_START))
    {
        return reply;
    }

    card.command[card.command_length++] = data;
    if (card.command_length == (int)sizeof(card.command))
    {
        card.command_length = 0;
        run_command();
    }

    return reply;
}

void SD_card_get_state(SD_Card_State* state)
{
    *state = card;
}

void SD_card_set_state(const SD_Card_State* state)
{
    card = *state;
}
