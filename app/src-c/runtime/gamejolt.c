#ifdef __APPLE__
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif
#endif
#include "metalsharp_backend/gamejolt.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/json_writer.h"
#include "metalsharp_backend/process.h"
#include "metalsharp_backend/steam_actions.h"
#include "metalsharp_backend/wine_runtime.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#ifdef __APPLE__
#include <libproc.h>
#endif
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct gamejolt_process {
    char* id;
    char* working_dir;
    char* runtime_dir;
    pid_t pid;
    struct gamejolt_process* next;
} gamejolt_process;

static gamejolt_process* g_gamejolt_processes;
static pthread_mutex_t g_gamejolt_processes_mutex = PTHREAD_MUTEX_INITIALIZER;

static char* join_path(const char* a, const char* b) {
    size_t x = strlen(a), y = strlen(b);
    bool slash = x > 0 && a[x - 1] != '/';
    char* out = malloc(x + y + (slash ? 1 : 0) + 1);
    if (out)
        snprintf(out, x + y + (slash ? 1 : 0) + 1, "%s%s%s", a, slash ? "/" : "", b);
    return out;
}

static bool mkdir_p(const char* path) {
    char* copy = strdup(path);
    if (!copy)
        return false;
    for (char* p = copy + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            (void)mkdir(copy, 0755);
            *p = '/';
        }
    }
    bool ok = mkdir(copy, 0755) == 0 || errno == EEXIST;
    free(copy);
    return ok;
}

static char* read_text(const char* path) {
    FILE* file = fopen(path, "rb");
    long size;
    char* text;
    size_t got;
    if (!file || fseek(file, 0, SEEK_END) != 0) {
        if (file)
            fclose(file);
        return NULL;
    }
    size = ftell(file);
    if (size < 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    text = malloc((size_t)size + 1);
    if (!text) {
        fclose(file);
        return NULL;
    }
    got = fread(text, 1, (size_t)size, file);
    fclose(file);
    text[got] = '\0';
    return text;
}

static char* field(const ms_json* object, const char* key, const char* fallback) {
    char* value = NULL;
    if (object)
        (void)ms_json_as_string(ms_json_object_get(object, key), &value);
    return value ? value : strdup(fallback ? fallback : "");
}

static char* storage_config_path(const char* home) {
    char* dir = join_path(home, "gamejolt");
    char* path = dir ? join_path(dir, "storage.json") : NULL;
    free(dir);
    return path;
}

static char* names_config_path(const char* home) {
    char* dir = join_path(home, "gamejolt");
    char* path = dir ? join_path(dir, "names.json") : NULL;
    free(dir);
    return path;
}

static char* engines_config_path(const char* home) {
    char* dir = join_path(home, "gamejolt");
    char* path = dir ? join_path(dir, "engines.json") : NULL;
    free(dir);
    return path;
}

static char* executables_config_path(const char* home) {
    char* dir = join_path(home, "gamejolt");
    char* path = dir ? join_path(dir, "executables.json") : NULL;
    free(dir);
    return path;
}

static bool path_within(const char* directory, const char* path);
static bool is_regular_file(const char* path);

static bool is_windows_executable(const char* path) {
    size_t length = path ? strlen(path) : 0;
    return length > 4 && !strcasecmp(path + length - 4, ".exe");
}

/* The executable chosen for a game in Game Settings (gamejolt/executables.json), while it is still a program in the
 * game's folder; NULL otherwise, and the game starts the one found for it. */
static char* chosen_game_executable(const char* home, const char* id, const char* game_directory) {
    char* config_path = executables_config_path(home);
    char* raw = config_path ? read_text(config_path) : NULL;
    char error[96];
    ms_json* config = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    char* chosen = field(config, id, "");
    free(config_path);
    free(raw);
    ms_json_free(config);
    if (chosen && chosen[0] && is_windows_executable(chosen) && path_within(game_directory, chosen) &&
        is_regular_file(chosen))
        return chosen;
    free(chosen);
    return NULL;
}

static char* custom_game_name(const char* home, const char* id, const char* fallback) {
    char* config_path = names_config_path(home);
    char* raw = config_path ? read_text(config_path) : NULL;
    char error[96];
    ms_json* config = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    char* name = field(config, id, fallback);
    free(config_path);
    free(raw);
    ms_json_free(config);
    return name;
}

static const char* canonical_gamejolt_engine(const char* engine) {
    /* The fex build: Mullion by default, and its DXVK lane (which runs on VKD3D / DXVK). */
    if (ms_wine_is_fex()) {
        if (!engine || !engine[0] || !strcasecmp(engine, "auto"))
            return "dxmt";
        if (!strcasecmp(engine, "dxvk"))
            return "dxvk";
    }
    /* OpenGL (Wine's own Direct3D, on WineMetalGL) on either runtime, as Windows programs have it. */
    if (engine && (!strcasecmp(engine, "wine_bare") || !strcasecmp(engine, "m32") || !strcasecmp(engine, "wine")))
        return "wine_bare";
    if (!engine || !engine[0] || !strcasecmp(engine, "auto") || !strcasecmp(engine, "vkd3d") ||
        !strcasecmp(engine, "dxvk") || !strcasecmp(engine, "dxvk_32"))
        return "vkd3d";
    if (!strcasecmp(engine, "d3dmetal") || !strcasecmp(engine, "d3dmetal_native"))
        return "d3dmetal";
    if (!strcasecmp(engine, "dxmt") || !strcasecmp(engine, "m10") || !strcasecmp(engine, "m11"))
        return "dxmt";
    if (!strcasecmp(engine, "dxmt_32") || !strcasecmp(engine, "m10_32") || !strcasecmp(engine, "m11_32"))
        return "dxmt_32";
    if (!strcasecmp(engine, "d3d9") || !strcasecmp(engine, "m9"))
        return "d3d9";
    return "vkd3d";
}

static char* custom_game_engine(const char* home, const char* id, const char* fallback) {
    char* config_path = engines_config_path(home);
    char* raw = config_path ? read_text(config_path) : NULL;
    char error[96];
    ms_json* config = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    char* configured = field(config, id, fallback);
    char* engine = strdup(canonical_gamejolt_engine(configured));
    free(configured);
    free(config_path);
    free(raw);
    ms_json_free(config);
    return engine;
}

static char* configured_root(const char* home) {
    char* config_path = storage_config_path(home);
    char* raw = config_path ? read_text(config_path) : NULL;
    char error[96];
    ms_json* config = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    char* root = field(config, "rootPath", "");
    free(config_path);
    free(raw);
    ms_json_free(config);
    if (!root || !root[0]) {
        free(root);
        return strdup(home);
    }
    return root;
}

static char* gamejolt_dir(const char* home) {
    char* root = configured_root(home);
    char* result;
    size_t length;
    if (!root)
        return NULL;
    length = strlen(root);
    while (length > 1 && root[length - 1] == '/')
        root[--length] = '\0';
    if (length >= 8 && strcmp(root + length - 8, "/GameJolt") == 0)
        result = strdup(root);
    else
        result = join_path(root, "GameJolt");
    free(root);
    return result;
}

static char* error_json(const char* message) {
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, false);
    ms_json_writer_key(&writer, "error");
    ms_json_writer_string(&writer, message);
    ms_json_writer_object_end(&writer);
    return ms_json_writer_take(&writer);
}

static bool path_is_within(const char* path, const char* root) {
    size_t length = root ? strlen(root) : 0;
    return path && root && length > 0 && strncmp(path, root, length) == 0 &&
           (path[length] == '\0' || path[length] == '/');
}

