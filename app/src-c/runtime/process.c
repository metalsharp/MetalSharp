#ifdef __APPLE__
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif
#endif
#include "metalsharp_backend/process.h"
#include "metalsharp_backend/game_tuning.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/json_writer.h"
#include "metalsharp_backend/launch_log.h"
#include "metalsharp_backend/steam_actions.h"
#include "metalsharp_backend/store_launcher.h"
#include "metalsharp_backend/subprocess.h"
#include "metalsharp_backend/ubisoft.h"
#include "metalsharp_backend/wine_runtime.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#if defined(__APPLE__)
#include <libproc.h>
#include <netinet/in.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#endif
#include <fcntl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct running_game {
    unsigned appid;
    pid_t pid;
    unsigned long long keep_until_ms;
    bool wine_fallback;
    /* Base name of the launched .exe, lower case; empty when unknown. */
    char executable[128];
    /* Its launch's log (#834): the log's path, MetalSharp's home and the route, when the launch has one; when it
     * started, and the launched process's status once it is reaped. */
    char* launch_log;
    char* launch_home;
    char launch_route[64];
    unsigned long long launch_started_ms;
    bool leader_exited;
    int leader_status;
    struct running_game* next;
} running_game;
typedef struct retired_child {
    pid_t pid;
    struct retired_child* next;
} retired_child;
static running_game* g_running;
static unsigned g_last_registered_appid;
static retired_child* g_retired_children;
static pthread_mutex_t g_running_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_background_task_mutex = PTHREAD_MUTEX_INITIALIZER;
static unsigned long g_background_task_generation;
static volatile sig_atomic_t g_background_shutdown_requested;

static unsigned long long process_monotonic_millis(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (unsigned long long)now.tv_sec * 1000ULL + (unsigned long long)now.tv_nsec / 1000000ULL;
}

bool ms_process_background_shutdown_requested(void) {
    return g_background_shutdown_requested != 0;
}

void ms_process_cancel_background_tasks(void) {
    pthread_mutex_lock(&g_background_task_mutex);
    g_background_task_generation++;
    pthread_mutex_unlock(&g_background_task_mutex);
}

void ms_process_request_background_shutdown(void) {
    g_background_shutdown_requested = 1;
}

typedef struct wine_process_list {
    pid_t* pids;
    size_t count;
    size_t capacity;
} wine_process_list;

static bool contains_ci(const char* value, const char* needle) {
    size_t length;
    if (!value || !needle || !needle[0])
        return false;
    length = strlen(needle);
    for (; *value; value++)
        if (!strncasecmp(value, needle, length))
            return true;
    return false;
}

static bool command_runs_executable(const char* command, const char* executable) {
    size_t length;
    if (!command || !executable || !executable[0])
        return false;
    length = strlen(executable);
    for (const char* at = command; *at; at++) {
        if (strncasecmp(at, executable, length))
            continue;
        bool starts = at == command || at[-1] == '\\' || at[-1] == '/' || at[-1] == ' ' || at[-1] == '"';
        bool ends = at[length] == '\0' || at[length] == ' ' || at[length] == '"';
        if (starts && ends)
            return true;
    }
    return false;
}

static bool process_executable_within(pid_t pid, const char* root) {
    char executable[PATH_MAX];
    if (!root || !root[0])
        return false;
#if defined(__APPLE__)
    if (proc_pidpath((int)pid, executable, sizeof(executable)) <= 0)
        return false;
#elif defined(__linux__)
    char proc_path[64];
    ssize_t bytes;
    snprintf(proc_path, sizeof(proc_path), "/proc/%ld/exe", (long)pid);
    bytes = readlink(proc_path, executable, sizeof(executable) - 1);
    if (bytes <= 0)
        return false;
    executable[bytes] = '\0';
#else
    (void)pid;
    return false;
#endif
    return ms_resolved_path_within(executable, root);
}

static bool process_is_steam(const char* command) {
    return contains_ci(command, "steam.exe") || contains_ci(command, "steamwebhelper") ||
           contains_ci(command, "steamservice.exe") || contains_ci(command, "steam_osx") ||
           contains_ci(command, "Steam.app/Contents/MacOS");
}

static bool process_is_wine_helper(const char* command) {
    return contains_ci(command, " reg import ") || contains_ci(command, " regedit ") ||
           contains_ci(command, "reg.exe") || contains_ci(command, "regedit.exe") ||
           contains_ci(command, "wineboot.exe") || contains_ci(command, "winedevice.exe") ||
           contains_ci(command, "winedbg.exe") || contains_ci(command, "services.exe") ||
           contains_ci(command, "rpcss.exe") || contains_ci(command, "svchost.exe") ||
           contains_ci(command, "conhost.exe") || contains_ci(command, "lsass.exe") ||
           contains_ci(command, "plugplay.exe") || contains_ci(command, "explorer.exe") ||
           contains_ci(command, "winemenubuilder.exe");
}

static bool wine_game_process_owned(pid_t pid, const char* command, const char* prefix, const char* runtime) {
    return command && contains_ci(command, ".exe") && !process_is_steam(command) && !process_is_wine_helper(command) &&
           (strstr(command, prefix) != NULL || strstr(command, runtime) != NULL ||
            process_executable_within(pid, runtime));
}

static bool wine_process_list_add(wine_process_list* list, pid_t pid) {
    pid_t* expanded;
    size_t capacity;
    if (list->count == list->capacity) {
        capacity = list->capacity ? list->capacity * 2 : 16;
        expanded = realloc(list->pids, capacity * sizeof(*expanded));
        if (!expanded)
            return false;
        list->pids = expanded;
        list->capacity = capacity;
    }
    list->pids[list->count++] = pid;
    return true;
}

typedef struct process_table_run {
    char columns[32];
    char* text;
    size_t length;
    int status;
} process_table_run;

