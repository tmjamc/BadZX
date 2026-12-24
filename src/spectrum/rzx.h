#ifndef RZX_H
#define RZX_H

#include <stdint.h>
#include <stddef.h>
#include "snapshot.h"

#define RZX_CREATOR_LENGTH  20

typedef enum
{
    RZX_OK,
    RZX_ERR_OPEN,
    RZX_ERR_READ,
    RZX_ERR_TOO_BIG,
    RZX_ERR_NO_MEMORY,
    RZX_ERR_BAD_HEADER,
    RZX_ERR_BAD_DATA,
    RZX_ERR_ENCRYPTED,          // Input recorded for a competition, protected with a key
    RZX_ERR_EXTERNAL_SNAPSHOT,  // The snapshot is a file outside the .rzx
    RZX_ERR_SNAPSHOT,           // The embedded snapshot could not be read
    RZX_ERR_NO_INPUT            // No input recording block
} Rzx_Result;

// One frame: the opcode fetches (R increments, the interrupt acknowledge excluded) until the interrupt, and the bytes that the INs
// of the frame returned. A frame that repeats the previous one's bytes points to them.
typedef struct
{
    uint16_t fetch_count;
    uint16_t in_count;
    uint32_t in_offset; // In the block's data
} Rzx_Frame;

typedef struct
{
    Snapshot_Z80* snapshot; // The snapshot before the block, applied when it starts (NULL: none)
    uint32_t tstates;       // T-state of the frame at the start of the block
    uint32_t frame_count;
    Rzx_Frame* frames;
    uint8_t* data;          // The unpacked frames, which the IN bytes point into
} Rzx_InputBlock;

typedef struct
{
    char creator[RZX_CREATOR_LENGTH + 1];
    uint16_t creator_major;
    uint16_t creator_minor;
    int block_count;
    Rzx_InputBlock* blocks;
} Rzx_Recording;

Rzx_Recording* Rzx_read_from_file(const char* file_name, Rzx_Result* result);
void Rzx_free(Rzx_Recording* recording);

#endif
