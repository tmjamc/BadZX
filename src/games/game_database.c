#include "game_database.h"

#include <stdlib.h>
#include <string.h>
#include "sqlite3.h"
#include "code_page.h"
#include "paths.h"
#include "platform.h"
#include "str.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define VERSION                1    // Of the tables, in the user_version of the file: also in CREATE_TABLES
#define BUSY_TIMEOUT           5000 // Milliseconds, while another BadZX writes
#define DAMAGED_FILE_EXTENSION ".damaged"

// The columns of Game_database_find_file and save_game are in this order
static const char* CREATE_TABLES =
    "CREATE TABLE games (id INTEGER PRIMARY KEY, year INTEGER NOT NULL, title TEXT NOT NULL, publisher TEXT NOT NULL, authors TEXT NOT NULL, genre TEXT NOT NULL, machine TEXT NOT NULL);"
    "CREATE TABLE files (md5 BLOB PRIMARY KEY, game_id INTEGER, look_again INTEGER NOT NULL) WITHOUT ROWID;" // Without a game, game_id is NULL
    "CREATE TABLE screens (game_id INTEGER NOT NULL, screen INTEGER NOT NULL, data BLOB NOT NULL, PRIMARY KEY (game_id, screen));"
    "PRAGMA user_version = 1;";

static sqlite3* database;
static char* database_file_name;
static bool damaged;

// Returns whether the result is one without an error
static bool check(int result)
{
    if (result == SQLITE_CORRUPT || result == SQLITE_NOTADB)
    {
        damaged = true;
    }

    return result == SQLITE_OK || result == SQLITE_ROW || result == SQLITE_DONE;
}

static bool execute(const char* sql)
{
    return database != NULL && check(sqlite3_exec(database, sql, NULL, NULL, NULL));
}

// Returns NULL if there is no database. SQLite ignores a NULL statement in all its functions, which then return an error
static sqlite3_stmt* prepare(const char* sql)
{
    sqlite3_stmt* statement = NULL;
    if (database != NULL)
    {
        check(sqlite3_prepare_v2(database, sql, -1, &statement, NULL));
    }
    return statement;
}

static bool next_row(sqlite3_stmt* statement)
{
    const int result = sqlite3_step(statement);
    return check(result) && result == SQLITE_ROW;
}

// Runs a statement that doesn't return rows, and frees it
static bool run(sqlite3_stmt* statement)
{
    const bool done = statement != NULL && check(sqlite3_step(statement));
    sqlite3_finalize(statement);
    return done;
}

static void read_text(sqlite3_stmt* statement, int column, char* buffer, size_t size)
{
    const char* text = (const char*)sqlite3_column_text(statement, column);
    Code_page_copy_utf8(buffer, size, text != NULL ? text : "");
}

static bool bind_text(sqlite3_stmt* statement, int parameter, const char* text)
{
    return check(sqlite3_bind_text(statement, parameter, text, -1, SQLITE_STATIC));
}

static int read_version(void)
{
    sqlite3_stmt* statement = prepare("PRAGMA user_version");
    const int version = next_row(statement) ? sqlite3_column_int(statement, 0) : -1;
    sqlite3_finalize(statement);
    return version;
}

// Another BadZX can be creating them at the same time, so the version is read again once nobody else can write
static bool create_tables(void)
{
    if (!execute("BEGIN IMMEDIATE"))
    {
        return false;
    }

    if (read_version() == 0 && !execute(CREATE_TABLES))
    {
        execute("ROLLBACK");
        return false;
    }

    return execute("COMMIT");
}

static bool open_file(void)
{
    // The handle also has to be closed after an error
    if (!check(sqlite3_open_v2(database_file_name, &database, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL)))
    {
        return false;
    }

    sqlite3_busy_timeout(database, BUSY_TIMEOUT);

    int version = read_version();
    if (version == 0 && create_tables())
    {
        version = read_version();
    }
    return version == VERSION;
}

static void close_file(void)
{
    sqlite3_close(database);
    database = NULL;

    if (damaged)
    {
        char* new_name = string_format("%s%s", database_file_name, DAMAGED_FILE_EXTENSION);
        if (new_name != NULL)
        {
            Platform_replace_file(new_name, database_file_name);
            free(new_name);
        }
        damaged = false;
    }
}

static bool save_game(const Game_Info* game, bool replace)
{
    sqlite3_stmt* statement = prepare(replace
        ? "INSERT OR REPLACE INTO games (id, year, title, publisher, authors, genre, machine) VALUES (?, ?, ?, ?, ?, ?, ?)"
        : "INSERT OR IGNORE INTO games (id, year, title, publisher, authors, genre, machine) VALUES (?, ?, ?, ?, ?, ?, ?)");
    const bool bound = check(sqlite3_bind_int(statement, 1, game->id))
        && check(sqlite3_bind_int(statement, 2, game->year))
        && bind_text(statement, 3, game->title)
        && bind_text(statement, 4, game->publisher)
        && bind_text(statement, 5, game->authors)
        && bind_text(statement, 6, game->genre)
        && bind_text(statement, 7, game->machine);

    return run(statement) && bound;
}