/* /game/running asks every store if its games run, some stores ask once per installed game. each ask was
 * own ps, every 2 sec, so lot of forks for nothing. now inside that one request all scans share one ps per
 * column set. outside of it (stop/kill loops) ps still runs live, they need fresh answer not old one */
static __thread bool g_process_table_snapshot;
static __thread process_table_run g_process_table_runs[2];
/* how to close last table opened on this thread. -1 = real ps pipe, pclose it. else its the shared
 * run exit status, we return it so caller still see when ps itself failed */
static __thread int g_process_table_status = -1;

#ifdef __APPLE__
/* KERN_PROCARGS2 starts with argc, the executable path and padding. Only
 * consume argc strings: anything following argv is not part of the command. */
static char* game_command(char* buffer, size_t length) {
    int argc;
    if (length <= sizeof(argc))
        return NULL;
    memcpy(&argc, buffer, sizeof(argc));
    char* end = buffer + length;
    char* arg = memchr(buffer + sizeof(argc), 0, length - sizeof(argc));
    if (!arg || argc <= 0)
        return NULL;
    while (arg < end && !*arg)
        arg++;
    char* command = arg;
    while (argc-- > 0) {
        char* nul = memchr(arg, 0, (size_t)(end - arg));
        if (!nul)
            return NULL;
        if (!argc)
            break;
        *nul = ' ';
        arg = nul + 1;
    }
    if (!strcasestr(command, ".exe"))
        return NULL;
    /* One record per process, even when an argument contains a newline. */
    for (char* p = command; *p; p++)
        if (*p == '\n' || *p == '\r')
            *p = ' ';
    return command;
}

/* The game probes all match Windows executables. Build just those rows for
 * this user, never reuse them across requests. Leave stop/kill scans live. */
static void snapshot_game_commands(process_table_run* run) {
    int size = proc_listpids(PROC_UID_ONLY, getuid(), NULL, 0);
    if (size <= 0 || size > INT_MAX - 64 * (int)sizeof(pid_t))
        return;
    size += 64 * sizeof(pid_t);
    pid_t* pids = malloc(size);
    if (!pids)
        return;
    int bytes = proc_listpids(PROC_UID_ONLY, getuid(), pids, size);
    if (bytes <= 0 || bytes >= size) {
        free(pids);
        return;
    }
    char* buffer = malloc(ARG_MAX);
    FILE* rows = buffer ? open_memstream(&run->text, &run->length) : NULL;
    if (rows) {
        bool readable = false;
        pid_t self = getpid();
        /* libproc lists newest first; prefer the oldest match as ps does. */
        for (size_t i = bytes / sizeof(pid_t); i > 0; i--) {
            pid_t pid = pids[i - 1];
            if (pid <= 1 || pid == self)
                continue;
            int mib[] = {CTL_KERN, KERN_PROCARGS2, pid};
            size_t length = ARG_MAX;
            if (sysctl(mib, 3, buffer, &length, NULL, 0) != 0)
                continue;
            readable = true;
            char* command = game_command(buffer, length);
            if (command && fprintf(rows, "%d %s\n", pid, command) < 0) {
                readable = false;
                break;
            }
        }
        if (fclose(rows) == 0 && readable) {
            strcpy(run->columns, "pid=,command=");
        } else {
            /* Fall back to the shared ps snapshot if enumeration failed. */
            free(run->text);
            *run = (process_table_run){0};
        }
    }
    free(buffer);
    free(pids);
}
#endif

FILE* ms_process_table_open(const char* columns) {
    static char empty[] = "\n";
    char command[64];
    process_table_run* run = NULL;
    FILE* pipe;
    snprintf(command, sizeof(command), "/bin/ps axo %s", columns);
    g_process_table_status = -1;
    if (!g_process_table_snapshot)
        return ms_popen(command);
    for (size_t i = 0; i < sizeof(g_process_table_runs) / sizeof(g_process_table_runs[0]); i++) {
        process_table_run* candidate = &g_process_table_runs[i];
        if (candidate->columns[0] && strcmp(candidate->columns, columns) != 0)
            continue;
        run = candidate;
        break;
    }
    if (!run)
        return ms_popen(command);
    if (!run->columns[0]) {
        size_t capacity = 0;
        char buffer[16384];
        size_t read;
        if (!(pipe = ms_popen(command)))
            return NULL;
        while ((read = fread(buffer, 1, sizeof(buffer), pipe)) > 0) {
            if (run->length + read > capacity) {
                size_t grown = capacity ? capacity * 2 : sizeof(buffer) * 4;
                char* text;
                while (grown < run->length + read)
                    grown *= 2;
                if (!(text = realloc(run->text, grown)))
                    break;
                run->text = text;
                capacity = grown;
            }
            memcpy(run->text + run->length, buffer, read);
            run->length += read;
        }
        run->status = pclose(pipe);
        snprintf(run->columns, sizeof(run->columns), "%s", columns);
    }
    g_process_table_status = run->status == -1 ? 1 << 8 : run->status;
    return run->length ? fmemopen(run->text, run->length, "r") : fmemopen(empty, 1, "r");
}

int ms_process_table_close(FILE* table) {
    if (g_process_table_status == -1)
        return pclose(table);
    fclose(table);
    return g_process_table_status;
}

void ms_process_table_snapshot(bool open) {
    for (size_t i = 0; i < sizeof(g_process_table_runs) / sizeof(g_process_table_runs[0]); i++) {
        free(g_process_table_runs[i].text);
        memset(&g_process_table_runs[i], 0, sizeof(g_process_table_runs[i]));
    }
    g_process_table_snapshot = open;
}

