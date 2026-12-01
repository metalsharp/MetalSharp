#ifndef METALSHARP_BACKEND_CURL_CONFIG_H
#define METALSHARP_BACKEND_CURL_CONFIG_H

#include <stdbool.h>
#include <stddef.h>

/* Options for curl that must not be on its command line, where every local process can read them (ps): API keys,
 * tokens, passwords, and URLs or bodies that carry one. They go to curl on its standard input instead, as a config
 * file (curl --config -):
 *
 *     ms_curl_config config;
 *     ms_curl_config_init(&config);
 *     ms_curl_config_add(&config, "header", "Authorization: Bearer ...");
 *     int fd = ms_curl_config_take_fd(&config);      // -1 on failure; the text is wiped either way
 *     ... in the child: dup2(fd, STDIN_FILENO), then exec curl with "--config", "-" among its arguments
 *     ... in the parent: close(fd)
 */
typedef struct {
    char* text;
    size_t length;
    size_t capacity;
    bool failed;
} ms_curl_config;

void ms_curl_config_init(ms_curl_config* config);

/* Adds `option = "value"` (option as curl's long name without the dashes: "url", "header", "user", "data",
 * "data-urlencode"). False, and the config fails as a whole, for a value with a line break or when out of memory. */
bool ms_curl_config_add(ms_curl_config* config, const char* option, const char* value);

/* The read end of a pipe that holds the config, for the child's standard input; the config is wiped and freed.
 * -1 when the config failed, is empty, or does not fit a pipe. */
int ms_curl_config_take_fd(ms_curl_config* config);

void ms_curl_config_free(ms_curl_config* config);

/* Zeroes a buffer that held a secret, in a way the compiler keeps. */
void ms_curl_secret_wipe(void* buffer, size_t size);

#endif
