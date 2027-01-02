#ifndef TAPE_CSW_H
#define TAPE_CSW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum
{
    TAPE_CSW_OK,
    TAPE_CSW_ERR_HEADER,
    TAPE_CSW_ERR_TRUNCATED,
    TAPE_CSW_ERR_EMPTY,
    TAPE_CSW_ERR_TOO_BIG,
    TAPE_CSW_ERR_NO_MEMORY
} Tape_CswResult;

bool Tape_csw_is_csw(const uint8_t* file, size_t length);

// Turns a .csw, version 1 or 2, into a .tzx, which the caller must free. As in a .wav, the blocks with the timings of the ROM are standard ones
Tape_CswResult Tape_csw_to_tzx(const uint8_t* file, size_t length, uint8_t** tzx, size_t* tzx_length);

#endif