static wine_process_list find_wine_executables(const char* home, const char* executable) {
    wine_process_list result = {0};
    char prefix[PATH_MAX], runtime[PATH_MAX], line[4096];
    FILE* pipe;
    snprintf(prefix, sizeof(prefix), "%s/prefix-steam", home);
    (void)ms_wine_process_root(home, runtime, sizeof(runtime));
    pipe = ms_process_table_open("pid=,command=");
    if (!pipe)
        return result;
    while (fgets(line, sizeof(line), pipe)) {
        char* command = line;
        char* end;
        char* newline;
        long raw_pid;
        while (*command == ' ' || *command == '\t')
            command++;
        errno = 0;
        raw_pid = strtol(command, &end, 10);
        if (errno != 0 || end == command || raw_pid <= 1 || raw_pid > INT_MAX || raw_pid == (long)getpid())
            continue;
        while (*end == ' ' || *end == '\t')
            end++;
        newline = strchr(end, '\n');
        if (newline)
            *newline = '\0';
        if (!wine_game_process_owned((pid_t)raw_pid, end, prefix, runtime))
            continue;
        if (executable && !command_runs_executable(end, executable))
            continue;
        if (!wine_process_list_add(&result, (pid_t)raw_pid))
            break;
    }
    ms_process_table_close(pipe);
    return result;
}

static wine_process_list find_non_steam_wine_executables(const char* home) {
    return find_wine_executables(home, NULL);
}

/* Game Settings' low priority for a game a launcher starts (or restarts): its Wine process gets nice 10
 * once it is seen. The watch looks for ten minutes, and for two after it last lowered one. */
#define PRIORITY_WATCH_NICE 10
#define PRIORITY_WATCH_MAX  8

typedef struct priority_watch {
    char* home;
    char executable[256];
} priority_watch;

static pthread_mutex_t g_priority_watch_mutex = PTHREAD_MUTEX_INITIALIZER;
static char g_priority_watches[PRIORITY_WATCH_MAX][256];

static void* priority_watch_worker(void* opaque) {
    priority_watch* watch = opaque;
    unsigned long long now = process_monotonic_millis(), deadline = now + 10ULL * 60 * 1000;
    while (!g_background_shutdown_requested && process_monotonic_millis() < deadline) {
        wine_process_list processes = find_wine_executables(watch->home, watch->executable);
        for (size_t i = 0; i < processes.count; i++) {
            errno = 0;
            int current = getpriority(PRIO_PROCESS, processes.pids[i]);
            if ((current != -1 || errno == 0) && current < PRIORITY_WATCH_NICE &&
                setpriority(PRIO_PROCESS, processes.pids[i], PRIORITY_WATCH_NICE) == 0) {
                unsigned long long until = process_monotonic_millis() + 2ULL * 60 * 1000;
                if (until < deadline)
                    deadline = until;
            }
        }
        free(processes.pids);
        sleep(3);
    }
    pthread_mutex_lock(&g_priority_watch_mutex);
    for (size_t i = 0; i < PRIORITY_WATCH_MAX; i++)
        if (!strcasecmp(g_priority_watches[i], watch->executable))
            g_priority_watches[i][0] = '\0';
    pthread_mutex_unlock(&g_priority_watch_mutex);
    free(watch->home);
    free(watch);
    return NULL;
}

void ms_process_watch_game_priority(const char* home, const char* executable) {
    priority_watch* watch = NULL;
    pthread_t thread;
    size_t slot = PRIORITY_WATCH_MAX;
    if (!home || !executable || !executable[0] || strlen(executable) >= sizeof(watch->executable))
        return;
    pthread_mutex_lock(&g_priority_watch_mutex);
    for (size_t i = 0; i < PRIORITY_WATCH_MAX; i++) {
        if (!strcasecmp(g_priority_watches[i], executable)) {
            pthread_mutex_unlock(&g_priority_watch_mutex);
            return; /* already watched */
        }
        if (!g_priority_watches[i][0] && slot == PRIORITY_WATCH_MAX)
            slot = i;
    }
    if (slot == PRIORITY_WATCH_MAX || !(watch = calloc(1, sizeof(*watch))) || !(watch->home = strdup(home))) {
        if (slot != PRIORITY_WATCH_MAX && watch)
            free(watch);
        pthread_mutex_unlock(&g_priority_watch_mutex);
        return;
    }
    snprintf(watch->executable, sizeof(watch->executable), "%s", executable);
    snprintf(g_priority_watches[slot], sizeof(g_priority_watches[slot]), "%s", executable);
    pthread_mutex_unlock(&g_priority_watch_mutex);
    if (pthread_create(&thread, NULL, priority_watch_worker, watch) != 0) {
        pthread_mutex_lock(&g_priority_watch_mutex);
        g_priority_watches[slot][0] = '\0';
        pthread_mutex_unlock(&g_priority_watch_mutex);
        free(watch->home);
        free(watch);
        return;
    }
    (void)pthread_detach(thread);
}

static size_t kill_non_steam_wine_executables(const char* home, wine_process_list* killed) {
    wine_process_list processes = find_non_steam_wine_executables(home);
    size_t count = 0;
    for (size_t i = 0; i < processes.count; i++) {
        pid_t pid = processes.pids[i];
        if (kill(pid, SIGKILL) == 0 || errno == ESRCH) {
            if (killed)
                (void)wine_process_list_add(killed, pid);
            count++;
        }
    }
    free(processes.pids);
    return count;
}

static ms_json* parse_root(const char* body, size_t len) {
    char e[128];
    ms_json* v = ms_json_parse(body ? body : "", len, e, sizeof(e));
    if (!v || ms_json_type_of(v) != MS_JSON_OBJECT) {
        ms_json_free(v);
        return NULL;
    }
    return v;
}
static bool u64(const ms_json* r, const char* key, unsigned long long* out) {
    long long n;
    if (!ms_json_as_i64(ms_json_object_get(r, key), &n) || n < 0)
        return false;
    *out = (unsigned long long)n;
    return true;
}
static char* error_json(const char* s) {
    ms_json_writer w;
    char* r;
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, false);
    ms_json_writer_key(&w, "error");
    ms_json_writer_string(&w, s);
    ms_json_writer_object_end(&w);
    r = ms_json_writer_take(&w);
    return r;
}
static void reap_retired_children(void) {
    retired_child** current = &g_retired_children;
    while (*current) {
        retired_child* child = *current;
        int status;
        pid_t waited = waitpid(child->pid, &status, WNOHANG);
        if (waited == child->pid || (waited < 0 && errno != EINTR)) {
            *current = child->next;
            free(child);
        } else
            current = &child->next;
    }
}

