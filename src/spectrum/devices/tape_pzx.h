#ifndef TAPE_PZX_H
#define TAPE_PZX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum
{
    TAPE_PZX_OK,
    TAPE_PZX_ERR_HEADER,
    TAPE_PZX_ERR_TRUNCATED,
    TAPE_PZX_ERR_TOO_BIG,
    TAPE_PZX_ERR_NO_MEMORY
} Tape_PzxResult;

bool Tape_pzx_is_pzx(const uint8_t* file, size_t length);

// Turns a .pzx into a .tzx with the same signal, which the caller must free. The blocks that LD-BYTES can read are blocks of data, also when the
// .pzx only has their pulses
Tape_PzxResult Tape_pzx_to_tzx(const uint8_t* file, size_t length, uint8_t** tzx, size_t* tzx_length);

#endif
