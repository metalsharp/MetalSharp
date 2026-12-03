/* The Epic Games Launcher itself (the Windows app) in its own prefix (prefix-epiclauncher), as Battle.net runs in
 * prefix-battlenet, and the games it installs. Legendary (epic.c) stays the Epic library's backend; this is for what
 * only the real launcher offers, such as a game's beta builds. Its games start through the launcher
 * (com.epicgames.launcher://apps/...?action=launch), which hands them their Epic sign-in.
 *
 * With LinuxHost on (config/linuxhost, fex), the facade runs every Wine command on MetalSharp Wine's Linux engine with
 * the prefix's twin (prefix-epiclauncher-linuxhost): the launcher, and the games it starts with it, run there, as a
 * game whose Easy Anti-Cheat supports Linux needs. The launcher and its games are then found in the twin. */
#include "metalsharp_backend/epic_launcher.h"
#include "metalsharp_backend/game_tuning.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/launch_log.h"
#include "metalsharp_backend/process.h"
#include "metalsharp_backend/steam_actions.h"
#include "metalsharp_backend/store_launcher.h"
#include "metalsharp_backend/wine_runtime.h"
#include <dirent.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define EPIC_LAUNCHER_INSTALLER_URL                                                                                    \
    "https://launcher-public-service-prod06.ol.epicgames.com/launcher/api/installer/download/"                         \
    "EpicGamesLauncherInstaller.msi"
#define EPIC_LAUNCHER_CACHE_DIR "cache/epiclauncher"
#define EPIC_LAUNCHER_PREFIX    "prefix-epiclauncher"
#define EPIC_LAUNCHER_MANIFESTS "drive_c/ProgramData/Epic/EpicGamesLauncher/Data/Manifests"
#define EPIC_LAUNCHER_PIPELINE  "dxmt"

/* -SkipBuildPatchPrereq: the launcher's first start installs Microsoft's runtimes, which stalls under Wine. On the
 * x86_64 runtime its Unreal UI renders with OpenGL (-opengl), as CrossOver runs it; MetalSharp Wine gets no switch. */
static const char* const EPIC_LAUNCHER_ARGS[] = {"-SkipBuildPatchPrereq"};
static const char* const EPIC_LAUNCHER_X86_64_ARGS[] = {"-opengl"};

static pthread_mutex_t epic_launcher_install_lock = PTHREAD_MUTEX_INITIALIZER;
static bool epic_launcher_install_active;

static unsigned epic_launcher_appid(const char* id) {
    /* Bit 28 only: apart from Steam's ids, Battle.net's (bit 29), Rockstar's (bit 30) and bit 31's stores. */
    return 0x10000000u | (ms_store_fnv1a(id) & 0x0fffffffu);
}

unsigned ms_epic_launcher_appid(const char* id) {
    return epic_launcher_appid(id);
}

/* The prefix Wine is given: the facade picks its Linux engine twin itself. */
static char* epic_launcher_prefix(const char* home) {
    return ms_store_path_join(home, EPIC_LAUNCHER_PREFIX);
}

/* The prefix the launcher and its games are in: the twin while LinuxHost is on. */
static char* epic_launcher_files_prefix(const char* home) {
    return ms_store_path_join(home,
                              ms_wine_linuxhost_on(home) ? EPIC_LAUNCHER_PREFIX "-linuxhost" : EPIC_LAUNCHER_PREFIX);
}

static char* epic_launcher_cache_file(const char* home, const char* name) {
    char* dir = ms_store_path_join(home, EPIC_LAUNCHER_CACHE_DIR);
    char* path = dir ? ms_store_path_join(dir, name) : NULL;
    free(dir);
    return path;
}

/* EpicGamesLauncher.exe: the 64-bit installer's Program Files\Epic Games (Win64), else an older one's
 * Program Files (x86) (Win64, then Win32). */