static void retire_child_if_needed(pid_t pid) {
    retired_child* child;
    int status;
    pid_t waited;
    if (pid <= 0)
        return;
    waited = waitpid(pid, &status, WNOHANG);
    if (waited != 0 && !(waited < 0 && errno == EINTR))
        return; /* Reaped already, not our child, or an unrecoverable wait error. */
    for (child = g_retired_children; child; child = child->next)
        if (child->pid == pid)
            return;
    child = calloc(1, sizeof(*child));
    if (child) {
        child->pid = pid;
        child->next = g_retired_children;
        g_retired_children = child;
    }
}

/* A game leaves the list: its launch's log says how it ended (#834), then it is freed. */
static void release_game(running_game* g, bool stopped) {
    if (g->launch_log)
        ms_launch_log_end(g->launch_home, g->launch_log, g->appid, g->launch_route, g->leader_exited, g->leader_status,
                          stopped, process_monotonic_millis() - g->launch_started_ms);
    free(g->launch_log);
    free(g->launch_home);
    free(g);
}

/* As active(), recording the launched process's status in `g` when it is reaped (for its launch's log). */
static bool game_active(running_game* g);

/* The game's launch that `g` still holds ends before another takes its place: its log says how it ended (#834), with
 * the launched process's status when MetalSharp can still read it, before that process is retired and its status
 * lost. A launch soon after the last one's end (its entry kept for keep_until_ms) gave "exit code isn't known". */
static void end_replaced_launch(running_game* g) {
    if (!g->launch_log)
        return;
    (void)game_active(g);
    ms_launch_log_end(g->launch_home, g->launch_log, g->appid, g->launch_route, g->leader_exited, g->leader_status,
                      false, process_monotonic_millis() - g->launch_started_ms);
    free(g->launch_log);
    free(g->launch_home);
    g->launch_log = NULL;
    g->launch_home = NULL;
}

static void remember(unsigned appid, pid_t pid) {
    running_game* g;
    reap_retired_children();
    for (g = g_running; g; g = g->next)
        if (g->appid == appid) {
            if (g->pid != pid) {
                end_replaced_launch(g);
                retire_child_if_needed(g->pid);
                g->leader_exited = false;
                g->leader_status = 0;
            }
            g->pid = pid;
            g->wine_fallback = false;
            return;
        }
    g = calloc(1, sizeof(*g));
    if (g) {
        g->appid = appid;
        g->pid = pid;
        g->wine_fallback = false;
        g->next = g_running;
        g_running = g;
    }
}

void ms_process_register_pending_game(unsigned appid, pid_t pid, unsigned grace_seconds) {
    running_game* g;
    if (appid == 0 || pid <= 0)
        return;
    pthread_mutex_lock(&g_running_mutex);
    g_last_registered_appid = appid;
    remember(appid, pid);
    for (g = g_running; g; g = g->next) {
        if (g->appid == appid) {
            g->keep_until_ms = process_monotonic_millis() + (unsigned long long)grace_seconds * 1000ULL;
            break;
        }
    }
    pthread_mutex_unlock(&g_running_mutex);
}

static void set_executable(unsigned appid, const char* executable) {
    const char* base = executable ? executable : "";
    for (const char* at = base; *at; at++)
        if (*at == '/' || *at == '\\')
            base = at + 1;
    for (running_game* g = g_running; g; g = g->next)
        if (g->appid == appid) {
            size_t i = 0;
            for (; base[i] && i + 1 < sizeof(g->executable); i++)
                g->executable[i] = (char)tolower((unsigned char)base[i]);
            g->executable[i] = '\0';
            return;
        }
}

void ms_process_register_game(unsigned appid, pid_t pid) {
    if (appid > 0 && pid > 0) {
        pthread_mutex_lock(&g_running_mutex);
        g_last_registered_appid = appid;
        remember(appid, pid);
        set_executable(appid, NULL);
        pthread_mutex_unlock(&g_running_mutex);
    }
}

void ms_process_set_launch_log(unsigned appid, const char* home, const char* path, const char* route) {
    if (!appid || !home || !path || !path[0])
        return;
    pthread_mutex_lock(&g_running_mutex);
    for (running_game* g = g_running; g; g = g->next)
        if (g->appid == appid) {
            /* a launch the game's next one replaced before its end was seen */
            end_replaced_launch(g);
            g->launch_log = strdup(path);
            g->launch_home = strdup(home);
            snprintf(g->launch_route, sizeof(g->launch_route), "%s", route ? route : "?");
            g->launch_started_ms = process_monotonic_millis();
            g->leader_exited = false;
            g->leader_status = 0;
            break;
        }
    pthread_mutex_unlock(&g_running_mutex);
}

void ms_process_register_game_executable(unsigned appid, pid_t pid, const char* executable) {
    if (appid > 0 && pid > 0) {
        pthread_mutex_lock(&g_running_mutex);
        g_last_registered_appid = appid;
        remember(appid, pid);
        set_executable(appid, executable);
        pthread_mutex_unlock(&g_running_mutex);
    }
}
static void forget(unsigned appid) {
    running_game** p = &g_running;
    while (*p) {
        if ((*p)->appid == appid) {
            running_game* old = *p;
            retire_child_if_needed(old->pid);
            *p = old->next;
            release_game(old, true);
            return;
        }
        p = &(*p)->next;
    }
}
static bool signal_game_process(pid_t pid, int signal_number) {
    if (kill(-pid, signal_number) == 0)
        return true;
    if (errno != ESRCH)
        return false;
    return kill(pid, signal_number) == 0 || errno == ESRCH;
}

