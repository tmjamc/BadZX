#ifndef TAPE_SAVER_H
#define TAPE_SAVER_H

#include <stdint.h>
#include <stdbool.h>
#include "paths.h"

// What the Spectrum saves with the routine of the ROM (SA-BYTES), written to a .tap or .tzx file. The blocks wait in memory until there is a file

// Inside SA-BYTES (see step in spectrum.c)
#define TAPE_SAVER_START_ADDRESS 0x04c6 // Some programs call it here, to skip SA/LD-RET
#define TAPE_SAVER_BREAK_ADDRESS 0x0534 // RET NC, after reading the key BREAK
#define TAPE_SAVER_END_ADDRESS   0x053e // The RET of a whole block

typedef enum
{
    TAPE_SAVER_NOTHING,      // No finished block, or no file
    TAPE_SAVER_HEADER_SAVED, // The last block written is a header, so its data comes next
    TAPE_SAVER_SAVED,
    TAPE_SAVER_ERR_WRITE     // The blocks that aren't in the file are kept, and there is no file any more
} Tape_SaverResult;

extern char Tape_saver_file_name[PATHS_SIZE]; // Empty if none was chosen
extern bool Tape_saver_is_saving;             // The CPU is inside SA-BYTES, also when the block isn't kept

void Tape_saver_start_block(void);
void Tape_saver_end_block(void);
void Tape_saver_cancel_block(void); // BREAK, a reset or a snapshot
void Tape_saver_save_instantly(void); // Goes from the start of SA-BYTES to its end
int16_t Tape_saver_get_sample(void); // The sound of the block being saved

bool Tape_saver_has_blocks(void); // Finished or being saved
bool Tape_saver_is_header_first(void); // The first block that waits is a header: another SAVE
void Tape_saver_discard(void); // Also the data of a header that is discarded, which comes later
bool Tape_saver_can_write(const char* file_name); // A .tap or .tzx file that can be changed, not inside a zip
// The blocks go at the end of the file, or replace what it has when the first one is written. An empty name: no file
void Tape_saver_set_file(const char* file_name, bool replace);
Tape_SaverResult Tape_saver_write(void); // The finished blocks
void Tape_saver_clean_up(void);

#endif
