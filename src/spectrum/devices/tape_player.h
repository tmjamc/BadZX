#ifndef TAPE_PLAYER_H
#define TAPE_PLAYER_H

#include <stdbool.h>
#include <stdint.h>
#include "tape.h"

typedef struct
{
    const Tape_Block* block;
    int block_index;
} Tape_PlayerBlock;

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
extern bool Tape_player_ear_bit_tracking;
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
bool Tape_player_get_signal(bool from_ula);
void Tape_player_clean_up(void);
void Tape_player_detect_loader(void);
void Tape_player_track_ear_bit(void);
bool Tape_player_loop_is_steady(void);
bool Tape_player_signal_steady_until(int64_t tact);
void Tape_player_loop_read(void);
float Tape_player_get_progress(void);
const char* Tape_player_get_status(void);

#endif