static bool process_group_active(pid_t pid) {
    return kill(-pid, 0) == 0 || errno == EPERM;
}

/* A game on MetalSharp Wine's Linux engine gets SIGTERM first: the engine's launcher then ends its session itself
 * (its wineserver saves the twin prefix's registry, and its display, input and socket folders go), which SIGKILL
 * skipped, leaving them behind for the next launch. What is still there after grace_ms is killed. */
static bool stop_game_process_gracefully(pid_t pid, unsigned grace_ms) {
    if (!signal_game_process(pid, SIGTERM))
        return false;
    for (unsigned waited = 0; waited < grace_ms && process_group_active(pid); waited += 100)
        usleep(100000);
    return !process_group_active(pid) || signal_game_process(pid, SIGKILL);
}

static bool active(pid_t pid) {
    int status;
    pid_t waited;
    if (pid <= 0)
        return false;
    /* A Wine leader may exit while its game remains in the process group. Keep
     * that group registered for status and stop requests, but reap the leader
     * so its zombie does not make a completed launch look active forever. */
    waited = waitpid(pid, &status, WNOHANG);
    if (waited == pid)
        return process_group_active(pid);
    if (waited == 0)
        return true;
    if (waited < 0 && errno != ECHILD)
        return errno == EINTR || errno == EPERM;
    if (kill(pid, 0) == 0 || errno == EPERM)
        return true;
    return process_group_active(pid);
}
static bool game_active(running_game* g) {
    int status;
    pid_t waited;
    if (g->pid <= 0 || g->leader_exited)
        return g->pid > 0 && process_group_active(g->pid);
    waited = waitpid(g->pid, &status, WNOHANG);
    if (waited == g->pid) {
        g->leader_exited = true;
        g->leader_status = status;
        return process_group_active(g->pid);
    }
    if (waited == 0)
        return true;
    if (waited < 0 && errno != ECHILD)
        return errno == EINTR || errno == EPERM;
    if (kill(g->pid, 0) == 0 || errno == EPERM)
        return true;
    return process_group_active(g->pid);
}

static void prune(void) {
    running_game** p = &g_running;
    reap_retired_children();
    while (*p) {
        if (!game_active(*p) && (*p)->keep_until_ms <= process_monotonic_millis()) {
            running_game* old = *p;
            *p = old->next;
            release_game(old, false);
        } else
            p = &(*p)->next;
    }
}

char* ms_process_launch_auto_json(const char* home, const char* body, size_t len, int* status) {
    /* /game/launch-auto is the direct pipeline entry point. It is not
     * the same operation as /steam/launch-game with its default Steam route. */
    return ms_steam_launch_auto_json(home, body, len, status);
}

bool ms_process_wine_program_running(const char* home) {
    wine_process_list processes = find_non_steam_wine_executables(home);
    const bool running = processes.count > 0;
    free(processes.pids);
    return running;
}

typedef struct indexed_game {
    unsigned appid;
    char* path;
    char* windows_path; /* Ubisoft requires a matching working directory instead. */
    char* executable;
    bool matched;
    struct indexed_game* next;
} indexed_game;

struct ms_game_index {
    char* home;
    unsigned long long expires;
    indexed_game* games;
};

static ms_game_index store_index;
static pthread_mutex_t index_mutex = PTHREAD_MUTEX_INITIALIZER;

static void free_indexed_game(indexed_game* game) {
    free(game->path);
    free(game->windows_path);
    free(game->executable);
    free(game);
}

void ms_game_index_add(ms_game_index* index, unsigned appid, const char* path, const char* windows_path,
                       const char* executable) {
    indexed_game* game = calloc(1, sizeof(*game));
    if (!game)
        return;
    game->appid = appid;
    game->path = strdup(path);
    game->windows_path = windows_path ? strdup(windows_path) : NULL;
    game->executable = strdup(executable);
    if (!game->path || (windows_path && !game->windows_path) || !game->executable) {
        free_indexed_game(game);
        return;
    }
    game->next = index->games;
    index->games = game;
}

void ms_game_index_invalidate(void) {
    pthread_mutex_lock(&index_mutex);
    store_index.expires = 0;
    pthread_mutex_unlock(&index_mutex);
}

/* Reconcile external installs even when no library client is connected (packed apps).
 * Never cache a PID: the same executable may move to a new Wine process on handoff. */
static void register_store_games(const char* home) {
    char runtime[PATH_MAX], line[8192];
    if (!ms_wine_process_root(home, runtime, sizeof(runtime)))
        return;
    FILE* pipe = ms_process_table_open("pid=,command=");
    if (!pipe)
        return;
    pthread_mutex_lock(&index_mutex);
    bool loaded = false;
    while (fgets(line, sizeof(line), pipe)) {
        long pid;
        int offset = 0;
        if (!contains_ci(line, ".exe") || sscanf(line, "%ld %n", &pid, &offset) != 1 || pid <= 1 || pid > INT_MAX ||
            pid == getpid() || !process_executable_within((pid_t)pid, runtime))
            continue;
        if (!loaded) {
            unsigned long long now = process_monotonic_millis();
            if (!store_index.home || strcmp(store_index.home, home) || now >= store_index.expires) {
                while (store_index.games) {
                    indexed_game* game = store_index.games;
                    store_index.games = game->next;
                    free_indexed_game(game);
                }
                free(store_index.home);
                store_index.home = strdup(home);
                ms_ubisoft_index_games(home, &store_index);
                ms_rockstar_index_games(home, &store_index);
                ms_battlenet_index_games(home, &store_index);
                ms_epic_launcher_index_games(home, &store_index);
                store_index.expires = now + 60000;
            }
            if (!store_index.games)
                break;
            for (indexed_game* game = store_index.games; game; game = game->next)
                game->matched = false;
            loaded = true;
        }
        char* command = line + offset;
        command[strcspn(command, "\n")] = '\0';
        for (indexed_game* game = store_index.games; game; game = game->next) {
            if (game->matched)
                continue;
            bool matches = game->windows_path
                               ? ms_store_command_runs(command, game->executable) &&
                                     (ms_store_command_in_windows_dir(command, game->windows_path) ||
                                      ms_store_contains_ci(command, game->path) ||
                                      ms_store_process_cwd_within((pid_t)pid, game->path))
                               : ms_ubisoft_match_game((pid_t)pid, command, game->executable, game->path);
            if (matches) {
                game->matched = true;
                ms_process_register_game_executable(game->appid, (pid_t)pid,
                                                    game->windows_path ? game->executable : NULL);
            }
        }
    }
    pthread_mutex_unlock(&index_mutex);
    ms_process_table_close(pipe);
}

