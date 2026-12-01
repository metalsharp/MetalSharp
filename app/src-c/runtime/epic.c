#include "metalsharp_backend/epic.h"
#include "metalsharp_backend/curl_config.h"
#include "metalsharp_backend/game_executable.h"
#include "metalsharp_backend/game_tuning.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/json_writer.h"
#include "metalsharp_backend/launch_log.h"
#include "metalsharp_backend/logs.h"
#include "metalsharp_backend/steam_actions.h"
#include "metalsharp_backend/wine_runtime.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define LEGENDARY_VERSION    "0.21.0"
#define LEGENDARY_URL        "https://github.com/legendary-gl/legendary/releases/download/0.21.0/legendary_macOS_arm64"
#define LEGENDARY_SHA256     "28f5f7d0eb8c029679d4faaa483ec85888af17a9a75977ae9170c21d8ce3428b"
#define LEGENDARY_MAX_OUTPUT (32U * 1024U * 1024U)

static char* epic_failure(const char* message) {
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, false);
    ms_json_writer_key(&writer, "error");
    ms_json_writer_string(&writer, message ? message : "Epic operation failed");
    ms_json_writer_object_end(&writer);
    return ms_json_writer_take(&writer);
}

static char* epic_join(const char* left, const char* right) {
    size_t left_length = strlen(left), right_length = strlen(right);
    bool slash = left_length > 0 && left[left_length - 1] != '/';
    char* result = malloc(left_length + right_length + (slash ? 2 : 1));
    if (result)
        snprintf(result, left_length + right_length + (slash ? 2 : 1), "%s%s%s", left, slash ? "/" : "", right);
    return result;
}

static bool epic_mkdir_p(const char* path) {
    char* copy = strdup(path);
    if (!copy)
        return false;
    for (size_t index = 1; copy[index]; index++) {
        if (copy[index] != '/')
            continue;
        copy[index] = 0;
        if (mkdir(copy, 0755) != 0 && errno != EEXIST) {
            free(copy);
            return false;
        }
        copy[index] = '/';
    }
    bool ok = mkdir(copy, 0755) == 0 || errno == EEXIST;
    free(copy);
    return ok;
}

static char* epic_read_text(const char* path, size_t limit) {
    FILE* file = fopen(path, "rb");
    char* data = NULL;
    long length;
    size_t read_length;
    if (!file || fseek(file, 0, SEEK_END) != 0)
        goto done;
    length = ftell(file);
    if (length < 0 || (size_t)length > limit || fseek(file, 0, SEEK_SET) != 0)
        goto done;
    data = malloc((size_t)length + 1);
    if (!data)
        goto done;
    read_length = fread(data, 1, (size_t)length, file);
    data[read_length] = 0;
done:
    if (file)
        fclose(file);
    return data;
}

static bool epic_write_text_atomic(const char* path, const char* text, mode_t mode) {
    char* temporary = malloc(strlen(path) + 40);
    int fd = -1;
    bool ok = false;
    if (!temporary)
        return false;
    snprintf(temporary, strlen(path) + 40, "%s.tmp.%ld", path, (long)getpid());
    fd = open(temporary, O_CREAT | O_EXCL | O_WRONLY, mode);
    if (fd < 0)
        goto done;
    size_t remaining = strlen(text);
    const char* cursor = text;
    while (remaining > 0) {
        ssize_t count = write(fd, cursor, remaining);
        if (count < 0) {
            if (errno == EINTR)
                continue;
            goto done;
        }
        cursor += count;
        remaining -= (size_t)count;
    }
    if (fsync(fd) != 0 || close(fd) != 0) {
        fd = -1;
        goto done;
    }
    fd = -1;
    if (rename(temporary, path) != 0)
        goto done;
    ok = true;
done:
    if (fd >= 0)
        close(fd);
    if (!ok)
        unlink(temporary);
    free(temporary);
    return ok;
}

static char* epic_root(const char* home) {
    return epic_join(home, "epic");
}

static char* epic_config_path(const char* home) {
    char* root = epic_root(home);
    char* result = root ? epic_join(root, "legendary") : NULL;
    free(root);
    return result;
}

static char* epic_logs_path(const char* home) {
    char* root = epic_root(home);
    char* result = root ? epic_join(root, "logs") : NULL;
    free(root);
    return result;
}

static char* epic_library_cache_path(const char* home) {
    char* root = epic_root(home);
    char* result = root ? epic_join(root, "library.json") : NULL;
    free(root);
    return result;
}

static char* epic_legendary_installed_path(const char* home) {
    char* config = epic_config_path(home);
    char* result = config ? epic_join(config, "installed.json") : NULL;
    free(config);
    return result;
}

static char* epic_tool_path(const char* home) {
    const char* override = getenv("METALSHARP_EPIC_LEGENDARY_BIN");
    if (override && override[0])
        return strdup(override);
    char* tools = epic_join(home, "tools/legendary");
    char* result = tools ? epic_join(tools, "legendary-" LEGENDARY_VERSION) : NULL;
    free(tools);
    return result;
}

static bool valid_app_name(const char* app_name) {
    size_t length = app_name ? strlen(app_name) : 0;
    if (length == 0 || length > 128)
        return false;
    for (size_t index = 0; index < length; index++)
        if (!isalnum((unsigned char)app_name[index]) && app_name[index] != '_' && app_name[index] != '-' &&
            app_name[index] != '.')
            return false;
    return true;
}

static char* request_app_name(const unsigned char* body, size_t body_length) {
    char error[160];
    char* app_name = NULL;
    ms_json* request = ms_json_parse((const char*)body, body_length, error, sizeof(error));
    if (request && ms_json_type_of(request) == MS_JSON_OBJECT)
        ms_json_as_string(ms_json_object_get(request, "appName"), &app_name);
    ms_json_free(request);
    if (!valid_app_name(app_name)) {
        free(app_name);
        return NULL;
    }
    return app_name;
}

static char* request_string(const unsigned char* body, size_t body_length, const char* key) {
    char error[160];
    char* value = NULL;
    ms_json* request = ms_json_parse((const char*)body, body_length, error, sizeof(error));
    if (request && ms_json_type_of(request) == MS_JSON_OBJECT)
        ms_json_as_string(ms_json_object_get(request, key), &value);
    ms_json_free(request);
    return value;
}

/* The Linux engine's lane (ms_linux_engine_available): legendary starts the game with metalsharp-linux-engine as its
 * Wine and the bottle's own Linux prefix, and none of MetalSharp Wine's launch steps run. */
#define EPIC_LINUX_ENGINE_LANE "linux_engine"

static bool is_linux_engine_lane(const char* pipeline) {
    return pipeline && !strcmp(pipeline, EPIC_LINUX_ENGINE_LANE);
}

static bool valid_pipeline(const char* pipeline) {
    static const char* const allowed[] = {"auto",   "d3dmetal", "vkd3d",  "dxmt", "dxmt_32", "m11",
                                          "m11_32", "m10",      "m10_32", "m9",   "d3d9",    "fna_arm64"};
    if (!pipeline)
        return false;
    /* the FEX build's Linux engine lane, kept while the engine is away (a launch then says it is missing) */
    if (is_linux_engine_lane(pipeline))
        return ms_wine_is_fex();
    /* the OpenGL lane (both runtimes) and MetalSharp Wine's DXVK lane */
    if (!strcmp(pipeline, "wine_bare") || (ms_wine_routes_lane("dxvk") && !strcmp(pipeline, "dxvk")))
        return true;
    for (size_t index = 0; index < sizeof(allowed) / sizeof(allowed[0]); index++)
        if (!strcmp(pipeline, allowed[index]))
            return true;
    return false;
}

static bool valid_mouse_mode(const char* mode) {
    return mode && (!strcmp(mode, "no-recenter") || !strcmp(mode, "auto"));
}

static char* epic_game_root(const char* home);

static bool path_within(const char* path, const char* root) {
    size_t length = root ? strlen(root) : 0;
    return length > 0 && !strncmp(path, root, length) && (path[length] == '/' || path[length] == 0);
}

static char* validated_install_root(const char* home, const char* requested) {
    if (!requested || !requested[0])
        return epic_game_root(home);
    char resolved[PATH_MAX];
    struct stat metadata;
    const char* user_home = getenv("HOME");
    if (requested[0] != '/' || !realpath(requested, resolved) || stat(resolved, &metadata) != 0 ||
        !S_ISDIR(metadata.st_mode))
        return NULL;
    if (strncmp(resolved, "/Volumes/", 9) && !path_within(resolved, home) && !path_within(resolved, user_home))
        return NULL;
    return ms_data_path_for_keeping(home, resolved);
}

static int epic_command_lock(const char* home) {
    char *root = epic_root(home), *path = NULL;
    int fd = -1;
    struct flock lock = {0};
    if (!root || !epic_mkdir_p(root))
        goto done;
    path = epic_join(root, "legendary.lock");
    fd = path ? open(path, O_CREAT | O_RDWR | O_CLOEXEC, 0600) : -1;
    if (fd < 0)
        goto done;
    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    while (fcntl(fd, F_SETLKW, &lock) != 0) {
        if (errno == EINTR)
            continue;
        close(fd);
        fd = -1;
        break;
    }
done:
    free(root);
    free(path);
    return fd;
}

/* stdin_fd: what the child reads on its standard input (a curl config with its secret options), or -1; it is
 * closed here either way. */
static int epic_run_capture_internal(const char* home, char* const argv[], const char* wine_prefix, char** output,
                                     const char* log_name, bool serialize_legendary, int stdin_fd) {
    int pipe_fds[2] = {-1, -1};
    pid_t child;
    int status = 0, log_fd = -1, lock_fd = -1;
    char *config = NULL, *logs = NULL, *log_path = NULL, *buffer = NULL;
    size_t length = 0, capacity = 8192;
    if (output)
        *output = NULL;
    if (serialize_legendary)
        lock_fd = epic_command_lock(home);
    if (serialize_legendary && lock_fd < 0)
        goto fail;
    config = epic_config_path(home);
    logs = epic_logs_path(home);
    if (!config || !logs || !epic_mkdir_p(config) || !epic_mkdir_p(logs) || pipe(pipe_fds) != 0)
        goto fail;
    log_path = epic_join(logs, log_name ? log_name : "legendary.log");
    log_fd = log_path ? open(log_path, O_CREAT | O_APPEND | O_WRONLY, 0600) : -1;
    child = fork();
    if (child == 0) {
        close(pipe_fds[0]);
        setenv("LEGENDARY_CONFIG_PATH", config, 1);
        if (wine_prefix)
            setenv("WINEPREFIX", wine_prefix, 1);
        dup2(pipe_fds[1], STDOUT_FILENO);
        if (log_fd >= 0)
            dup2(log_fd, STDERR_FILENO);
        if (stdin_fd >= 0)
            dup2(stdin_fd, STDIN_FILENO);
        close(pipe_fds[1]);
        if (log_fd >= 0)
            close(log_fd);
        execv(argv[0], argv);
        _exit(127);
    }
    close(pipe_fds[1]);
    pipe_fds[1] = -1;
    if (stdin_fd >= 0)
        close(stdin_fd);
    stdin_fd = -1;
    if (child < 0)
        goto fail;
    buffer = malloc(capacity);
    if (!buffer) {
        kill(child, SIGTERM);
        goto wait_fail;
    }
    for (;;) {
        if (length + 4096 + 1 > capacity) {
            size_t next = capacity * 2;
            if (next > LEGENDARY_MAX_OUTPUT)
                next = LEGENDARY_MAX_OUTPUT;
            if (next <= capacity) {
                kill(child, SIGTERM);
                goto wait_fail;
            }
            char* grown = realloc(buffer, next);
            if (!grown) {
                kill(child, SIGTERM);
                goto wait_fail;
            }
            buffer = grown;
            capacity = next;
        }
        ssize_t count = read(pipe_fds[0], buffer + length, capacity - length - 1);
        if (count > 0) {
            length += (size_t)count;
            continue;
        }
        if (count < 0 && errno == EINTR)
            continue;
        break;
    }
    buffer[length] = 0;
wait_fail:
    while (waitpid(child, &status, 0) < 0 && errno == EINTR)
        ;
    if (output) {
        *output = buffer;
        buffer = NULL;
    }
    free(buffer);
    close(pipe_fds[0]);
    if (log_fd >= 0)
        close(log_fd);
    free(config);
    free(logs);
    free(log_path);
    if (lock_fd >= 0)
        close(lock_fd);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
fail:
    if (stdin_fd >= 0)
        close(stdin_fd);
    if (pipe_fds[0] >= 0)
        close(pipe_fds[0]);
    if (pipe_fds[1] >= 0)
        close(pipe_fds[1]);
    if (log_fd >= 0)
        close(log_fd);
    free(buffer);
    free(config);
    free(logs);
    free(log_path);
    if (lock_fd >= 0)
        close(lock_fd);
    return -1;
}