static char* epic_launcher_executable(const char* home) {
    static const char* const candidates[] = {
        "drive_c/Program Files/Epic Games/Launcher/Portal/Binaries/Win64/EpicGamesLauncher.exe",
        "drive_c/Program Files (x86)/Epic Games/Launcher/Portal/Binaries/Win64/EpicGamesLauncher.exe",
        "drive_c/Program Files (x86)/Epic Games/Launcher/Portal/Binaries/Win32/EpicGamesLauncher.exe",
    };
    char* prefix = epic_launcher_files_prefix(home);
    char* found = NULL;
    for (size_t i = 0; prefix && !found && i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        char* path = ms_store_path_join(prefix, candidates[i]);
        if (path && ms_store_is_file(path))
            found = path;
        else
            free(path);
    }
    free(prefix);
    return found;
}

/* --- Installed games: the launcher's Manifests\*.item ------------------------------------------ */

typedef struct {
    ms_store_game game;
    char launch_executable[PATH_MAX]; /* the manifest's LaunchExecutable, relative to the install folder */
} epic_launcher_game;

static char* epic_launcher_json_string(const ms_json* object, const char* key) {
    char* value = NULL;
    return ms_json_as_string(ms_json_object_get(object, key), &value) ? value : NULL;
}

static bool epic_launcher_json_true(const ms_json* object, const char* key) {
    bool value = false;
    return ms_json_as_bool(ms_json_object_get(object, key), &value) && value;
}

/* One manifest as a game: a complete install of a main app (not an add-on), with its folder in the prefix. */
static bool epic_launcher_game_from_manifest(const char* prefix, const char* path, epic_launcher_game* out) {
    char* text = ms_store_read_text(path, 4 * 1024 * 1024);
    ms_json* manifest = text ? ms_json_parse(text, strlen(text), NULL, 0) : NULL;
    char* app = manifest ? epic_launcher_json_string(manifest, "AppName") : NULL;
    char* main_app = manifest ? epic_launcher_json_string(manifest, "MainGameAppName") : NULL;
    char* name = manifest ? epic_launcher_json_string(manifest, "DisplayName") : NULL;
    char* location = manifest ? epic_launcher_json_string(manifest, "InstallLocation") : NULL;
    char* executable = manifest ? epic_launcher_json_string(manifest, "LaunchExecutable") : NULL;
    char* namespace = manifest ? epic_launcher_json_string(manifest, "CatalogNamespace") : NULL;
    char* item = manifest ? epic_launcher_json_string(manifest, "CatalogItemId") : NULL;
    char* host = location ? ms_store_wine_path_to_host(prefix, location) : NULL;
    bool ok = app && location && host && ms_store_valid_id(app) && ms_store_is_dir(host) &&
              !epic_launcher_json_true(manifest, "bIsIncompleteInstall") &&
              (!main_app || !main_app[0] || !strcmp(main_app, app));
    if (ok) {
        memset(out, 0, sizeof(*out));
        snprintf(out->game.id, sizeof(out->game.id), "%s", app);
        snprintf(out->game.name, sizeof(out->game.name), "%s", name && name[0] ? name : app);
        snprintf(out->game.path, sizeof(out->game.path), "%s", host);
        snprintf(out->game.windows_path, sizeof(out->game.windows_path), "%s", location);
        /* The launch URI's catalog part: <namespace>:<item> */
        if (namespace && item && ms_store_valid_id(namespace) && ms_store_valid_id(item))
            snprintf(out->game.uid, sizeof(out->game.uid), "%s:%s", namespace, item);
        if (executable) {
            for (char* c = executable; *c; c++)
                if (*c == '\\')
                    *c = '/';
            if (!strstr(executable, ".."))
                snprintf(out->launch_executable, sizeof(out->launch_executable), "%s", executable);
        }
    }
    ms_json_free(manifest);
    free(text);
    free(app);
    free(main_app);
    free(name);
    free(location);
    free(executable);
    free(namespace);
    free(item);
    free(host);
    return ok;
}

