#ifndef SD_CARD_H
#define SD_CARD_H

#include <stdint.h>
#include <stdbool.h>

// An SD card of high capacity (SDHC), as it's seen through its SPI bus. Its contents are the image of a whole card, which is read by sectors, as it
// can have many GB. It can't be written: the card answers with an error

#define SD_CARD_SECTOR_SIZE 512
#define SD_CARD_REPLY_SIZE  (SD_CARD_SECTOR_SIZE + 8)

// What the card is doing, for the saved states of the machine. Without the file
typedef struct
{
    bool idle; // Since it has power until it's initialized: then it only takes a few commands
    bool application_command;
    bool reading_blocks;
    bool receiving_blocks;
    uint8_t command[6];
    uint8_t command_length;
    int write_tokens_left; // Blocks that the computer can still send
    int write_bytes_left;
    uint32_t next_sector;
    int reply_index;
    int reply_length;
    uint8_t reply[SD_CARD_REPLY_SIZE];
} SD_Card_State;

bool SD_card_insert(const char* file_name); // Returns false, without a card, if the file can't be read
void SD_card_eject(void);
bool SD_card_is_inserted(void);

void SD_card_reset(void); // As when it gets power
void SD_card_deselect(void);
uint8_t SD_card_transfer(uint8_t data); // A byte in each direction at the same time

void SD_card_get_state(SD_Card_State* state);
void SD_card_set_state(const SD_Card_State* state);

#endif