static int epic_run_capture(const char* home, char* const argv[], const char* wine_prefix, char** output,
                            const char* log_name) {
    return epic_run_capture_internal(home, argv, wine_prefix, output, log_name, true, -1);
}

static int epic_run_capture_external(const char* home, char* const argv[], char** output, const char* log_name) {
    return epic_run_capture_internal(home, argv, NULL, output, log_name, false, -1);
}

static int epic_run_capture_external_stdin(const char* home, char* const argv[], int stdin_fd, char** output,
                                           const char* log_name) {
    return epic_run_capture_internal(home, argv, NULL, output, log_name, false, stdin_fd);
}

static bool legendary_binary_shape(const char* path) {
    unsigned char header[8];
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    ssize_t count = read(fd, header, sizeof(header));
    close(fd);
    return count == (ssize_t)sizeof(header) && header[0] == 0xcf && header[1] == 0xfa && header[2] == 0xed &&
           header[3] == 0xfe && header[4] == 0x0c && header[5] == 0x00 && header[6] == 0x00 && header[7] == 0x01;
}

static bool legendary_sha256_matches(const char* path) {
    int pipe_fds[2];
    pid_t child;
    int status = 0;
    char output[256] = {0};
    if (pipe(pipe_fds) != 0)
        return false;
    child = fork();
    if (child == 0) {
        close(pipe_fds[0]);
        dup2(pipe_fds[1], STDOUT_FILENO);
        dup2(pipe_fds[1], STDERR_FILENO);
        close(pipe_fds[1]);
        char* const argv[] = {"/usr/bin/shasum", "-a", "256", (char*)path, NULL};
        execv(argv[0], argv);
        _exit(127);
    }
    close(pipe_fds[1]);
    ssize_t count = read(pipe_fds[0], output, sizeof(output) - 1);
    close(pipe_fds[0]);
    while (waitpid(child, &status, 0) < 0 && errno == EINTR)
        ;
    return count > 64 && WIFEXITED(status) && WEXITSTATUS(status) == 0 &&
           !strncmp(output, LEGENDARY_SHA256, strlen(LEGENDARY_SHA256));
}

static bool legendary_available(const char* home) {
    char* tool = epic_tool_path(home);
    bool available = tool && access(tool, X_OK) == 0 && legendary_binary_shape(tool) && legendary_sha256_matches(tool);
    free(tool);
    return available;
}

static char* epic_game_root(const char* home) {
    char *config_dir = epic_join(home, "launcher-games/epic"), *location = NULL, *configured = NULL, *result = NULL;
    if (!config_dir)
        return NULL;
    location = epic_join(config_dir, "location.txt");
    configured = location ? epic_read_text(location, PATH_MAX) : NULL;
    if (configured) {
        char* newline = strpbrk(configured, "\r\n");
        if (newline)
            *newline = 0;
        size_t home_length = strlen(home);
        if (configured[0] == '/' && (!strncmp(configured, "/Volumes/", 9) ||
                                     (!strncmp(configured, home, home_length) &&
                                      (configured[home_length] == '/' || configured[home_length] == 0))))
            result = strdup(configured);
    }
    if (!result)
        result = epic_join(config_dir, "library");
    if (result)
        epic_mkdir_p(result);
    free(config_dir);
    free(location);
    free(configured);
    return result;
}

static char* epic_account_name(const char* home) {
    char *config = epic_config_path(home), *user_path = config ? epic_join(config, "user.json") : NULL;
    char* raw = user_path ? epic_read_text(user_path, 1024 * 1024) : NULL;
    char* display_name = NULL;
    if (raw) {
        char error[160];
        ms_json* user = ms_json_parse(raw, strlen(raw), error, sizeof(error));
        if (user && ms_json_type_of(user) == MS_JSON_OBJECT)
            ms_json_as_string(ms_json_object_get(user, "displayName"), &display_name);
        ms_json_free(user);
    }
    free(config);
    free(user_path);
    free(raw);
    return display_name;
}

static char* epic_status(const char* home, bool ok, const char* error_message) {
    char *tool = epic_tool_path(home), *config = epic_config_path(home), *root = epic_game_root(home);
    char* account = epic_account_name(home);
    bool tool_available = legendary_available(home);
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, ok);
    ms_json_writer_key(&writer, "toolAvailable");
    ms_json_writer_bool(&writer, tool_available);
    ms_json_writer_key(&writer, "toolVersion");
    ms_json_writer_string(&writer, LEGENDARY_VERSION);
    ms_json_writer_key(&writer, "toolPath");
    ms_json_writer_string(&writer, tool ? tool : "");
    ms_json_writer_key(&writer, "authenticated");
    ms_json_writer_bool(&writer, account && account[0]);
    ms_json_writer_key(&writer, "account");
    if (account && account[0])
        ms_json_writer_string(&writer, account);
    else
        ms_json_writer_null(&writer);
    ms_json_writer_key(&writer, "configPath");
    ms_json_writer_string(&writer, config ? config : "");
    ms_json_writer_key(&writer, "gameRoot");
    ms_json_writer_string(&writer, root ? root : "");
    /* whether the Linux engine lane is offered (the FEX build, with the engine installed) */
    ms_json_writer_key(&writer, "linuxEngine");
    ms_json_writer_bool(&writer, ms_linux_engine_available(home));
    if (error_message) {
        ms_json_writer_key(&writer, "error");
        ms_json_writer_string(&writer, error_message);
    }
    ms_json_writer_object_end(&writer);
    free(tool);
    free(config);
    free(root);
    free(account);
    return ms_json_writer_take(&writer);
}

char* ms_epic_status_json(const char* home) {
    return epic_status(home, true, NULL);
}

char* ms_epic_install_tool_json(const char* home) {
    char *tool = epic_tool_path(home), *directory = NULL, *temporary = NULL, *logs = NULL, *log_path = NULL;
    int log_fd = -1, status = -1;
    char* result = NULL;
    if (!tool)
        return epic_failure("could not resolve Legendary tool path");
    char* slash = strrchr(tool, '/');
    if (slash)
        directory = strndup(tool, (size_t)(slash - tool));
    if (!directory || !epic_mkdir_p(directory)) {
        result = epic_failure("could not create Legendary tool directory");
        goto done;
    }
    if (access(tool, X_OK) == 0 && legendary_binary_shape(tool) && legendary_sha256_matches(tool)) {
        result = epic_status(home, true, NULL);
        goto done;
    }
    temporary = malloc(strlen(tool) + 32);
    if (!temporary) {
        result = epic_failure("out of memory");
        goto done;
    }
    snprintf(temporary, strlen(tool) + 32, "%s.part.%ld", tool, (long)getpid());
    logs = epic_logs_path(home);
    if (!logs || !epic_mkdir_p(logs)) {
        result = epic_failure("could not create Epic log directory");
        goto done;
    }
    log_path = epic_join(logs, "legendary-install.log");
    log_fd = log_path ? open(log_path, O_CREAT | O_TRUNC | O_WRONLY, 0600) : -1;
    pid_t child = fork();
    if (child == 0) {
        if (log_fd >= 0) {
            dup2(log_fd, STDOUT_FILENO);
            dup2(log_fd, STDERR_FILENO);
        }
        char* const argv[] = {"/usr/bin/curl",
                              "--fail",
                              "--location",
                              "--silent",
                              "--show-error",
                              "--proto",
                              "=https",
                              "--proto-redir",
                              "=https",
                              "--tlsv1.2",
                              "--retry",
                              "2",
                              "--connect-timeout",
                              "20",
                              "--max-time",
                              "1800",
                              "--max-filesize",
                              "67108864",
                              "-A",
                              "MetalSharp/" MS_BACKEND_VERSION,
                              "-o",
                              temporary,
                              LEGENDARY_URL,
                              NULL};
        execv(argv[0], argv);
        _exit(127);
    }
    if (child < 0) {
        result = epic_failure("could not start Legendary download");
        goto done;
    }
    while (waitpid(child, &status, 0) < 0 && errno == EINTR)
        ;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || !legendary_binary_shape(temporary) ||
        !legendary_sha256_matches(temporary) || chmod(temporary, 0755) != 0 || rename(temporary, tool) != 0) {
        result = epic_failure("Legendary download failed integrity validation");
        goto done;
    }
    result = epic_status(home, true, NULL);
done:
    if (log_fd >= 0)
        close(log_fd);
    if (temporary)
        unlink(temporary);
    free(tool);
    free(directory);
    free(temporary);
    free(logs);
    free(log_path);
    return result;
}

char* ms_epic_auth_json(const char* home, const unsigned char* body, size_t body_length) {
    char error[160];
    char* code = NULL;
    ms_json* request = ms_json_parse((const char*)body, body_length, error, sizeof(error));
    if (request && ms_json_type_of(request) == MS_JSON_OBJECT)
        ms_json_as_string(ms_json_object_get(request, "code"), &code);
    ms_json_free(request);
    if (!code || strlen(code) < 8 || strlen(code) > 4096) {
        free(code);
        return epic_failure("a valid Epic authorization code is required");
    }
    char* tool = epic_tool_path(home);
    if (!tool || !legendary_available(home)) {
        free(code);
        free(tool);
        return epic_failure("Legendary is not installed");
    }
    char* const argv[] = {tool, "auth", "--code", code, NULL};
    int status = epic_run_capture(home, argv, NULL, NULL, "legendary-auth.log");
    free(code);
    free(tool);
    char* account = status == 0 ? epic_account_name(home) : NULL;
    bool authenticated = account && account[0];
    free(account);
    if (!authenticated)
        return epic_failure("Epic authentication failed; sign in again or inspect legendary-auth.log");
    return epic_status(home, true, NULL);
}

char* ms_epic_logout_json(const char* home) {
    char* tool = epic_tool_path(home);
    if (!tool || !legendary_available(home)) {
        free(tool);
        return epic_failure("Legendary is not installed");
    }
    char* const argv[] = {tool, "auth", "--delete", NULL};
    int status = epic_run_capture(home, argv, NULL, NULL, "legendary-auth.log");
    if (status == 0) {
        char* cache = epic_library_cache_path(home);
        if (cache)
            unlink(cache);
        free(cache);
    }
    free(tool);
    return status == 0 ? epic_status(home, true, NULL) : epic_failure("Epic logout failed");
}

static char* json_string_field(const ms_json* object, const char* key) {
    char* result = NULL;
    if (object)
        ms_json_as_string(ms_json_object_get(object, key), &result);
    return result;
}

static const ms_json* installed_for_app(const ms_json* installed, const char* app_name) {
    if (!installed)
        return NULL;
    if (ms_json_type_of(installed) == MS_JSON_OBJECT)
        return ms_json_object_get(installed, app_name);
    if (ms_json_type_of(installed) != MS_JSON_ARRAY)
        return NULL;
    for (size_t index = 0; index < ms_json_array_length(installed); index++) {
        const ms_json* item = ms_json_array_get(installed, index);
        char* candidate = json_string_field(item, "app_name");
        bool match = candidate && !strcmp(candidate, app_name);
        free(candidate);
        if (match)
            return item;
    }
    return NULL;
}

static char* epic_installed_game_path(const char* home, const char* app_name) {
    char* path = epic_legendary_installed_path(home);
    char* raw = path ? epic_read_text(path, LEGENDARY_MAX_OUTPUT) : NULL;
    char error[160];
    ms_json* installed = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    const ms_json* record = installed_for_app(installed, app_name);
    char* install_path = json_string_field(record, "install_path");
    free(path);
    free(raw);
    ms_json_free(installed);
    return install_path;
}

/* Put the bottle's graphics route DLLs next to the game's exe (the same staging
 * Steam games get), or clear MetalSharp's route DLLs for Auto/Wine. */
/* A stable id for an Epic game's per-game settings (caches, launch.env), with the top bit set like
 * the other launchers' synthetic ids so it is never taken for a Steam app. */
static unsigned epic_game_id(const char* app_name) {
    unsigned hash = 5381;
    for (const unsigned char* c = (const unsigned char*)app_name; c && *c; c++)
        hash = hash * 33 + *c;
    return hash | 0x80000000u;
}

static char* epic_prefix_path(const char* home, const char* app_name);