/* The launcher's installed games (malloc'd). */
static size_t epic_launcher_scan(const char* home, epic_launcher_game** games) {
    char* prefix = epic_launcher_files_prefix(home);
    char* dir = prefix ? ms_store_path_join(prefix, EPIC_LAUNCHER_MANIFESTS) : NULL;
    DIR* listing = dir ? opendir(dir) : NULL;
    epic_launcher_game* list = NULL;
    size_t count = 0, capacity = 0;
    struct dirent* entry;
    while (listing && (entry = readdir(listing)) && count < 1024) {
        size_t length = strlen(entry->d_name);
        if (length < 6 || strcasecmp(entry->d_name + length - 5, ".item"))
            continue;
        char* path = ms_store_path_join(dir, entry->d_name);
        epic_launcher_game game;
        if (path && epic_launcher_game_from_manifest(prefix, path, &game)) {
            bool listed = false;
            for (size_t i = 0; i < count && !listed; i++)
                listed = !strcmp(list[i].game.id, game.game.id);
            if (!listed && count == capacity) {
                size_t grown = capacity ? capacity * 2 : 8;
                epic_launcher_game* next = realloc(list, grown * sizeof(*list));
                if (next) {
                    list = next;
                    capacity = grown;
                }
            }
            if (!listed && count < capacity)
                list[count++] = game;
        }
        free(path);
    }
    if (listing)
        closedir(listing);
    free(dir);
    free(prefix);
    *games = list;
    return count;
}

static const epic_launcher_game* epic_launcher_find(const epic_launcher_game* games, size_t count, const char* id) {
    for (size_t i = 0; id && i < count; i++)
        if (!strcmp(games[i].game.id, id))
            return &games[i];
    return NULL;
}

/* The game's LaunchExecutable, else its largest executable. */
static char* epic_launcher_find_executable(const ms_store_game* game);

static const ms_store_provider EPIC_LAUNCHER_PROVIDER = {"epiclauncher",
                                                         "epiclauncher_id",
                                                         "Epic Games Launcher",
                                                         EPIC_LAUNCHER_PIPELINE,
                                                         epic_launcher_appid,
                                                         epic_launcher_find_executable,
                                                         NULL};

/* The provider's callback gets the store game alone: the manifests are read again for its LaunchExecutable. The
 * scan's home is the one the routes run with (one backend, one home). */
static const char* epic_launcher_scan_home;

static bool epic_launcher_ignored_executable(const char* name) {
    static const char* const ignored[] = {"launcher", "crash", "eac", "easyanticheat", "battleye", "setup"};
    for (size_t i = 0; i < sizeof(ignored) / sizeof(ignored[0]); i++)
        if (ms_store_contains_ci(name, ignored[i]))
            return true;
    return false;
}

static char* epic_launcher_find_executable(const ms_store_game* game) {
    epic_launcher_game* games = NULL;
    size_t count = epic_launcher_scan_home ? epic_launcher_scan(epic_launcher_scan_home, &games) : 0;
    const epic_launcher_game* found = epic_launcher_find(games, count, game->id);
    char* executable = NULL;
    if (found && found->launch_executable[0]) {
        executable = ms_store_path_join(game->path, found->launch_executable);
        if (executable && !ms_store_is_file(executable)) {
            free(executable);
            executable = NULL;
        }
    }
    free(games);
    if (!executable) {
        off_t size = 0;
        ms_store_largest_executable(game->path, 0, 4, epic_launcher_ignored_executable, &executable, &size);
    }
    return executable;
}

/* The store games of a scan, for the shared library and save routes (malloc'd). */
static ms_store_game* epic_launcher_store_games(const epic_launcher_game* games, size_t count) {
    ms_store_game* out = count ? calloc(count, sizeof(*out)) : NULL;
    for (size_t i = 0; out && i < count; i++)
        out[i] = games[i].game;
    return out;
}

/* --- Processes ------------------------------------------------------------------------------- */

static bool epic_launcher_write_cache(const char* home, const char* name, const char* text) {
    char* dir = ms_store_path_join(home, EPIC_LAUNCHER_CACHE_DIR);
    char* path = epic_launcher_cache_file(home, name);
    FILE* file = dir && path && ms_store_mkdir_p(dir) ? fopen(path, "wb") : NULL;
    if (file) {
        fprintf(file, "%s\n", text);
        fclose(file);
    }
    free(dir);
    free(path);
    return file != NULL;
}

static pid_t epic_launcher_read_pid_file(const char* home) {
    char* path = epic_launcher_cache_file(home, "client.pid");
    char* text = path ? ms_store_read_text(path, 64) : NULL;
    long value = text ? strtol(text, NULL, 10) : 0;
    free(path);
    free(text);
    return value > 1 && value <= INT_MAX ? (pid_t)value : 0;
}

