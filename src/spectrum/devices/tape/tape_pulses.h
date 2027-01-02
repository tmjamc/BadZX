#ifndef TAPE_PULSES_H
#define TAPE_PULSES_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// The CSW recordings (0x18) and the generalized data (0x19) of a .tzx, as a list of pulses. The two highest bits of each one
// say what it does with the level of the signal, and the others are its time, in T-states of a 3.5 MHz CPU
#define TAPE_PULSE_LEVEL_SHIFT 30
#define TAPE_PULSE_TACTS_MASK  0x3fffffff

typedef enum
{
    TAPE_PULSE_EDGE = 0,
    TAPE_PULSE_SAME = 1,
    TAPE_PULSE_LOW  = 2,
    TAPE_PULSE_HIGH = 3
} Tape_PulseLevel;

typedef enum
{
    TAPE_PULSES_OK,
    TAPE_PULSES_ERR_DAMAGED,
    TAPE_PULSES_ERR_TOO_MANY,
    TAPE_PULSES_ERR_NO_MEMORY
} Tape_PulsesResult;

typedef struct
{
    uint32_t* items; // The caller frees it, only after TAPE_PULSES_OK. NULL without pulses
    uint32_t count;
    int64_t tacts;
} Tape_Pulses;

// Receives the pulses of a CSW recording. Returns false to stop
typedef bool (*Tape_PulsesAddCsw)(void* user, uint32_t samples);

// Unpacks the pulses of a CSW recording, also the one of a .csw file. Returns false if it's damaged, its compression is unknown or add stopped it
bool Tape_pulses_unpack_csw(const uint8_t* data, size_t length, int compression, Tape_PulsesAddCsw add, void* user);

// The data is what follows the length of the block
Tape_PulsesResult Tape_pulses_read_csw(const uint8_t* data, size_t length, uint32_t max_count, Tape_Pulses* pulses);
Tape_PulsesResult Tape_pulses_read_generalized(const uint8_t* data, size_t length, uint32_t max_count, Tape_Pulses* pulses);

#endif