/* launching: the game starts next, so its Game Settings are prepared too (game_tuning.h). */
static bool epic_stage_route(const char* home, const char* app_name, const char* pipeline, const char* known_executable,
                             bool launching) {
    char* path = epic_legendary_installed_path(home);
    char* raw = path ? epic_read_text(path, LEGENDARY_MAX_OUTPUT) : NULL;
    char error[160];
    ms_json* installed = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    const ms_json* record = installed_for_app(installed, app_name);
    char* install_path = json_string_field(record, "install_path");
    char* relative = json_string_field(record, "executable");
    char* executable = NULL;
    bool ok = false;
    free(path);
    free(raw);
    ms_json_free(installed);
    if (!install_path)
        goto done;
    if (known_executable && known_executable[0])
        executable = strdup(known_executable);
    else if (ms_game_executable_override_load(home, "epic", app_name, install_path, &executable) == 0) {
        executable = ms_witcher3_game_executable(install_path);
        if (!executable && relative && relative[0]) {
            executable = relative[0] == '/' ? strdup(relative) : epic_join(install_path, relative);
            if (executable && access(executable, F_OK) != 0) {
                free(executable);
                executable = NULL;
            }
        }
        if (!executable)
            executable = ms_game_find_executable_in_directory(install_path);
    }
    if (!executable)
        goto done;
    if (!pipeline || !pipeline[0] || !strcmp(pipeline, "auto") || !strcmp(pipeline, "wine_bare")) {
        ms_steam_cleanup_route_dlls(home, pipeline && pipeline[0] ? pipeline : "auto", install_path, executable);
        ok = true;
    } else
        ok = ms_steam_stage_route_for_executable(home, pipeline, install_path, executable);
    /* The fex build: legendary starts the game, which takes its route from launch.env. */
    if (ok)
        ok = ms_steam_write_game_launch_env(home, epic_game_id(app_name), pipeline, install_path, executable);
    if (launching) {
        char* prefix = epic_prefix_path(home, app_name);
        if (prefix)
            ms_game_tuning_prepare_launch(home, "epic", app_name, prefix, install_path, executable);
        free(prefix);
    }
done:
    free(executable);
    free(relative);
    free(install_path);
    return ok;
}

static char* epic_thegamesdb_key_path(const char* home) {
    return epic_join(home, "cache/thegamesdb_config.json");
}

static char* epic_thegamesdb_api_key(const char* home) {
    char* path = epic_thegamesdb_key_path(home);
    char* text = path ? epic_read_text(path, 8192) : NULL;
    char* key = NULL;
    char error[128];
    ms_json* config = text ? ms_json_parse(text, strlen(text), error, sizeof(error)) : NULL;
    if (config && ms_json_type_of(config) == MS_JSON_OBJECT)
        (void)ms_json_as_string(ms_json_object_get(config, "api_key"), &key);
    ms_json_free(config);
    free(text);
    free(path);
    return key;
}

char* ms_epic_thegamesdb_api_key_status_json(const char* home) {
    char* key = epic_thegamesdb_api_key(home);
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "configured");
    ms_json_writer_bool(&writer, key && key[0]);
    ms_json_writer_object_end(&writer);
    free(key);
    return ms_json_writer_take(&writer);
}

char* ms_epic_save_thegamesdb_api_key_json(const char* home, const unsigned char* body, size_t body_length,
                                           int* status) {
    char error[128];
    ms_json* request = body ? ms_json_parse((const char*)body, body_length, error, sizeof(error)) : NULL;
    char* key = NULL;
    char *directory = epic_join(home, "cache"), *path = epic_thegamesdb_key_path(home), *json = NULL, *result = NULL;
    ms_json_writer writer;
    if (status)
        *status = 400;
    if (!request || ms_json_type_of(request) != MS_JSON_OBJECT ||
        !ms_json_as_string(ms_json_object_get(request, "key"), &key) || strlen(key) > 1024) {
        ms_json_free(request);
        free(key);
        free(directory);
        free(path);
        return epic_failure("a valid TheGamesDB API key is required");
    }
    for (const unsigned char* character = (const unsigned char*)key; *character; character++) {
        if (*character < 0x20 || *character == 0x7f) {
            ms_json_free(request);
            free(key);
            free(directory);
            free(path);
            return epic_failure("TheGamesDB API key contains invalid characters");
        }
    }
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "api_key");
    ms_json_writer_string(&writer, key);
    ms_json_writer_object_end(&writer);
    json = ms_json_writer_take(&writer);
    bool saved = directory && path && json && epic_mkdir_p(directory) && epic_write_text_atomic(path, json, 0600);
    if (saved) {
        ms_json_writer_init(&writer);
        ms_json_writer_object_begin(&writer);
        ms_json_writer_key(&writer, "ok");
        ms_json_writer_bool(&writer, true);
        ms_json_writer_key(&writer, "configured");
        ms_json_writer_bool(&writer, key[0] != '\0');
        ms_json_writer_object_end(&writer);
        result = ms_json_writer_take(&writer);
        if (status)
            *status = result ? 200 : 500;
    } else {
        result = epic_failure("could not save TheGamesDB API key");
        if (status)
            *status = 500;
    }
    ms_json_free(request);
    free(key);
    free(directory);
    free(path);
    free(json);
    return result;
}

static char* epic_thegamesdb_cache_path(const char* home, const char* app_name) {
    char* directory = epic_join(home, "epic/artwork");
    char filename[160];
    snprintf(filename, sizeof(filename), "%s.json", app_name);
    char* path = directory ? epic_join(directory, filename) : NULL;
    free(directory);
    return path;
}

#define EPIC_ARTWORK_MAX_BYTES (10U * 1024U * 1024U)

static char* epic_thegamesdb_image_path(const char* home, const char* app_name, const char* url) {
    char* directory = epic_join(home, "epic/artwork");
    const char* extension = ".jpg";
    const char* filename_start = url ? strrchr(url, '/') : NULL;
    const char* dot = filename_start ? strrchr(filename_start, '.') : NULL;
    if (dot && strcasecmp(dot, ".png") == 0)
        extension = ".png";
    else if (dot && strcasecmp(dot, ".webp") == 0)
        extension = ".webp";
    char filename[160];
    snprintf(filename, sizeof(filename), "%s%s", app_name, extension);
    char* path = directory ? epic_join(directory, filename) : NULL;
    free(directory);
    return path;
}

