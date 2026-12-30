#ifndef GAME_DATABASE_H
#define GAME_DATABASE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

// What was found online about the files of the user, kept in a SQLite file so each one is only looked for once. A file is known by the MD5 of
// its contents (unpacked, if it was in a zip), so its name and its folder can change.
// It isn't protected against several threads: only one uses it, from opening it to closing it. Two BadZX can use the same file

#define GAME_DATABASE_MD5_LENGTH 16

typedef struct
{
    int id;    // Of ZXDB
    int year;  // 0 if it isn't known, and the texts are empty
    char title[256];
    char publisher[128];
    char authors[256];
    char genre[64];
    char machine[64]; // As ZXDB calls it: ZX-Spectrum 48K/128K
} Game_Info;

typedef enum
{
    GAME_DATABASE_UNKNOWN, // It has to be looked for
    GAME_DATABASE_NO_GAME, // It was looked for and it isn't known, or the user said that it's none of the ones found
    GAME_DATABASE_FOUND
} Game_DatabaseResult;

// The values are stored in the file
typedef enum
{
    GAME_SCREEN_LOADING = 0,
    GAME_SCREEN_RUNNING = 1,
    GAME_SCREEN_COUNT
} Game_Screen;

// Creates the file if it doesn't exist. One that can't be read is kept with another name (.damaged), and a new one starts. Returns false if there
// is no database: the folder can't be written, or a newer version of BadZX made the file. The other functions can be called anyway, and
// then they don't find nor save anything
bool Game_database_open(const char* file_name);
void Game_database_close(void);

// The game is only filled if it's found. After the time given to Game_database_save_no_game, the file is unknown again
Game_DatabaseResult Game_database_find_file(const uint8_t md5[GAME_DATABASE_MD5_LENGTH], time_t now, Game_Info* game);

// They replace what was known about the file, and the first one also the information of the game, which other files can share
bool Game_database_save_file(const uint8_t md5[GAME_DATABASE_MD5_LENGTH], const Game_Info* game);
bool Game_database_save_choice(const uint8_t md5[GAME_DATABASE_MD5_LENGTH], const Game_Info* game); // The game is only saved if it isn't there: it can lack its authors
bool Game_database_save_no_game(const uint8_t md5[GAME_DATABASE_MD5_LENGTH], time_t look_again); // 0: never, as the user decided it

// Only the information of the game
bool Game_database_save_game(const Game_Info* game);

// A picture as it was downloaded: a screen of the Spectrum (6912 bytes) or a file of an image. Without data (length 0, data isn't NULL), the game
// is known to have none
bool Game_database_save_screen(int game_id, Game_Screen screen, const uint8_t* data, size_t length);

// The caller frees it. Returns NULL if it isn't there, and a length of 0 if the game has none
uint8_t* Game_database_read_screen(int game_id, Game_Screen screen, size_t* length);

#endif
