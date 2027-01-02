#include "game_lookup.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app_version.h"
#include "cJSON.h"
#include "code_page.h"
#include "file.h"
#include "game_names.h"
#include "http_client.h"
#include "md5.h"
#include "paths.h"
#include "platform.h"
#include "str.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// The checks use a server of their own
#ifndef GAME_LOOKUP_SERVER
#define GAME_LOOKUP_SERVER "https://api.zxinfo.dk/v5"
#define GAME_LOOKUP_MEDIA  "https://zxinfo.dk/media"
#endif

#define USER_AGENT          "BadZX/" APP_VERSION_SHORT // The server asks the programs for their name
#define DATABASE_FILE_NAME  "games.db"
#define FILE_MAX_LENGTH     (64 * 1024 * 1024)
#define ANSWER_MAX_LENGTH   (2 * 1024 * 1024)
#define PICTURE_MAX_LENGTH  (512 * 1024)
#define SEARCH_SIZE         "30"
#define SEARCH_TITLE_MAX    200 // The server accepts no more
#define ONLINE_DELAY        (PLATFORM_TICKS_PER_SECOND / 2)
#define LOOK_AGAIN_SECONDS  (30 * 24 * 60 * 60) // The games that aren't there today can be there another day
#define STOP_WAIT_MS        1000
#define ADDRESS_SIZE        1024
#define GAME_ID_DIGITS      7

typedef enum
{
    STEP_NONE,
    STEP_DATABASE,
    STEP_ONLINE,
    STEP_CHOICE, // Of the user
    STEP_SEARCH, // Also of the user
    STEP_SCREENS // Of a game that is in the database without them. The rest of the game can also be incomplete
} Step;

typedef struct
{
    Step step;
    int file_number; // Of the file selected then, to ignore the answers about another one. In STEP_SEARCH, of the search
    char path[PATHS_SIZE]; // In STEP_SEARCH, the text
    uint8_t md5[MD5_LENGTH]; // But for the database, that calculates it
    Game_Info choice; // Its ID is 0 for none. In STEP_SCREENS, the game
} Request;

// What is still to come after an answer
typedef enum
{
    NEXT_NOTHING,
    NEXT_ANSWER, // Another one, already asked for
    NEXT_ONLINE, // The database doesn't have the file
    NEXT_SCREENS // Nor the screens of the game
} Next;

typedef struct
{
    Game_Lookup lookup;
    int file_number;
    uint8_t md5[MD5_LENGTH];
    Next next;
    bool taken; // By the emulation thread
} Answer;

// Two, so a server that doesn't answer never delays what is in the database
typedef struct
{
    Platform_Thread* thread;
    Platform_Condition request_waiting;
    Request request;
} Worker;

bool Game_lookup_online;

// Between the threads, with the lock
static Platform_Lock lock = PLATFORM_LOCK_INIT;
static Worker database_worker = { .request_waiting = PLATFORM_CONDITION_INIT };
static Worker online_worker = { .request_waiting = PLATFORM_CONDITION_INIT };
static Answer answer;
static Request choice_request; // For the database worker, before the other one: it's never lost, not even when BadZX closes
static Request search_request; // For the online worker, before the other one: the user is waiting for it
static Game_Search search_answer;
static int search_answer_number;
static bool stopping;

// For the functions of game_database.h. Never taken while waiting for the server
static Platform_Lock database_lock = PLATFORM_LOCK_INIT;

// Of the emulation thread
static Game_Lookup shown;
static char selected_path[PATHS_SIZE];
static uint8_t selected_md5[MD5_LENGTH];
static int selected_file_number;
static int64_t selected_ticks;
static Next next_step;
static Game_Search shown_search;
static int search_number;

#pragma region Games in JSON
static void free_screens(Game_Lookup* lookup)
{
    for (int i = 0; i < GAME_SCREEN_COUNT; i++)
    {
        free(lookup->screens[i].data);
        lookup->screens[i] = (Game_Picture){ 0 };
    }
}