static bool process_cwd_within(pid_t pid, const char* root) {
#ifdef __APPLE__
    struct proc_vnodepathinfo info;
    int bytes = proc_pidinfo((int)pid, PROC_PIDVNODEPATHINFO, 0, &info, (int)sizeof(info));
    return bytes == (int)sizeof(info) && path_is_within(info.pvi_cdir.vip_path, root);
#else
    (void)pid;
    (void)root;
    return false;
#endif
}

static bool process_executable_within(pid_t pid, const char* root) {
#ifdef __APPLE__
    char executable[PROC_PIDPATHINFO_MAXSIZE];
    int bytes = proc_pidpath((int)pid, executable, sizeof(executable));
    return bytes > 0 && path_is_within(executable, root);
#else
    (void)pid;
    (void)root;
    return false;
#endif
}

static bool gamejolt_process_matches(const gamejolt_process* game, pid_t pid) {
    return pid > 1 && pid != getpid() &&
           ((process_cwd_within(pid, game->working_dir) && process_executable_within(pid, game->runtime_dir)) ||
            process_executable_within(pid, game->working_dir));
}

static bool signal_gamejolt_children(const gamejolt_process* game, int signal_number, bool* found) {
#ifdef __APPLE__
    FILE* pipe = popen("/bin/ps axo pid=", "r");
    char line[64];
    bool ok = true;
    *found = false;
    if (!pipe)
        return false;
    while (fgets(line, sizeof(line), pipe)) {
        char* end;
        long value;
        errno = 0;
        value = strtol(line, &end, 10);
        if (errno || end == line || value <= 1 || value > INT_MAX || value == game->pid)
            continue;
        pid_t pid = (pid_t)value;
        if (!gamejolt_process_matches(game, pid))
            continue;
        *found = true;
        if (signal_number != 0 && kill(pid, signal_number) != 0 && errno != ESRCH)
            ok = false;
    }
    if (pclose(pipe) != 0)
        ok = false;
    return ok;
#else
    (void)game;
    (void)signal_number;
    *found = false;
    return true;
#endif
}

static bool gamejolt_pid_active(const gamejolt_process* game) {
    int wait_error = 0;
    pid_t pid = game->pid;
    pid_t waited = waitpid(pid, NULL, WNOHANG);
    if (waited < 0)
        wait_error = errno;
    bool group_active = kill(-pid, 0) == 0 || errno == EPERM;
    bool leader_active = waited == 0 || (waited < 0 && wait_error == ECHILD && (kill(pid, 0) == 0 || errno == EPERM)) ||
                         (waited < 0 && wait_error == EINTR);
    bool detached_game_active = false;
    (void)signal_gamejolt_children(game, 0, &detached_game_active);
    return group_active || leader_active || detached_game_active;
}

static bool signal_gamejolt_process(const gamejolt_process* game, int signal_number) {
    pid_t pid = game->pid;
    bool group_ok = kill(-pid, signal_number) == 0;
    if (!group_ok && errno == ESRCH)
        group_ok = kill(pid, signal_number) == 0 || errno == ESRCH;
    bool detached_found = false;
    bool detached_ok = signal_gamejolt_children(game, signal_number, &detached_found);
    return group_ok && detached_ok;
}

static bool terminate_gamejolt_process(const gamejolt_process* game) {
    struct timespec delay = {0, 50000000L};
    if (!signal_gamejolt_process(game, SIGTERM))
        return false;
    for (int i = 0; i < 5 && gamejolt_pid_active(game); i++)
        (void)nanosleep(&delay, NULL);
    if (gamejolt_pid_active(game) && !signal_gamejolt_process(game, SIGKILL))
        return false;
    for (int i = 0; i < 20 && gamejolt_pid_active(game); i++)
        (void)nanosleep(&delay, NULL);
    return !gamejolt_pid_active(game);
}

static void gamejolt_forget_locked(const char* id) {
    gamejolt_process** current = &g_gamejolt_processes;
    while (*current) {
        if (!strcmp((*current)->id, id)) {
            gamejolt_process* old = *current;
            *current = old->next;
            free(old->id);
            free(old->working_dir);
            free(old->runtime_dir);
            free(old);
            return;
        }
        current = &(*current)->next;
    }
}

static void gamejolt_prune_locked(void) {
    gamejolt_process** current = &g_gamejolt_processes;
    while (*current) {
        if (!gamejolt_pid_active(*current)) {
            gamejolt_process* old = *current;
            *current = old->next;
            free(old->id);
            free(old->working_dir);
            free(old->runtime_dir);
            free(old);
        } else {
            current = &(*current)->next;
        }
    }
}

static pid_t gamejolt_launch_response_pid(const char* response) {
    char error[96];
    ms_json* parsed = response ? ms_json_parse(response, strlen(response), error, sizeof(error)) : NULL;
    bool ok = false;
    long long value = 0;
    pid_t pid = 0;
    if (parsed && ms_json_as_bool(ms_json_object_get(parsed, "ok"), &ok) && ok &&
        ms_json_as_i64(ms_json_object_get(parsed, "pid"), &value) && value > 1 && value <= INT_MAX)
        pid = (pid_t)value;
    ms_json_free(parsed);
    return pid;
}

void ms_gamejolt_register_game_process(const char* home, const char* id, pid_t pid, const char* executable) {
    if (!home || !id || !id[0] || pid <= 1 || !executable || !executable[0])
        return;
    char* working_dir = strdup(executable);
    char* slash = working_dir ? strrchr(working_dir, '/') : NULL;
    char* runtime_dir = ms_wine_process_root_dup(home);
    if (slash && slash != working_dir)
        *slash = '\0';
    else if (slash)
        slash[1] = '\0';
    if (!working_dir || !runtime_dir) {
        free(working_dir);
        free(runtime_dir);
        return;
    }
    char* resolved = realpath(working_dir, NULL);
    if (resolved) {
        free(working_dir);
        working_dir = resolved;
    }
    resolved = realpath(runtime_dir, NULL);
    if (resolved) {
        free(runtime_dir);
        runtime_dir = resolved;
    }
    pthread_mutex_lock(&g_gamejolt_processes_mutex);
    for (gamejolt_process* current = g_gamejolt_processes; current; current = current->next) {
        if (!strcmp(current->id, id)) {
            current->pid = pid;
            free(current->working_dir);
            free(current->runtime_dir);
            current->working_dir = working_dir;
            current->runtime_dir = runtime_dir;
            pthread_mutex_unlock(&g_gamejolt_processes_mutex);
            return;
        }
    }
    gamejolt_process* entry = calloc(1, sizeof(*entry));
    if (entry) {
        entry->id = strdup(id);
        if (entry->id) {
            entry->pid = pid;
            entry->working_dir = working_dir;
            entry->runtime_dir = runtime_dir;
            entry->next = g_gamejolt_processes;
            g_gamejolt_processes = entry;
        } else {
            free(entry->id);
            free(entry);
            free(working_dir);
            free(runtime_dir);
        }
    } else {
        free(working_dir);
        free(runtime_dir);
    }
    pthread_mutex_unlock(&g_gamejolt_processes_mutex);
}

char* ms_gamejolt_running_json(void) {
    ms_json_writer writer;
    pthread_mutex_lock(&g_gamejolt_processes_mutex);
    gamejolt_prune_locked();
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "running");
    ms_json_writer_array_begin(&writer);
    for (gamejolt_process* current = g_gamejolt_processes; current; current = current->next) {
        ms_json_writer_object_begin(&writer);
        ms_json_writer_key(&writer, "id");
        ms_json_writer_string(&writer, current->id);
        ms_json_writer_key(&writer, "pid");
        ms_json_writer_u64(&writer, (unsigned long long)current->pid);
        ms_json_writer_object_end(&writer);
    }
    ms_json_writer_array_end(&writer);
    ms_json_writer_object_end(&writer);
    char* result = ms_json_writer_take(&writer);
    pthread_mutex_unlock(&g_gamejolt_processes_mutex);
    return result;
}