char* ms_process_running_json(const char* home) {
    running_game* g;
    ms_json_writer w;
    char* out;
    bool odyssey_registered = false;
    pid_t odyssey_pid = 0;
    wine_process_list wine_processes;
    ms_process_table_snapshot(true);
#ifdef __APPLE__
    snapshot_game_commands(&g_process_table_runs[0]);
#endif
    wine_processes = find_non_steam_wine_executables(home);
    pid_t eve_pid = ms_steam_eve_process_pid(home);
    pid_t marvel_rivals_pid = ms_steam_marvel_rivals_process_pid(home);
    pid_t baldurs_gate_3_pid = ms_steam_baldurs_gate_3_process_pid(home);
    register_store_games(home);
    if (eve_pid > 0)
        ms_process_register_game(8500, eve_pid);
    if (marvel_rivals_pid > 0)
        ms_process_register_game(2767030, marvel_rivals_pid);
    if (baldurs_gate_3_pid > 0)
        ms_process_register_game(1086940, baldurs_gate_3_pid);
    pthread_mutex_lock(&g_running_mutex);
    if (wine_processes.count > 0 && g_last_registered_appid > 0) {
        for (g = g_running; g; g = g->next)
            if (g->appid == g_last_registered_appid && !game_active(g)) {
                /* The launched process and its group are gone. A game whose
                 * executable is known runs on only while that executable does
                 * (closing it from inside the game stops it); otherwise any
                 * other Wine program in the prefix stands in for it. */
                if (g->executable[0]) {
                    wine_process_list same = find_wine_executables(home, g->executable);
                    if (same.count > 0) {
                        g->pid = same.pids[0];
                        g->wine_fallback = true;
                    }
                    free(same.pids);
                } else {
                    g->pid = wine_processes.pids[0];
                    g->wine_fallback = true;
                }
                break;
            }
    }
    prune();
    for (g = g_running; g; g = g->next)
        if (g->appid == 812140) {
            odyssey_registered = true;
            break;
        }
    if (!odyssey_registered)
        odyssey_pid = ms_steam_odyssey_activity_pid(home);
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    ms_json_writer_key(&w, "running");
    ms_json_writer_array_begin(&w);
    for (g = g_running; g; g = g->next) {
        ms_json_writer_object_begin(&w);
        ms_json_writer_key(&w, "appid");
        ms_json_writer_u64(&w, g->appid);
        ms_json_writer_key(&w, "pid");
        ms_json_writer_u64(&w, (unsigned)g->pid);
        ms_json_writer_object_end(&w);
    }
    if (!odyssey_registered && odyssey_pid > 0) {
        ms_json_writer_object_begin(&w);
        ms_json_writer_key(&w, "appid");
        ms_json_writer_u64(&w, 812140);
        ms_json_writer_key(&w, "pid");
        ms_json_writer_u64(&w, (unsigned)odyssey_pid);
        ms_json_writer_object_end(&w);
    }
    ms_json_writer_array_end(&w);
    ms_json_writer_object_end(&w);
    out = ms_json_writer_take(&w);
    pthread_mutex_unlock(&g_running_mutex);
    ms_process_table_snapshot(false);
    free(wine_processes.pids);
    return out;
}

static void end_linux_engine_sessions(const char* home);