static void epic_launcher_clear_cache(const char* home) {
    char* path = epic_launcher_cache_file(home, "client.pid");
    if (path)
        (void)unlink(path);
    free(path);
}

typedef struct {
    const char* prefix;
    pid_t group;
} epic_launcher_client_match;

static bool epic_launcher_match_client(pid_t pid, pid_t group, const char* command, void* context) {
    const epic_launcher_client_match* target = context;
    return ms_store_command_runs(command, "EpicGamesLauncher.exe") &&
           (ms_store_contains_ci(command, target->prefix) || ms_store_process_cwd_within(pid, target->prefix) ||
            (target->group > 1 && group == target->group));
}

/* The running launcher: a Wine process of EpicGamesLauncher.exe in the prefix, or, on the Linux engine (whose Windows
 * processes the host's process list does not show as Wine's), the session MetalSharp started while it lasts. */
static pid_t epic_launcher_client_pid(const char* home) {
    char* prefix = epic_launcher_prefix(home);
    pid_t started = epic_launcher_read_pid_file(home);
    epic_launcher_client_match target = {prefix, started};
    pid_t pid = 0;
    if (prefix && ms_store_is_dir(prefix))
        (void)ms_store_wine_processes(home, epic_launcher_match_client, &target, 0, &pid, NULL);
    free(prefix);
    if (pid <= 0 && started > 1 && ms_wine_linuxhost_on(home) && kill(started, 0) == 0)
        pid = started;
    return pid;
}

static bool epic_launcher_stop_prefix(const char* home) {
    char* prefix = epic_launcher_prefix(home);
    bool ok = ms_store_stop_prefix(home, prefix);
    pid_t started = epic_launcher_read_pid_file(home);
    free(prefix);
    /* The Linux engine's session ends with its wineserver; one that outlives it is ended with its group. */
    if (ok && started > 1 && kill(started, 0) == 0) {
        (void)kill(-started, SIGTERM);
        for (unsigned i = 0; i < 20 && kill(started, 0) == 0; i++)
            usleep(100000);
        if (kill(started, 0) == 0)
            (void)kill(-started, SIGKILL);
    }
    if (ok)
        epic_launcher_clear_cache(home);
    return ok;
}

/* --- Starting the launcher and games ---------------------------------------------------------- */

/* The lane the launcher's own UI runs on: Battle.net's, D3DMetal on the x86_64 runtime and Mullion on MetalSharp
 * Wine. */
static const char* epic_launcher_lane(void) {
    return ms_wine_is_fex() ? "dxmt" : "d3dmetal";
}

static void epic_launcher_apply_env(const char* home, const void* context) {
    ms_steam_apply_graphics_route(home, (const char*)context);
}

static bool epic_launcher_initialize_prefix(const char* home, char* error, size_t error_size) {
    char* prefix = epic_launcher_prefix(home);
    bool ok = prefix &&
              ms_store_initialize_prefix(home, prefix, "epiclauncher", "the Epic Games Launcher", error, error_size);
    free(prefix);
    return ok;
}

static bool epic_launcher_wait_for_client(const char* home, unsigned seconds) {
    for (unsigned i = 0; i < seconds * 2; i++) {
        if (epic_launcher_client_pid(home) > 0)
            return true;
        usleep(500000);
    }
    return false;
}

/* Runs EpicGamesLauncher.exe with extra (a launch URI, or nothing to open the launcher). The launcher is one
 * instance: run again with a URI, it hands the URI to the running one and exits. */