static bool epic_artwork_signature(const unsigned char* bytes, size_t length) {
    static const unsigned char png_signature[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    return length >= 12 && ((bytes[0] == 0xff && bytes[1] == 0xd8 && bytes[2] == 0xff) ||
                            memcmp(bytes, png_signature, sizeof(png_signature)) == 0 ||
                            (memcmp(bytes, "RIFF", 4) == 0 && memcmp(bytes + 8, "WEBP", 4) == 0));
}

static bool epic_artwork_file_valid(const char* path) {
    unsigned char signature[12];
    struct stat metadata;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    bool valid = fstat(fd, &metadata) == 0 && S_ISREG(metadata.st_mode) && metadata.st_size >= 12 &&
                 (uint64_t)metadata.st_size <= EPIC_ARTWORK_MAX_BYTES &&
                 read(fd, signature, sizeof(signature)) == (ssize_t)sizeof(signature) &&
                 epic_artwork_signature(signature, sizeof(signature));
    close(fd);
    return valid;
}

static bool epic_copy_artwork_fixture(const char* source, const char* destination) {
    int input = -1, output = -1;
    struct stat metadata;
    unsigned char buffer[16384];
    bool ok = false;
    input = open(source, O_RDONLY | O_CLOEXEC);
    if (input < 0 || fstat(input, &metadata) != 0 || !S_ISREG(metadata.st_mode) || metadata.st_size < 12 ||
        (uint64_t)metadata.st_size > EPIC_ARTWORK_MAX_BYTES)
        goto done;
    output = open(destination, O_CREAT | O_TRUNC | O_WRONLY | O_CLOEXEC, 0600);
    if (output < 0)
        goto done;
    for (;;) {
        ssize_t count = read(input, buffer, sizeof(buffer));
        if (count < 0) {
            if (errno == EINTR)
                continue;
            goto done;
        }
        if (count == 0)
            break;
        size_t written = 0;
        while (written < (size_t)count) {
            ssize_t amount = write(output, buffer + written, (size_t)count - written);
            if (amount < 0) {
                if (errno == EINTR)
                    continue;
                goto done;
            }
            written += (size_t)amount;
        }
    }
    if (fsync(output) != 0)
        goto done;
    ok = true;
done:
    if (input >= 0)
        close(input);
    if (output >= 0 && close(output) != 0)
        ok = false;
    return ok;
}

static bool epic_download_thegamesdb_artwork(const char* home, const char* app_name, const char* url) {
    char *path = epic_thegamesdb_image_path(home, app_name, url), *temporary = NULL,
         *directory = epic_join(home, "epic/artwork");
    const char* fixture = getenv("METALSHARP_THEGAMESDB_IMAGE_FIXTURE");
    bool saved = false;
    if (!path || !directory || !epic_mkdir_p(directory))
        goto done;
    if (epic_artwork_file_valid(path)) {
        saved = true;
        goto done;
    }
    temporary = malloc(strlen(path) + 40);
    if (!temporary)
        goto done;
    snprintf(temporary, strlen(path) + 40, "%s.tmp.%ld", path, (long)getpid());
    (void)unlink(temporary);
    if (fixture && fixture[0]) {
        if (!epic_copy_artwork_fixture(fixture, temporary))
            goto done;
    } else {
        char max_size[24];
        snprintf(max_size, sizeof(max_size), "%u", EPIC_ARTWORK_MAX_BYTES);
        char* const argv[] = {"/usr/bin/curl",
                              "--fail",
                              "--location",
                              "--silent",
                              "--show-error",
                              "--proto",
                              "=https",
                              "--proto-redir",
                              "=https",
                              "--max-redirs",
                              "3",
                              "--connect-timeout",
                              "5",
                              "--max-time",
                              "15",
                              "--max-filesize",
                              max_size,
                              "-A",
                              "MetalSharp/" MS_BACKEND_VERSION,
                              "--output",
                              temporary,
                              (char*)url,
                              NULL};
        if (!url || strncmp(url, "https://cdn.thegamesdb.net/images/", 34) != 0 ||
            epic_run_capture_external(home, argv, NULL, "thegamesdb-artwork.log") != 0)
            goto done;
    }
    if (epic_artwork_file_valid(temporary) && rename(temporary, path) == 0)
        saved = true;
done:
    if (temporary)
        (void)unlink(temporary);
    free(temporary);
    free(directory);
    free(path);
    return saved;
}

static char* epic_thegamesdb_cached_artwork(const char* home, const char* app_name, const char* url) {
    char* path = epic_thegamesdb_image_path(home, app_name, url);
    if (!path || !epic_download_thegamesdb_artwork(home, app_name, url)) {
        free(path);
        return NULL;
    }
    return path;
}

static char* epic_thegamesdb_image_url(const ms_json* response, const char* title) {
    const ms_json *code_value = ms_json_object_get(response, "code"),
                  *games = ms_json_object_get(ms_json_object_get(response, "data"), "games"),
                  *boxart = ms_json_object_get(ms_json_object_get(response, "include"), "boxart"),
                  *base_url = ms_json_object_get(boxart, "base_url"), *images = ms_json_object_get(boxart, "data");
    long long code = 0;
    if (!ms_json_as_i64(code_value, &code) || code != 200 || ms_json_type_of(games) != MS_JSON_ARRAY ||
        ms_json_type_of(images) != MS_JSON_OBJECT)
        return NULL;
    for (size_t index = 0; index < ms_json_array_length(games); index++) {
        const ms_json* game = ms_json_array_get(games, index);
        char *candidate_title = json_string_field(game, "game_title"), *image_key = NULL;
        long long game_id = 0;
        if (!candidate_title || strcasecmp(candidate_title, title) != 0 ||
            !ms_json_as_i64(ms_json_object_get(game, "id"), &game_id) || game_id <= 0) {
            free(candidate_title);
            continue;
        }
        free(candidate_title);
        char id[32];
        snprintf(id, sizeof(id), "%lld", game_id);
        const ms_json* game_images = ms_json_object_get(images, id);
        if (ms_json_type_of(game_images) != MS_JSON_ARRAY)
            continue;
        for (size_t image_index = 0; image_index < ms_json_array_length(game_images); image_index++) {
            const ms_json* image = ms_json_array_get(game_images, image_index);
            char *type = json_string_field(image, "type"), *side = json_string_field(image, "side"),
                 *filename = json_string_field(image, "filename");
            bool is_front_boxart = type && side && filename && !strcmp(type, "boxart") && !strcmp(side, "front");
            free(type);
            free(side);
            if (!is_front_boxart || !filename[0] || filename[0] == '/' || strstr(filename, "..") ||
                strchr(filename, '?') || strstr(filename, "://")) {
                free(filename);
                continue;
            }
            char* base = json_string_field(base_url, "medium");
            if (!base || !base[0]) {
                free(base);
                base = json_string_field(base_url, "small");
            }
            if (!base || strncmp(base, "https://cdn.thegamesdb.net/images/", 34) != 0) {
                free(base);
                base = strdup("https://cdn.thegamesdb.net/images/medium/");
            }
            if (base) {
                size_t base_length = base ? strlen(base) : 0;
                bool needs_slash = base_length > 0 && base[base_length - 1] != '/';
                image_key = malloc(base_length + strlen(filename) + (needs_slash ? 2 : 1));
                if (image_key)
                    snprintf(image_key, base_length + strlen(filename) + (needs_slash ? 2 : 1), "%s%s%s",
                             base ? base : "https://cdn.thegamesdb.net/images/medium/", needs_slash ? "/" : "",
                             filename);
            }
            free(base);
            free(filename);
            return image_key;
        }
    }
    return NULL;
}

static char* epic_thegamesdb_artwork_url(const char* home, const char* app_name, const char* title) {
    static pthread_mutex_t artwork_mutex = PTHREAD_MUTEX_INITIALIZER;
    char *cache_path = NULL, *raw = NULL, *api_key = NULL, *response_text = NULL, *result = NULL;
    bool cache_hit = false;
    char error[160];
    ms_json *cached = NULL, *response = NULL;
    if (!home || !valid_app_name(app_name) || !title || !title[0])
        return NULL;
    pthread_mutex_lock(&artwork_mutex);
    cache_path = epic_thegamesdb_cache_path(home, app_name);
    raw = cache_path ? epic_read_text(cache_path, 65536) : NULL;
    cached = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    if (cached && ms_json_type_of(cached) == MS_JSON_OBJECT) {
        char* cached_title = json_string_field(cached, "title");
        const ms_json* cached_url = ms_json_object_get(cached, "url");
        cache_hit = cached_title && strcasecmp(cached_title, title) == 0 && cached_url;
        if (cache_hit)
            (void)ms_json_as_string(cached_url, &result);
        free(cached_title);
    }
    ms_json_free(cached);
    free(raw);
    raw = NULL;
    if (cache_hit) {
        if (result) {
            char* image_path = epic_thegamesdb_cached_artwork(home, app_name, result);
            free(result);
            result = image_path;
        }
        goto done;
    }
    api_key = epic_thegamesdb_api_key(home);
    if (!api_key || !api_key[0])
        goto done;
    const char* fixture = getenv("METALSHARP_THEGAMESDB_FIXTURE");
    if (fixture && fixture[0]) {
        response_text = epic_read_text(fixture, 1024 * 1024);
    } else {
        /* the API key goes to curl on its standard input, not its command line (issue 857) */
        char *key_arg = malloc(strlen(api_key) + 8), *name_arg = malloc(strlen(title) + 6);
        int status, config_fd = -1;
        if (key_arg && name_arg) {
            ms_curl_config config;
            sprintf(key_arg, "apikey=%s", api_key);
            sprintf(name_arg, "name=%s", title);
            ms_curl_config_init(&config);
            (void)ms_curl_config_add(&config, "data-urlencode", key_arg);
            config_fd = ms_curl_config_take_fd(&config);
            ms_curl_secret_wipe(key_arg, strlen(key_arg));
        }
        if (config_fd >= 0) {
            char* const argv[] = {"/usr/bin/curl",
                                  "--fail",
                                  "--location",
                                  "--silent",
                                  "--show-error",
                                  "--proto",
                                  "=https",
                                  "--proto-redir",
                                  "=https",
                                  "--max-redirs",
                                  "3",
                                  "--connect-timeout",
                                  "5",
                                  "--max-time",
                                  "15",
                                  "-A",
                                  "MetalSharp/" MS_BACKEND_VERSION,
                                  "--get",
                                  "--config",
                                  "-",
                                  "--data-urlencode",
                                  name_arg,
                                  "--data-urlencode",
                                  "include=boxart",
                                  "--data-urlencode",
                                  "mode=natural",
                                  "--data-urlencode",
                                  "filter[platform]=3",
                                  "https://api.thegamesdb.net/v1.1/Games/ByGameName",
                                  NULL};
            status = epic_run_capture_external_stdin(home, argv, config_fd, &response_text, "thegamesdb-artwork.log");
            if (status != 0) {
                free(response_text);
                response_text = NULL;
            }
        }
        free(key_arg);
        free(name_arg);
    }
    response = response_text ? ms_json_parse(response_text, strlen(response_text), error, sizeof(error)) : NULL;
    if (response && ms_json_type_of(response) == MS_JSON_OBJECT) {
        long long code = 0;
        if (ms_json_as_i64(ms_json_object_get(response, "code"), &code) && code == 200) {
            char* remote_url = epic_thegamesdb_image_url(response, title);
            ms_json_writer writer;
            char* cache_raw;
            char* cache_directory = epic_join(home, "epic/artwork");
            ms_json_writer_init(&writer);
            ms_json_writer_object_begin(&writer);
            ms_json_writer_key(&writer, "title");
            ms_json_writer_string(&writer, title);
            ms_json_writer_key(&writer, "url");
            if (remote_url)
                ms_json_writer_string(&writer, remote_url);
            else
                ms_json_writer_null(&writer);
            ms_json_writer_object_end(&writer);
            cache_raw = ms_json_writer_take(&writer);
            if (cache_path && cache_directory && cache_raw && epic_mkdir_p(cache_directory))
                (void)epic_write_text_atomic(cache_path, cache_raw, 0600);
            free(cache_directory);
            free(cache_raw);
            if (remote_url)
                result = epic_thegamesdb_cached_artwork(home, app_name, remote_url);
            free(remote_url);
        }
    }
    ms_json_free(response);
    free(response_text);
done:
    pthread_mutex_unlock(&artwork_mutex);
    free(cache_path);
    free(api_key);
    return result;
}

static char* epic_artwork_url(const char* home, const char* app_name, const char* title, const ms_json* game,
                              bool* from_thegamesdb) {
    const ms_json* metadata = ms_json_object_get(game, "metadata");
    const ms_json* images = metadata ? ms_json_object_get(metadata, "keyImages") : NULL;
    char* fallback = NULL;
    if (from_thegamesdb)
        *from_thegamesdb = false;
    if (!images || ms_json_type_of(images) != MS_JSON_ARRAY)
        fallback = NULL;
    else {
        for (size_t index = 0; index < ms_json_array_length(images); index++) {
            const ms_json* image = ms_json_array_get(images, index);
            char *type = json_string_field(image, "type"), *url = json_string_field(image, "url");
            if (url && url[0] && !fallback)
                fallback = strdup(url);
            bool preferred = type && (!strcmp(type, "DieselGameBoxTall") || !strcmp(type, "OfferImageTall") ||
                                      !strcmp(type, "Thumbnail"));
            free(type);
            if (preferred && url && url[0]) {
                free(fallback);
                return url;
            }
            free(url);
        }
    }
    if (!fallback) {
        fallback = epic_thegamesdb_artwork_url(home, app_name, title);
        if (fallback && from_thegamesdb)
            *from_thegamesdb = true;
    }
    return fallback;
}

static char* epic_version(const ms_json* game) {
    const ms_json* assets = ms_json_object_get(game, "asset_infos");
    const ms_json* windows = assets ? ms_json_object_get(assets, "Windows") : NULL;
    return json_string_field(windows, "build_version");
}

static char* epic_process_path(const char* home, const char* app_name, const char* suffix);
static pid_t read_process_pid_suffix(const char* home, const char* app_name, const char* suffix);
static bool epic_game_running(const char* home, const char* app_name);
static bool process_running(pid_t pid);

static char* epic_bottle_path(const char* home, const char* app_name) {
    char* bottles = epic_join(home, "bottles");
    char* name = malloc(strlen(app_name) + 6);
    char* result = NULL;
    if (name) {
        sprintf(name, "epic_%s", app_name);
        result = bottles ? epic_join(bottles, name) : NULL;
    }
    free(bottles);
    free(name);
    return result;
}

static char* epic_prefix_path(const char* home, const char* app_name) {
    char* bottle = epic_bottle_path(home, app_name);
    char* prefix = bottle ? epic_join(bottle, "prefix") : NULL;
    free(bottle);
    return prefix;
}

/* The Linux engine's prefix for the game: a Linux Wine's own, which can't be the bottle's MetalSharp Wine prefix. The
 * engine wants a folder called "prefix" and makes its parent the guest's home. */
static char* epic_linux_engine_prefix_path(const char* home, const char* app_name) {
    char* bottle = epic_bottle_path(home, app_name);
    char* prefix = bottle ? epic_join(bottle, "linux-engine/prefix") : NULL;
    free(bottle);
    return prefix;
}

static char* epic_bottle_field(const char* home, const char* app_name, const char* key) {
    char* bottle = epic_bottle_path(home, app_name);
    char* manifest = bottle ? epic_join(bottle, "bottle.json") : NULL;
    char* raw = manifest ? epic_read_text(manifest, 1024 * 1024) : NULL;
    char* value = NULL;
    if (raw) {
        char error[160];
        ms_json* json = ms_json_parse(raw, strlen(raw), error, sizeof(error));
        if (json && ms_json_type_of(json) == MS_JSON_OBJECT)
            ms_json_as_string(ms_json_object_get(json, key), &value);
        ms_json_free(json);
    }
    free(bottle);
    free(manifest);
    free(raw);
    return value;
}

static bool epic_bottle_initialized(const char* home, const char* app_name) {
    char* prefix = epic_prefix_path(home, app_name);
    char* system_reg = prefix ? epic_join(prefix, "system.reg") : NULL;
    struct stat metadata;
    char* pipeline = epic_bottle_field(home, app_name, "preferred_pipeline");
    char* mouse_mode = epic_bottle_field(home, app_name, "mouse_mode");
    /* A Linux engine bottle has no MetalSharp Wine prefix: the engine makes its own on the first launch. */
    bool prefix_ready =
        is_linux_engine_lane(pipeline) || (system_reg && stat(system_reg, &metadata) == 0 && S_ISREG(metadata.st_mode));
    bool initialized = prefix_ready && valid_pipeline(pipeline) && valid_mouse_mode(mouse_mode);
    free(prefix);
    free(system_reg);
    free(pipeline);
    free(mouse_mode);
    return initialized;
}

static char* epic_games_response(const char* home, const ms_json* games, const ms_json* installed) {
    ms_json_writer writer;
    char* account = epic_account_name(home);
    char* root = epic_game_root(home);
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "authenticated");
    ms_json_writer_bool(&writer, account && account[0]);
    ms_json_writer_key(&writer, "account");
    if (account && account[0])
        ms_json_writer_string(&writer, account);
    else
        ms_json_writer_null(&writer);
    ms_json_writer_key(&writer, "gameRoot");
    ms_json_writer_string(&writer, root ? root : "");
    ms_json_writer_key(&writer, "games");
    ms_json_writer_array_begin(&writer);
    if (games && ms_json_type_of(games) == MS_JSON_ARRAY) {
        for (size_t index = 0; index < ms_json_array_length(games); index++) {
            const ms_json* game = ms_json_array_get(games, index);
            char *app_name = json_string_field(game, "app_name"), *title = json_string_field(game, "app_title");
            if (!valid_app_name(app_name) || !title) {
                free(app_name);
                free(title);
                continue;
            }
            const ms_json* install = installed_for_app(installed, app_name);
            bool artwork_from_thegamesdb = false;
            char *version = epic_version(game),
                 *artwork = epic_artwork_url(home, app_name, title, game, &artwork_from_thegamesdb);
            char* install_path = json_string_field(install, "install_path");
            char* executable = json_string_field(install, "executable");
            char* witcher3_executable = ms_witcher3_game_executable(install_path);
            char* metadata_executable = NULL;
            char* saved_executable = NULL;
            int saved_executable_status =
                install_path ? ms_game_executable_override_load(home, "epic", app_name, install_path, &saved_executable)
                             : 0;
            if (saved_executable_status > 0) {
                free(executable);
                executable = saved_executable;
                saved_executable = NULL;
            } else if (saved_executable_status < 0) {
                free(executable);
                executable = NULL;
            } else if (witcher3_executable) {
                free(executable);
                executable = witcher3_executable;
                witcher3_executable = NULL;
            } else if (install_path && executable && executable[0] != '/') {
                metadata_executable = epic_join(install_path, executable);
                if (metadata_executable && access(metadata_executable, F_OK) == 0) {
                    free(executable);
                    executable = metadata_executable;
                    metadata_executable = NULL;
                }
            }
            free(witcher3_executable);
            free(metadata_executable);
            free(saved_executable);
            char* pipeline = epic_bottle_field(home, app_name, "preferred_pipeline");
            char* mouse_mode = epic_bottle_field(home, app_name, "mouse_mode");
            double install_size = 0;
            if (install)
                ms_json_as_number(ms_json_object_get(install, "install_size"), &install_size);
            ms_json_writer_object_begin(&writer);
            ms_json_writer_key(&writer, "appName");
            ms_json_writer_string(&writer, app_name);
            ms_json_writer_key(&writer, "title");
            ms_json_writer_string(&writer, title);
            ms_json_writer_key(&writer, "version");
            if (version)
                ms_json_writer_string(&writer, version);
            else
                ms_json_writer_null(&writer);
            ms_json_writer_key(&writer, "artworkUrl");
            if (artwork)
                ms_json_writer_string(&writer, artwork);
            else
                ms_json_writer_null(&writer);
            ms_json_writer_key(&writer, "artworkSource");
            if (artwork_from_thegamesdb)
                ms_json_writer_string(&writer, "TheGamesDB");
            else
                ms_json_writer_null(&writer);
            ms_json_writer_key(&writer, "installed");
            ms_json_writer_bool(&writer, install != NULL);
            ms_json_writer_key(&writer, "bottleInitialized");
            ms_json_writer_bool(&writer, epic_bottle_initialized(home, app_name));
            ms_json_writer_key(&writer, "pipeline");
            ms_json_writer_string(&writer, valid_pipeline(pipeline) ? pipeline : "auto");
            ms_json_writer_key(&writer, "mouseMode");
            ms_json_writer_string(&writer, valid_mouse_mode(mouse_mode) ? mouse_mode : "no-recenter");
            ms_json_writer_key(&writer, "running");
            ms_json_writer_bool(&writer, epic_game_running(home, app_name));
            ms_json_writer_key(&writer, "downloading");
            ms_json_writer_bool(&writer, process_running(read_process_pid_suffix(home, app_name, "pid")));
            ms_json_writer_key(&writer, "installPath");
            if (install_path)
                ms_json_writer_string(&writer, install_path);
            else
                ms_json_writer_null(&writer);
            ms_json_writer_key(&writer, "executable");
            if (executable)
                ms_json_writer_string(&writer, executable);
            else
                ms_json_writer_null(&writer);
            ms_json_writer_key(&writer, "installSize");
            ms_json_writer_u64(&writer, install_size > 0 ? (unsigned long long)install_size : 0);
            ms_json_writer_object_end(&writer);
            free(app_name);
            free(title);
            free(version);
            free(artwork);
            free(install_path);
            free(executable);
            free(pipeline);
            free(mouse_mode);
        }
    }
    ms_json_writer_array_end(&writer);
    ms_json_writer_object_end(&writer);
    free(account);
    free(root);
    return ms_json_writer_take(&writer);
}

