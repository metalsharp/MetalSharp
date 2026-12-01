/* curl's secret options on its standard input (issue 857): how values are quoted, that curl itself reads them back
 * as written, and that nothing of them is on its command line. */
#include "metalsharp_backend/curl_config.h"

#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static char* read_fd(int fd) {
    char* text = calloc(1, 16384);
    size_t length = 0;
    ssize_t count;
    assert(text);
    while ((count = read(fd, text + length, 16383 - length)) > 0)
        length += (size_t)count;
    close(fd);
    return text;
}

int main(int argc, char** argv) {
    ms_curl_config config;
    char source[PATH_MAX], output[PATH_MAX], url[PATH_MAX + 16], argv_path[PATH_MAX];
    assert(argc == 2);

    /* quoting */
    ms_curl_config_init(&config);
    assert(ms_curl_config_add(&config, "header", "Authorization: Bearer a\"b\\c"));
    assert(ms_curl_config_add(&config, "user", "name:pass word"));
    int fd = ms_curl_config_take_fd(&config);
    assert(fd >= 0 && !config.text);
    char* text = read_fd(fd);
    assert(strcmp(text, "header = \"Authorization: Bearer a\\\"b\\\\c\"\nuser = \"name:pass word\"\n") == 0);
    free(text);

    /* a value that would start another line, an option that is not a name, and an empty config are refused */
    ms_curl_config_init(&config);
    assert(!ms_curl_config_add(&config, "header", "X: 1\nurl = \"http://example.invalid\""));
    assert(ms_curl_config_take_fd(&config) < 0);
    ms_curl_config_init(&config);
    assert(!ms_curl_config_add(&config, "header = \"x\"\nurl", "y"));
    assert(ms_curl_config_take_fd(&config) < 0);
    ms_curl_config_init(&config);
    assert(ms_curl_config_take_fd(&config) < 0);

    /* curl reads a URL and an output path with a quote and a backslash in it from its standard input */
    snprintf(source, sizeof(source), "%s/source.txt", argv[1]);
    snprintf(output, sizeof(output), "%s/out \"quoted\" back\\slash.txt", argv[1]);
    snprintf(url, sizeof(url), "file://%s", source);
    FILE* file = fopen(source, "w");
    assert(file && fputs("fetched", file) >= 0 && fclose(file) == 0);
    ms_curl_config_init(&config);
    assert(ms_curl_config_add(&config, "url", url));
    assert(ms_curl_config_add(&config, "output", output));
    fd = ms_curl_config_take_fd(&config);
    assert(fd >= 0);
    pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        dup2(fd, STDIN_FILENO);
        execl("/usr/bin/curl", "curl", "--silent", "--fail", "--config", "-", (char*)NULL);
        _exit(127);
    }
    close(fd);
    int status = 0;
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    file = fopen(output, "r");
    char fetched[16] = "";
    assert(file && fgets(fetched, sizeof(fetched), file) && fclose(file) == 0);
    assert(strcmp(fetched, "fetched") == 0);

    /* and a program started this way has only "--config -" on its command line: a stand-in that records its own */
    snprintf(argv_path, sizeof(argv_path), "%s/argv.txt", argv[1]);
    ms_curl_config_init(&config);
    assert(ms_curl_config_add(&config, "header", "Authorization: Bearer smoke-secret"));
    fd = ms_curl_config_take_fd(&config);
    assert(fd >= 0);
    child = fork();
    assert(child >= 0);
    if (child == 0) {
        dup2(fd, STDIN_FILENO);
        setenv("ARGV_OUT", argv_path, 1);
        execl("/bin/sh", "sh", "-c", "ps -o args= -p $$ > \"$ARGV_OUT\"; cat >> \"$ARGV_OUT.stdin\"", "curl",
              "--config", "-", (char*)NULL);
        _exit(127);
    }
    close(fd);
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    int in = open(argv_path, O_RDONLY);
    assert(in >= 0);
    text = read_fd(in);
    assert(strstr(text, "--config -") && !strstr(text, "smoke-secret"));
    free(text);
    strcat(argv_path, ".stdin");
    in = open(argv_path, O_RDONLY);
    assert(in >= 0);
    text = read_fd(in);
    assert(strcmp(text, "header = \"Authorization: Bearer smoke-secret\"\n") == 0);
    free(text);

    puts("curl config tests passed");
    return 0;
}