char* ms_gamejolt_stop_json(const unsigned char* body, size_t length, int* status) {
    char error[96];
    ms_json* request =
        ms_json_parse((const char*)(body ? body : (const unsigned char*)"{}"), body ? length : 2, error, sizeof(error));
    char* id = field(request, "id", "");
    bool stopped = false;
    if (status)
        *status = 400;
    if (!request || !id[0]) {
        free(id);
        ms_json_free(request);
        return error_json("GameJolt game id required");
    }
    pthread_mutex_lock(&g_gamejolt_processes_mutex);
    gamejolt_prune_locked();
    for (gamejolt_process* current = g_gamejolt_processes; current; current = current->next) {
        if (!strcmp(current->id, id)) {
            stopped = terminate_gamejolt_process(current);
            if (stopped)
                gamejolt_forget_locked(id);
            break;
        }
    }
    pthread_mutex_unlock(&g_gamejolt_processes_mutex);
    free(id);
    ms_json_free(request);
    if (!stopped)
        return error_json("GameJolt game is not running or could not be stopped");
    if (status)
        *status = 200;
    return strdup("{\"ok\":true}");
}

char* ms_gamejolt_stop_all_json(int* status) {
    size_t stopped = 0;
    bool failed = false;
    pthread_mutex_lock(&g_gamejolt_processes_mutex);
    gamejolt_prune_locked();
    gamejolt_process** current = &g_gamejolt_processes;
    while (*current) {
        gamejolt_process* entry = *current;
        if (terminate_gamejolt_process(entry)) {
            *current = entry->next;
            free(entry->id);
            free(entry->working_dir);
            free(entry->runtime_dir);
            free(entry);
            stopped++;
        } else {
            failed = true;
            current = &entry->next;
        }
    }
    pthread_mutex_unlock(&g_gamejolt_processes_mutex);
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, !failed);
    ms_json_writer_key(&writer, "stopped");
    ms_json_writer_u64(&writer, stopped);
    ms_json_writer_object_end(&writer);
    if (status)
        *status = failed ? 500 : 200;
    return ms_json_writer_take(&writer);
}

static bool has_suffix(const char* value, const char* suffix) {
    size_t value_len = strlen(value), suffix_len = strlen(suffix);
    return value_len >= suffix_len && strcasecmp(value + value_len - suffix_len, suffix) == 0;
}

static unsigned long long path_hash(const char* value) {
    unsigned long long hash = 1469598103934665603ULL;
    for (const unsigned char* p = (const unsigned char*)value; *p; ++p) {
        hash ^= *p;
        hash *= 1099511628211ULL;
    }
    return hash;
}

