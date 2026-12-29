#ifndef RZX_H
#define RZX_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "snapshot.h"

#define RZX_CREATOR_LENGTH  20
#define RZX_END_FRAMES      2       // To record at the end of a recording, it goes on from so many frames before it: the last one can be too short
#define RZX_PICTURE_FRAMES  50      // One picture per second
#define RZX_PICTURE_SIZE    6912    // The bytes of the screen, without the border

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
    RZX_ERR_NO_INPUT,           // No input recording block
    RZX_ERR_WRITE,
    RZX_ERR_UNSUPPORTED_MODEL   // Rzx_can_record_model is false
} Rzx_Result;

// One frame: the opcode fetches (R increments, the interrupt acknowledge excluded) until the interrupt, and the bytes that the INs
// of the frame returned. A frame that repeats the previous one's bytes points to them.
typedef struct
{
    uint16_t fetch_count;
    uint16_t in_count;
    uint32_t in_offset; // In the block's data
} Rzx_Frame;

// Each block that starts with a snapshot is a bookmark: a point that the playback can jump to. The files of other programs don't tell the types, so they are all manual but the start.
typedef enum
{
    RZX_BOOKMARK_START,     // The start of the recording
    RZX_BOOKMARK_BREAK,     // After a reset or a snapshot load
    RZX_BOOKMARK_MANUAL,    // Rzx_record_bookmark
    RZX_BOOKMARK_TAKE_OVER  // Where the recording went on from a playback
} Rzx_BookmarkType;

typedef struct Rzx_Packed Rzx_Packed; // A snapshot as the file keeps it

typedef struct
{
    int id;                     // Of its bookmark
    Rzx_BookmarkType type;
    bool continues;             // It goes on from the middle of the last frame of the block before, so they can be joined. Only known of the ones that BadZX marked
    uint32_t start_frame;       // The frames before it
    const Model_Info* model;
    Snapshot_Z80* snapshot;     // The state at its start, with the exact registers if it was recorded or played here (a file doesn't have MEMPTR and Q).
                                // NULL in some blocks of other emulators, which go on from the one before
    Rzx_Packed* packed;         // The snapshot, or NULL until it's written
    uint32_t tstates;           // T-state of the frame at its start
    uint32_t frame_count;
    size_t frame_capacity;
    Rzx_Frame* frames;
    uint8_t* data;              // What the frames point into: their IN bytes (and their headers, in the blocks read from a file)
    uint32_t data_length;
    size_t data_capacity;
} Rzx_Block;

// A state in the middle of a block: the file has it as another block, with a mark, so that the playback can go to any frame soon
typedef struct
{
    uint32_t frame;             // The frames before it
    int block_index;
    uint32_t frame_index;
    uint32_t tstates;
    Snapshot_Z80* snapshot;
    Rzx_Packed* packed;
} Rzx_State;

// The same for the one that plays and the one that is being recorded
typedef struct
{
    char creator[RZX_CREATOR_LENGTH + 1];
    uint16_t creator_major;
    uint16_t creator_minor;
    int block_count;
    Rzx_Block* blocks;
    int state_count;            // Only of the ones read from a file, until they are played
    Rzx_State* states;
} Rzx_Recording;

typedef enum
{
    RZX_PLAYBACK_NONE,
    RZX_PLAYBACK_FINISHED,  // The last frame was played
    RZX_PLAYBACK_DESYNC,    // A frame read more or fewer INs than recorded: the emulation doesn't follow the recording
    RZX_PLAYBACK_STOPPED,   // Stopped from outside (reset)
    RZX_PLAYBACK_TAKEN_OVER // The recording goes on from it
} Rzx_PlaybackEnd;

// What the last recording played or recorded has (also after it ends)
typedef struct
{
    char creator[RZX_CREATOR_LENGTH + 1];   // The emulator that wrote it. Empty if there is none
    uint16_t creator_major;
    uint16_t creator_minor;
    int model_count;                        // Its machines, in the order they appear
    const Model_Info* models[MODEL_COUNT];
    int block_count;
    uint32_t frame_count;
} Rzx_Info;

extern Rzx_Info Rzx_info;

typedef struct
{
    int id;                 // Never used again, and higher than the ones before it
    Rzx_BookmarkType type;
    uint32_t frame;         // The frames before it
} Rzx_Bookmark;

extern bool Rzx_playing;
extern uint32_t Rzx_frame_fetches;          // Fetch count of the current frame, compared with Z80_fetch_count
extern bool Rzx_interrupt_after_instruction; // An interrupt delayed by an EI, taken after the next instruction
extern uint32_t Rzx_frames_played;
extern uint32_t Rzx_frames_total;
extern Rzx_PlaybackEnd Rzx_playback_end;    // Why the last playback ended
extern bool Rzx_playback_stays_open;        // The playback doesn't finish: it waits at the end of the last frame, to go back from there
extern bool Rzx_playback_at_end;            // It's waiting there
extern uint32_t Rzx_desync_ins_read;        // On a desync: the INs of the frame, and the recorded ones
extern uint32_t Rzx_desync_ins_recorded;

// Recording. The INs of each frame and its fetches until the next interrupt signal are kept in memory, in input blocks that start with a
// snapshot (when the recording starts, after a reset or a snapshot load, and at each bookmark), and written when it stops.
extern bool Rzx_recording;
extern bool Rzx_record_block_pending;       // Recording, but its next block starts outside the interrupt signal
extern bool Rzx_record_bookmark_pending;    // A bookmark waits for a state that a snapshot can hold (it needs the emulation running)
extern bool Rzx_take_over_pending;          // Playing, but the recording goes on from here as soon as the state can be held by a snapshot
extern uint32_t Rzx_frames_recorded;        // Of the last recording, in all its blocks
extern Rzx_Result Rzx_record_stop_reason;   // RZX_OK, or why the core stopped the recording by itself
extern Rzx_Result Rzx_record_write_result;  // Of the last recording. RZX_ERR_NO_INPUT: nothing was recorded, so there's no file
extern bool Rzx_record_unsaved;             // The last recording could not be written, and it's kept until it's saved or another one starts