static void copy_json_text(char* buffer, size_t size, const cJSON* text)
{
    Code_page_copy_utf8(buffer, size, cJSON_IsString(text) ? text->valuestring : "");
}

// The names of a list, separated by commas. As many as fit
static void copy_json_names(char* buffer, size_t size, const cJSON* list, const char* type)
{
    size_t length = 0;
    buffer[0] = '\0';

    const cJSON* item;
    cJSON_ArrayForEach(item, list)
    {
        const cJSON* name = cJSON_GetObjectItemCaseSensitive(item, "name");
        const cJSON* item_type = cJSON_GetObjectItemCaseSensitive(item, "type");
        if (!cJSON_IsString(name) || (type != NULL && cJSON_IsString(item_type) && strcmp(item_type->valuestring, type) != 0))
        {
            continue;
        }

        const int written = snprintf(buffer + length, size - length, "%s%s", length > 0 ? ", " : "", name->valuestring);
        if (written < 0 || (size_t)written >= size - length)
        {
            if (length > 0)
            {
                buffer[length] = '\0';
            }
            else
            {
                Code_page_copy_utf8(buffer, size, name->valuestring);
            }
            break;
        }
        length += (size_t)written;
    }
}

// An entry of ZXDB as all the answers have it. Returns false if it isn't one
static bool read_game(const cJSON* entry, Game_Info* game)
{
    const cJSON* id = cJSON_GetObjectItemCaseSensitive(entry, "_id");
    const cJSON* source = cJSON_GetObjectItemCaseSensitive(entry, "_source");
    const cJSON* title = cJSON_GetObjectItemCaseSensitive(source, "title");
    const cJSON* year = cJSON_GetObjectItemCaseSensitive(source, "originalYearOfRelease");

    game->id = cJSON_IsString(id) ? atoi(id->valuestring) : 0;
    game->year = cJSON_IsNumber(year) ? year->valueint : 0;
    copy_json_text(game->title, sizeof(game->title), title);
    copy_json_text(game->genre, sizeof(game->genre), cJSON_GetObjectItemCaseSensitive(source, "genre"));
    copy_json_text(game->machine, sizeof(game->machine), cJSON_GetObjectItemCaseSensitive(source, "machineType"));
    copy_json_names(game->publisher, sizeof(game->publisher), cJSON_GetObjectItemCaseSensitive(source, "publishers"), NULL);
    copy_json_names(game->authors, sizeof(game->authors), cJSON_GetObjectItemCaseSensitive(source, "authors"), "Creator");

    return game->id > 0 && game->title[0] != '\0';
}

// Returns the status of HTTP, and 0 also if what it receives isn't JSON
static int get_json(const char* address, cJSON** json)
{
    uint8_t* data;
    size_t length;
    int status = Http_client_get(address, ANSWER_MAX_LENGTH, &data, &length);

    *json = NULL;
    if (status == HTTP_CLIENT_OK)
    {
        *json = data != NULL ? cJSON_ParseWithLength((const char*)data, length) : NULL;
        if (*json == NULL)
        {
            status = 0;
        }
    }

    free(data);
    return status;
}
#pragma endregion

#pragma region Database
static void save_file(const uint8_t* md5, const Game_Info* game)
{
    Platform_lock(&database_lock);
    Game_database_save_file(md5, game);
    Platform_unlock(&database_lock);
}

static void save_no_game(const uint8_t* md5, time_t look_again)
{
    Platform_lock(&database_lock);
    Game_database_save_no_game(md5, look_again);
    Platform_unlock(&database_lock);
}

// All that the server knows of a game, or NULL. The caller deletes it
static cJSON* get_entry(int game_id, Game_Info* game)
{
    char address[ADDRESS_SIZE];
    snprintf(address, sizeof(address), "%s/entries/%07d?mode=compact", GAME_LOOKUP_SERVER, game_id);

    cJSON* entry;
    if (get_json(address, &entry) != HTTP_CLIENT_OK || !read_game(entry, game))
    {
        cJSON_Delete(entry);
        return NULL;
    }
    return entry;
}

