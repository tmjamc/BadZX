#ifndef RZX_INTERNAL_H
#define RZX_INTERNAL_H

// Shared by rzx.c (playback, recording and saving) and rzx_file.c (the format of the file)

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "rzx.h"
#include "snapshot.h"

#define CREATOR_NAME                "BadZX"
#define SNAPSHOT_EXTENSION          "z80"
#define SAVED_STATES_MAX            640                         // About 85 MB

// What each input block of the file is
#define BLOCK_START                 'S'
#define BLOCK_BREAK                 'R'
#define BLOCK_BOOKMARK              'B'
#define BLOCK_TAKE_OVER             'F'
#define BLOCK_UNKNOWN               'U' // A bookmark that may not go on from the block before it: from a file without marks
#define BLOCK_STATE                 'T' // It isn't a bookmark, only a state of the block before it

struct Rzx_Packed
{
    int references; // Only changed on the emulation thread: a save in progress has its own
    size_t length;
    uint8_t* data;
};

// An input block of the file, with its snapshot
typedef struct
{
    uint8_t type;
    Rzx_Packed* snapshot;   // Or NULL
    uint32_t tstates;
    const Rzx_Frame* frames;
    uint32_t frame_count;
    const uint8_t* data;
} Rzx_SavePart;

struct Rzx_Save
{
    Rzx_SavePart* parts;
    int part_count;
    void** copies;          // Of what the recording goes on changing
    int copy_count;
    char* file_name;
    int generation;         // Or NO_GENERATION: a small copy, always written
    size_t length;          // Of the file
    Rzx_Result result;
};

void Rzx_release_packed(Rzx_Packed* packed);
// A snapshot as the file keeps it. Returns NULL without memory
Rzx_Packed* Rzx_pack_snapshot(const Snapshot_Z80* snapshot);
void Rzx_free_blocks(Rzx_Block* blocks, int count);
// Make room for more frames and INs in a block. They return false without memory
bool Rzx_reserve_frames(Rzx_Block* block, uint32_t count);
bool Rzx_reserve_data(Rzx_Block* block, uint32_t length);
// The bytes of the file. Returns NULL without memory. If it's too big, it couldn't be opened
uint8_t* Rzx_save_to_buffer(const Rzx_Save* save, size_t* length, bool* too_big);

#endif
