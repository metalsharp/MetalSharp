#ifndef METALSHARP_BACKEND_HTTP_SERVER_H
#define METALSHARP_BACKEND_HTTP_SERVER_H

#include <signal.h>
#include <stdbool.h>
#include <stddef.h>

#define MS_HTTP_MAX_HEADER_BYTES (64U * 1024U)
#define MS_HTTP_MAX_BODY_BYTES   (64U * 1024U * 1024U)

typedef struct {
    char* method;
    char* target;
    char* path;
    char* query;
    char* client_token;
    unsigned char* body;
    size_t body_length;
} ms_http_request;

typedef struct {
    int status;
    const char* content_type;
    const unsigned char* body;
    size_t body_length;
    bool owns_body;
} ms_http_response;

typedef bool (*ms_http_handler)(const ms_http_request* request, ms_http_response* response, void* context);

void ms_http_request_free(ms_http_request* request);

/* Capture and unset the optional per-launch token before any helper is started.
 * Returns 0 for legacy mode, 1 for authenticated mode, -1 for invalid configuration. */
int ms_http_take_client_token(char token[65]);
/* Serve HTTP/1.1 on an owner-only Unix socket (see local_socket.h) until
 * stop_fd becomes readable (-1 to serve indefinitely). Connections from other
 * users are dropped before a request is read. */
int ms_http_serve_unix(const char* socket_path, int stop_fd, ms_http_handler handler, void* context,
                       const char* client_token);

#endif