static char* epic_cached_games_json(const char* home) {
    char *cache_path = epic_library_cache_path(home), *installed_path = epic_legendary_installed_path(home);
    char* games_raw = cache_path ? epic_read_text(cache_path, LEGENDARY_MAX_OUTPUT) : NULL;
    char* installed_raw = installed_path ? epic_read_text(installed_path, LEGENDARY_MAX_OUTPUT) : NULL;
    char error[160];
    ms_json *games = NULL, *installed = NULL;
    char* result = NULL;
    if (games_raw)
        games = ms_json_parse(games_raw, strlen(games_raw), error, sizeof(error));
    if (installed_raw)
        installed = ms_json_parse(installed_raw, strlen(installed_raw), error, sizeof(error));
    if (games && ms_json_type_of(games) == MS_JSON_ARRAY)
        result = epic_games_response(home, games, installed);
    free(cache_path);
    free(installed_path);
    free(games_raw);
    free(installed_raw);
    ms_json_free(games);
    ms_json_free(installed);
    return result;
}

char* ms_epic_games_json(const char* home, int force_refresh) {
    char *tool = NULL, *games_raw = NULL, *installed_raw = NULL, *cache_path = NULL;
    char error[160];
    ms_json *games = NULL, *installed = NULL;
    char* result = NULL;
    char* account = epic_account_name(home);
    if (!account || !account[0]) {
        free(account);
        return epic_failure("Epic account is not authenticated");
    }
    free(account);
    if (!force_refresh) {
        result = epic_cached_games_json(home);
        if (result)
            return result;
    }
    tool = epic_tool_path(home);
    if (!tool || !legendary_available(home)) {
        free(tool);
        return epic_failure("Legendary is not installed");
    }
    char* const games_argv[] = {
        tool, "list", "--platform", "Windows", "--json", force_refresh ? "--force-refresh" : NULL, NULL};
    int status = epic_run_capture(home, games_argv, NULL, &games_raw, "legendary-sync.log");
    if (status != 0 || !games_raw) {
        result = epic_cached_games_json(home);
        if (!result)
            result = epic_failure("Epic library sync failed; sign in again or inspect legendary-sync.log");
        goto done;
    }
    char* const installed_argv[] = {tool, "list-installed", "--json", NULL};
    if (epic_run_capture(home, installed_argv, NULL, &installed_raw, "legendary-sync.log") != 0) {
        free(installed_raw);
        installed_raw = strdup("[]");
    }
    games = ms_json_parse(games_raw, strlen(games_raw), error, sizeof(error));
    installed = installed_raw ? ms_json_parse(installed_raw, strlen(installed_raw), error, sizeof(error)) : NULL;
    if (!games || ms_json_type_of(games) != MS_JSON_ARRAY) {
        result = epic_cached_games_json(home);
        if (!result)
            result = epic_failure("Legendary returned an invalid Epic library response");
        goto done;
    }
    cache_path = epic_library_cache_path(home);
    if (cache_path) {
        char* root = epic_root(home);
        if (root && epic_mkdir_p(root))
            (void)epic_write_text_atomic(cache_path, games_raw, 0600);
        free(root);
    }
    result = epic_games_response(home, games, installed);
done:
    free(tool);
    free(cache_path);
    free(games_raw);
    free(installed_raw);
    ms_json_free(games);
    ms_json_free(installed);
    return result;
}

static void* epic_startup_sync_worker(void* opaque) {
    char* home = (char*)opaque;
    char* result = ms_epic_games_json(home, 1);
    free(result);
    free(home);
    return NULL;
}

void ms_epic_sync_on_startup(const char* home) {
    pthread_t thread;
    char* copy = home ? strdup(home) : NULL;
    if (!copy)
        return;
    if (pthread_create(&thread, NULL, epic_startup_sync_worker, copy) != 0) {
        free(copy);
        return;
    }
    (void)pthread_detach(thread);
}

static char* epic_process_path(const char* home, const char* app_name, const char* suffix) {
    char* processes = epic_join(home, "epic/processes");
    char* filename = malloc(strlen(app_name) + strlen(suffix) + 2);
    char* result = NULL;
    if (processes)
        epic_mkdir_p(processes);
    if (filename) {
        sprintf(filename, "%s.%s", app_name, suffix);
        result = processes ? epic_join(processes, filename) : NULL;
    }
    free(processes);
    free(filename);
    return result;
}

static pid_t read_process_pid_suffix(const char* home, const char* app_name, const char* suffix) {
    char* path = epic_process_path(home, app_name, suffix);
    char* raw = path ? epic_read_text(path, 64) : NULL;
    long value = raw ? strtol(raw, NULL, 10) : 0;
    free(path);
    free(raw);
    return value > 1 && value <= INT_MAX ? (pid_t)value : 0;
}

static pid_t read_process_pid(const char* home, const char* app_name) {
    return read_process_pid_suffix(home, app_name, "pid");
}

static bool process_running(pid_t pid) {
    return pid > 1 && (kill(pid, 0) == 0 || errno == EPERM);
}

/* The fex build: <app>.launch.pgid holds the launch's process group (legendary, the game and what
 * it starts). legendary does not wait for the game and the supervisor's `wineserver -w` can miss
 * a server not started yet, so the game runs while its group has members; the file goes with them. */
static bool epic_game_running(const char* home, const char* app_name) {
    pid_t group;
    char* path;
    if (process_running(read_process_pid_suffix(home, app_name, "launch.pid")))
        return true;
    if (!ms_wine_metalsharp_launch_model() || (group = read_process_pid_suffix(home, app_name, "launch.pgid")) <= 1)
        return false;
    if (kill(-group, 0) == 0 || errno == EPERM)
        return true;
    if ((path = epic_process_path(home, app_name, "launch.pgid")))
        (void)unlink(path);
    free(path);
    return false;
}

char* ms_epic_running_json(const char* home) {
    /* The fex build lists by process group (launch.pgid outlives the supervisor's launch.pid). */
    const char* suffix = ms_wine_metalsharp_launch_model() ? ".launch.pgid" : ".launch.pid";
    char* processes_path = epic_join(home, "epic/processes");
    DIR* processes = processes_path ? opendir(processes_path) : NULL;
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "running");
    ms_json_writer_array_begin(&writer);
    if (processes) {
        struct dirent* entry;
        while ((entry = readdir(processes)) != NULL) {
            size_t name_length = strlen(entry->d_name);
            size_t suffix_length = strlen(suffix);
            char app_name[129];
            size_t app_length;
            if (name_length <= suffix_length || strcmp(entry->d_name + name_length - suffix_length, suffix))
                continue;
            app_length = name_length - suffix_length;
            if (app_length >= sizeof(app_name))
                continue;
            memcpy(app_name, entry->d_name, app_length);
            app_name[app_length] = '\0';
            if (valid_app_name(app_name) && epic_game_running(home, app_name))
                ms_json_writer_string(&writer, app_name);
        }
        closedir(processes);
    }
    ms_json_writer_array_end(&writer);
    ms_json_writer_object_end(&writer);
    free(processes_path);
    return ms_json_writer_take(&writer);
}

/* A game launch's own log (launch_log.h, #834), whose summary names log_path for legendary's and Wine's output. */
typedef struct {
    const char* path;
    const char* stamp;
    unsigned id;
    const char* route;
    const char* executable;
    const char* folder;
} epic_launch_log;

/* tuning_app: the Epic game whose Game Settings the launch takes (legendary passes them to the game), or NULL.
 * launch: the game launch's log, or NULL. */
static pid_t spawn_detached(const char* home, char* const argv[], const char* prefix, const char* graphics_backend,
                            const char* working_directory, const char* log_path, const char* tuning_app,
                            const epic_launch_log* launch) {
    int pid_pipe[2];
    pid_t child, launched = 0;
    if (pipe(pid_pipe) != 0)
        return 0;
    child = fork();
    if (child == 0) {
        close(pid_pipe[0]);
        if (setsid() < 0)
            _exit(1);
        pid_t grandchild = fork();
        if (grandchild < 0)
            _exit(1);
        if (grandchild > 0) {
            (void)write(pid_pipe[1], &grandchild, sizeof(grandchild));
            _exit(0);
        }
        close(pid_pipe[1]);
        char* config = epic_config_path(home);
        if (config)
            setenv("LEGENDARY_CONFIG_PATH", config, 1);
        if (prefix)
            setenv("WINEPREFIX", prefix, 1);
        if (graphics_backend)
            ms_steam_apply_graphics_route(home, graphics_backend);
        if (tuning_app)
            ms_game_tuning_apply_child(home, "epic", tuning_app);
        if (working_directory)
            chdir(working_directory);
        int log_fd = open(log_path, O_CREAT | O_TRUNC | O_WRONLY, 0600);
        if (log_fd >= 0) {
            dup2(log_fd, STDOUT_FILENO);
            dup2(log_fd, STDERR_FILENO);
            close(log_fd);
        }
        long max_fd = sysconf(_SC_OPEN_MAX);
        for (int fd = 3; fd < (max_fd > 0 && max_fd < 65536 ? max_fd : 1024); fd++)
            close(fd);
        if (launch && launch->path)
            ms_launch_log_child_summary(launch->path, launch->stamp, ms_wine_is_fex() ? "fex" : "regular", launch->id,
                                        launch->route, launch->executable, launch->folder, argv, log_path);
        execv(argv[0], argv);
        _exit(127);
    }
    close(pid_pipe[1]);
    if (child > 0) {
        ssize_t count = read(pid_pipe[0], &launched, sizeof(launched));
        if (count != (ssize_t)sizeof(launched))
            launched = 0;
        int status;
        while (waitpid(child, &status, 0) < 0 && errno == EINTR)
            ;
    }
    close(pid_pipe[0]);
    return launched;
}