static bool is_regular_file(const char* path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool path_within(const char* directory, const char* path) {
    size_t length = directory ? strlen(directory) : 0;
    return directory && path && length > 0 && strncmp(path, directory, length) == 0 &&
           (path[length] == '\0' || path[length] == '/');
}

static char* archive_stem(const char* filename) {
    char* stem = strdup(filename);
    if (!stem)
        return NULL;
    char* slash = strrchr(stem, '/');
    char* name = slash ? slash + 1 : stem;
    if (has_suffix(name, ".tar.gz"))
        name[strlen(name) - strlen(".tar.gz")] = '\0';
    else if (has_suffix(name, ".tar.bz2"))
        name[strlen(name) - strlen(".tar.bz2")] = '\0';
    else if (has_suffix(name, ".tar.xz"))
        name[strlen(name) - strlen(".tar.xz")] = '\0';
    else {
        char* dot = strrchr(name, '.');
        if (dot)
            *dot = '\0';
    }
    return stem;
}

static bool extract_archive(const char* archive, const char* destination) {
    pid_t pid = fork();
    int status = 0;
    if (pid < 0)
        return false;
    if (pid == 0) {
        const char* name = strrchr(archive, '/');
        name = name ? name + 1 : archive;
        if (has_suffix(name, ".zip"))
            execl("/usr/bin/ditto", "ditto", "-x", "-k", archive, destination, (char*)NULL);
        else if (has_suffix(name, ".tar.gz") || has_suffix(name, ".tgz"))
            execl("/usr/bin/tar", "tar", "-xzf", archive, "-C", destination, (char*)NULL);
        else if (has_suffix(name, ".tar.bz2"))
            execl("/usr/bin/tar", "tar", "-xjf", archive, "-C", destination, (char*)NULL);
        else if (has_suffix(name, ".rar"))
            execl("/usr/bin/bsdtar", "bsdtar", "-xf", archive, "-C", destination, (char*)NULL);
        else
            execl("/usr/bin/tar", "tar", "-xf", archive, "-C", destination, (char*)NULL);
        _exit(127);
    }
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static void extract_archives(const char* directory) {
    DIR* dir = opendir(directory);
    struct dirent* entry;
    if (!dir)
        return;
    while ((entry = readdir(dir)) != NULL) {
        char* archive;
        char* stem;
        char* destination;
        struct stat st;
        if (!has_suffix(entry->d_name, ".zip") && !has_suffix(entry->d_name, ".rar") &&
            !has_suffix(entry->d_name, ".tar.gz") && !has_suffix(entry->d_name, ".tgz") &&
            !has_suffix(entry->d_name, ".tar.bz2") && !has_suffix(entry->d_name, ".tar.xz"))
            continue;
        archive = join_path(directory, entry->d_name);
        if (!archive || stat(archive, &st) != 0 || !S_ISREG(st.st_mode)) {
            free(archive);
            continue;
        }
        stem = archive_stem(entry->d_name);
        destination = stem ? join_path(directory, stem) : NULL;
        if (destination && mkdir_p(destination) && extract_archive(archive, destination))
            (void)unlink(archive);
        free(archive);
        free(stem);
        free(destination);
    }
    closedir(dir);
}

static char* native_app_cover(const char* game_directory, const char* app_path) {
    char* resources = join_path(app_path, "Contents/Resources");
    char* cache = join_path(game_directory, ".metalsharp-cover.png");
    DIR* dir;
    struct dirent* entry;
    if (!resources || !cache) {
        free(resources);
        free(cache);
        return NULL;
    }
    if (is_regular_file(cache)) {
        free(resources);
        return cache;
    }
    dir = opendir(resources);
    if (!dir) {
        free(resources);
        free(cache);
        return NULL;
    }
    while ((entry = readdir(dir)) != NULL) {
        char* icon;
        pid_t pid;
        int status = 0;
        if (!has_suffix(entry->d_name, ".icns"))
            continue;
        icon = join_path(resources, entry->d_name);
        if (!icon)
            continue;
        pid = fork();
        if (pid == 0) {
            execl("/usr/bin/sips", "sips", "-s", "format", "png", icon, "--out", cache, (char*)NULL);
            _exit(127);
        }
        if (pid > 0) {
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
                ;
        }
        free(icon);
        if (pid > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0 && is_regular_file(cache)) {
            closedir(dir);
            free(resources);
            return cache;
        }
    }
    closedir(dir);
    free(resources);
    free(cache);
    return NULL;
}

static const char* find_tool(const char* name) {
    static const char* const prefixes[] = {"/opt/homebrew/bin/", "/usr/local/bin/", "/usr/bin/"};
    static char paths[2][PATH_MAX];
    const char* bundled =
        strcmp(name, "icotool") == 0 ? getenv("METALSHARP_ICOTOOL_PATH") : getenv("METALSHARP_WRESTOOL_PATH");
    size_t slot = strcmp(name, "icotool") == 0 ? 1 : 0;
    if (bundled && access(bundled, X_OK) == 0)
        return bundled;
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        snprintf(paths[slot], sizeof(paths[slot]), "%s%s", prefixes[i], name);
        if (access(paths[slot], X_OK) == 0)
            return paths[slot];
    }
    return NULL;
}

static bool wait_success(pid_t pid) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    return pid > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static char* windows_exe_cover(const char* game_directory, const char* executable) {
    const char* wrestool = find_tool("wrestool");
    const char* icotool = find_tool("icotool");
    char* cache = join_path(game_directory, ".metalsharp-cover.png");
    char* output = join_path(game_directory, ".metalsharp-icon");
    char* resource = output ? join_path(output, "resource.ico") : NULL;
    DIR* dir;
    struct dirent* entry;
    if (!wrestool || !icotool || !cache || !output || !resource || !mkdir_p(output)) {
        free(cache);
        free(output);
        free(resource);
        return NULL;
    }
    pid_t pid = fork();
    if (pid == 0) {
        int fd = open(resource, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        char* const args[] = {(char*)wrestool, "-x", "--type=14", (char*)executable, NULL};
        if (fd < 0 || dup2(fd, STDOUT_FILENO) < 0)
            _exit(127);
        close(fd);
        execv(wrestool, args);
        _exit(127);
    }
    if (!wait_success(pid))
        goto fail;
    pid = fork();
    if (pid == 0) {
        char* const args[] = {(char*)icotool, "-x", "-o", output, resource, NULL};
        execv(icotool, args);
        _exit(127);
    }
    if (!wait_success(pid))
        goto fail;
    dir = opendir(output);
    if (!dir)
        goto fail;
    while ((entry = readdir(dir)) != NULL) {
        char* image;
        if (!has_suffix(entry->d_name, ".png"))
            continue;
        image = join_path(output, entry->d_name);
        if (image && rename(image, cache) == 0) {
            free(image);
            closedir(dir);
            unlink(resource);
            rmdir(output);
            free(output);
            free(resource);
            return cache;
        }
        free(image);
    }
    closedir(dir);
fail:
    unlink(resource);
    free(cache);
    free(output);
    free(resource);
    return NULL;
}

static void prepare_native_app(const char* app_path) {
    char* macos = join_path(app_path, "Contents/MacOS");
    DIR* dir = macos ? opendir(macos) : NULL;
    struct dirent* entry;
    if (!dir) {
        free(macos);
        return;
    }
    while ((entry = readdir(dir)) != NULL) {
        char* path;
        struct stat st;
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
        path = join_path(macos, entry->d_name);
        if (path && stat(path, &st) == 0 && S_ISREG(st.st_mode))
            (void)chmod(path, st.st_mode | S_IXUSR | S_IXGRP | S_IXOTH);
        free(path);
    }
    closedir(dir);
    free(macos);
}

static bool contains_case_insensitive(const char* value, const char* needle) {
    size_t needle_length = strlen(needle);
    for (const char* p = value; p && *p; ++p)
        if (!strncasecmp(p, needle, needle_length))
            return true;
    return false;
}

static bool preferred_game_executable(const char* name) {
    return !contains_case_insensitive(name, "unitycrashhandler") && !contains_case_insensitive(name, "crashreport") &&
           !contains_case_insensitive(name, "crashreportclient") &&
           !contains_case_insensitive(name, "unrealcefsubprocess") && !contains_case_insensitive(name, "uninstall") &&
           !contains_case_insensitive(name, "ue4prereq") && !contains_case_insensitive(name, "setup");
}

static void find_game_assets(const char* directory, unsigned depth, char** executable, bool* native, char** cover) {
    DIR* dir;
    struct dirent* entry;
    if (depth > 6 || !directory || !executable || !native || !cover)
        return;
    dir = opendir(directory);
    if (!dir)
        return;
    while ((entry = readdir(dir)) != NULL) {
        char* path;
        /* .metalsharp holds MetalSharp's files (the game's Game Jolt art, its route's launch.env), not the game's */
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..") || !strcmp(entry->d_name, ".metalsharp"))
            continue;
        path = join_path(directory, entry->d_name);
        if (!path)
            continue;
        if (has_suffix(entry->d_name, ".app")) {
            if (!*executable) {
                *executable = path;
                *native = true;
                path = NULL;
            }
            free(path);
            continue;
        }
        if (is_regular_file(path)) {
            if (has_suffix(entry->d_name, ".png") || has_suffix(entry->d_name, ".jpg") ||
                has_suffix(entry->d_name, ".jpeg") || has_suffix(entry->d_name, ".webp")) {
                bool preferred =
                    strncasecmp(entry->d_name, "cover", 5) == 0 || strncasecmp(entry->d_name, "icon", 4) == 0 ||
                    strncasecmp(entry->d_name, "art", 3) == 0 || strncasecmp(entry->d_name, "banner", 6) == 0;
                if (!*cover || preferred) {
                    free(*cover);
                    *cover = strdup(path);
                }
            }
            if (has_suffix(entry->d_name, ".exe") && preferred_game_executable(entry->d_name)) {
                const char* current_name = *executable ? strrchr(*executable, '/') : NULL;
                current_name = current_name ? current_name + 1 : *executable;
                if (!*executable ||
                    (!preferred_game_executable(current_name) && preferred_game_executable(entry->d_name))) {
                    free(*executable);
                    *executable = path;
                    *native = false;
                    path = NULL;
                }
            }
            free(path);
        } else if (depth < 6) {
            find_game_assets(path, depth + 1, executable, native, cover);
            free(path);
        } else {
            free(path);
        }
    }
    closedir(dir);
}

/* The runtime's lanes, as Steam games and Windows programs are offered them (the app's variant.rs): VKD3D / DXVK is one
 * lane, D3D12 down to D3D3, and Mullion runs 32-bit games too, so DXMT(32) and D3D9 are no longer lanes of their own
 * (an engine saved as one still runs). The x86_64 runtime recommends VKD3D / DXVK, the fex build Mullion. */
/* The art the app saved from the game's Game Jolt page (host_actions.rs, fetch_gamejolt_art): <game>/.metalsharp/
 * gamejolt-<kind>.<ext>, kind "card" or "hero". It comes before the executable's icon (#822). */
static char* saved_gamejolt_art(const char* game_directory, const char* kind) {
    static const char* const extensions[] = {"jpg", "jpeg", "png", "webp", "gif"};
    char path[PATH_MAX];
    for (size_t i = 0; game_directory && kind && i < sizeof(extensions) / sizeof(extensions[0]); ++i) {
        int written =
            snprintf(path, sizeof(path), "%s/.metalsharp/gamejolt-%s.%s", game_directory, kind, extensions[i]);
        if (written > 0 && (size_t)written < sizeof(path) && is_regular_file(path))
            return strdup(path);
    }
    return NULL;
}

/* A game's name before the user renames it: Game Jolt's own title (saved with its art in .metalsharp/gamejolt.json),
 * else its folder's name, with spaces for the dashes and underscores of a download's slug and its words capitalized
 * when it has no capitals of its own ("the-joy-of-creation" reads "The Joy Of Creation"). */
static char* gamejolt_default_name(const char* directory, const char* folder) {
    char* meta = join_path(directory, ".metalsharp/gamejolt.json");
    char* raw = meta ? read_text(meta) : NULL;
    char error[96];
    ms_json* json = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    char* title = json ? field(json, "title", "") : NULL;
    free(meta);
    free(raw);
    ms_json_free(json);
    if (title && title[0] && strlen(title) <= 160)
        return title;
    free(title);
    char* name = strdup(folder ? folder : "");
    bool capitals = false;
    for (char* c = name; c && *c; ++c) {
        if (*c == '-' || *c == '_')
            *c = ' ';
        capitals = capitals || (*c >= 'A' && *c <= 'Z');
    }
    for (char* c = name; name && !capitals && *c; ++c)
        if (*c >= 'a' && *c <= 'z' && (c == name || c[-1] == ' '))
            *c = (char)(*c - 'a' + 'A');
    return name;
}

static void write_pipeline_options(ms_json_writer* writer) {
    static const char* const options[][2] = {
        {"d3dmetal", "D3DMetal"}, {"vkd3d", "VKD3D / DXVK"}, {"dxmt", "Mullion (DXMT)"}, {"wine_bare", "OpenGL"}};
    static const char* const fex_options[][2] = {
        {"dxmt", "Mullion (DXMT)"}, {"vkd3d", "VKD3D / DXVK"}, {"wine_bare", "OpenGL"}};
    const char* const(*list)[2] = ms_wine_is_fex() ? fex_options : options;
    size_t count = ms_wine_is_fex() ? sizeof(fex_options) / sizeof(fex_options[0]) : sizeof(options) / sizeof(options[0]);
    ms_json_writer_array_begin(writer);
    for (size_t i = 0; i < count; ++i) {
        ms_json_writer_object_begin(writer);
        ms_json_writer_key(writer, "id");
        ms_json_writer_string(writer, list[i][0]);
        ms_json_writer_key(writer, "name");
        ms_json_writer_string(writer, list[i][1]);
        ms_json_writer_key(writer, "recommended");
        ms_json_writer_bool(writer, ms_wine_is_fex() ? i == 0 : i == 1);
        ms_json_writer_object_end(writer);
    }
    ms_json_writer_array_end(writer);
}

static void write_game(ms_json_writer* writer, const char* home, const char* directory, const char* executable,
                       bool native, const char* cover) {
    char id[64];
    const char* slash = strrchr(directory, '/');
    const char* name = slash ? slash + 1 : directory;
    snprintf(id, sizeof(id), "gamejolt_%llx", path_hash(directory));
    char* default_name = gamejolt_default_name(directory, name);
    char* display_name = custom_game_name(home, id, default_name ? default_name : name);
    free(default_name);
    ms_json_writer_object_begin(writer);
    ms_json_writer_key(writer, "id");
    ms_json_writer_string(writer, id);
    ms_json_writer_key(writer, "name");
    ms_json_writer_string(writer, display_name ? display_name : name);
    ms_json_writer_key(writer, "install_dir");
    ms_json_writer_string(writer, directory);
    ms_json_writer_key(writer, "exe_path");
    ms_json_writer_string(writer, executable);
    ms_json_writer_key(writer, "installed");
    ms_json_writer_bool(writer, true);
    ms_json_writer_key(writer, "native");
    ms_json_writer_bool(writer, native);
    ms_json_writer_key(writer, "engine");
    {
        char* engine = custom_game_engine(home, id, native ? "native" : "auto");
        ms_json_writer_string(writer, native ? "native" : engine);
        free(engine);
    }
    ms_json_writer_key(writer, "cover_path");
    if (cover)
        ms_json_writer_string(writer, cover);
    else
        ms_json_writer_null(writer);
    ms_json_writer_key(writer, "hero_path");
    {
        char* hero = saved_gamejolt_art(directory, "hero");
        if (hero)
            ms_json_writer_string(writer, hero);
        else
            ms_json_writer_null(writer);
        free(hero);
    }
    ms_json_writer_key(writer, "bottle_id");
    ms_json_writer_string(writer, native ? "" : id);
    ms_json_writer_key(writer, "available_pipelines");
    if (native)
        ms_json_writer_array_begin(writer), ms_json_writer_array_end(writer);
    else
        write_pipeline_options(writer);
    ms_json_writer_object_end(writer);
    free(display_name);
}

char* ms_gamejolt_storage_json(const char* home) {
    char* root = configured_root(home);
    char* directory = gamejolt_dir(home);
    ms_json_writer writer;
    if (!root || !directory) {
        free(root);
        free(directory);
        return error_json("failed to resolve GameJolt storage");
    }
    (void)mkdir_p(directory);
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "mode");
    ms_json_writer_string(&writer, strcmp(root, home) == 0 ? "internal" : "external");
    ms_json_writer_key(&writer, "rootPath");
    ms_json_writer_string(&writer, root);
    ms_json_writer_key(&writer, "gamejoltDir");
    ms_json_writer_string(&writer, directory);
    ms_json_writer_object_end(&writer);
    free(root);
    free(directory);
    return ms_json_writer_take(&writer);
}

char* ms_gamejolt_set_storage_json(const char* home, const unsigned char* body, size_t length) {
    char error[96];
    ms_json* request =
        ms_json_parse((const char*)(body ? body : (const unsigned char*)"{}"), body ? length : 2, error, sizeof(error));
    char* root = field(request, "rootPath", "");
    char* config_dir = join_path(home, "gamejolt");
    char* config_path = config_dir ? join_path(config_dir, "storage.json") : NULL;
    ms_json_writer writer;
    char* raw;
    FILE* file;
    bool ok;
    if (!request || !root || !root[0] || !config_dir || !config_path || !mkdir_p(config_dir)) {
        ms_json_free(request);
        free(root);
        free(config_dir);
        free(config_path);
        return error_json("a valid GameJolt storage folder is required");
    }
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "rootPath");
    ms_json_writer_string(&writer, root);
    ms_json_writer_object_end(&writer);
    raw = ms_json_writer_take(&writer);
    file = fopen(config_path, "wb");
    ok = file && raw && fputs(raw, file) >= 0;
    if (file)
        fclose(file);
    free(raw);
    free(root);
    free(config_dir);
    free(config_path);
    ms_json_free(request);
    if (!ok)
        return error_json("failed to save GameJolt storage location");
    return ms_gamejolt_storage_json(home);
}

