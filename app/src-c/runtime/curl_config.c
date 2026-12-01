#define __STDC_WANT_LIB_EXT1__ 1
#include "metalsharp_backend/curl_config.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* What a pipe takes without a reader on macOS; a config is a few hundred bytes. */
#define MS_CURL_CONFIG_MAX 8192

void ms_curl_secret_wipe(void* buffer, size_t size) {
    if (buffer && size)
        memset_s(buffer, size, 0, size);
}

void ms_curl_config_init(ms_curl_config* config) {
    memset(config, 0, sizeof(*config));
}

void ms_curl_config_free(ms_curl_config* config) {
    if (config->text) {
        memset_s(config->text, config->capacity, 0, config->capacity);
        free(config->text);
    }
    memset(config, 0, sizeof(*config));
}

static bool config_reserve(ms_curl_config* config, size_t extra) {
    if (config->length + extra + 1 <= config->capacity)
        return true;
    size_t capacity = config->capacity ? config->capacity * 2 : 512;
    while (capacity < config->length + extra + 1)
        capacity *= 2;
    /* not realloc: the old block would keep a copy of the secret */
    char* text = malloc(capacity);
    if (!text)
        return false;
    if (config->text) {
        memcpy(text, config->text, config->length);
        memset_s(config->text, config->capacity, 0, config->capacity);
        free(config->text);
    }
    config->text = text;
    config->capacity = capacity;
    return true;
}

bool ms_curl_config_add(ms_curl_config* config, const char* option, const char* value) {
    if (config->failed || !option || !option[0] || !value || strpbrk(value, "\r\n") ||
        strspn(option, "abcdefghijklmnopqrstuvwxyz0123456789-") != strlen(option) ||
        !config_reserve(config, strlen(option) + strlen(value) * 2 + 8)) {
        config->failed = true;
        return false;
    }
    char* out = config->text + config->length;
    out += strlen(strcpy(out, option));
    out += strlen(strcpy(out, " = \""));
    /* in a quoted value curl reads \\ and \" as those characters, and \t, \n, \r and \v as controls */
    for (const char* p = value; *p; p++) {
        if (*p == '\\' || *p == '"')
            *out++ = '\\';
        *out++ = *p;
    }
    *out++ = '"';
    *out++ = '\n';
    *out = 0;
    config->length = (size_t)(out - config->text);
    return true;
}

int ms_curl_config_take_fd(ms_curl_config* config) {
    int fds[2] = {-1, -1}, result = -1;
    if (!config->failed && config->length > 0 && config->length <= MS_CURL_CONFIG_MAX && pipe(fds) == 0) {
        size_t written = 0;
        (void)fcntl(fds[1], F_SETFL, fcntl(fds[1], F_GETFL) | O_NONBLOCK);
        while (written < config->length) {
            ssize_t count = write(fds[1], config->text + written, config->length - written);
            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0)
                break;
            written += (size_t)count;
        }
        close(fds[1]);
        if (written == config->length) {
            (void)fcntl(fds[0], F_SETFD, FD_CLOEXEC);
            result = fds[0];
        } else {
            close(fds[0]);
        }
    }
    ms_curl_config_free(config);
    return result;
}