char* ms_epic_install_json(const char* home, const unsigned char* body, size_t body_length) {
    char* app_name = request_app_name(body, body_length);
    char* requested_root = request_string(body, body_length, "installPath");
    char *tool = NULL, *root = NULL, *logs = NULL, *log_path = NULL, *pid_path = NULL;
    char* result = NULL;
    if (!app_name)
        return epic_failure("invalid Epic app name");
    tool = epic_tool_path(home);
    root = validated_install_root(home, requested_root);
    logs = epic_logs_path(home);
    if (!tool || !root || !logs || !legendary_available(home) || !epic_mkdir_p(root) || access(root, W_OK) != 0 ||
        !epic_mkdir_p(logs)) {
        result = epic_failure(requested_root ? "the selected Epic install location is not allowed or writable"
                                             : "Epic download environment is not ready");
        goto done;
    }
    log_path = epic_process_path(home, app_name, "install.log");
    pid_path = epic_process_path(home, app_name, "pid");
    pid_t existing = read_process_pid(home, app_name);
    if (process_running(existing)) {
        result = epic_failure("an Epic operation is already running for this game");
        goto done;
    }
    char* const argv[] = {tool,          "-y", "install",    app_name,      "--platform", "Windows",
                          "--base-path", root, "--skip-sdl", "--skip-dlcs", NULL};
    pid_t pid = spawn_detached(home, argv, NULL, NULL, NULL, log_path, NULL, NULL);
    if (pid <= 1) {
        result = epic_failure("could not start Epic game download");
        goto done;
    }
    char pid_text[32];
    snprintf(pid_text, sizeof(pid_text), "%ld\n", (long)pid);
    if (!epic_write_text_atomic(pid_path, pid_text, 0600)) {
        kill(pid, SIGTERM);
        result = epic_failure("could not record Epic download state");
        goto done;
    }
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "appName");
    ms_json_writer_string(&writer, app_name);
    ms_json_writer_key(&writer, "pid");
    ms_json_writer_u64(&writer, (unsigned long long)pid);
    ms_json_writer_key(&writer, "logPath");
    ms_json_writer_string(&writer, log_path);
    ms_json_writer_object_end(&writer);
    result = ms_json_writer_take(&writer);
done:
    free(app_name);
    free(requested_root);
    free(tool);
    free(root);
    free(logs);
    free(log_path);
    free(pid_path);
    return result;
}

static double progress_from_log(const char* text) {
    double latest = 0;
    if (!text)
        return 0;
    for (const char* cursor = text; *cursor; cursor++) {
        if (*cursor != '%')
            continue;
        const char* start = cursor;
        while (start > text && (isdigit((unsigned char)start[-1]) || start[-1] == '.'))
            start--;
        if (start < cursor) {
            double value = strtod(start, NULL);
            if (value >= 0 && value <= 100)
                latest = value;
        }
    }
    return latest;
}

static char* last_log_line(const char* text) {
    if (!text || !text[0])
        return strdup("");
    const char* end = text + strlen(text);
    while (end > text && (end[-1] == '\n' || end[-1] == '\r'))
        end--;
    const char* start = end;
    while (start > text && start[-1] != '\n' && start[-1] != '\r')
        start--;
    return strndup(start, (size_t)(end - start));
}

char* ms_epic_progress_json(const char* home, const unsigned char* body, size_t body_length) {
    char* app_name = request_app_name(body, body_length);
    if (!app_name)
        return epic_failure("invalid Epic app name");
    char* log_path = epic_process_path(home, app_name, "install.log");
    char* log = log_path ? epic_read_text(log_path, 8U * 1024U * 1024U) : NULL;
    char* line = last_log_line(log);
    pid_t pid = read_process_pid(home, app_name);
    bool running = process_running(pid);
    double progress = progress_from_log(log);
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "appName");
    ms_json_writer_string(&writer, app_name);
    ms_json_writer_key(&writer, "active");
    ms_json_writer_bool(&writer, running);
    ms_json_writer_key(&writer, "percent");
    ms_json_writer_double(&writer, progress);
    ms_json_writer_key(&writer, "message");
    ms_json_writer_string(&writer, line ? line : "");
    ms_json_writer_key(&writer, "logPath");
    ms_json_writer_string(&writer, log_path ? log_path : "");
    ms_json_writer_object_end(&writer);
    free(app_name);
    free(log_path);
    free(log);
    free(line);
    return ms_json_writer_take(&writer);
}

char* ms_epic_cancel_json(const char* home, const unsigned char* body, size_t body_length) {
    char* app_name = request_app_name(body, body_length);
    if (!app_name)
        return epic_failure("invalid Epic app name");
    pid_t pid = read_process_pid(home, app_name);
    bool stopped = !process_running(pid);
    if (!stopped) {
        pid_t group = getpgid(pid);
        if (group > 1 && group != getpgrp())
            stopped = kill(-group, SIGTERM) == 0;
        else
            stopped = kill(pid, SIGTERM) == 0;
    }
    char* pid_path = epic_process_path(home, app_name, "pid");
    if (pid_path)
        unlink(pid_path);
    free(pid_path);
    free(app_name);
    return stopped ? strdup("{\"ok\":true}") : epic_failure("could not stop the Epic game download");
}

static int initialize_epic_prefix(const char* home, const char* prefix) {
    char* wine;
    char* output = NULL;
    if (ms_wine_is_fex()) {
        char error[512];
        if (!epic_mkdir_p(prefix) || !ms_wine_fex_convert_prefix(home, prefix, error, sizeof(error))) {
            ms_log_event(home, error);
            return -1;
        }
        return 0;
    }
    wine = epic_join(home, "runtime/wine/bin/metalsharp-wine");
    if (!wine || access(wine, X_OK) != 0 || !epic_mkdir_p(prefix)) {
        free(wine);
        return -1;
    }
    char* const argv[] = {wine, "wineboot", "-u", NULL};
    int status = epic_run_capture(home, argv, prefix, &output, "legendary-launch.log");
    free(output);
    free(wine);
    return status;
}

static bool write_epic_bottle_manifest(const char* home, const char* app_name, const char* pipeline,
                                       const char* mouse_mode) {
    char* bottle = epic_bottle_path(home, app_name);
    char* prefix = epic_prefix_path(home, app_name);
    char* manifest = bottle ? epic_join(bottle, "bottle.json") : NULL;
    ms_json_writer writer;
    if (!bottle || !prefix || !manifest || !epic_mkdir_p(bottle)) {
        free(bottle);
        free(prefix);
        free(manifest);
        return false;
    }
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "id");
    char* id = malloc(strlen(app_name) + 6);
    if (id)
        sprintf(id, "epic_%s", app_name);
    ms_json_writer_string(&writer, id ? id : app_name);
    ms_json_writer_key(&writer, "name");
    ms_json_writer_string(&writer, app_name);
    ms_json_writer_key(&writer, "bottle_type");
    ms_json_writer_string(&writer, "epic");
    ms_json_writer_key(&writer, "prefix_path");
    ms_json_writer_string(&writer, prefix);
    ms_json_writer_key(&writer, "preferred_pipeline");
    ms_json_writer_string(&writer, pipeline);
    ms_json_writer_key(&writer, "mouse_mode");
    ms_json_writer_string(&writer, mouse_mode);
    ms_json_writer_object_end(&writer);
    char* raw = ms_json_writer_take(&writer);
    bool ok = raw && epic_write_text_atomic(manifest, raw, 0600);
    free(id);
    free(raw);
    free(bottle);
    free(prefix);
    free(manifest);
    return ok;
}

static int configure_epic_mouse(const char* home, const char* prefix, const char* mouse_mode) {
    char* wine = epic_join(home, "runtime/wine/bin/metalsharp-wine");
    char* output = NULL;
    if (!wine)
        return -1;
    char* const disable_argv[] = {
        wine,      "reg", "add", "HKCU\\Software\\Wine\\DirectInput", "/v", "MouseWarpOverride", "/t", "REG_SZ", "/d",
        "disable", "/f",  NULL};
    char* const auto_argv[] = {wine, "reg", "delete", "HKCU\\Software\\Wine\\DirectInput", "/v", "MouseWarpOverride",
                               "/f", NULL};
    int status = epic_run_capture(home, !strcmp(mouse_mode, "no-recenter") ? disable_argv : auto_argv, prefix, &output,
                                  "legendary-launch.log");
    free(output);
    free(wine);
    return !strcmp(mouse_mode, "auto") ? 0 : status;
}

char* ms_epic_initialize_json(const char* home, const unsigned char* body, size_t body_length) {
    char* app_name = request_app_name(body, body_length);
    char* pipeline = request_string(body, body_length, "pipeline");
    char* mouse_mode = request_string(body, body_length, "mouseMode");
    char* prefix = NULL;
    char* result = NULL;
    if (!app_name || !valid_pipeline(pipeline) || !valid_mouse_mode(mouse_mode)) {
        result = epic_failure("valid Epic app, pipeline, and mouse mode are required");
        goto done;
    }
    if (is_linux_engine_lane(pipeline)) {
        /* The Linux engine's bottle: its prefix folder, which the engine fills on the first launch, and the manifest.
         * MetalSharp Wine's prefix, mouse setting and route are left as they are. */
        if (!ms_linux_engine_available(home)) {
            result = epic_failure("the Linux engine is not installed");
            goto done;
        }
        prefix = epic_linux_engine_prefix_path(home, app_name);
        if (!prefix || !epic_mkdir_p(prefix) || chmod(prefix, 0700) != 0 ||
            !write_epic_bottle_manifest(home, app_name, pipeline, mouse_mode)) {
            result = epic_failure("could not initialize the isolated Epic game bottle");
            goto done;
        }
    } else {
        prefix = epic_prefix_path(home, app_name);
        if (!prefix || initialize_epic_prefix(home, prefix) != 0 ||
            configure_epic_mouse(home, prefix, mouse_mode) != 0 ||
            !write_epic_bottle_manifest(home, app_name, pipeline, mouse_mode)) {
            result = epic_failure("could not initialize the isolated Epic game bottle");
            goto done;
        }
        /* Saving the bottle applies its route to the installed game right away. */
        (void)epic_stage_route(home, app_name, pipeline, NULL, false);
    }
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "appName");
    ms_json_writer_string(&writer, app_name);
    ms_json_writer_key(&writer, "prefixPath");
    ms_json_writer_string(&writer, prefix);
    ms_json_writer_key(&writer, "pipeline");
    ms_json_writer_string(&writer, pipeline);
    ms_json_writer_key(&writer, "mouseMode");
    ms_json_writer_string(&writer, mouse_mode);
    ms_json_writer_object_end(&writer);
    result = ms_json_writer_take(&writer);
done:
    free(app_name);
    free(pipeline);
    free(mouse_mode);
    free(prefix);
    return result;
}

char* ms_epic_save_executable_json(const char* home, const unsigned char* body, size_t body_length) {
    char *app_name = request_app_name(body, body_length),
         *selected = request_string(body, body_length, "executablePath");
    char *install_path = NULL, *result = NULL;
    char failure[256] = "Could not save Epic game executable";
    if (!app_name || !selected || !selected[0]) {
        free(app_name);
        free(selected);
        return epic_failure("A valid Epic app name and executablePath are required");
    }
    install_path = epic_installed_game_path(home, app_name);
    if (!install_path) {
        result = epic_failure("Installed Epic game was not found");
        goto done;
    }
    if (!ms_game_executable_override_save(home, "epic", app_name, install_path, selected, failure, sizeof(failure))) {
        result = epic_failure(failure);
        goto done;
    }
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "executablePath");
    ms_json_writer_string(&writer, selected);
    ms_json_writer_object_end(&writer);
    result = ms_json_writer_take(&writer);
done:
    free(app_name);
    free(selected);
    free(install_path);
    return result;
}

/* On Windows an Epic game's parent is the Epic Games Launcher, and some launchers check it. GTA V Enhanced's
 * PlayGTAV.exe starts the Rockstar Games Launcher, which looks for EpicGamesLauncher.exe above it; started straight
 * from legendary it found no parent ("Could not do OpenProcess on parent process"), tried to relaunch through
 * com.epicgames.launcher:, and opened without the Epic entitlement (GTA V showed "Buy now"). Epic games start under
 * Wine's own start.exe, staged in the bottle under the Epic Games Launcher's name and path: start /wait /unix runs
 * the game from its folder and waits for it, so the launch is otherwise the same. */
#define EPIC_LAUNCHER_PARENT_DIR    "drive_c/Program Files (x86)/Epic Games/Launcher/Portal/Binaries/Win64"
#define EPIC_LAUNCHER_PARENT_MARKER "EpicGamesLauncher.metalsharp"

