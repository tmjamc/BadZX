#ifndef HTTP_CLIENT_H
#define HTTP_CLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HTTP_CLIENT_OK        200
#define HTTP_CLIENT_NOT_FOUND 404

// Downloads small files with what each system has for it: http_client_windows.c (WinHTTP), http_client_linux.c (libcurl) and
// http_client_macos.m (NSURLSession). The system checks the certificates and knows the proxy.
// Only for one thread, as Http_client_get waits for the answer. That thread can be left alone when BadZX closes

// The user agent is how BadZX introduces itself to the servers. Returns false if the system can't do it: a Linux without libcurl
bool Http_client_init(const char* user_agent);
void Http_client_clean_up(void);

// Returns the status of HTTP, or 0 without a whole answer: no network, a wrong certificate, an answer longer than
// max_length or one that takes more than 20 seconds. The caller frees the buffer, which is NULL if the answer is empty or there is none.
// An address with https is never sent to one without it
int Http_client_get(const char* url, size_t max_length, uint8_t** buffer, size_t* length);

#endif