char* ms_gamejolt_set_name_json(const char* home, const unsigned char* body, size_t length) {
    char error[96];
    ms_json* request =
        ms_json_parse((const char*)(body ? body : (const unsigned char*)"{}"), body ? length : 2, error, sizeof(error));
    char* id = field(request, "id", "");
    char* name = field(request, "name", "");
    char* config_path = names_config_path(home);
    char* config_dir = join_path(home, "gamejolt");
    char* raw = config_path ? read_text(config_path) : NULL;
    ms_json* previous = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    ms_json_writer writer;
    char* serialized;
    FILE* file;
    bool found = false;
    if (!request || !id[0] || !name[0] || strlen(id) > 128 || strlen(name) > 160 || !config_path || !config_dir ||
        !mkdir_p(config_dir)) {
        ms_json_free(request);
        ms_json_free(previous);
        free(id);
        free(name);
        free(config_path);
        free(config_dir);
        free(raw);
        return error_json("a non-empty GameJolt name is required");
    }
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    if (previous && ms_json_type_of(previous) == MS_JSON_OBJECT) {
        for (size_t i = 0; i < ms_json_object_length(previous); ++i) {
            const char* key = ms_json_object_key_at(previous, i);
            char* value = NULL;
            ms_json_writer_key(&writer, key);
            if (key && !strcmp(key, id)) {
                ms_json_writer_string(&writer, name);
                found = true;
            } else if (ms_json_as_string(ms_json_object_value_at(previous, i), &value)) {
                ms_json_writer_string(&writer, value);
                free(value);
            } else {
                char* value_json = ms_json_stringify(ms_json_object_value_at(previous, i));
                ms_json_writer_raw(&writer, value_json ? value_json : "null");
                free(value_json);
            }
        }
    }
    if (!found) {
        ms_json_writer_key(&writer, id);
        ms_json_writer_string(&writer, name);
    }
    ms_json_writer_object_end(&writer);
    serialized = ms_json_writer_take(&writer);
    file = fopen(config_path, "wb");
    if (!file || !serialized || fputs(serialized, file) < 0) {
        if (file)
            fclose(file);
        free(serialized);
        ms_json_free(request);
        ms_json_free(previous);
        free(id);
        free(name);
        free(config_path);
        free(config_dir);
        free(raw);
        return error_json("failed to save GameJolt name");
    }
    fclose(file);
    free(serialized);
    ms_json_free(request);
    ms_json_free(previous);
    free(config_path);
    free(config_dir);
    free(raw);
    {
        ms_json_writer result;
        ms_json_writer_init(&result);
        ms_json_writer_object_begin(&result);
        ms_json_writer_key(&result, "ok");
        ms_json_writer_bool(&result, true);
        ms_json_writer_key(&result, "id");
        ms_json_writer_string(&result, id);
        ms_json_writer_key(&result, "name");
        ms_json_writer_string(&result, name);
        ms_json_writer_object_end(&result);
        free(id);
        free(name);
        return ms_json_writer_take(&result);
    }
}