static bool epic_launcher_run(const char* home, const char* extra, const char* pipeline, unsigned appid,
                              const char* program, pid_t* pid, char* log, size_t log_size) {
    char* launcher = epic_launcher_executable(home);
    char* wine = ms_store_wine(home);
    char* prefix = epic_launcher_prefix(home);
    char* dir = launcher ? strdup(launcher) : NULL;
    bool ok = launcher && wine && prefix && dir && strrchr(dir, '/');
    if (ok) {
        char* argv[2 + sizeof(EPIC_LAUNCHER_ARGS) / sizeof(EPIC_LAUNCHER_ARGS[0]) +
                   sizeof(EPIC_LAUNCHER_X86_64_ARGS) / sizeof(EPIC_LAUNCHER_X86_64_ARGS[0]) + 2];
        size_t argc = 0;
        argv[argc++] = wine;
        argv[argc++] = launcher;
        for (size_t i = 0; i < sizeof(EPIC_LAUNCHER_ARGS) / sizeof(EPIC_LAUNCHER_ARGS[0]); i++)
            argv[argc++] = (char*)EPIC_LAUNCHER_ARGS[i];
        for (size_t i = 0;
             !ms_wine_is_fex() && i < sizeof(EPIC_LAUNCHER_X86_64_ARGS) / sizeof(EPIC_LAUNCHER_X86_64_ARGS[0]); i++)
            argv[argc++] = (char*)EPIC_LAUNCHER_X86_64_ARGS[i];
        if (extra)
            argv[argc++] = (char*)extra;
        argv[argc] = NULL;
        *strrchr(dir, '/') = '\0';
        ok = ms_store_start_wine_logged(home, prefix, dir, argv, epic_launcher_apply_env, pipeline, appid, program,
                                        pipeline, pid, log, log_size);
    }
    free(launcher);
    free(wine);
    free(prefix);
    free(dir);
    return ok;
}

/* The EOS overlay deadlocks the launcher under Wine: with its OverlayPath registered, the launcher stops for good after
 * "LogEOSOverlay: OverlayPath registry key found in HKLM", before its window. Without it the launcher runs (its games'
 * EOS sign-in does not need the overlay). The EOS installer registers it again on updates, so it goes before each
 * start; reg's status is not the result (a value already gone is fine). */
static void epic_launcher_hide_eos_overlay(const char* home) {
    char* wine = ms_store_wine(home);
    char* prefix = epic_launcher_prefix(home);
    if (wine && prefix) {
        char* argv[] = {wine, "reg",         "delete", "HKLM\\Software\\Wow6432Node\\Epic Games\\EOS",
                        "/v", "OverlayPath", "/f",     NULL};
        int status = 0;
        (void)ms_store_run_wine(home, prefix, NULL, argv, epic_launcher_apply_env, epic_launcher_lane(), true, &status,
                                NULL);
    }
    free(wine);
    free(prefix);
}

static bool epic_launcher_start_client(const char* home) {
    pid_t pid = 0;
    char log[PATH_MAX];
    /* A client left from the prefix's earlier session can stall, as Battle.net's did: it starts fresh. */
    if (ms_wine_is_fex())
        (void)epic_launcher_stop_prefix(home);
    epic_launcher_hide_eos_overlay(home);
    if (!epic_launcher_run(home, NULL, epic_launcher_lane(), ms_launch_log_program_id("Epic Games Launcher"),
                           "Epic Games Launcher", &pid, log, sizeof(log)))
        return false;
    char text[32];
    snprintf(text, sizeof(text), "%ld", (long)pid);
    (void)epic_launcher_write_cache(home, "client.pid", text);
    return true;
}

static void* epic_launcher_install_worker(void* opaque) {
    char* home = opaque;
    char error[256] = {0};
    char* dir = ms_store_path_join(home, EPIC_LAUNCHER_CACHE_DIR);
    char* installer = dir ? ms_store_path_join(dir, "EpicGamesLauncherInstaller.msi") : NULL;
    char* wine = ms_store_wine(home);
    char* prefix = epic_launcher_prefix(home);
    bool ok = dir && installer && prefix && ms_store_mkdir_p(dir);
    if (ok)
        ok = epic_launcher_initialize_prefix(home, error, sizeof(error));
    if (ok && !wine) {
        ok = false;
        snprintf(error, sizeof(error), "MetalSharp Wine is not available to install the Epic Games Launcher");
    }
    if (!ok && !error[0])
        snprintf(error, sizeof(error), "Could not prepare the Epic Games Launcher installer");
    if (ok) {
        ms_store_write_state(home, EPIC_LAUNCHER_CACHE_DIR, "downloading", NULL);
        ok = ms_store_download(EPIC_LAUNCHER_INSTALLER_URL, installer);
        if (!ok)
            snprintf(error, sizeof(error), "Could not download the Epic Games Launcher installer from Epic");
    }
    if (ok) {
        /* msiexec's exit status is not the result: the installed launcher is. */
        char* argv[] = {wine, "msiexec", "/i", installer, "/qn", NULL};
        int status = 0;
        ms_store_write_state(home, EPIC_LAUNCHER_CACHE_DIR, "installing", NULL);
        ok = ms_store_run_wine(home, prefix, dir, argv, epic_launcher_apply_env, epic_launcher_lane(), true, &status,
                               NULL);
        if (!ok)
            snprintf(error, sizeof(error), "The Epic Games Launcher installer could not be started");
    }
    if (ok) {
        char* launcher = epic_launcher_executable(home);
        if (!launcher) {
            ok = false;
            snprintf(error, sizeof(error),
                     "Installer finished, but the Epic Games Launcher was not found in its prefix");
        }
        free(launcher);
    }
    if (ok && epic_launcher_client_pid(home) <= 0 && !epic_launcher_start_client(home)) {
        ok = false;
        snprintf(error, sizeof(error), "The Epic Games Launcher installed, but could not be launched");
    }
    ms_store_write_state(home, EPIC_LAUNCHER_CACHE_DIR, ok ? "ready" : "error", ok ? NULL : error);
    free(dir);
    free(installer);
    free(wine);
    free(prefix);
    pthread_mutex_lock(&epic_launcher_install_lock);
    epic_launcher_install_active = false;
    pthread_mutex_unlock(&epic_launcher_install_lock);
    free(home);
    return NULL;
}