Rzx_Recording* Rzx_read_from_file(const char* file_name, Rzx_Result* result);
void Rzx_free(Rzx_Recording* recording);

// Plays a recording, which belongs to the playback from then on: applies its first snapshot and starts its first frame
void Rzx_playback_start(Rzx_Recording* recording);
void Rzx_playback_stop(Rzx_PlaybackEnd end);
// The next IN byte of the frame. Returns false (and stops the playback) if the frame has no more.
bool Rzx_playback_in(uint8_t* value);
// Called when Z80_fetch_count reaches Rzx_frame_fetches: checks the frame, starts the next one and takes its interrupt
void Rzx_playback_frame_end(void);
// Goes on playing from a bookmark
void Rzx_playback_jump(int index);
// Before running the recording up to a frame: goes back to the closest saved state if the playback is past it, or forward if there is one
// ahead. Returns false if it can't be reached. The states are saved while the recording plays, so there are none of what hasn't been played
bool Rzx_playback_restore(uint32_t frame);
// The screen at the start of that second, or NULL if it hasn't been played or recorded yet
const uint8_t* Rzx_get_picture(uint32_t second);
// Whether the playback can go there soon: it has been played or recorded, or the file has a state close before it
bool Rzx_is_second_ready(uint32_t second);
extern int Rzx_pictures_version;            // Changes when the pictures of some seconds are no longer valid

// A recording made here can be reviewed: it plays from memory, it's written when it's closed, and it can go on from any frame
extern bool Rzx_reviewing;                  // Also Rzx_playing
extern bool Rzx_review_modified;            // The file doesn't have it as it is now
extern bool Rzx_record_ended;               // It has been written when it stopped or was closed, or not: Rzx_record_write_result. Cleared by who tells it

// Starts recording to the file (written when it stops), and discards an unsaved recording. While a recording plays, takes over from it: the
// new one has what was played until now, with its bookmarks, and goes on from there (a few instructions later, Rzx_take_over_pending until
// then; not started if the playback ends before). What was after that point is kept for Rzx_undo_cut. NULL, only while reviewing: the same file.
Rzx_Result Rzx_record_start(const char* file_name);
// Not the Inves nor the custom models: the snapshots of the recording can't tell which machine it was
bool Rzx_can_record_model(const Model_Info* model);
// Ends the recording, writes it and closes it. Returns the result of the write (RZX_OK if it wasn't recording).
Rzx_Result Rzx_record_stop(void);
// Ends the recording without writing nor closing it: it becomes a playback, at its end. Returns false (and nothing changes) if nothing was recorded yet
bool Rzx_record_review(void);
// Whether nothing has changed since Rzx_record_review, so the recording can go on as if it had never stopped. The caller has to put the machine back
// as it was then, exactly, before Rzx_record_resume
bool Rzx_record_can_resume(void);
void Rzx_record_resume(void);
// Writes the recording that is being reviewed. It stays open
Rzx_Result Rzx_review_save(void);
// It has been written since it started, so to go on recording another file is better
bool Rzx_review_has_file(void);
// The last point where a recording went on from the middle of what there was: brings back what was after it instead of what was recorded there,
// which is kept for the next call. Stops the recording. Returns false if there is none
bool Rzx_undo_cut(void);
bool Rzx_can_undo_cut(void);
extern bool Rzx_cut_undone;                 // The next call does it again
extern uint32_t Rzx_cut_frame;              // Where the last call left the playback
// Writes the unsaved recording, or the one that is being reviewed, to another file. If it fails, nothing changes
Rzx_Result Rzx_record_save(const char* file_name);
void Rzx_record_discard(void);

// A file that is written in three steps: the first and the last ones go on the emulation thread, and the write on any other
typedef struct Rzx_Save Rzx_Save;
void Rzx_save_write(Rzx_Save* save);
Rzx_Result Rzx_save_end(Rzx_Save* save, size_t* length); // The length of the file can be NULL

// The recording in progress, or the one that is being reviewed, without stopping it, in case something fails before it's saved. NULL if there
// is nothing to write, or if the file is already the one that the user saved. Nothing is written if the recording has been written or closed since then
Rzx_Save* Rzx_autosave_prepare(void);

// A small copy of the one that plays or is being reviewed, without its bookmarks and states. The blocks that don't go on from the one before keep
// their snapshots: a reset, a load, and the ones of files that don't tell it. NULL without memory
Rzx_Save* Rzx_finish_prepare(const char* file_name);
// While a take over is pending, outside the interrupt signal: returns true if the playback became a recording (or ended without memory)
bool Rzx_take_over(void);
void Rzx_record_in(uint8_t value);
// At each instruction during the interrupt signal: returns true at the first one, where it ends the frame and takes the interrupt
bool Rzx_record_interrupt_signal(void);
// Outside the signal, while a block or a bookmark is pending: starts its block, unless the machine is in a state that a snapshot can't hold
void Rzx_record_start_block(void);
// After a reset or a snapshot load: ends the block and starts another one with the new state
void Rzx_record_break(void);
// Inserts a bookmark in the recording, a few instructions later (Rzx_record_bookmark_pending until then)
void Rzx_record_bookmark(void);
// The bookmarks of the recording in progress, or of the one that plays
int Rzx_bookmark_count(void);
Rzx_Bookmark Rzx_get_bookmark(int index);

#endif