char* ms_gamejolt_save_executable_json(const char* home, const unsigned char* body, size_t length) {
    char error[96];
    ms_json* request =
        ms_json_parse((const char*)(body ? body : (const unsigned char*)"{}"), body ? length : 2, error, sizeof(error));
    char* id = field(request, "id", "");
    char* executable = field(request, "executablePath", "");
    char* games = ms_gamejolt_json(home);
    ms_json* library = games ? ms_json_parse(games, strlen(games), error, sizeof(error)) : NULL;
    const ms_json* array = library ? ms_json_object_get(library, "games") : NULL;
    char* install_dir = NULL;
    bool native = false;
    char* config_path = executables_config_path(home);
    char* config_dir = join_path(home, "gamejolt");
    char* raw = config_path ? read_text(config_path) : NULL;
    ms_json* previous = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    const char* problem = NULL;
    char* serialized = NULL;
    ms_json_writer writer;
    FILE* file;
    bool found = false;
    for (size_t i = 0; array && id[0] && i < ms_json_array_length(array) && !install_dir; ++i) {
        const ms_json* game = ms_json_array_get(array, i);
        char* item_id = field(game, "id", "");
        if (!strcmp(item_id, id)) {
            install_dir = field(game, "install_dir", "");
            (void)ms_json_as_bool(ms_json_object_get(game, "native"), &native);
        }
        free(item_id);
    }
    if (!request || !id[0] || !install_dir || !install_dir[0])
        problem = "GameJolt game not found";
    else if (native)
        problem = "this GameJolt game is a Mac app";
    else if (!is_windows_executable(executable) || !is_regular_file(executable))
        problem = "choose a Windows program (.exe)";
    else if (!path_within(install_dir, executable))
        problem = "choose a program in the game's folder";
    else if (!config_path || !config_dir || !mkdir_p(config_dir))
        problem = "failed to save GameJolt executable";
    if (!problem) {
        ms_json_writer_init(&writer);
        ms_json_writer_object_begin(&writer);
        if (previous && ms_json_type_of(previous) == MS_JSON_OBJECT) {
            for (size_t i = 0; i < ms_json_object_length(previous); ++i) {
                const char* key = ms_json_object_key_at(previous, i);
                char* value = NULL;
                if (key && !strcmp(key, id)) {
                    ms_json_writer_key(&writer, key);
                    ms_json_writer_string(&writer, executable);
                    found = true;
                } else if (key && ms_json_as_string(ms_json_object_value_at(previous, i), &value)) {
                    ms_json_writer_key(&writer, key);
                    ms_json_writer_string(&writer, value);
                    free(value);
                }
            }
        }
        if (!found) {
            ms_json_writer_key(&writer, id);
            ms_json_writer_string(&writer, executable);
        }
        ms_json_writer_object_end(&writer);
        serialized = ms_json_writer_take(&writer);
        file = serialized ? fopen(config_path, "wb") : NULL;
        if (!file || fputs(serialized, file) < 0)
            problem = "failed to save GameJolt executable";
        if (file)
            fclose(file);
    }
    free(serialized);
    ms_json_free(request);
    ms_json_free(library);
    ms_json_free(previous);
    free(games);
    free(install_dir);
    free(config_path);
    free(config_dir);
    free(raw);
    if (problem) {
        free(id);
        free(executable);
        return error_json(problem);
    }
    {
        ms_json_writer result;
        ms_json_writer_init(&result);
        ms_json_writer_object_begin(&result);
        ms_json_writer_key(&result, "ok");
        ms_json_writer_bool(&result, true);
        ms_json_writer_key(&result, "id");
        ms_json_writer_string(&result, id);
        ms_json_writer_key(&result, "executablePath");
        ms_json_writer_string(&result, executable);
        ms_json_writer_object_end(&result);
        free(id);
        free(executable);
        return ms_json_writer_take(&result);
    }
}

/* Put the chosen route's DLLs next to the game's exe right away (launches
 * stage too, through the shared external-launch path). */
static void gamejolt_stage_route(const char* home, const char* id, const char* engine) {
    char* games = ms_gamejolt_json(home);
    char error[96];
    ms_json* root = games ? ms_json_parse(games, strlen(games), error, sizeof(error)) : NULL;
    const ms_json* array = root ? ms_json_object_get(root, "games") : NULL;
    for (size_t i = 0; array && i < ms_json_array_length(array); ++i) {
        const ms_json* game = ms_json_array_get(array, i);
        char* item_id = field(game, "id", "");
        bool match = !strcmp(item_id, id);
        free(item_id);
        if (!match)
            continue;
        bool native = false;
        (void)ms_json_as_bool(ms_json_object_get(game, "native"), &native);
        char* executable = field(game, "exe_path", "");
        char* install_dir = field(game, "install_dir", "");
        if (!native && executable[0] && install_dir[0]) {
            (void)ms_steam_stage_route_for_executable(home, engine, install_dir, executable);
            /* The fex build: the game takes its route from launch.env however it starts. */
            (void)ms_steam_write_game_launch_env(home, (unsigned)path_hash(executable) | 0x80000000u, engine,
                                                 install_dir, executable);
        }
        free(executable);
        free(install_dir);
        break;
    }
    ms_json_free(root);
    free(games);
}