static bool epic_launcher_start_install(const char* home) {
    pthread_t thread;
    char* copy;
    pthread_mutex_lock(&epic_launcher_install_lock);
    if (epic_launcher_install_active) {
        pthread_mutex_unlock(&epic_launcher_install_lock);
        return true;
    }
    epic_launcher_install_active = true;
    pthread_mutex_unlock(&epic_launcher_install_lock);
    copy = strdup(home);
    if (!copy || pthread_create(&thread, NULL, epic_launcher_install_worker, copy) != 0) {
        free(copy);
        pthread_mutex_lock(&epic_launcher_install_lock);
        epic_launcher_install_active = false;
        pthread_mutex_unlock(&epic_launcher_install_lock);
        return false;
    }
    (void)pthread_detach(thread);
    return true;
}

/* com.epicgames.launcher://apps/<namespace>%3A<item>%3A<app>?action=launch&silent=true, or by app name alone. */
bool ms_epic_launcher_launch_uri(const char* catalog, const char* app, char* out, size_t out_size) {
    char encoded[160] = "";
    if (!app || !ms_store_valid_id(app) || !out || !out_size)
        return false;
    if (catalog && catalog[0]) {
        const char* colon = strchr(catalog, ':');
        if (!colon || strchr(colon + 1, ':') || colon == catalog || !colon[1] ||
            snprintf(encoded, sizeof(encoded), "%.*s%%3A%s%%3A", (int)(colon - catalog), catalog, colon + 1) >=
                (int)sizeof(encoded))
            return false;
    }
    return snprintf(out, out_size, "com.epicgames.launcher://apps/%s%s?action=launch&silent=true", encoded, app) <
           (int)out_size;
}

/* --- Routes ----------------------------------------------------------------------------------- */

char* ms_epic_launcher_status_json(const char* home) {
    bool active;
    char* launcher = epic_launcher_executable(home);
    char* prefix = epic_launcher_files_prefix(home);
    char* out;
    pthread_mutex_lock(&epic_launcher_install_lock);
    active = epic_launcher_install_active;
    pthread_mutex_unlock(&epic_launcher_install_lock);
    out = ms_store_status_json(home, EPIC_LAUNCHER_CACHE_DIR, launcher != NULL,
                               launcher && epic_launcher_client_pid(home) > 0, active, prefix);
    free(launcher);
    free(prefix);
    return out;
}

char* ms_epic_launcher_launch_json(const char* home, int* status) {
    char* launcher = epic_launcher_executable(home);
    char error[256] = {0};
    if (status)
        *status = 500;
    if (!launcher) {
        if (!epic_launcher_start_install(home))
            return ms_store_error_json("Could not start the Epic Games Launcher installation");
        if (status)
            *status = 202;
        return strdup("{\"ok\":true,\"installing\":true}");
    }
    free(launcher);
    if (epic_launcher_client_pid(home) <= 0) {
        if (!epic_launcher_initialize_prefix(home, error, sizeof(error)))
            return ms_store_error_json(error);
        if (!epic_launcher_start_client(home))
            return ms_store_error_json("Could not start the Epic Games Launcher");
    }
    if (status)
        *status = 200;
    return strdup("{\"ok\":true,\"running\":true}");
}