// The entry is kept, for its screens
static Game_LookupState save_game_of_file(const uint8_t* md5, int game_id, Game_Info* game, cJSON** entry)
{
    *entry = get_entry(game_id, game);
    if (*entry == NULL)
    {
        return GAME_LOOKUP_NO_ANSWER;
    }

    save_file(md5, game);
    return GAME_LOOKUP_FOUND;
}
#pragma endregion

#pragma region Screens
// Another file was selected meanwhile
static bool is_replaced(void)
{
    Platform_lock(&lock);
    const bool replaced = online_worker.request.step != STEP_NONE || stopping;
    Platform_unlock(&lock);
    return replaced;
}

// Nor does a search of the user wait for all the screens: they go on after it
static bool are_screens_interrupted(void)
{
    Platform_lock(&lock);
    const bool interrupted = online_worker.request.step != STEP_NONE || search_request.step != STEP_NONE || stopping;
    Platform_unlock(&lock);
    return interrupted;
}

// A server can answer with something else, as a page that says that the file isn't there
static bool is_picture(const uint8_t* data, size_t length)
{
    return length == GAME_LOOKUP_SCREEN_LENGTH || (length > 4 && (memcmp(data, "GIF8", 4) == 0 || memcmp(data, "\x89PNG", 4) == 0));
}

// Returns false if it has to be tried again another time. Without a picture in that address, its data is NULL
static bool download_picture(const cJSON* path, Game_Picture* picture)
{
    if (!cJSON_IsString(path) || path->valuestring[0] != '/')
    {
        return true;
    }

    char address[ADDRESS_SIZE];
    int length = snprintf(address, sizeof(address), "%s", GAME_LOOKUP_MEDIA);
    for (const char* c = path->valuestring; *c != '\0'; c++)
    {
        if (length + 4 > ADDRESS_SIZE)
        {
            return true;
        }

        const bool plain = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || strchr("/-._~", *c) != NULL;
        length += snprintf(address + length, (size_t)(ADDRESS_SIZE - length), plain ? "%c" : "%%%02X", (uint8_t)*c);
    }

    const int status = Http_client_get(address, PICTURE_MAX_LENGTH, &picture->data, &picture->length);
    if (status == HTTP_CLIENT_OK && picture->data != NULL && is_picture(picture->data, picture->length))
    {
        return true;
    }

    free(picture->data);
    *picture = (Game_Picture){ 0 };
    return status == HTTP_CLIENT_OK || status == HTTP_CLIENT_NOT_FOUND;
}

// The first one of that type, or NULL
static const cJSON* find_screen(const cJSON* entry, const char* type)
{
    const cJSON* screens = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(entry, "_source"), "screens");
    const cJSON* screen;
    cJSON_ArrayForEach(screen, screens)
    {
        const cJSON* screen_type = cJSON_GetObjectItemCaseSensitive(screen, "type");
        if (cJSON_IsString(screen_type) && strcmp(screen_type->valuestring, type) == 0)
        {
            return screen;
        }
    }
    return NULL;
}

// Not all the screens are there as the memory of the Spectrum: the others are images
static bool download_screen(const cJSON* entry, Game_Screen screen, Game_Picture* picture)
{
    const cJSON* item = find_screen(entry, screen == GAME_SCREEN_LOADING ? "Loading screen" : "Running screen");
    if (item == NULL && screen == GAME_SCREEN_RUNNING)
    {
        item = find_screen(entry, "Opening screen");
    }

    return download_picture(cJSON_GetObjectItemCaseSensitive(item, "scrUrl"), picture)
        && (picture->data != NULL || (!are_screens_interrupted() && download_picture(cJSON_GetObjectItemCaseSensitive(item, "url"), picture)));
}