char* ms_gamejolt_set_engine_json(const char* home, const unsigned char* body, size_t length) {
    char error[96];
    ms_json* request =
        ms_json_parse((const char*)(body ? body : (const unsigned char*)"{}"), body ? length : 2, error, sizeof(error));
    char* id = field(request, "id", "");
    char* engine = field(request, "engine", "");
    char* path = engines_config_path(home);
    char* dir = join_path(home, "gamejolt");
    char* raw = path ? read_text(path) : NULL;
    ms_json* previous = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    ms_json_writer writer;
    char* serialized;
    FILE* file;
    /* The lanes write_pipeline_options offers, and the older ones an earlier app may still send. */
    bool valid = !strcmp(engine, "d3dmetal") || !strcmp(engine, "vkd3d") || !strcmp(engine, "dxmt") ||
                 !strcmp(engine, "wine_bare") || !strcmp(engine, "dxmt_32") || !strcmp(engine, "d3d9") ||
                 (ms_wine_is_fex() && !strcmp(engine, "dxvk"));
    bool found = false;
    if (!request || !id[0] || !engine[0] || !valid || !path || !dir || !mkdir_p(dir)) {
        ms_json_free(request);
        ms_json_free(previous);
        free(id);
        free(engine);
        free(path);
        free(dir);
        free(raw);
        return error_json("invalid GameJolt engine");
    }
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    if (previous && ms_json_type_of(previous) == MS_JSON_OBJECT) {
        for (size_t i = 0; i < ms_json_object_length(previous); ++i) {
            const char* key = ms_json_object_key_at(previous, i);
            char* value = NULL;
            ms_json_writer_key(&writer, key);
            if (key && !strcmp(key, id)) {
                ms_json_writer_string(&writer, engine);
                found = true;
            } else if (ms_json_as_string(ms_json_object_value_at(previous, i), &value)) {
                ms_json_writer_string(&writer, value);
                free(value);
            }
        }
    }
    if (!found) {
        ms_json_writer_key(&writer, id);
        ms_json_writer_string(&writer, engine);
    }
    ms_json_writer_object_end(&writer);
    serialized = ms_json_writer_take(&writer);
    file = fopen(path, "wb");
    if (!file || !serialized || fputs(serialized, file) < 0) {
        if (file)
            fclose(file);
        free(serialized);
        ms_json_free(request);
        ms_json_free(previous);
        free(id);
        free(engine);
        free(path);
        free(dir);
        free(raw);
        return error_json("failed to save GameJolt engine");
    }
    fclose(file);
    free(serialized);
    ms_json_free(request);
    ms_json_free(previous);
    free(path);
    free(dir);
    free(raw);
    gamejolt_stage_route(home, id, engine);
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "id");
    ms_json_writer_string(&writer, id);
    ms_json_writer_key(&writer, "engine");
    ms_json_writer_string(&writer, engine);
    ms_json_writer_object_end(&writer);
    free(id);
    free(engine);
    return ms_json_writer_take(&writer);
}

char* ms_gamejolt_uninstall_json(const char* home, const unsigned char* body, size_t length) {
    char error[96];
    ms_json* request =
        ms_json_parse((const char*)(body ? body : (const unsigned char*)"{}"), body ? length : 2, error, sizeof(error));
    char* target = field(request, "installDir", "");
    char* directory = gamejolt_dir(home);
    char* root = configured_root(home);
    char* resolved_target = target[0] ? realpath(target, NULL) : NULL;
    char* resolved_directory = directory ? realpath(directory, NULL) : NULL;
    bool legacy_root = false;
    bool valid = false;
    if (root) {
        const char* root_name = strrchr(root, '/');
        legacy_root = root_name && !strcasecmp(root_name + 1, "GameJolt");
    }
    if (resolved_target && resolved_directory && strcmp(resolved_target, resolved_directory) != 0)
        valid = path_within(resolved_directory, resolved_target);
    if (!valid && legacy_root) {
        char* resolved_root = realpath(root, NULL);
        if (resolved_root && resolved_target && strcmp(resolved_target, resolved_root) != 0)
            valid = path_within(resolved_root, resolved_target);
        free(resolved_root);
    }
    if (!request || !target[0] || !valid) {
        ms_json_free(request);
        free(target);
        free(directory);
        free(root);
        free(resolved_target);
        free(resolved_directory);
        return error_json("invalid GameJolt uninstall path");
    }
    pid_t pid = fork();
    if (pid == 0) {
        execl("/bin/rm", "rm", "-rf", "--", resolved_target, (char*)NULL);
        _exit(127);
    }
    bool removed = wait_success(pid);
    ms_json_free(request);
    free(target);
    free(directory);
    free(root);
    free(resolved_target);
    free(resolved_directory);
    if (!removed)
        return error_json("failed to uninstall GameJolt game");
    {
        ms_json_writer writer;
        ms_json_writer_init(&writer);
        ms_json_writer_object_begin(&writer);
        ms_json_writer_key(&writer, "ok");
        ms_json_writer_bool(&writer, true);
        ms_json_writer_object_end(&writer);
        return ms_json_writer_take(&writer);
    }
}

static void write_games_from_directory(ms_json_writer* writer, const char* home, const char* directory,
                                       const char* skip_directory) {
    DIR* dir = opendir(directory);
    struct dirent* entry;
    if (!dir)
        return;
    extract_archives(directory);
    rewinddir(dir);
    while ((entry = readdir(dir)) != NULL) {
        char* game_dir;
        char* executable = NULL;
        char* cover = NULL;
        bool native = false;
        struct stat st;
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..") ||
            (skip_directory && !strcmp(entry->d_name, skip_directory)))
            continue;
        game_dir = join_path(directory, entry->d_name);
        if (!game_dir || stat(game_dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
            free(game_dir);
            continue;
        }
        if (has_suffix(entry->d_name, ".rar") || has_suffix(entry->d_name, ".zip") ||
            has_suffix(entry->d_name, ".7z")) {
            char* stem = archive_stem(entry->d_name);
            char* normalized = stem ? join_path(directory, stem) : NULL;
            if (normalized && access(normalized, F_OK) != 0 && rename(game_dir, normalized) == 0) {
                free(game_dir);
                game_dir = normalized;
            } else {
                free(normalized);
            }
            free(stem);
        }
        extract_archives(game_dir);
        native = has_suffix(entry->d_name, ".app");
        executable = native ? strdup(game_dir) : NULL;
        if (!executable)
            find_game_assets(game_dir, 0, &executable, &native, &cover);
        if (executable && !native) {
            /* Game Settings > Runtime > Choose EXE */
            char id[64];
            char* chosen;
            snprintf(id, sizeof(id), "gamejolt_%llx", path_hash(game_dir));
            if ((chosen = chosen_game_executable(home, id, game_dir))) {
                free(executable);
                executable = chosen;
            }
        }
        if (native && executable && !cover)
            cover = native_app_cover(game_dir, executable);
        if (executable) {
            /* The game's Game Jolt art, else (a Windows game) its executable's icon */
            char* saved_cover = saved_gamejolt_art(game_dir, "card");
            char* embedded_cover = saved_cover ? NULL : native ? NULL : windows_exe_cover(game_dir, executable);
            if (saved_cover || embedded_cover) {
                free(cover);
                cover = saved_cover ? saved_cover : embedded_cover;
            }
        }
        if (executable)
            write_game(writer, home, game_dir, executable, native, cover);
        free(game_dir);
        free(executable);
        free(cover);
    }
    closedir(dir);
}

char* ms_gamejolt_json(const char* home) {
    char* root = configured_root(home);
    char* directory = gamejolt_dir(home);
    ms_json_writer writer;
    if (!directory || !mkdir_p(directory)) {
        free(directory);
        return error_json("failed to create GameJolt folder");
    }
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "storage");
    {
        char* storage = ms_gamejolt_storage_json(home);
        ms_json_writer_raw(&writer, storage ? storage : "{}");
        free(storage);
    }
    ms_json_writer_key(&writer, "games");
    ms_json_writer_array_begin(&writer);
    write_games_from_directory(&writer, home, directory, NULL);
    if (root && strcmp(root, directory) != 0) {
        const char* root_name = strrchr(root, '/');
        if (root_name && !strcasecmp(root_name + 1, "GameJolt"))
            write_games_from_directory(&writer, home, root, "GameJolt");
    }
    ms_json_writer_array_end(&writer);
    ms_json_writer_object_end(&writer);
    free(root);
    free(directory);
    return ms_json_writer_take(&writer);
}

