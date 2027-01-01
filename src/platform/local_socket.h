#ifndef LOCAL_SOCKET_H
#define LOCAL_SOCKET_H

#include <stdbool.h>
#include <stddef.h>

// A server for programs of the same computer (127.0.0.1), one thread only. Nothing waits but Local_socket_send:
// local_socket_windows.c, and local_socket_posix.c for Linux and macOS

typedef struct Local_Socket Local_Socket;

// NULL if it can't, as when the port is being used
Local_Socket* Local_socket_listen(int port);

// NULL if nobody has connected
Local_Socket* Local_socket_accept(Local_Socket* listener);

// Returns the number of bytes, 0 if there is nothing yet, or -1 if the connection has ended
int Local_socket_receive(Local_Socket* connection, void* data, size_t size);

// Returns false if the connection has ended, or the other program doesn't read
bool Local_socket_send(Local_Socket* connection, const void* data, size_t length);

// Also with NULL
void Local_socket_close(Local_Socket* connection);

#endif