// Another file of the same game can have saved them. Returns false if one isn't there
static bool read_screens(Game_Lookup* found)
{
    bool complete = true;

    Platform_lock(&database_lock);
    for (int i = 0; i < GAME_SCREEN_COUNT; i++)
    {
        Game_Picture* picture = &found->screens[i];
        picture->data = Game_database_read_screen(found->game.id, (Game_Screen)i, &picture->length);
        complete = complete && picture->data != NULL;
    }
    Platform_unlock(&database_lock);
    return complete;
}

// The ones that the game is known not to have
static void remove_empty_screens(Game_Lookup* found)
{
    for (int i = 0; i < GAME_SCREEN_COUNT; i++)
    {
        if (found->screens[i].length == 0)
        {
            free(found->screens[i].data);
            found->screens[i].data = NULL;
        }
    }
}
#pragma endregion

#pragma region Search
// The other computers of ZXDB, that BadZX doesn't emulate. An unknown one can be a Spectrum
static bool is_other_computer(const char* machine)
{
    static const char* OTHERS[] = { "ZX8", "ZX-Spectrum Next", "SAM", "Sinclair QL", "Jupiter", "Lambda", "Cambridge", "ZX-Evolution", "ATM", "AT Computer", "Baltic" };

    for (size_t i = 0; i < sizeof(OTHERS) / sizeof(OTHERS[0]); i++)
    {
        if (strncmp(machine, OTHERS[i], strlen(OTHERS[i])) == 0)
        {
            return true;
        }
    }
    return false;
}

static void write_search_address(const char* title, char address[ADDRESS_SIZE])
{
    int length = snprintf(address, ADDRESS_SIZE, "%s/search/", GAME_LOOKUP_SERVER);

    for (int i = 0; title[i] != '\0' && i < SEARCH_TITLE_MAX; i++)
    {
        length += snprintf(address + length, (size_t)(ADDRESS_SIZE - length), "%%%02X", (uint8_t)title[i]);
    }

    snprintf(address + length, (size_t)(ADDRESS_SIZE - length), "?mode=tiny&contenttype=SOFTWARE&size=" SEARCH_SIZE);
}

static void add_games(const cJSON* hits, const char* title, Game_NamesLikeness likeness, Game_Info* games, int* count, int max_count)
{
    const cJSON* hit;
    cJSON_ArrayForEach(hit, hits)
    {
        if (*count == max_count)
        {
            break;
        }

        Game_Info* game = &games[*count];
        if (read_game(hit, game) && !is_other_computer(game->machine) && Game_names_compare(title, game->title) == likeness)
        {
            (*count)++;
        }
    }
}

static Game_LookupState search_by_name(const Request* request, Game_Lookup* found, cJSON** entry)
{
    char title[GAME_NAMES_SIZE];
    Game_names_get_title(request->path, title);

    if (title[0] != '\0')
    {
        char address[ADDRESS_SIZE];
        write_search_address(title, address);

        cJSON* json;
        if (get_json(address, &json) != HTTP_CLIENT_OK)
        {
            cJSON_Delete(json);
            return GAME_LOOKUP_NO_ANSWER;
        }

        // The server sorts them by likeness, and always adds others that only have a word in common
        const cJSON* hits = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(json, "hits"), "hits");
        add_games(hits, title, GAME_NAMES_SAME, found->candidates, &found->candidate_count, GAME_LOOKUP_CANDIDATES_MAX);
        const int same_count = found->candidate_count;
        add_games(hits, title, GAME_NAMES_SIMILAR, found->candidates, &found->candidate_count, GAME_LOOKUP_CANDIDATES_MAX);
        cJSON_Delete(json);

        if (same_count == 1)
        {
            return save_game_of_file(request->md5, found->candidates[0].id, &found->game, entry);
        }

        if (found->candidate_count > 0)
        {
            return GAME_LOOKUP_SEVERAL;
        }
    }

    save_no_game(request->md5, time(NULL) + LOOK_AGAIN_SECONDS);
    return GAME_LOOKUP_NOT_FOUND;
}