char* ms_epic_launcher_stop_json(const char* home, int* status) {
    bool ok = epic_launcher_stop_prefix(home);
    if (status)
        *status = ok ? 200 : 500;
    return ok ? strdup("{\"ok\":true,\"running\":false}")
              : ms_store_error_json("Could not stop the Epic Games Launcher processes");
}

/* A route over the store games: the scan, its store games, and the route's result. */
typedef char* (*epic_launcher_store_route)(const char* home, const ms_store_provider* provider,
                                           const ms_store_game* games, size_t count, const char* body,
                                           size_t body_length, int* status);

static char* epic_launcher_with_games(const char* home, epic_launcher_store_route route, const char* body,
                                      size_t body_length, int* status) {
    epic_launcher_game* games = NULL;
    epic_launcher_scan_home = home;
    size_t count = epic_launcher_scan(home, &games);
    ms_store_game* store = epic_launcher_store_games(games, count);
    char* out = route(home, &EPIC_LAUNCHER_PROVIDER, store, store ? count : 0, body, body_length, status);
    free(store);
    free(games);
    return out;
}

static char* epic_launcher_library_route(const char* home, const ms_store_provider* provider,
                                         const ms_store_game* games, size_t count, const char* body, size_t body_length,
                                         int* status) {
    (void)body;
    (void)body_length;
    (void)status;
    return ms_store_library_json(home, provider, games, count);
}

char* ms_epic_launcher_library_json(const char* home) {
    return epic_launcher_with_games(home, epic_launcher_library_route, NULL, 0, NULL);
}

char* ms_epic_launcher_save_pipeline_json(const char* home, const char* body, size_t body_length, int* status) {
    return epic_launcher_with_games(home, ms_store_save_pipeline_json, body, body_length, status);
}

char* ms_epic_launcher_save_executable_json(const char* home, const char* body, size_t body_length, int* status) {
    return epic_launcher_with_games(home, ms_store_save_executable_json, body, body_length, status);
}