char* ms_gamejolt_cover_path(const char* home, const char* id) {
    char* games = ms_gamejolt_json(home);
    char error[96];
    ms_json* root = games ? ms_json_parse(games, strlen(games), error, sizeof(error)) : NULL;
    const ms_json* array = root ? ms_json_object_get(root, "games") : NULL;
    char* result = NULL;
    if (array && id) {
        for (size_t i = 0; i < ms_json_array_length(array); ++i) {
            char* item_id = field(ms_json_array_get(array, i), "id", "");
            if (!strcmp(item_id, id)) {
                char* cover = field(ms_json_array_get(array, i), "cover_path", "");
                if (cover[0] && is_regular_file(cover))
                    result = cover;
                else
                    free(cover);
                free(item_id);
                break;
            }
            free(item_id);
        }
    }
    ms_json_free(root);
    free(games);
    return result;
}

char* ms_gamejolt_launch_json(const char* home, const unsigned char* body, size_t length) {
    char error[96];
    ms_json* request =
        ms_json_parse((const char*)(body ? body : (const unsigned char*)"{}"), body ? length : 2, error, sizeof(error));
    char* id = field(request, "id", "");
    char* executable = field(request, "exePath", "");
    char* engine = field(request, "engine", "auto");
    char* directory = gamejolt_dir(home);
    char* root = configured_root(home);
    bool legacy_root = false;
    bool valid_path;
    pid_t pid;
    ms_json_writer writer;
    if (root) {
        const char* root_name = strrchr(root, '/');
        legacy_root = root_name && !strcasecmp(root_name + 1, "GameJolt");
    }
    valid_path = path_within(directory, executable) || (legacy_root && path_within(root, executable));
    if (!request || !id[0] || !executable[0] || !directory || !valid_path) {
        ms_json_free(request);
        free(id);
        free(executable);
        free(engine);
        free(directory);
        free(root);
        return error_json("invalid GameJolt game path");
    }
    if (access(executable, F_OK) != 0) {
        ms_json_free(request);
        free(id);
        free(executable);
        free(engine);
        free(directory);
        free(root);
        return error_json("GameJolt executable not found");
    }
    bool native = has_suffix(executable, ".app");
    if (native)
        prepare_native_app(executable);
    if (!native) {
        /* The top bit marks a synthetic (non-Steam) id; without it the fex build's direct launch would
         * give the game a SteamAppId. */
        unsigned synthetic_id = (unsigned)path_hash(executable) | (ms_wine_is_fex() ? 0x80000000u : 0);
        ms_json_writer request_writer;
        char* launch_body;
        char* result;
        ms_json_writer_init(&request_writer);
        ms_json_writer_object_begin(&request_writer);
        ms_json_writer_key(&request_writer, "appid");
        ms_json_writer_u64(&request_writer, synthetic_id ? synthetic_id : 1);
        ms_json_writer_key(&request_writer, "exePath");
        ms_json_writer_string(&request_writer, executable);
        ms_json_writer_key(&request_writer, "pipeline");
        ms_json_writer_string(&request_writer,
                              !strcmp(engine, "auto") ? (ms_wine_is_fex() ? "dxmt" : "vkd3d") : engine);
        /* Its Game Settings (game_tuning.h) */
        ms_json_writer_key(&request_writer, "tuningProvider");
        ms_json_writer_string(&request_writer, "gamejolt");
        ms_json_writer_key(&request_writer, "tuningId");
        ms_json_writer_string(&request_writer, id);
        ms_json_writer_object_end(&request_writer);
        launch_body = ms_json_writer_take(&request_writer);
        result = launch_body ? ms_steam_launch_external_json(home, launch_body, strlen(launch_body), NULL)
                             : error_json("failed to prepare GameJolt launch");
        pid_t launched_pid = gamejolt_launch_response_pid(result);
        if (launched_pid > 1)
            ms_gamejolt_register_game_process(home, id, launched_pid, executable);
        free(launch_body);
        ms_json_free(request);
        free(id);
        free(executable);
        free(engine);
        free(directory);
        free(root);
        return result;
    }
    if (!native && ms_wine_is_fex()) {
        char prefix_error[512];
        char* prefix = join_path(home, "sharp-prefix");
        bool prepared = prefix && ms_wine_fex_convert_prefix(home, prefix, prefix_error, sizeof(prefix_error));
        free(prefix);
        if (!prepared) {
            free(id);
            free(executable);
            free(engine);
            free(directory);
            free(root);
            ms_json_free(request);
            return error_json("could not prepare the Wine prefix for GameJolt games");
        }
    }
    pid = fork();
    if (pid == 0) {
        char* slash = strrchr(executable, '/');
        (void)setpgid(0, 0);
        if (native) {
            execl("/usr/bin/open", "open", "-W", executable, (char*)NULL);
        } else {
            char* wine = join_path(home, "runtime/wine/bin/metalsharp-wine");
            if (slash)
                *slash = '\0';
            char* prefix = join_path(home, "sharp-prefix");
            if (prefix) {
                setenv("WINEPREFIX", prefix, 1);
                free(prefix);
            }
            setenv("MS_GRAPHICS_BACKEND", engine, 1);
            setenv("MS_GAMEJOLT", "1", 1);
            (void)chdir(slash ? executable : directory);
            if (wine) {
                execl(wine, wine, slash ? slash + 1 : executable, (char*)NULL);
                free(wine);
            }
        }
        _exit(127);
    }
    if (pid < 0) {
        free(id);
        free(executable);
        free(engine);
        free(directory);
        free(root);
        ms_json_free(request);
        return error_json("failed to launch GameJolt game");
    }
    (void)setpgid(pid, pid);
    if (native)
        ms_process_register_game((unsigned)path_hash(executable), pid);
    ms_gamejolt_register_game_process(home, id, pid, executable);
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "pid");
    ms_json_writer_u64(&writer, (unsigned long long)pid);
    ms_json_writer_key(&writer, "pipeline");
    ms_json_writer_string(&writer, native ? "native" : engine);
    ms_json_writer_object_end(&writer);
    free(id);
    free(executable);
    free(engine);
    free(directory);
    free(root);
    ms_json_free(request);
    return ms_json_writer_take(&writer);
}

char* ms_gamejolt_pid_status_json(const unsigned char* body, size_t length) {
    char error[96];
    ms_json* request =
        ms_json_parse((const char*)(body ? body : (const unsigned char*)"{}"), body ? length : 2, error, sizeof(error));
    long long pid_value = 0;
    bool running = false;
    ms_json_writer writer;
    if (!request || !ms_json_as_i64(ms_json_object_get(request, "pid"), &pid_value) || pid_value <= 0 ||
        pid_value > INT_MAX) {
        ms_json_free(request);
        return error_json("a valid process id is required");
    }
    {
        pid_t pid = (pid_t)pid_value;
        pid_t child_state = waitpid(pid, NULL, WNOHANG);
        bool group_running = kill(-pid, 0) == 0 || errno == EPERM;
        bool leader_running =
            child_state == 0 || (child_state < 0 && errno == ECHILD && (kill(pid, 0) == 0 || errno == EPERM));
        running = group_running || leader_running;
    }
    ms_json_free(request);
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "running");
    ms_json_writer_bool(&writer, running);
    ms_json_writer_object_end(&writer);
    return ms_json_writer_take(&writer);
}
