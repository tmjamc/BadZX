#ifndef GAME_LOOKUP_H
#define GAME_LOOKUP_H

#include <stdbool.h>
#include "game_database.h"

// Tells which game is in a file, for the open dialog: first in the database of BadZX (games.db, in the folder of the settings) and then online, in
// ZXInfo (https://zxinfo.dk), by the MD5 of the file and by its name. What it finds goes to the database. It works on threads of its own, and
// its functions are only for the emulation thread

#define GAME_LOOKUP_CANDIDATES_MAX 8
#define GAME_LOOKUP_SCREEN_LENGTH  6912
#define GAME_LOOKUP_SEARCH_MAX     30

typedef enum
{
    GAME_LOOKUP_NONE,       // No file, or one that can't be read
    GAME_LOOKUP_SEARCHING,
    GAME_LOOKUP_FOUND,
    GAME_LOOKUP_SEVERAL,    // The user has to choose
    GAME_LOOKUP_NOT_FOUND,
    GAME_LOOKUP_NOT_ONLINE, // It isn't in the database, and Game_lookup_online is false
    GAME_LOOKUP_NO_ANSWER   // Without network, or the server failed. It's tried again when the file is selected again
} Game_LookupState;

// As it was downloaded: a screen of the Spectrum (GAME_LOOKUP_SCREEN_LENGTH bytes), or the file of a .gif or .png
typedef struct
{
    uint8_t* data; // NULL if there is none
    size_t length;
} Game_Picture;

typedef struct
{
    Game_LookupState state;
    Game_Info game;                                    // Found
    Game_Picture screens[GAME_SCREEN_COUNT];           // Found. They come after the rest
    int screens_version;                               // Another number each time that they change
    Game_Info candidates[GAME_LOOKUP_CANDIDATES_MAX];  // Several, the most similar ones first. Without their authors
    int candidate_count;
} Game_Lookup;

// What the user looks for, to choose the game of a file
typedef struct
{
    Game_LookupState state;                  // None, searching, several (also with only one), not found or no answer
    Game_Info games[GAME_LOOKUP_SEARCH_MAX]; // The most similar ones first
    int count;
    int version;                             // Another number each time that it changes
} Game_Search;

// The user has accepted it: the server gets the MD5 of the files, their names and the address of the computer
extern bool Game_lookup_online;

// The file can be inside a zip. NULL for none. Nothing happens if it's the one already selected
void Game_lookup_select(const char* path);

// To call it in each frame while its result is shown. It only goes online if the same file stays selected for half a second
const Game_Lookup* Game_lookup_update(void);

// Of the selected file, or an empty text
const char* Game_lookup_get_path(void);

// By name, or by the ID of ZXDB if it's a number. It goes online whether the user accepted it or not: it's only for what they ask for
void Game_lookup_search(const char* text);
const Game_Search* Game_lookup_update_search(void); // To call it in each frame while it's shown

// The game of the selected file, instead of the one that it had, or NULL if none is the right one, and then the file isn't looked for again
void Game_lookup_choose(const Game_Info* game);

void Game_lookup_clean_up(void);

#endif