char* ms_epic_launcher_launch_game_json(const char* home, const char* body, size_t body_length, int* status) {
    epic_launcher_game* games = NULL;
    ms_store_game* store = NULL;
    const ms_store_game* game;
    char *requested = NULL, *pipeline = NULL, *executable = NULL;
    char failure[512] = "Could not launch the installed Epic Games Launcher game";
    char launch_log[PATH_MAX] = "";
    char uri[512];
    int code = 400;
    pid_t pid = 0;
    unsigned appid;
    char* out = NULL;
    size_t count;
    epic_launcher_scan_home = home;
    count = epic_launcher_scan(home, &games);
    store = epic_launcher_store_games(games, count);
    game = ms_store_request_game(&EPIC_LAUNCHER_PROVIDER, store, store ? count : 0, body, body_length, &requested);
    if (!game) {
        code = 404;
        snprintf(failure, sizeof(failure), "Installed Epic Games Launcher game was not found in its manifests");
        goto done;
    }
    appid = epic_launcher_appid(game->id);
    pipeline = ms_store_canonical_pipeline(requested)
                   ? strdup(ms_store_canonical_pipeline(requested))
                   : ms_store_pipeline_for_game(home, &EPIC_LAUNCHER_PROVIDER, appid);
    code = 500;
    if (!pipeline)
        goto done;
    {
        char* launcher = epic_launcher_executable(home);
        bool installed = launcher != NULL;
        free(launcher);
        if (!installed) {
            code = 409;
            snprintf(failure, sizeof(failure), "The Epic Games Launcher is not installed in its MetalSharp prefix");
            goto done;
        }
    }
    {
        char init_error[256] = {0};
        if (!epic_launcher_initialize_prefix(home, init_error, sizeof(init_error))) {
            snprintf(failure, sizeof(failure), "%s",
                     init_error[0] ? init_error : "Could not initialize the Epic Games Launcher prefix");
            goto done;
        }
    }
    if (ms_store_game_executable(home, &EPIC_LAUNCHER_PROVIDER, game, &executable) < 0) {
        code = 409;
        snprintf(failure, sizeof(failure), "The saved game executable is no longer valid; choose it again");
        goto done;
    }
    if (!executable) {
        code = 404;
        snprintf(failure, sizeof(failure), "No launchable Windows executable was found for %s", game->name);
        goto done;
    }
    if (!ms_epic_launcher_launch_uri(game->uid, game->id, uri, sizeof(uri))) {
        snprintf(failure, sizeof(failure), "Could not build the Epic launch link for %s", game->name);
        goto done;
    }
    if (!ms_steam_stage_route_for_executable(home, pipeline, game->path, executable)) {
        snprintf(failure, sizeof(failure), "Could not stage the %s graphics route for %s", pipeline, game->name);
        goto done;
    }
    /* The launcher starts the game: its route rides in launch.env. */
    if (!ms_steam_write_game_launch_env(home, appid, pipeline, game->path, executable)) {
        snprintf(failure, sizeof(failure), "Could not write the %s launch environment for %s", pipeline, game->name);
        goto done;
    }
    ms_steam_deploy_controller_input_shims(home, game->path);
    {
        char* tuning_prefix = epic_launcher_files_prefix(home);
        if (tuning_prefix)
            ms_game_tuning_prepare_launch(home, "epiclauncher", game->id, tuning_prefix, game->path, executable);
        free(tuning_prefix);
    }
    /* The game takes its sign-in from the launcher, so the launcher runs first. */
    if (epic_launcher_client_pid(home) <= 0) {
        if (!epic_launcher_start_client(home)) {
            snprintf(failure, sizeof(failure), "Could not start the Epic Games Launcher for %s", game->name);
            goto done;
        }
        (void)epic_launcher_wait_for_client(home, 30);
    }
    if (!epic_launcher_run(home, uri, pipeline, appid, NULL, &pid, launch_log, sizeof(launch_log))) {
        snprintf(failure, sizeof(failure), "Could not hand %s to the Epic Games Launcher", game->name);
        goto done;
    }
    /* The launch link's process ends once the launcher has it: the game is its executable from then on. */
    ms_process_register_game_executable(appid, pid, executable);
    ms_process_register_pending_game(appid, pid, 300);
    ms_process_set_launch_log(appid, home, launch_log, pipeline);
    {
        char response[96];
        snprintf(response, sizeof(response), "{\"ok\":true,\"pid\":%ld,\"appid\":%u}", (long)pid, appid);
        out = strdup(response);
        code = 200;
    }
done:
    if (status)
        *status = code;
    if (!out)
        out = ms_store_error_json(failure);
    free(games);
    free(store);
    free(requested);
    free(pipeline);
    free(executable);
    return out;
}

typedef struct {
    const ms_store_game* game;
    const char* executable;
} epic_launcher_game_process;

static bool epic_launcher_match_game(pid_t pid, pid_t group, const char* command, void* context) {
    const epic_launcher_game_process* target = context;
    (void)group;
    return ms_store_command_runs(command, target->executable) &&
           (ms_store_command_in_windows_dir(command, target->game->windows_path) ||
            ms_store_contains_ci(command, target->game->path) || ms_store_process_cwd_within(pid, target->game->path));
}

void ms_epic_launcher_register_running_games(const char* home) {
    epic_launcher_game* games = NULL;
    size_t count;
    char* launcher = epic_launcher_executable(home);
    if (!launcher)
        return;
    free(launcher);
    epic_launcher_scan_home = home;
    count = epic_launcher_scan(home, &games);
    for (size_t i = 0; i < count; i++) {
        char* executable = NULL;
        pid_t pid = 0;
        if (ms_store_game_executable(home, &EPIC_LAUNCHER_PROVIDER, &games[i].game, &executable) >= 0 && executable) {
            epic_launcher_game_process target = {&games[i].game, executable};
            (void)ms_store_wine_processes(home, epic_launcher_match_game, &target, 0, &pid, NULL);
            if (pid > 1)
                ms_process_register_game_executable(epic_launcher_appid(games[i].game.id), pid, executable);
        }
        free(executable);
    }
    free(games);
}