// A number can also be a name, as 1942, so the game with that ID goes first and the others after it
static void search_games(const char* text, Game_Search* found)
{
    if (strspn(text, "0123456789") == strlen(text) && strlen(text) <= GAME_ID_DIGITS)
    {
        cJSON* entry = get_entry(atoi(text), &found->games[0]);
        found->count = entry != NULL ? 1 : 0;
        cJSON_Delete(entry);
    }

    char address[ADDRESS_SIZE];
    write_search_address(text, address);

    cJSON* json;
    const int status = get_json(address, &json);
    const cJSON* hits = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(json, "hits"), "hits");

    const int first = found->count;
    const Game_NamesLikeness LIKENESSES[] = { GAME_NAMES_SAME, GAME_NAMES_SIMILAR, GAME_NAMES_DIFFERENT };
    for (int i = 0; i < 3; i++)
    {
        add_games(hits, text, LIKENESSES[i], found->games, &found->count, GAME_LOOKUP_SEARCH_MAX);
    }
    cJSON_Delete(json);

    // The one of the ID can be again among the others
    for (int i = first; first > 0 && i < found->count; i++)
    {
        if (found->games[i].id == found->games[0].id)
        {
            memmove(&found->games[i], &found->games[i + 1], (size_t)(found->count - i - 1) * sizeof(Game_Info));
            found->count--;
            break;
        }
    }

    found->state = found->count > 0 ? GAME_LOOKUP_SEVERAL : (status == HTTP_CLIENT_OK ? GAME_LOOKUP_NOT_FOUND : GAME_LOOKUP_NO_ANSWER);
}
#pragma endregion

#pragma region Answering a request
static Game_LookupState look_online(const Request* request, Game_Lookup* found, cJSON** entry)
{
    char address[ADDRESS_SIZE];
    int length = snprintf(address, sizeof(address), "%s/filecheck/", GAME_LOOKUP_SERVER);
    for (int i = 0; i < MD5_LENGTH; i++)
    {
        length += snprintf(address + length, sizeof(address) - (size_t)length, "%02x", request->md5[i]);
    }

    cJSON* json;
    const int status = get_json(address, &json);
    const cJSON* id = cJSON_GetObjectItemCaseSensitive(json, "entry_id");
    const int game_id = cJSON_IsString(id) ? atoi(id->valuestring) : 0;
    cJSON_Delete(json);

    if (is_replaced())
    {
        return GAME_LOOKUP_NO_ANSWER;
    }

    if (status == HTTP_CLIENT_OK && game_id > 0)
    {
        return save_game_of_file(request->md5, game_id, &found->game, entry);
    }

    return status == HTTP_CLIENT_NOT_FOUND ? search_by_name(request, found, entry) : GAME_LOOKUP_NO_ANSWER;
}

static void get_screens(const cJSON* entry, Answer* found)
{
    Game_Lookup* lookup = &found->lookup;

    if (!read_screens(lookup))
    {
        for (int i = 0; i < GAME_SCREEN_COUNT; i++)
        {
            Game_Picture* picture = &lookup->screens[i];
            if (picture->data != NULL)
            {
                continue;
            }

            if (!are_screens_interrupted() && download_screen(entry, (Game_Screen)i, picture))
            {
                Platform_lock(&database_lock);
                Game_database_save_screen(lookup->game.id, (Game_Screen)i, picture->data != NULL ? picture->data : (const uint8_t*)"", picture->length);
                Platform_unlock(&database_lock);
            }
            else if (are_screens_interrupted())
            {
                found->next = NEXT_SCREENS;
                break;
            }
        }
    }

    remove_empty_screens(lookup);
}

// What the database has of the game that was found, or of the one that the user chose
static void complete_from_database(Answer* found)
{
    found->lookup.state = GAME_LOOKUP_FOUND;
    found->next = read_screens(&found->lookup) ? NEXT_NOTHING : NEXT_SCREENS;
    remove_empty_screens(&found->lookup);
}

