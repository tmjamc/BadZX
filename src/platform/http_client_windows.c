#include "http_client.h"

#include <stdlib.h>
#include <windows.h>
#include <winhttp.h>
#include "code_page.h"
#include "platform.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define HOST_SIZE       256
#define STEP_TIMEOUT    5000 // Milliseconds, for each step until the answer starts
#define TOTAL_TIMEOUT   20000
#define FIRST_CAPACITY  16384

static HINTERNET session;

bool Http_client_init(const char* user_agent)
{
    wchar_t* wide_user_agent = Code_page_utf8_to_wide(user_agent);
    if (wide_user_agent == NULL)
    {
        return false;
    }

    session = WinHttpOpen(wide_user_agent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    free(wide_user_agent);

    if (session == NULL)
    {
        return false;
    }

    WinHttpSetTimeouts(session, STEP_TIMEOUT, STEP_TIMEOUT, STEP_TIMEOUT, STEP_TIMEOUT);

    DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(session, WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof(decompression));

    return true;
}

void Http_client_clean_up(void)
{
    if (session != NULL)
    {
        WinHttpCloseHandle(session);
        session = NULL;
    }
}

// Returns false if it isn't whole
static bool read_answer(HINTERNET request, int64_t end_ticks, size_t max_length, uint8_t** buffer, size_t* length)
{
    size_t capacity = 0;

    for (;;)
    {
        if (*length == capacity)
        {
            // One byte more than the maximum, to notice an answer that is longer
            capacity = min(capacity == 0 ? FIRST_CAPACITY : capacity * 2, max_length + 1);

            uint8_t* new_buffer = realloc(*buffer, capacity);
            if (new_buffer == NULL)
            {
                return false;
            }
            *buffer = new_buffer;
        }

        // Reading more than what has already arrived would wait for all of it, however slow the server is
        DWORD available = 0;
        DWORD read = 0;
        if (!WinHttpQueryDataAvailable(request, &available) || Platform_get_ticks() > end_ticks)
        {
            return false;
        }

        if (available == 0)
        {
            return true;
        }

        if (!WinHttpReadData(request, *buffer + *length, (DWORD)min(capacity - *length, available), &read) || read == 0)
        {
            return false;
        }

        *length += read;
        if (*length > max_length)
        {
            return false;
        }
    }
}

static int send_request(HINTERNET request, size_t max_length, uint8_t** buffer, size_t* length)
{
    const int64_t end_ticks = Platform_get_ticks() + TOTAL_TIMEOUT * PLATFORM_TICKS_PER_MILLISECOND;

    DWORD disabled_features = WINHTTP_DISABLE_COOKIES;
    WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disabled_features, sizeof(disabled_features));

    DWORD status = 0;
    DWORD status_size = sizeof(status);
    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
        || !WinHttpReceiveResponse(request, NULL)
        || !WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_NO_HEADER_INDEX))
    {
        return 0;
    }

    if (!read_answer(request, end_ticks, max_length, buffer, length))
    {
        return 0;
    }

    // WinHTTP doesn't tell that the connection was cut. There is no length if the answer was compressed, or if the server didn't know it
    DWORD expected_length = 0;
    DWORD expected_length_size = sizeof(expected_length);
    const bool has_length = WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &expected_length, &expected_length_size, WINHTTP_NO_HEADER_INDEX);

    return has_length && expected_length != *length ? 0 : (int)status;
}

int Http_client_get(const char* url, size_t max_length, uint8_t** buffer, size_t* length)
{
    *buffer = NULL;
    *length = 0;

    wchar_t* wide_url = Code_page_utf8_to_wide(url);
    if (wide_url == NULL)
    {
        return 0;
    }

    int status = 0;
    wchar_t host[HOST_SIZE];

    // The path points to the address, with what follows it: ?mode=tiny
    URL_COMPONENTS parts = { .dwStructSize = sizeof(parts), .lpszHostName = host, .dwHostNameLength = HOST_SIZE, .dwUrlPathLength = (DWORD)-1 };
    if (session != NULL && WinHttpCrackUrl(wide_url, 0, 0, &parts))
    {
        // WinHTTP keeps the connections of the session open for a while, so the next request to the same server is faster
        HINTERNET connection = WinHttpConnect(session, host, parts.nPort, 0);
        if (connection != NULL)
        {
            HINTERNET request = WinHttpOpenRequest(connection, L"GET", parts.lpszUrlPath, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
            if (request != NULL)
            {
                status = send_request(request, max_length, buffer, length);
                WinHttpCloseHandle(request);
            }
            WinHttpCloseHandle(connection);
        }
    }

    free(wide_url);

    if (status == 0 || *length == 0)
    {
        free(*buffer);
        *buffer = NULL;
        *length = 0;
    }
    return status;
}
