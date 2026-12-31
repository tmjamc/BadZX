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
    TAPE_PLAYER_LIST_TRUNCATED
} Tape_PlayerListResult;

extern Tape_PlayerBlock* Tape_player_blocks;
extern int Tape_player_block_count;
extern int Tape_player_block_index;
extern int16_t Tape_player_sample;
extern bool Tape_player_loader_active;
extern bool Tape_player_is_playing;
extern bool Tape_player_is_loading;
extern float* Tape_player_progress_stop_points;
extern int Tape_player_progress_stop_points_count;

bool Tape_player_instant_load(void);
bool Tape_player_is_fast_loading(void);
Tape_PlayerListResult Tape_player_build_block_list(void);
void Tape_player_set_index(int block_index);
void Tape_player_play(bool delayed);
void Tape_player_stop(void);
void Tape_player_hold(void); // The tape waits, at this point of its signal, until the release
void Tape_player_release(void);
bool Tape_player_get_signal(bool from_ula);
void Tape_player_clean_up(void);
void Tape_player_detect_loader(void);
void Tape_player_track_ear_bit(void);
float Tape_player_get_progress(void);
void Tape_player_get_state(Tape_PlayerState* state);
void Tape_player_set_state(const Tape_PlayerState* state); // Does nothing if the tape is another one

#endif
