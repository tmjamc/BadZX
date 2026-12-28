#ifndef TAPE_WAV_H
#define TAPE_WAV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum
{
    TAPE_WAV_OK,
    TAPE_WAV_ERR_HEADER,
    TAPE_WAV_ERR_FORMAT,
    TAPE_WAV_ERR_NO_MEMORY
} Tape_WavResult;

bool Tape_wav_is_wav(const uint8_t* file, size_t length);

// Turns the recording of a tape into a .tzx, which the caller must free: the blocks with the timings of the ROM and a right checksum are standard
// ones, and the rest are direct recordings
Tape_WavResult Tape_wav_to_tzx(const uint8_t* file, size_t length, uint8_t** tzx, size_t* tzx_length);

// The emulator is closing: a conversion in another thread ends soon, with an error
void Tape_wav_cancel(void);

#endif