char* ms_process_kill_json(const char* home, const char* body, size_t len, int* status) {
    ms_json* r = parse_root(body, len);
    unsigned long long pid64 = 0, aid = 0;
    pid_t pid = 0;
    bool registered = false;
    bool wine_fallback = false;
    running_game* g;
    ms_json_writer w;
    char* out;
    if (status)
        *status = 400;
    if (!r)
        return error_json("invalid JSON object");
    (void)u64(r, "pid", &pid64);
    (void)u64(r, "appid", &aid);
    if (aid == 8500) {
        pid_t eve_pid = ms_steam_eve_process_pid(home);
        pthread_mutex_lock(&g_running_mutex);
        forget((unsigned)aid);
        pthread_mutex_unlock(&g_running_mutex);
        if (!ms_steam_stop_eve_processes(home)) {
            ms_json_free(r);
            if (status)
                *status = 500;
            return error_json("failed to stop EVE Online launcher and game processes");
        }
        ms_json_free(r);
        ms_json_writer_init(&w);
        ms_json_writer_object_begin(&w);
        ms_json_writer_key(&w, "ok");
        ms_json_writer_bool(&w, true);
        ms_json_writer_key(&w, "pid");
        ms_json_writer_u64(&w, (unsigned)(eve_pid > 0 ? eve_pid : pid64));
        ms_json_writer_object_end(&w);
        if (status)
            *status = 200;
        return ms_json_writer_take(&w);
    }
    if (aid == 2767030) {
        pid_t marvel_pid = ms_steam_marvel_rivals_process_pid(home);
        pthread_mutex_lock(&g_running_mutex);
        forget((unsigned)aid);
        pthread_mutex_unlock(&g_running_mutex);
        if (!ms_steam_stop_marvel_rivals_processes(home)) {
            ms_json_free(r);
            if (status)
                *status = 500;
            return error_json("failed to stop Marvel Rivals game processes");
        }
        ms_json_free(r);
        ms_json_writer_init(&w);
        ms_json_writer_object_begin(&w);
        ms_json_writer_key(&w, "ok");
        ms_json_writer_bool(&w, true);
        ms_json_writer_key(&w, "pid");
        ms_json_writer_u64(&w, (unsigned)(marvel_pid > 0 ? marvel_pid : pid64));
        ms_json_writer_object_end(&w);
        if (status)
            *status = 200;
        return ms_json_writer_take(&w);
    }
    if (aid == 1086940) {
        pid_t game_pid = ms_steam_baldurs_gate_3_process_pid(home);
        pthread_mutex_lock(&g_running_mutex);
        forget((unsigned)aid);
        pthread_mutex_unlock(&g_running_mutex);
        if (!ms_steam_stop_baldurs_gate_3_processes(home)) {
            ms_json_free(r);
            if (status)
                *status = 500;
            return error_json("failed to stop Baldur's Gate 3 processes");
        }
        ms_json_free(r);
        ms_json_writer_init(&w);
        ms_json_writer_object_begin(&w);
        ms_json_writer_key(&w, "ok");
        ms_json_writer_bool(&w, true);
        ms_json_writer_key(&w, "pid");
        ms_json_writer_u64(&w, (unsigned)(game_pid > 0 ? game_pid : pid64));
        ms_json_writer_object_end(&w);
        if (status)
            *status = 200;
        return ms_json_writer_take(&w);
    }
    if (aid == 812140) {
        bool stop_ok;
        pid_t activity_pid = ms_steam_odyssey_activity_pid(home);
        ms_steam_cancel_background_tasks();
        pthread_mutex_lock(&g_running_mutex);
        for (g = g_running; g; g = g->next)
            if (g->appid == (unsigned)aid) {
                pid = g->pid;
                registered = true;
                wine_fallback = g->wine_fallback;
                break;
            }
        forget((unsigned)aid);
        pthread_mutex_unlock(&g_running_mutex);
        if (pid > 1 && active(pid))
            (void)(registered ? signal_game_process(pid, SIGKILL) : kill(pid, SIGKILL) == 0);
        stop_ok = ms_steam_stop_odyssey_processes(home);
        ms_json_free(r);
        if (!stop_ok) {
            if (status)
                *status = 500;
            return error_json("failed to stop Assassin's Creed Odyssey and Ubisoft Connect processes");
        }
        ms_json_writer_init(&w);
        ms_json_writer_object_begin(&w);
        ms_json_writer_key(&w, "ok");
        ms_json_writer_bool(&w, true);
        ms_json_writer_key(&w, "pid");
        ms_json_writer_u64(&w, (unsigned)(pid > 0 ? pid : activity_pid));
        ms_json_writer_object_end(&w);
        out = ms_json_writer_take(&w);
        if (status)
            *status = 200;
        return out;
    }
    if (aid) {
        pthread_mutex_lock(&g_running_mutex);
        for (g = g_running; g; g = g->next)
            if (g->appid == (unsigned)aid) {
                pid = g->pid;
                registered = true;
                break;
            }
    } else {
        pthread_mutex_lock(&g_running_mutex);
    }
    if (pid == 0 && pid64 > 0) {
        pid = (pid_t)pid64;
        for (g = g_running; g; g = g->next)
            if (g->pid == pid) {
                registered = true;
                break;
            }
    }
    if (pid <= 0) {
        pthread_mutex_unlock(&g_running_mutex);
        if (aid > 0) {
            wine_process_list killed = {0};
            (void)kill_non_steam_wine_executables(home, &killed);
            if (killed.count > 0) {
                ms_json_writer_init(&w);
                ms_json_writer_object_begin(&w);
                ms_json_writer_key(&w, "ok");
                ms_json_writer_bool(&w, true);
                ms_json_writer_key(&w, "pid");
                ms_json_writer_u64(&w, (unsigned)killed.pids[0]);
                ms_json_writer_object_end(&w);
                out = ms_json_writer_take(&w);
                if (status)
                    *status = 200;
                free(killed.pids);
                ms_json_free(r);
                return out;
            }
            free(killed.pids);
        }
        ms_json_free(r);
        return error_json("pid required");
    }
    if (status)
        *status = 500;
    /* On the Linux engine: the EAC switch, or LinuxHost for every launch. */
    bool linux_engine = ms_wine_linuxhost_on(home);
    if (aid && !linux_engine) {
        char tuning_id[32];
        snprintf(tuning_id, sizeof(tuning_id), "%llu", aid);
        linux_engine = ms_game_tuning_eac(home, "steam", tuning_id);
    }
    if (!(registered ? (linux_engine ? stop_game_process_gracefully(pid, 2000) : signal_game_process(pid, SIGKILL))
                     : (kill(pid, SIGKILL) == 0 || errno == ESRCH))) {
        if (aid > 0) {
            size_t fallback_count = kill_non_steam_wine_executables(home, NULL);
            if (fallback_count > 0) {
                if (aid)
                    forget((unsigned)aid);
                pthread_mutex_unlock(&g_running_mutex);
                ms_json_free(r);
                ms_json_writer_init(&w);
                ms_json_writer_object_begin(&w);
                ms_json_writer_key(&w, "ok");
                ms_json_writer_bool(&w, true);
                ms_json_writer_key(&w, "pid");
                ms_json_writer_u64(&w, (unsigned)pid);
                ms_json_writer_object_end(&w);
                if (status)
                    *status = 200;
                return ms_json_writer_take(&w);
            }
        }
        char msg[128];
        snprintf(msg, sizeof(msg), "failed to kill pid %d: %s", (int)pid, strerror(errno));
        pthread_mutex_unlock(&g_running_mutex);
        ms_json_free(r);
        return error_json(msg);
    }
    if (wine_fallback)
        (void)kill_non_steam_wine_executables(home, NULL);
    /* a game on the Linux engine: its helpers, and the Steam bridge, so Steam shows it stopped */
    if (linux_engine)
        end_linux_engine_sessions(home);
    if (aid)
        forget((unsigned)aid);
    pthread_mutex_unlock(&g_running_mutex);
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    ms_json_writer_key(&w, "pid");
    ms_json_writer_u64(&w, (unsigned)pid);
    ms_json_writer_object_end(&w);
    out = ms_json_writer_take(&w);
    if (status)
        *status = 200;
    ms_json_free(r);
    return out;
}