// Without waiting for the server. What the list of games doesn't have, as the authors, comes with the screens
static void save_choice(const Request* request, Answer* found)
{
    memcpy(found->md5, request->md5, MD5_LENGTH);
    found->next = NEXT_NOTHING;

    if (request->choice.id == 0)
    {
        save_no_game(request->md5, 0);
        found->lookup.state = GAME_LOOKUP_NOT_FOUND;
        return;
    }

    Platform_lock(&database_lock);
    Game_database_save_choice(request->md5, &request->choice);
    if (Game_database_find_file(request->md5, time(NULL), &found->lookup.game) != GAME_DATABASE_FOUND)
    {
        found->lookup.game = request->choice; // It couldn't be saved
    }
    Platform_unlock(&database_lock);

    complete_from_database(found);
}

static void look_in_database(const char* path, Answer* found)
{
    uint8_t* data;
    size_t length;
    if (File_read(path, FILE_MAX_LENGTH, &data, &length) != FILE_READ_OK)
    {
        found->lookup.state = GAME_LOOKUP_NONE;
        return;
    }

    Md5_calculate(data, length, found->md5);
    free(data);

    Platform_lock(&database_lock);
    const Game_DatabaseResult database_result = Game_database_find_file(found->md5, time(NULL), &found->lookup.game);
    Platform_unlock(&database_lock);

    found->next = NEXT_NOTHING;
    switch (database_result)
    {
        case GAME_DATABASE_FOUND:
            complete_from_database(found);
            break;

        case GAME_DATABASE_NO_GAME:
            found->lookup.state = GAME_LOOKUP_NOT_FOUND;
            break;

        default:
            found->lookup.state = GAME_LOOKUP_SEARCHING;
            found->next = NEXT_ONLINE;
            break;
    }
}
#pragma endregion

#pragma region Worker thread
// Waits for a request. Returns false when BadZX closes
static bool take_request(Worker* worker, Request* request)
{
    Platform_lock(&lock);
    Request* waiting = NULL;
    while (waiting == NULL)
    {
        if (worker == &database_worker && choice_request.step != STEP_NONE)
        {
            waiting = &choice_request;
        }
        else if (stopping)
        {
            break;
        }
        else if (worker == &online_worker && search_request.step != STEP_NONE)
        {
            waiting = &search_request;
        }
        else if (worker->request.step != STEP_NONE)
        {
            waiting = &worker->request;
        }
        else
        {
            Platform_condition_wait(&worker->request_waiting, &lock);
        }
    }

    if (waiting != NULL)
    {
        *request = *waiting;
        waiting->step = STEP_NONE;
    }

    Platform_unlock(&lock);
    return waiting != NULL;
}

// The screens are no longer of who gives it
static void give_answer(const Request* request, Answer* new_answer)
{
    Platform_lock(&lock);
    new_answer->file_number = request->file_number;
    if (request->file_number >= answer.file_number) // A late one doesn't replace what is known of the file selected now
    {
        free_screens(&answer.lookup);
        answer = *new_answer;
    }
    else
    {
        free_screens(&new_answer->lookup);
    }
    Platform_unlock(&lock);
}

static void run_database(void* data)
{
    (void)data;

    char* file_name = Paths_join(Paths_roaming_app_data, DATABASE_FILE_NAME);
    if (file_name != NULL)
    {
        Platform_lock(&database_lock);
        Game_database_open(file_name);
        Platform_unlock(&database_lock);
        free(file_name);
    }

    Request request;
    while (take_request(&database_worker, &request))
    {
        Answer found = { 0 };
        if (request.step == STEP_CHOICE)
        {
            save_choice(&request, &found);
        }
        else
        {
            look_in_database(request.path, &found);
        }
        give_answer(&request, &found);
    }

    // The other thread can still be waiting for the server: without a database, it doesn't save anything
    Platform_lock(&database_lock);
    Game_database_close();
    Platform_unlock(&database_lock);
}

static void answer_search(const Request* request, bool can_ask)
{
    static Game_Search found; // Only for this thread
    found = (Game_Search){ .state = GAME_LOOKUP_NO_ANSWER };
    if (can_ask)
    {
        search_games(request->path, &found);
    }

    Platform_lock(&lock);
    search_answer = found;
    search_answer_number = request->file_number;
    Platform_unlock(&lock);
}