// Without a game, its ID is 0
static bool save_file(const uint8_t* md5, int game_id, time_t look_again)
{
    sqlite3_stmt* statement = prepare("INSERT OR REPLACE INTO files (md5, game_id, look_again) VALUES (?, NULLIF(?, 0), ?)");
    const bool bound = check(sqlite3_bind_blob(statement, 1, md5, GAME_DATABASE_MD5_LENGTH, SQLITE_STATIC))
        && check(sqlite3_bind_int(statement, 2, game_id))
        && check(sqlite3_bind_int64(statement, 3, (sqlite3_int64)look_again));

    return run(statement) && bound;
}

static bool save_file_and_game(const uint8_t* md5, const Game_Info* game, bool replace)
{
    if (!execute("BEGIN IMMEDIATE"))
    {
        return false;
    }

    if (save_game(game, replace) && save_file(md5, game->id, 0) && execute("COMMIT"))
    {
        return true;
    }

    execute("ROLLBACK");
    return false;
}

bool Game_database_open(const char* file_name)
{
    Game_database_close();

    database_file_name = string_copy(file_name);
    if (database_file_name == NULL)
    {
        return false;
    }

    Paths_create_folders(file_name);

    bool is_open = open_file();
    if (!is_open && damaged)
    {
        close_file();
        is_open = open_file();
    }

    if (!is_open)
    {
        Game_database_close();
    }
    return is_open;
}

void Game_database_close(void)
{
    if (database_file_name != NULL)
    {
        close_file();
        free(database_file_name);
        database_file_name = NULL;
    }
}

Game_DatabaseResult Game_database_find_file(const uint8_t md5[GAME_DATABASE_MD5_LENGTH], time_t now, Game_Info* game)
{
    Game_DatabaseResult result = GAME_DATABASE_UNKNOWN;

    sqlite3_stmt* statement = prepare("SELECT look_again, games.id, year, title, publisher, authors, genre, machine FROM files LEFT JOIN games ON games.id = files.game_id WHERE md5 = ?");
    if (check(sqlite3_bind_blob(statement, 1, md5, GAME_DATABASE_MD5_LENGTH, SQLITE_STATIC)) && next_row(statement))
    {
        const sqlite3_int64 look_again = sqlite3_column_int64(statement, 0);

        if (sqlite3_column_type(statement, 1) != SQLITE_NULL)
        {
            game->id = sqlite3_column_int(statement, 1);
            game->year = sqlite3_column_int(statement, 2);
            read_text(statement, 3, game->title, sizeof(game->title));
            read_text(statement, 4, game->publisher, sizeof(game->publisher));
            read_text(statement, 5, game->authors, sizeof(game->authors));
            read_text(statement, 6, game->genre, sizeof(game->genre));
            read_text(statement, 7, game->machine, sizeof(game->machine));
            result = GAME_DATABASE_FOUND;
        }
        else if (look_again == 0 || (sqlite3_int64)now < look_again)
        {
            result = GAME_DATABASE_NO_GAME;
        }
    }

    sqlite3_finalize(statement);
    return result;
}

bool Game_database_save_file(const uint8_t md5[GAME_DATABASE_MD5_LENGTH], const Game_Info* game)
{
    return save_file_and_game(md5, game, true);
}

bool Game_database_save_choice(const uint8_t md5[GAME_DATABASE_MD5_LENGTH], const Game_Info* game)
{
    return save_file_and_game(md5, game, false);
}

bool Game_database_save_game(const Game_Info* game)
{
    return save_game(game, true);
}

bool Game_database_save_no_game(const uint8_t md5[GAME_DATABASE_MD5_LENGTH], time_t look_again)
{
    return save_file(md5, 0, look_again);
}

bool Game_database_save_screen(int game_id, Game_Screen screen, const uint8_t* data, size_t length)
{
    sqlite3_stmt* statement = prepare("INSERT OR REPLACE INTO screens (game_id, screen, data) VALUES (?, ?, ?)");
    const bool bound = check(sqlite3_bind_int(statement, 1, game_id))
        && check(sqlite3_bind_int(statement, 2, screen))
        && check(sqlite3_bind_blob64(statement, 3, data, length, SQLITE_STATIC));

    return run(statement) && bound;
}

uint8_t* Game_database_read_screen(int game_id, Game_Screen screen, size_t* length)
{
    uint8_t* copy = NULL;

    sqlite3_stmt* statement = prepare("SELECT data FROM screens WHERE game_id = ? AND screen = ?");
    if (check(sqlite3_bind_int(statement, 1, game_id)) && check(sqlite3_bind_int(statement, 2, screen)) && next_row(statement))
    {
        const void* data = sqlite3_column_blob(statement, 0); // NULL if it's empty
        const size_t data_length = (size_t)sqlite3_column_bytes(statement, 0);

        if (sqlite3_errcode(database) != SQLITE_NOMEM && (copy = malloc(data_length + 1)) != NULL)
        {
            if (data != NULL)
            {
                memcpy(copy, data, data_length);
            }
            *length = data_length;
        }
    }

    sqlite3_finalize(statement);
    return copy;
}