static bool epic_copy_file_atomic(const char* source, const char* destination, mode_t mode) {
    char* temporary = malloc(strlen(destination) + 40);
    char buffer[64 * 1024];
    int in = -1, out = -1;
    bool ok = false;
    if (!temporary)
        return false;
    snprintf(temporary, strlen(destination) + 40, "%s.tmp.%ld", destination, (long)getpid());
    in = open(source, O_RDONLY);
    out = in >= 0 ? open(temporary, O_CREAT | O_TRUNC | O_WRONLY, mode) : -1;
    if (out < 0)
        goto done;
    for (;;) {
        ssize_t count = read(in, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0)
            goto done;
        if (count == 0)
            break;
        for (ssize_t written = 0; written < count;) {
            ssize_t step = write(out, buffer + written, (size_t)(count - written));
            if (step < 0 && errno == EINTR)
                continue;
            if (step < 0)
                goto done;
            written += step;
        }
    }
    if (close(out) != 0) {
        out = -1;
        goto done;
    }
    out = -1;
    ok = rename(temporary, destination) == 0;
done:
    if (in >= 0)
        close(in);
    if (out >= 0)
        close(out);
    if (!ok)
        unlink(temporary);
    free(temporary);
    return ok;
}

/* Stages the runtime's start.exe as the bottle's EpicGamesLauncher.exe. An Epic Games Launcher that MetalSharp did
 * not stage (no marker beside it) is left alone, and the game then starts without it, as before. */
static bool epic_stage_launcher_parent(const char* home, const char* prefix) {
    static const char* const sources[] = {"runtime/wine/lib/wine/aarch64-windows/start.exe",
                                          "runtime/wine/lib/wine/x86_64-windows/start.exe"};
    char* dir = epic_join(prefix, EPIC_LAUNCHER_PARENT_DIR);
    char* target = dir ? epic_join(dir, "EpicGamesLauncher.exe") : NULL;
    char* marker = dir ? epic_join(dir, EPIC_LAUNCHER_PARENT_MARKER) : NULL;
    char* source = NULL;
    bool ok = false;
    if (!dir || !target || !marker)
        goto done;
    if (access(target, F_OK) == 0 && access(marker, F_OK) != 0)
        goto done;
    for (size_t index = 0; index < sizeof(sources) / sizeof(sources[0]) && !source; index++) {
        source = epic_join(home, sources[index]);
        if (source && access(source, R_OK) != 0) {
            free(source);
            source = NULL;
        }
    }
    ok = source && epic_mkdir_p(dir) &&
         (access(marker, F_OK) == 0 ||
          epic_write_text_atomic(marker,
                                 "MetalSharp staged EpicGamesLauncher.exe (Wine's start.exe) as the parent "
                                 "of this bottle's Epic games.\n",
                                 0644)) &&
         epic_copy_file_atomic(source, target, 0755);
done:
    free(dir);
    free(target);
    free(marker);
    free(source);
    return ok;
}

/* legendary's --wine for an Epic game: metalsharp-wine-game-launcher (beside it in the cache), with the game started
 * under the staged EpicGamesLauncher.exe. legendary passes the game's executable as a host path. */
static char* epic_launcher_parent_wrapper_path(const char* home) {
    static const char wrapper[] =
        "#!/bin/sh\n"
        "launcher=\"${0%/*}/metalsharp-wine-game-launcher\"\n"
        "case \"${1-}\" in /*.exe|/*.EXE) ;; *) exec \"$launcher\" \"$@\" ;; esac\n"
        "exec \"$launcher\" 'C:\\Program Files (x86)\\Epic Games\\Launcher\\Portal\\Binaries\\Win64\\"
        "EpicGamesLauncher.exe' /wait /b /unix \"$@\"\n";
    char* path = epic_join(home, "cache/metalsharp-epic-game-launcher");
    char* existing = path ? epic_read_text(path, sizeof(wrapper) * 2) : NULL;
    bool ok = path && existing && !strcmp(existing, wrapper) && access(path, X_OK) == 0;
    free(existing);
    if (path && !ok)
        ok = epic_write_text_atomic(path, wrapper, 0755) && chmod(path, 0755) == 0;
    if (!ok) {
        free(path);
        return NULL;
    }
    return path;
}

/* Records a launch's supervisor (launch.pid) and, under MetalSharp Wine's launch model, its process group
 * (launch.pgid, which outlives the supervisor while the game runs). */
static void epic_record_launch(const char* home, const char* app_name, pid_t pid, const char* launch_pid_path) {
    char pid_text[32];
    snprintf(pid_text, sizeof(pid_text), "%ld\n", (long)pid);
    if (ms_wine_metalsharp_launch_model()) {
        pid_t group = getpgid(pid);
        char* group_path = epic_process_path(home, app_name, "launch.pgid");
        char group_text[32];
        snprintf(group_text, sizeof(group_text), "%ld\n", (long)group);
        if (group > 1 && group_path)
            (void)epic_write_text_atomic(group_path, group_text, 0600);
        free(group_path);
    }
    if (launch_pid_path) {
        (void)epic_write_text_atomic(launch_pid_path, pid_text, 0600);
        if (!process_running(pid)) {
            char* recorded_pid = epic_read_text(launch_pid_path, 64);
            if (recorded_pid && strtol(recorded_pid, NULL, 10) == (long)pid)
                unlink(launch_pid_path);
            free(recorded_pid);
        }
    }
}

static char* epic_launch_response(const char* app_name, pid_t pid, const char* prefix, const char* log_path) {
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "appName");
    ms_json_writer_string(&writer, app_name);
    ms_json_writer_key(&writer, "pid");
    ms_json_writer_u64(&writer, (unsigned long long)pid);
    ms_json_writer_key(&writer, "prefixPath");
    ms_json_writer_string(&writer, prefix);
    ms_json_writer_key(&writer, "logPath");
    ms_json_writer_string(&writer, log_path);
    ms_json_writer_object_end(&writer);
    return ms_json_writer_take(&writer);
}

/* <app>.launch.linux-engine: the running launch is the Linux engine's, which its Stop ends by process group (the
 * bottle's lane can change while it runs). */
#define EPIC_LINUX_ENGINE_MARKER "launch.linux-engine"

/* The game's title, for the Linux engine's menu bar and Dock name: legendary's install record, else the library's. */
static char* epic_game_title(const char* home, const char* app_name) {
    char* paths[2] = {epic_legendary_installed_path(home), epic_library_cache_path(home)};
    static const char* const keys[2] = {"title", "app_title"};
    char* title = NULL;
    for (size_t index = 0; index < 2; index++) {
        char* raw = !title && paths[index] ? epic_read_text(paths[index], LEGENDARY_MAX_OUTPUT) : NULL;
        char error[160];
        ms_json* json = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
        if (json)
            title = json_string_field(installed_for_app(json, app_name), keys[index]);
        if (title && !title[0]) {
            free(title);
            title = NULL;
        }
        ms_json_free(json);
        free(raw);
        free(paths[index]);
    }
    return title;
}

/* The Linux engine's supervisor: legendary with metalsharp-linux-engine as its Wine and the game's Linux prefix, and
 * METALSHARP_APP_NAME for the engine. No wineserver follows (the engine's Wine is its own); the launch is tracked by
 * its process group, as MetalSharp Wine's are. $1 legendary, $2 app, $3 engine, $4 prefix, $5 executable or "",
 * $6 title, $7 launch.pid. */
static const char epic_linux_engine_supervisor[] =
    "pid_marker=$7; supervisor_pid=$$; "
    "cleanup_pid_marker() { if [ -r \"$pid_marker\" ]; then IFS= read -r stored_pid < \"$pid_marker\"; "
    "if [ \"$stored_pid\" = \"$supervisor_pid\" ]; then IFS= read -r confirmed_pid < \"$pid_marker\"; "
    "if [ \"$confirmed_pid\" = \"$supervisor_pid\" ]; then /bin/rm -f \"$pid_marker\"; fi; fi; fi; }; "
    "trap cleanup_pid_marker EXIT; "
    "METALSHARP_APP_NAME=$6; export METALSHARP_APP_NAME; "
    "if [ -n \"$8\" ]; then LINUXHOST_GRAPHICS_BACKEND=$8; export LINUXHOST_GRAPHICS_BACKEND; fi; "
    "if [ -n \"$5\" ]; then \"$1\" launch \"$2\" --skip-version-check --wine \"$3\" --wine-prefix \"$4\" "
    "--override-exe \"$5\"; else \"$1\" launch \"$2\" --skip-version-check --wine \"$3\" "
    "--wine-prefix \"$4\"; fi";

/* Starts the supervisor above (its own session and process group, WINEPREFIX the Linux prefix, no graphics route or
 * Game Settings, which are MetalSharp Wine's) logging to log_path, and records the launch. The pid, or 0. */
static pid_t epic_spawn_linux_engine(const char* home, const char* app_name, const char* tool, const char* engine,
                                     const char* prefix, const char* override_exe, const char* title,
                                     const char* log_path, const char* launch_pid_path, const char* lane) {
    char* marker = epic_process_path(home, app_name, EPIC_LINUX_ENGINE_MARKER);
    char* const argv[] = {"/bin/sh",
                          "-c",
                          (char*)epic_linux_engine_supervisor,
                          "metalsharp-epic-supervisor",
                          (char*)tool,
                          (char*)app_name,
                          (char*)engine,
                          (char*)prefix,
                          override_exe ? (char*)override_exe : (char*)"",
                          (char*)(title && title[0] ? title : app_name),
                          (char*)launch_pid_path,
                          (char*)(lane ? lane : ""),
                          NULL};
    pid_t pid = marker && epic_write_text_atomic(marker, EPIC_LINUX_ENGINE_LANE "\n", 0600)
                    ? spawn_detached(home, argv, prefix, NULL, NULL, log_path, NULL, NULL)
                    : 0;
    if (pid > 1)
        epic_record_launch(home, app_name, pid, launch_pid_path);
    else if (marker)
        (void)unlink(marker);
    free(marker);
    return pid;
}

/* An Epic game on the Linux engine lane: legendary --wine metalsharp-linux-engine --wine-prefix
 * <bottle>/linux-engine/prefix. None of MetalSharp Wine's steps run (route staging, the prefix's mouse setting, the
 * EpicGamesLauncher.exe parent, the input shims, wineserver -w). tool: legendary, checked by the caller. */
static char* epic_launch_linux_engine(const char* home, const char* app_name, const char* tool, const char* lane) {
    char engine[PATH_MAX];
    char* prefix = epic_linux_engine_prefix_path(home, app_name);
    char* logs = epic_logs_path(home);
    char* log_path = epic_process_path(home, app_name, "launch.log");
    char* launch_pid_path = epic_process_path(home, app_name, "launch.pid");
    char *install_path = NULL, *override_exe = NULL, *title = NULL, *result = NULL;
    pid_t pid;
    if (!ms_linux_engine_available(home) || !ms_linux_engine_path(home, engine, sizeof(engine))) {
        result = epic_failure("the Linux engine is not installed");
        goto done;
    }
    if (!tool || !prefix || !logs || !log_path || !launch_pid_path || !epic_mkdir_p(logs) || !epic_mkdir_p(prefix)) {
        result = epic_failure("could not initialize the isolated Epic game bottle");
        goto done;
    }
    if (epic_game_running(home, app_name)) {
        result = epic_failure("this Epic game is already running");
        goto done;
    }
    if (!epic_bottle_initialized(home, app_name)) {
        result = epic_failure("initialize this Epic game bottle before launching");
        goto done;
    }
    install_path = epic_installed_game_path(home, app_name);
    if (install_path) {
        int saved_executable_status =
            ms_game_executable_override_load(home, "epic", app_name, install_path, &override_exe);
        if (saved_executable_status < 0) {
            result = epic_failure("the saved game executable is no longer valid; choose it again");
            goto done;
        }
        if (saved_executable_status == 0)
            override_exe = ms_witcher3_game_executable(install_path);
    }
    title = epic_game_title(home, app_name);
    pid = epic_spawn_linux_engine(home, app_name, tool, engine, prefix, override_exe, title, log_path, launch_pid_path,
                                  lane);
    result =
        pid > 1 ? epic_launch_response(app_name, pid, prefix, log_path) : epic_failure("could not launch Epic game");
done:
    free(prefix);
    free(logs);
    free(log_path);
    free(launch_pid_path);
    free(install_path);
    free(override_exe);
    free(title);
    return result;
}

static void epic_sleep_ms(long milliseconds) {
    struct timespec delay = {milliseconds / 1000, (milliseconds % 1000) * 1000000L};
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR)
        ;
}

/* Ends a Linux engine launch: SIGTERM to its process group (legendary, the engine and the game: the engine's
 * launch.sh ends the game and its helpers on it), SIGKILL to what is left after three seconds. */
