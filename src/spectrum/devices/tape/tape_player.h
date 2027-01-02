#ifndef TAPE_PLAYER_H
#define TAPE_PLAYER_H

#include <stdbool.h>
#include "tape.h"
#include "tape_ear_tracker.h"

typedef struct
{
    const Tape_Block* block;
    int block_index;
} Tape_PlayerBlock;

// Where the tape is. The times are from the current T-state
typedef struct
{
    int list_version; // The tape that it's of
    int block_index;
    int16_t sample;
    bool loader_active;
    bool is_playing;
    bool is_loading;
    int step;
    int64_t next_edge_distance;
    bool is_held;
    int64_t held_edge_distance;
    bool signal;
    int pulses_count;
    uint32_t data_index;
    uint8_t data_bits_mask;
    int port_read_count;
    bool ear_bit_checked;
    int64_t ear_bit_checked_distance;
    int auto_stop_counter;
    int recording_block_index;
    uint32_t recording_data_index;
    uint8_t recording_bits_mask;
    int64_t recording_read_distance;
    Tape_EarTrackerState ear_tracker;
} Tape_PlayerState;

typedef enum
{
    TAPE_PLAYER_LIST_OK,
    TAPE_PLAYER_LIST_ERR_NO_MEMORY,
    // The loops or jumps never end: the list has the blocks up to the limit
    TAPE_PLAYER_LIST_TRUNCATED
} Tape_PlayerListResult;

// The blocks in the order they are played, with the loops, jumps and calls already followed
extern Tape_PlayerBlock* Tape_player_blocks;
extern int Tape_player_block_count;
extern int Tape_player_block_index; // The one that is playing, or the next one
extern int16_t Tape_player_sample; // For the sound
extern bool Tape_player_loader_active; // A program is reading the tape
extern bool Tape_player_is_playing;
extern bool Tape_player_is_loading; // Pulses or data are coming, not a pause nor a recording
extern float* Tape_player_progress_stop_points; // Where the tape stops by itself, from 0 to 1, for the bar of the progress
extern int Tape_player_progress_stop_points_count;

// Does the work of LD-BYTES at once, with the next block. Returns false if that block has to be played
bool Tape_player_instant_load(void);
bool Tape_player_is_fast_loading(void);
// From Tape_blocks. Also stops the tape and rewinds it
Tape_PlayerListResult Tape_player_build_block_list(void);
void Tape_player_set_index(int block_index); // Of Tape_blocks: goes to the first played block from it on
// From the start of the current block: at once or, delayed, when the frame ends
void Tape_player_play(bool delayed);
void Tape_player_stop(void);
void Tape_player_hold(void); // The tape waits, at this point of its signal, until the release
void Tape_player_release(void);
// Moves the tape up to the current T-state and returns the level of its signal. from_ula: a program is reading the port, not the sound
bool Tape_player_get_signal(bool from_ula);
void Tape_player_clean_up(void);
// Called in each read of the port 0xfe: several close together whose EAR bit is checked are a loader, which starts the tape with Auto play
void Tape_player_detect_loader(void);
// Called before each instruction while the EAR bit of the last read is followed (Tape_ear_tracker_active)
void Tape_player_track_ear_bit(void);
// Of the whole tape, from 0 to 1
float Tape_player_get_progress(void);
void Tape_player_get_state(Tape_PlayerState* state);
void Tape_player_set_state(const Tape_PlayerState* state); // Does nothing if the tape is another one

#endif
