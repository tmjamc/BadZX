#include "local_socket.h"

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <winsock2.h>
#include <windows.h>

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SEND_TIMEOUT_MS 1000

struct Local_Socket
{
    SOCKET handle;
};

static Local_Socket* create(SOCKET handle)
{
    Local_Socket* connection = malloc(sizeof(Local_Socket));
    u_long non_blocking = 1;
    if (connection == NULL || ioctlsocket(handle, FIONBIO, &non_blocking) != 0)
    {
        closesocket(handle);
        free(connection);
        return NULL;
    }

    connection->handle = handle;
    return connection;
}

Local_Socket* Local_socket_listen(int port)
{
    // Windows frees it when the application ends
    static bool started = false;
    WSADATA information;
    if (!started && WSAStartup(MAKEWORD(2, 2), &information) != 0)
    {
        return NULL;
    }
    started = true;

    const SOCKET handle = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (handle == INVALID_SOCKET)
    {
        return NULL;
    }

    // Another program can't take the port meanwhile
    const BOOL exclusive = TRUE;
    setsockopt(handle, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&exclusive, sizeof(exclusive));

    struct sockaddr_in address = { 0 };
    address.sin_family = AF_INET;
    address.sin_port = htons((uint16_t)port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(handle, (const struct sockaddr*)&address, sizeof(address)) != 0 || listen(handle, 1) != 0)
    {
        closesocket(handle);
        return NULL;
    }

    return create(handle);
}

Local_Socket* Local_socket_accept(Local_Socket* listener)
{
    const SOCKET handle = accept(listener->handle, NULL, NULL);
    if (handle == INVALID_SOCKET)
    {
        return NULL;
    }

    // The answers are short, and the other program waits for each one
    const BOOL no_delay = TRUE;
    setsockopt(handle, IPPROTO_TCP, TCP_NODELAY, (const char*)&no_delay, sizeof(no_delay));

    return create(handle);
}

int Local_socket_receive(Local_Socket* connection, void* data, size_t size)
{
    const int count = (int)recv(connection->handle, data, (int)min(size, INT_MAX), 0);
    if (count > 0)
    {
        return count;
    }

    return count < 0 && WSAGetLastError() == WSAEWOULDBLOCK ? 0 : -1;
}

static bool wait_until_writable(SOCKET handle)
{
    WSAPOLLFD poll = { handle, POLLOUT, 0 };
    return WSAPoll(&poll, 1, SEND_TIMEOUT_MS) > 0;
}

bool Local_socket_send(Local_Socket* connection, const void* data, size_t length)
{
    const char* next = data;
    while (length > 0)
    {
        const int count = (int)send(connection->handle, next, (int)min(length, INT_MAX), 0);
        if (count > 0)
        {
            next += count;
            length -= (size_t)count;
        }
        else if (!WSAGetLastError() == WSAEWOULDBLOCK || !wait_until_writable(connection->handle))
        {
            return false;
        }
    }

    return true;
}

void Local_socket_close(Local_Socket* connection)
{
    if (connection != NULL)
    {
        closesocket(connection->handle);
        free(connection);
    }
}
