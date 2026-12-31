#include "http_client.h"

#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include "compiler.h"

// libcurl is opened when it's needed, so BadZX also starts on a system without it. These are the values of its curl.h, which never change
#define CURL_GLOBAL_DEFAULT 3
#define CURLE_OK            0
#define CURLPROTO_HTTP      1L
#define CURLPROTO_HTTPS     2L

#define CURLINFO_RESPONSE_CODE 0x200002

#define CURLOPT_LOW_SPEED_LIMIT   19
#define CURLOPT_LOW_SPEED_TIME    20
#define CURLOPT_FOLLOWLOCATION    52
#define CURLOPT_MAXREDIRS         68
#define CURLOPT_NOSIGNAL          99
#define CURLOPT_TIMEOUT_MS        155
#define CURLOPT_CONNECTTIMEOUT_MS 156
#define CURLOPT_PROTOCOLS         181
#define CURLOPT_REDIR_PROTOCOLS   182
#define CURLOPT_WRITEDATA         10001
#define CURLOPT_URL               10002
#define CURLOPT_USERAGENT         10018
#define CURLOPT_ACCEPT_ENCODING   10102
#define CURLOPT_WRITEFUNCTION     20011

#define CONNECT_TIMEOUT 5000L // Milliseconds
#define TOTAL_TIMEOUT   20000L
#define SILENCE_TIMEOUT 5L // Seconds without receiving anything, as on the other systems
#define REDIRECTIONS    5L
#define FIRST_CAPACITY  16384

typedef struct
{
    uint8_t* data;
    size_t length;
    size_t capacity;
    size_t max_length;
} Answer;

static void* library;
static void* curl;

static int (*global_init)(long);
static void (*global_cleanup)(void);
static void* (*easy_init)(void);
static void (*easy_cleanup)(void*);
static int (*easy_setopt)(void*, int, ...);
static int (*easy_perform)(void*);
static int (*easy_getinfo)(void*, int, ...);

// Any result but the size of the data stops the download
static size_t write_answer(const char* data, size_t size, size_t count, void* user_data)
{
    Answer* answer = user_data;
    const size_t length = size * count;

    if (length > answer->max_length - answer->length)
    {
        return length + 1;
    }

    if (length > answer->capacity - answer->length)
    {
        const size_t capacity = max(max(answer->capacity * 2, answer->length + length), FIRST_CAPACITY);
        uint8_t* new_data = realloc(answer->data, capacity);
        if (new_data == NULL)
        {
            return length + 1;
        }
        answer->data = new_data;
        answer->capacity = capacity;
    }

    if (length > 0)
    {
        memcpy(answer->data + answer->length, data, length);
        answer->length += length;
    }
    return length;
}

static bool load_library(void)
{
    static const char* NAMES[] = { "libcurl.so.4", "libcurl-gnutls.so.4" };

    for (int i = 0; i < 2 && library == NULL; i++)
    {
        library = dlopen(NAMES[i], RTLD_NOW | RTLD_LOCAL);
    }

    if (library == NULL)
    {
        return false;
    }

    global_init = dlsym(library, "curl_global_init");
    global_cleanup = dlsym(library, "curl_global_cleanup");
    easy_init = dlsym(library, "curl_easy_init");
    easy_cleanup = dlsym(library, "curl_easy_cleanup");
    easy_setopt = dlsym(library, "curl_easy_setopt");
    easy_perform = dlsym(library, "curl_easy_perform");
    easy_getinfo = dlsym(library, "curl_easy_getinfo");

    return global_init != NULL && global_cleanup != NULL && easy_init != NULL && easy_cleanup != NULL && easy_setopt != NULL && easy_perform != NULL && easy_getinfo != NULL;
}

bool Http_client_init(const char* user_agent)
{
    if (!load_library() || global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
    {
        return false;
    }

    // The same one for all the requests, which keeps the connection open for the next one
    curl = easy_init();
    if (curl == NULL)
    {
        return false;
    }

    easy_setopt(curl, CURLOPT_USERAGENT, user_agent); // It makes a copy
    easy_setopt(curl, CURLOPT_NOSIGNAL, 1L); // Its signals aren't for programs with several threads
    easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, CONNECT_TIMEOUT);
    easy_setopt(curl, CURLOPT_TIMEOUT_MS, TOTAL_TIMEOUT);
    easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, SILENCE_TIMEOUT);
    easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    easy_setopt(curl, CURLOPT_MAXREDIRS, REDIRECTIONS);
    easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
    easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, ""); // All the ones it knows
    easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_answer);

    return true;
}

// The library stays open: closing it isn't safe with some of the ones that it uses
void Http_client_clean_up(void)
{
    if (curl != NULL)
    {
        easy_cleanup(curl);
        global_cleanup();
        curl = NULL;
    }
}

int Http_client_get(const char* url, size_t max_length, uint8_t** buffer, size_t* length)
{
    *buffer = NULL;
    *length = 0;

    if (curl == NULL)
    {
        return 0;
    }

    Answer answer = { .max_length = max_length };
    long status = 0;

    const bool is_secure = _strnicmp(url, "https:", 6) == 0;
    easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, is_secure ? CURLPROTO_HTTPS : CURLPROTO_HTTP | CURLPROTO_HTTPS);
    easy_setopt(curl, CURLOPT_URL, url);
    easy_setopt(curl, CURLOPT_WRITEDATA, &answer);

    if (easy_perform(curl) != CURLE_OK || easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status) != CURLE_OK)
    {
        free(answer.data);
        return 0;
    }

    *buffer = answer.data;
    *length = answer.length;
    return (int)status;
}