static void epic_stop_linux_engine(const char* home, const char* app_name) {
    pid_t group = read_process_pid_suffix(home, app_name, "launch.pgid");
    char* paths[3] = {epic_process_path(home, app_name, "launch.pid"), epic_process_path(home, app_name, "launch.pgid"),
                      epic_process_path(home, app_name, EPIC_LINUX_ENGINE_MARKER)};
    if (group > 1 && group != getpgrp() && kill(-group, SIGTERM) == 0) {
        for (int step = 0; step < 30 && kill(-group, 0) == 0; step++)
            epic_sleep_ms(100);
        if (kill(-group, 0) == 0)
            (void)kill(-group, SIGKILL);
    }
    for (size_t index = 0; index < 3; index++) {
        if (paths[index])
            (void)unlink(paths[index]);
        free(paths[index]);
    }
}

static bool epic_launched_on_linux_engine(const char* home, const char* app_name) {
    char* marker = epic_process_path(home, app_name, EPIC_LINUX_ENGINE_MARKER);
    char* lane = epic_bottle_field(home, app_name, "preferred_pipeline");
    bool linux_engine = (marker && access(marker, F_OK) == 0) || is_linux_engine_lane(lane);
    free(marker);
    free(lane);
    return linux_engine;
}

char* ms_epic_launch_json(const char* home, const unsigned char* body, size_t body_length) {
    char* app_name = request_app_name(body, body_length);
    char *tool = NULL, *wine = NULL, *real_wine = NULL, *wineserver = NULL, *prefix = NULL, *logs = NULL,
         *log_path = NULL;
    char* launch_pid_path = NULL;
    char *pipeline = NULL, *mouse_mode = NULL, *install_path = NULL, *override_exe = NULL;
    char* result = NULL;
    if (!app_name)
        return epic_failure("invalid Epic app name");
    pipeline = epic_bottle_field(home, app_name, "preferred_pipeline");
    /* the Linux engine lane, or any lane under LinuxHost (the runtime toggle's), which the engine takes as its own:
     * Mullion through Neptune, VKD3D / DXVK, OpenGL. The game keeps the bottle's Linux prefix either way. */
    if (is_linux_engine_lane(pipeline) || ms_wine_linuxhost_on(home)) {
        const char* lane = pipeline && !is_linux_engine_lane(pipeline) && strcmp(pipeline, "auto") ? pipeline : NULL;
        tool = epic_tool_path(home);
        if (!ms_linux_engine_available(home))
            result = epic_failure("the Linux engine is not installed");
        else if (!tool || !legendary_available(home))
            result = epic_failure("could not initialize the isolated Epic game bottle");
        else
            result = epic_launch_linux_engine(home, app_name, tool, lane);
        goto done;
    }
    free(pipeline);
    pipeline = NULL;
    tool = epic_tool_path(home);
    real_wine = epic_join(home, "runtime/wine/bin/metalsharp-wine");
    wine = ms_steam_wine_launch_wrapper_path(home);
    if (!wine)
        wine = real_wine ? strdup(real_wine) : NULL;
    wineserver = epic_join(home, "runtime/wine/bin/wineserver");
    prefix = epic_prefix_path(home, app_name);
    logs = epic_logs_path(home);
    log_path = epic_process_path(home, app_name, "launch.log");
    launch_pid_path = epic_process_path(home, app_name, "launch.pid");
    if (!tool || !wine || !wineserver || !prefix || !logs || !log_path || !launch_pid_path ||
        !legendary_available(home) || !real_wine || access(real_wine, X_OK) != 0 || access(wineserver, X_OK) != 0 ||
        !epic_mkdir_p(logs)) {
        result = epic_failure("could not initialize the isolated Epic game bottle");
        goto done;
    }
    if (epic_game_running(home, app_name)) {
        result = epic_failure("this Epic game is already running");
        goto done;
    }
    pipeline = epic_bottle_field(home, app_name, "preferred_pipeline");
    mouse_mode = epic_bottle_field(home, app_name, "mouse_mode");
    if (!epic_bottle_initialized(home, app_name) || !valid_pipeline(pipeline) || !valid_mouse_mode(mouse_mode)) {
        result = epic_failure("initialize this Epic game bottle before launching");
        goto done;
    }
    install_path = epic_installed_game_path(home, app_name);
    if (install_path) {
        int saved_executable_status;
        ms_steam_deploy_controller_input_shims(home, install_path);
        saved_executable_status = ms_game_executable_override_load(home, "epic", app_name, install_path, &override_exe);
        if (saved_executable_status < 0) {
            result = epic_failure("the saved game executable is no longer valid; choose it again");
            goto done;
        }
        if (saved_executable_status == 0)
            override_exe = ms_witcher3_game_executable(install_path);
        (void)epic_stage_route(home, app_name, pipeline, override_exe, true);
    }
    if (configure_epic_mouse(home, prefix, mouse_mode) != 0) {
        result = epic_failure("could not apply Epic game mouse settings");
        goto done;
    }
    /* With the parent staged, the game starts under EpicGamesLauncher.exe; otherwise as before. The wrapper runs
     * metalsharp-wine-game-launcher, so it is used only when that one is in place. */
    if (strcmp(wine, real_wine) && epic_stage_launcher_parent(home, prefix)) {
        char* parent_wrapper = epic_launcher_parent_wrapper_path(home);
        if (parent_wrapper) {
            free(wine);
            wine = parent_wrapper;
        }
    }
    static const char* supervisor_script =
        "pid_marker=$7; supervisor_pid=$$; "
        "cleanup_pid_marker() { if [ -r \"$pid_marker\" ]; then IFS= read -r stored_pid < \"$pid_marker\"; "
        "if [ \"$stored_pid\" = \"$supervisor_pid\" ]; then IFS= read -r confirmed_pid < \"$pid_marker\"; "
        "if [ \"$confirmed_pid\" = \"$supervisor_pid\" ]; then /bin/rm -f \"$pid_marker\"; fi; fi; fi; }; "
        "trap cleanup_pid_marker EXIT; "
        "if [ -n \"$5\" ]; then \"$1\" launch \"$2\" --skip-version-check --wine \"$3\" --wine-prefix \"$4\" "
        "--override-exe \"$5\"; else \"$1\" launch \"$2\" --skip-version-check --wine \"$3\" "
        "--wine-prefix \"$4\"; fi; "
        "launch_status=$?; WINEPREFIX=\"$4\" \"$6\" -w; exit $launch_status";
    char* const argv[] = {"/bin/sh",
                          "-c",
                          (char*)supervisor_script,
                          "metalsharp-epic-supervisor",
                          tool,
                          app_name,
                          wine,
                          prefix,
                          override_exe ? override_exe : (char*)"",
                          wineserver,
                          launch_pid_path,
                          NULL};
    /* this launch is MetalSharp Wine's: a Linux engine launch's marker left from before goes */
    char* linux_engine_marker = epic_process_path(home, app_name, EPIC_LINUX_ENGINE_MARKER);
    if (linux_engine_marker)
        (void)unlink(linux_engine_marker);
    free(linux_engine_marker);
    /* The launch's own log (#834): the Mac, versions, Wine settings, the summary and how it ended; legendary's and
     * Wine's output stay in log_path, which it names. */
    char launch_path[PATH_MAX] = "", launch_stamp[64] = "", launch_key[512];
    const char* launch_route = pipeline && pipeline[0] ? pipeline : "auto";
    snprintf(launch_key, sizeof(launch_key), "epic:%s", app_name);
    epic_launch_log launch = {NULL,
                              launch_stamp,
                              ms_launch_log_program_id(launch_key),
                              launch_route,
                              override_exe ? override_exe : install_path,
                              install_path};
    if (ms_log_stamp(launch_stamp, sizeof(launch_stamp)) &&
        ms_launch_log_begin_program(home, launch.id, NULL, launch_route, ms_wine_is_fex() ? "fex" : "regular", prefix,
                                    NULL, launch_path, sizeof(launch_path)))
        launch.path = launch_path;
    pid_t pid = spawn_detached(home, argv, prefix, pipeline, NULL, log_path, app_name, &launch);
    if (pid <= 1) {
        if (launch.path)
            ms_launch_log_end(home, launch.path, launch.id, launch_route, false, 0, false, 0);
        result = epic_failure("could not launch Epic game");
        goto done;
    }
    if (launch.path)
        ms_launch_log_watch(home, launch.path, launch.id, launch_route, pid);
    epic_record_launch(home, app_name, pid, launch_pid_path);
    result = epic_launch_response(app_name, pid, prefix, log_path);
done:
    free(app_name);
    free(tool);
    free(wine);
    free(real_wine);
    free(wineserver);
    free(prefix);
    free(logs);
    free(log_path);
    free(launch_pid_path);
    free(pipeline);
    free(mouse_mode);
    free(install_path);
    free(override_exe);
    return result;
}

char* ms_epic_stop_json(const char* home, const unsigned char* body, size_t body_length) {
    char* app_name = request_app_name(body, body_length);
    if (!app_name)
        return epic_failure("invalid Epic app name");
    if (epic_launched_on_linux_engine(home, app_name)) {
        epic_stop_linux_engine(home, app_name);
        free(app_name);
        return strdup("{\"ok\":true}");
    }
    char *wineserver = epic_join(home, "runtime/wine/bin/wineserver"), *prefix = epic_prefix_path(home, app_name);
    if (!wineserver || !prefix || access(wineserver, X_OK) != 0) {
        free(app_name);
        free(wineserver);
        free(prefix);
        return epic_failure("Epic game bottle is unavailable");
    }
    char* const argv[] = {wineserver, "-k", NULL};
    char* output = NULL;
    int status = epic_run_capture(home, argv, prefix, &output, "legendary-launch.log");
    free(output);
    char* pid_path = epic_process_path(home, app_name, "launch.pid");
    char* group_path = epic_process_path(home, app_name, "launch.pgid");
    if (status == 0 && pid_path)
        unlink(pid_path);
    if (status == 0 && group_path)
        unlink(group_path);
    free(pid_path);
    free(group_path);
    free(app_name);
    free(wineserver);
    free(prefix);
    return status == 0 ? strdup("{\"ok\":true}") : epic_failure("could not stop Epic game bottle");
}

char* ms_epic_stop_all_json(const char* home) {
    char* processes = epic_join(home, "epic/processes");
    DIR* directory = processes ? opendir(processes) : NULL;
    size_t stopped = 0;
    if (directory) {
        struct dirent* entry;
        while ((entry = readdir(directory)) != NULL) {
            size_t length = strlen(entry->d_name);
            static const char suffix[] = ".launch.pid";
            if (length <= sizeof(suffix) - 1 || strcmp(entry->d_name + length - (sizeof(suffix) - 1), suffix))
                continue;
            char* app_name = strndup(entry->d_name, length - (sizeof(suffix) - 1));
            if (!valid_app_name(app_name)) {
                free(app_name);
                continue;
            }
            char* request = malloc(strlen(app_name) + 32);
            if (request) {
                sprintf(request, "{\"appName\":\"%s\"}", app_name);
                char* response = ms_epic_stop_json(home, (const unsigned char*)request, strlen(request));
                if (response && strstr(response, "\"ok\":true"))
                    stopped++;
                free(response);
            }
            free(request);
            free(app_name);
        }
        closedir(directory);
    }
    /* A Linux engine launch's supervisor ends with legendary while the game runs on: those go by their marker. */
    directory = processes ? opendir(processes) : NULL;
    if (directory) {
        struct dirent* entry;
        static const char marker_suffix[] = "." EPIC_LINUX_ENGINE_MARKER;
        while ((entry = readdir(directory)) != NULL) {
            size_t length = strlen(entry->d_name);
            if (length <= sizeof(marker_suffix) - 1 ||
                strcmp(entry->d_name + length - (sizeof(marker_suffix) - 1), marker_suffix))
                continue;
            char* app_name = strndup(entry->d_name, length - (sizeof(marker_suffix) - 1));
            if (valid_app_name(app_name) && epic_game_running(home, app_name)) {
                epic_stop_linux_engine(home, app_name);
                stopped++;
            }
            free(app_name);
        }
        closedir(directory);
    }
    free(processes);
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "stopped");
    ms_json_writer_u64(&writer, stopped);
    ms_json_writer_object_end(&writer);
    return ms_json_writer_take(&writer);
}

char* ms_epic_uninstall_json(const char* home, const unsigned char* body, size_t body_length) {
    char* app_name = request_app_name(body, body_length);
    if (!app_name)
        return epic_failure("invalid Epic app name");
    char* tool = epic_tool_path(home);
    if (!tool || !legendary_available(home)) {
        free(app_name);
        free(tool);
        return epic_failure("Legendary is not installed");
    }
    /* Legendary removes the game's files; its bottle (Wine prefix, with saves and settings) stays. */
    char* const argv[] = {tool, "-y", "uninstall", app_name, NULL};
    int status = epic_run_capture(home, argv, NULL, NULL, "legendary-uninstall.log");
    free(app_name);
    free(tool);
    return status == 0 ? strdup("{\"ok\":true}") : epic_failure("Epic game uninstall failed");
}
