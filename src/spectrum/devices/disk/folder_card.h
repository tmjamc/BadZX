#ifndef FOLDER_CARD_H
#define FOLDER_CARD_H

#include <stdint.h>
#include <stdbool.h>

// A folder of the PC seen as a whole SD card, with its partition in FAT32: the tables and the folders are made up, and the files are read when their
// sectors are. The list of files is the one of the moment it was opened. It can't be written. Without the hidden files and the ones of 4 GB or more

// Returns the sectors of the card, or 0, without a card, if the folder has too many files for one
uint32_t Folder_card_open(const char* path);
void Folder_card_close(void);
void Folder_card_end_frame(void); // Closes the last file if it's no longer being read: while it's open, Windows doesn't let other programs replace it

// Returns false if the file has changed or can't be read
bool Folder_card_read_sector(uint32_t sector, uint8_t* data);

#endif
