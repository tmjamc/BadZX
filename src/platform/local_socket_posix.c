#include "local_socket.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

// Linux and macOS

#define SEND_TIMEOUT_MS 1000
#define NO_SOCKET       -1

// Writing to a connection that has ended must be an error, not a signal that closes BadZX
#ifdef MSG_NOSIGNAL
#define SEND_FLAGS MSG_NOSIGNAL
#else
#define SEND_FLAGS 0
#endif

struct Local_Socket
{
    int handle;
};

static Local_Socket* create(int handle)
{
    // Or the programs that BadZX starts, as the browser with the manual, keep the port and the connection open
    fcntl(handle, F_SETFD, FD_CLOEXEC);

    Local_Socket* connection = malloc(sizeof(Local_Socket));
    if (connection == NULL || fcntl(handle, F_SETFL, fcntl(handle, F_GETFL) | O_NONBLOCK) != 0)
    {
        close(handle);
        free(connection);
        return NULL;
    }

    connection->handle = handle;
    return connection;
}

static bool wait_until_writable(int handle)
{
    struct pollfd poll_handle = { handle, POLLOUT, 0 };
    return poll(&poll_handle, 1, SEND_TIMEOUT_MS) > 0;
}

Local_Socket* Local_socket_listen(int port)
{
    const int handle = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (handle == NO_SOCKET)
    {
        return NULL;
    }

    // Without it, the port can't be used again until a while after closing BadZX
    const int reuse = 1;
    setsockopt(handle, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct sockaddr_in address = { 0 };
    address.sin_family = AF_INET;
    address.sin_port = htons((uint16_t)port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(handle, (const struct sockaddr*)&address, sizeof(address)) != 0 || listen(handle, 1) != 0)
    {
        close(handle);
        return NULL;
    }

    return create(handle);
}

Local_Socket* Local_socket_accept(Local_Socket* listener)
{
    const int handle = accept(listener->handle, NULL, NULL);
    if (handle == NO_SOCKET)
    {
        return NULL;
    }

    // The answers are short, and the other program waits for each one
    const int on = 1;
    setsockopt(handle, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
#ifdef SO_NOSIGPIPE
    setsockopt(handle, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif

    return create(handle);
}

int Local_socket_receive(Local_Socket* connection, void* data, size_t size)
{
    const int count = (int)recv(connection->handle, data, size, 0);
    if (count > 0)
    {
        return count;
    }

    return count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? 0 : -1;
}

bool Local_socket_send(Local_Socket* connection, const void* data, size_t length)
{
    const char* next = data;
    while (length > 0)
    {
        const int count = (int)send(connection->handle, next, length, SEND_FLAGS);
        if (count > 0)
        {
            next += count;
            length -= (size_t)count;
        }
        else if (!(errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) || !wait_until_writable(connection->handle))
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
        close(connection->handle);
        free(connection);
    }
}