static void run_online(void* data)
{
    (void)data;

    const bool can_ask = Http_client_init(USER_AGENT);

    Request request;
    while (take_request(&online_worker, &request))
    {
        if (request.step == STEP_SEARCH)
        {
            answer_search(&request, can_ask);
            continue;
        }

        Answer found = { 0 };
        memcpy(found.md5, request.md5, MD5_LENGTH);
        cJSON* entry = NULL;

        if (request.step == STEP_SCREENS)
        {
            entry = can_ask ? get_entry(request.choice.id, &found.lookup.game) : NULL;
            if (entry != NULL)
            {
                // Only the game: the user can have chosen another one for the file meanwhile
                Platform_lock(&database_lock);
                Game_database_save_game(&found.lookup.game);
                Platform_unlock(&database_lock);
            }
            else
            {
                found.lookup.game = request.choice;
            }
            found.lookup.state = GAME_LOOKUP_FOUND;
        }
        else
        {
            found.lookup.state = can_ask ? look_online(&request, &found.lookup, &entry) : GAME_LOOKUP_NO_ANSWER;
        }

        if (entry != NULL)
        {
            // The game first, without waiting for its screens
            Answer game = found;
            game.next = NEXT_ANSWER;
            give_answer(&request, &game);

            get_screens(entry, &found);
            cJSON_Delete(entry);
        }

        give_answer(&request, &found);
    }

    Http_client_clean_up();
}

static bool start_worker(Worker* worker)
{
    if (worker->thread == NULL)
    {
        worker->thread = Platform_thread_start(worker == &database_worker ? run_database : run_online, NULL);
    }
    return worker->thread != NULL;
}

// It takes the place of the one that is waiting, about the file selected before
static void send_request(Step step, const Game_Info* choice)
{
    Worker* worker = step == STEP_DATABASE || step == STEP_CHOICE ? &database_worker : &online_worker;
    Request* request = step == STEP_CHOICE ? &choice_request : &worker->request;
    if (!start_worker(worker))
    {
        next_step = NEXT_NOTHING;
        return;
    }

    Platform_lock(&lock);
    request->step = step;
    request->file_number = selected_file_number;
    memcpy(request->path, selected_path, sizeof(selected_path));
    memcpy(request->md5, selected_md5, MD5_LENGTH);
    if (choice != NULL)
    {
        request->choice = *choice;
    }
    answer.file_number = 0;
    Platform_condition_signal(&worker->request_waiting);
    Platform_unlock(&lock);

    next_step = NEXT_ANSWER;
}
#pragma endregion

#pragma region Public functions
// The screens that are already shown stay if the new answer doesn't have them: the server failed
static void take_answer(void)
{
    Game_Lookup previous = shown;

    shown = answer.lookup;
    shown.screens_version = previous.screens_version + 1;
    for (int i = 0; i < GAME_SCREEN_COUNT; i++)
    {
        if (shown.screens[i].data == NULL)
        {
            shown.screens[i] = previous.screens[i];
            previous.screens[i].data = NULL;
        }
        answer.lookup.screens[i] = (Game_Picture){ 0 };
    }
    free_screens(&previous);

    memcpy(selected_md5, answer.md5, MD5_LENGTH);
    next_step = answer.next;
    answer.taken = true;
}

void Game_lookup_select(const char* path)
{
    if (path == NULL || strlen(path) >= sizeof(selected_path))
    {
        path = "";
    }

    if (strcmp(path, selected_path) == 0)
    {
        return;
    }

    strcpy(selected_path, path);
    selected_file_number++;
    selected_ticks = Platform_get_ticks();
    next_step = NEXT_NOTHING;
    shown.state = GAME_LOOKUP_NONE;
    free_screens(&shown);
    shown.screens_version++;

    if (path[0] != '\0')
    {
        send_request(STEP_DATABASE, NULL);
        shown.state = next_step == NEXT_ANSWER ? GAME_LOOKUP_SEARCHING : GAME_LOOKUP_NONE;
    }
}