/* What a game on MetalSharp Wine's Linux engine (the Runtime tab's EAC switch) can leave when its process group is
 * killed: the engine's helpers, which stay if they left the group, and the Steam side of the Steam bridge, a Wine
 * program in the Steam prefix which Steam counts as the game. Ending that one is what makes Steam show the game
 * stopped, as its own Stop button does. */
/* pkill -<signal> -f pattern; with signal 0 (pgrep), whether a process matches. */
static bool pkill_pattern(const char* signal_name, const char* pattern) {
    int wait_status = 0;
    pid_t child = fork();
    if (child == 0) {
        int null_fd = open("/dev/null", O_WRONLY);
        if (null_fd >= 0) {
            (void)dup2(null_fd, STDOUT_FILENO);
            (void)dup2(null_fd, STDERR_FILENO);
        }
        if (signal_name)
            execl("/usr/bin/pkill", "pkill", signal_name, "-f", pattern, (char*)NULL);
        else
            execl("/usr/bin/pgrep", "pgrep", "-f", pattern, (char*)NULL);
        _exit(127);
    }
    if (child < 0)
        return false;
    while (waitpid(child, &wait_status, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(wait_status) && WEXITSTATUS(wait_status) == 0;
}

static void end_linux_engine_sessions(const char* home) {
    const char* patterns[3];
    char engine[PATH_MAX];
    bool any = false;
    if (!home || snprintf(engine, sizeof(engine), "%s/runtime/MetalSharp-Wine.app/Contents/lib/linuxhost/", home) >=
                     (int)sizeof(engine))
        return;
    patterns[0] = "steambridge.exe host [0-9]+ --once";
    patterns[1] = engine;
    patterns[2] = NULL;
    /* SIGTERM first, so the engine's launcher runs its cleanup; then up to 2 s before SIGKILL. */
    for (size_t i = 0; patterns[i]; i++)
        any |= pkill_pattern("-TERM", patterns[i]);
    for (unsigned waited = 0; any && waited < 2000; waited += 100) {
        bool left = false;
        for (size_t i = 0; patterns[i] && !left; i++)
            left = pkill_pattern(NULL, patterns[i]);
        if (!left)
            return;
        usleep(100000);
    }
    for (size_t i = 0; any && patterns[i]; i++)
        (void)pkill_pattern("-KILL", patterns[i]);
}

char* ms_process_force_quit_json(const char* home, int* status) {
    running_game* g;
    ms_json_writer w;
    char* out;
    size_t count = 0;
    wine_process_list killed_wine = {0};
    ms_steam_cancel_background_tasks();
    (void)kill_non_steam_wine_executables(home, &killed_wine);
    end_linux_engine_sessions(home);
    pthread_mutex_lock(&g_running_mutex);
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    ms_json_writer_key(&w, "terminated");
    ms_json_writer_array_begin(&w);
    for (g = g_running; g;) {
        running_game* next = g->next;
        if (signal_game_process(g->pid, SIGKILL)) {
            ms_json_writer_object_begin(&w);
            ms_json_writer_key(&w, "appid");
            ms_json_writer_u64(&w, g->appid);
            ms_json_writer_key(&w, "pid");
            ms_json_writer_u64(&w, (unsigned)g->pid);
            ms_json_writer_object_end(&w);
            count++;
        }
        /* Dropped from the list here, so reap it later instead of leaving a zombie. */
        retire_child_if_needed(g->pid);
        free(g);
        g = next;
    }
    for (size_t i = 0; i < killed_wine.count; i++) {
        ms_json_writer_object_begin(&w);
        ms_json_writer_key(&w, "appid");
        ms_json_writer_u64(&w, 0);
        ms_json_writer_key(&w, "pid");
        ms_json_writer_u64(&w, (unsigned)killed_wine.pids[i]);
        ms_json_writer_object_end(&w);
        count++;
    }
    g_running = NULL;
    pthread_mutex_unlock(&g_running_mutex);
    ms_json_writer_array_end(&w);
    ms_json_writer_key(&w, "errors");
    ms_json_writer_array_begin(&w);
    ms_json_writer_array_end(&w);
    ms_json_writer_key(&w, "count");
    ms_json_writer_u64(&w, count);
    ms_json_writer_object_end(&w);
    out = ms_json_writer_take(&w);
    if (status)
        *status = 200;
    free(killed_wine.pids);
    return out;
}
char* ms_process_force_kill_json(const char* home, int* status) {
    ms_json_writer w;
    char* out;
    size_t count = kill_non_steam_wine_executables(home, NULL);
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    ms_json_writer_key(&w, "terminated_count");
    ms_json_writer_u64(&w, count);
    ms_json_writer_key(&w, "backendPid");
    ms_json_writer_u64(&w, (unsigned)getpid());
    ms_json_writer_object_end(&w);
    out = ms_json_writer_take(&w);
    if (status)
        *status = 200;
    return out;
}