const Game_Lookup* Game_lookup_update(void)
{
    if (next_step == NEXT_ANSWER)
    {
        Platform_lock(&lock);
        if (answer.file_number == selected_file_number && !answer.taken)
        {
            take_answer();
        }
        Platform_unlock(&lock);
    }

    if (next_step == NEXT_ONLINE)
    {
        shown.state = Game_lookup_online ? GAME_LOOKUP_SEARCHING : GAME_LOOKUP_NOT_ONLINE;
    }

    if ((next_step == NEXT_ONLINE || next_step == NEXT_SCREENS) && Game_lookup_online && Platform_get_ticks() - selected_ticks >= ONLINE_DELAY)
    {
        send_request(next_step == NEXT_ONLINE ? STEP_ONLINE : STEP_SCREENS, &shown.game);
        if (next_step == NEXT_NOTHING && shown.state == GAME_LOOKUP_SEARCHING)
        {
            shown.state = GAME_LOOKUP_NO_ANSWER;
        }
    }

    return &shown;
}

const char* Game_lookup_get_path(void)
{
    return selected_path;
}

void Game_lookup_search(const char* text)
{
    search_number++;
    shown_search.count = 0;
    shown_search.version++;
    shown_search.state = GAME_LOOKUP_NONE;

    if (text[0] == '\0')
    {
        return;
    }

    if (!start_worker(&online_worker))
    {
        shown_search.state = GAME_LOOKUP_NO_ANSWER;
        return;
    }

    Platform_lock(&lock);
    search_request.step = STEP_SEARCH;
    search_request.file_number = search_number;
    Code_page_copy_utf8(search_request.path, sizeof(search_request.path), text);
    Platform_condition_signal(&online_worker.request_waiting);
    Platform_unlock(&lock);

    shown_search.state = GAME_LOOKUP_SEARCHING;
}

const Game_Search* Game_lookup_update_search(void)
{
    if (shown_search.state == GAME_LOOKUP_SEARCHING)
    {
        const int version = shown_search.version;

        Platform_lock(&lock);
        if (search_answer_number == search_number)
        {
            shown_search = search_answer;
            shown_search.version = version + 1;
        }
        Platform_unlock(&lock);
    }

    return &shown_search;
}

void Game_lookup_choose(const Game_Info* game)
{
    // Only then the MD5 of the file is known
    if (shown.state != GAME_LOOKUP_FOUND && shown.state != GAME_LOOKUP_SEVERAL && shown.state != GAME_LOOKUP_NOT_FOUND)
    {
        return;
    }

    static const Game_Info NO_GAME = { 0 };
    selected_file_number++; // The screens of the game that it had can still be coming
    send_request(STEP_CHOICE, game != NULL ? game : &NO_GAME);
    shown.state = next_step == NEXT_ANSWER ? GAME_LOOKUP_SEARCHING : GAME_LOOKUP_NO_ANSWER;
    free_screens(&shown);
    shown.screens_version++;
}

void Game_lookup_clean_up(void)
{
    Platform_lock(&lock);
    stopping = true;
    Platform_condition_signal(&database_worker.request_waiting);
    Platform_condition_signal(&online_worker.request_waiting);
    Platform_unlock(&lock);

    // If it's waiting for the server it's left alone. The database goes last, for what it was saving
    if (online_worker.thread != NULL)
    {
        Platform_thread_wait(online_worker.thread, STOP_WAIT_MS);
        online_worker.thread = NULL;
    }
    if (database_worker.thread != NULL)
    {
        Platform_thread_wait(database_worker.thread, STOP_WAIT_MS);
        database_worker.thread = NULL;
    }

    free_screens(&shown);
    Platform_lock(&lock);
    free_screens(&answer.lookup);
    Platform_unlock(&lock);
}
#pragma endregion
