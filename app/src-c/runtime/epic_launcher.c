/* Epic Games: the Epic Games Launcher (the Windows app) in its own prefix (prefix-epiclauncher), as Battle.net runs in
 * prefix-battlenet, and the games it installs. Its games start through the launcher
 * (com.epicgames.launcher://apps/...?action=launch), which hands them their Epic sign-in.
 *
 * One prefix for both runtimes, as Steam's: the x86_64 runtime brings a prefix the FEX build made up to its own Wine,
 * and the FEX build converts the prefix (keeping its x86_64 backup) when it is switched to. The Epic games folder
 * (library_locations.c, "MetalSharp Epic Games" on the drive the user picked) is the prefix's Y:, and the launcher's
 * default install folder.
 *
 * A game whose EAC switch is on (Game Settings > Runtime; the FEX build with MetalSharp Wine's Linux engine) starts
 * on the Linux engine, where Easy Anti-Cheat's Linux support runs: the launcher runs there for it, in the prefix's
 * Linux engine twin (prefix-epiclauncher-linuxhost), which shares the prefix's user folders and is given the game
 * and the launcher's list of games before each such start. */
#include "metalsharp_backend/epic_launcher.h"
#include "metalsharp_backend/game_tuning.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/launch_log.h"
#include "metalsharp_backend/library_locations.h"
#include "metalsharp_backend/process.h"
#include "metalsharp_backend/steam_actions.h"
#include "metalsharp_backend/store_launcher.h"
#include "metalsharp_backend/wine_runtime.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <pwd.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define EPIC_LAUNCHER_INSTALLER_URL                                                                                    \
    "https://launcher-public-service-prod06.ol.epicgames.com/launcher/api/installer/download/"                         \
    "EpicGamesLauncherInstaller.msi"
#define EPIC_LAUNCHER_CACHE_DIR "cache/epiclauncher"
#define EPIC_LAUNCHER_PREFIX    "prefix-epiclauncher"
#define EPIC_LAUNCHER_TWIN      EPIC_LAUNCHER_PREFIX "-linuxhost"
#define EPIC_LAUNCHER_MANIFESTS "drive_c/ProgramData/Epic/EpicGamesLauncher/Data/Manifests"
#define EPIC_LAUNCHER_PIPELINE  "dxmt"

/* -SkipBuildPatchPrereq: the launcher's first start installs Microsoft's runtimes, which stalls under Wine. On the
 * x86_64 runtime its Unreal UI renders with OpenGL (-opengl), as CrossOver runs it; MetalSharp Wine (and its Linux
 * engine) gets no switch. */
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

/* The prefix: the launcher and its games are found there on both runtimes. On the Linux engine, Wine is given it too
 * and the facade picks its twin itself. */
static char* epic_launcher_prefix(const char* home) {
    return ms_store_path_join(home, EPIC_LAUNCHER_PREFIX);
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
    char* prefix = epic_launcher_prefix(home);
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
    char manifest[PATH_MAX];          /* its Manifests\*.item */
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
        snprintf(out->manifest, sizeof(out->manifest), "%s", path);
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
    char* prefix = epic_launcher_prefix(home);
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

/* client.pid: the launcher MetalSharp started on Wine; linuxhost.pid: the Linux engine session it started for a game
 * whose EAC switch is on (the launcher, then that game, run there). */
#define EPIC_LAUNCHER_CLIENT_PID    "client.pid"
#define EPIC_LAUNCHER_LINUXHOST_PID "linuxhost.pid"

static pid_t epic_launcher_read_pid_file(const char* home, const char* name) {
    char* path = epic_launcher_cache_file(home, name);
    char* text = path ? ms_store_read_text(path, 64) : NULL;
    long value = text ? strtol(text, NULL, 10) : 0;
    free(path);
    free(text);
    return value > 1 && value <= INT_MAX ? (pid_t)value : 0;
}

static void epic_launcher_clear_pid_file(const char* home, const char* name) {
    char* path = epic_launcher_cache_file(home, name);
    if (path)
        (void)unlink(path);
    free(path);
}

/* The Linux engine session MetalSharp started, while it lasts (its Windows processes are not the host's Wine
 * processes, so the session's front end stands for them). */
static pid_t epic_launcher_linuxhost_session(const char* home) {
    pid_t session = epic_launcher_read_pid_file(home, EPIC_LAUNCHER_LINUXHOST_PID);
    return session > 1 && (kill(session, 0) == 0 || errno == EPERM) ? session : 0;
}

/* Ends a process group MetalSharp started: politely, then for good. */
static void epic_launcher_end_group(pid_t leader) {
    if (leader <= 1 || kill(leader, 0) != 0)
        return;
    (void)kill(-leader, SIGTERM);
    for (unsigned i = 0; i < 20 && kill(leader, 0) == 0; i++)
        usleep(100000);
    if (kill(leader, 0) == 0)
        (void)kill(-leader, SIGKILL);
}

/* The Linux engine session ends with its group: its wineserver and the twin's processes with it. */
static void epic_launcher_stop_linuxhost(const char* home) {
    epic_launcher_end_group(epic_launcher_linuxhost_session(home));
    epic_launcher_clear_pid_file(home, EPIC_LAUNCHER_LINUXHOST_PID);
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

/* The launcher on Wine: a Wine process of EpicGamesLauncher.exe in the prefix. */
static pid_t epic_launcher_wine_client_pid(const char* home) {
    char* prefix = epic_launcher_prefix(home);
    epic_launcher_client_match target = {prefix, epic_launcher_read_pid_file(home, EPIC_LAUNCHER_CLIENT_PID)};
    pid_t pid = 0;
    if (prefix && ms_store_is_dir(prefix))
        (void)ms_store_wine_processes(home, epic_launcher_match_client, &target, 0, &pid, NULL);
    free(prefix);
    return pid;
}

/* The running launcher: on Wine, else the Linux engine session started for an EAC game. */
static pid_t epic_launcher_client_pid(const char* home) {
    pid_t pid = epic_launcher_wine_client_pid(home);
    return pid > 0 ? pid : epic_launcher_linuxhost_session(home);
}

/* The launcher on Wine and what it started: the prefix's wineserver, and the group MetalSharp started it in. */
static bool epic_launcher_stop_wine(const char* home) {
    char* prefix = epic_launcher_prefix(home);
    bool ok = ms_store_stop_prefix(home, prefix);
    free(prefix);
    if (ok) {
        epic_launcher_end_group(epic_launcher_read_pid_file(home, EPIC_LAUNCHER_CLIENT_PID));
        epic_launcher_clear_pid_file(home, EPIC_LAUNCHER_CLIENT_PID);
    }
    return ok;
}

static bool epic_launcher_stop_prefix(const char* home) {
    epic_launcher_stop_linuxhost(home);
    return epic_launcher_stop_wine(home);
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

/* A game's start: its route and its Game Settings, the EAC switch among them (which sends the launcher, and the game
 * with it, to the Linux engine). */
typedef struct {
    const char* pipeline;
    const char* game_id;
} epic_launcher_game_env;

static void epic_launcher_apply_game_env(const char* home, const void* context) {
    const epic_launcher_game_env* env = context;
    ms_steam_apply_graphics_route(home, env->pipeline);
    ms_game_tuning_apply_child(home, EPIC_LAUNCHER_PROVIDER.source, env->game_id);
}

/* The launcher's settings file in the prefix (the user's profile is the Mac user's name there), malloc'd. */
static char* epic_launcher_settings_path(const char* home) {
    struct passwd* user = getpwuid(getuid());
    char path[PATH_MAX];
    if (!user || !user->pw_name || !user->pw_name[0] || strchr(user->pw_name, '/') ||
        snprintf(path, sizeof(path),
                 "%s/" EPIC_LAUNCHER_PREFIX "/drive_c/users/%s/AppData/Local/EpicGamesLauncher/Saved/Config/"
                 "WindowsEditor/GameUserSettings.ini",
                 home, user->pw_name) >= (int)sizeof(path))
        return NULL;
    return strdup(path);
}

/* With an Epic games folder saved (Y:), the launcher installs there unless it has a default install folder of its own
 * already: [Launcher] DefaultAppInstallLocation=Y:\ in its settings. The rest of the file, its sign-in among it, is
 * copied as it is. */
static void epic_launcher_default_install_folder(const char* home) {
    static const char key[] = "DefaultAppInstallLocation=";
    static const char section[] = "[Launcher]";
    ms_library_location location;
    bool available = false;
    char* path;
    char* text;
    char* temp = NULL;
    FILE* file = NULL;
    if (!ms_library_location_get(home, "epic", &location, &available) || !available ||
        !(path = epic_launcher_settings_path(home)))
        return;
    text = ms_store_read_text(path, 4 * 1024 * 1024);
    if (!text && ms_store_is_file(path))
        goto done; /* unreadable or too large: left as it is */
    if (text && ms_store_contains_ci(text, key))
        goto done;
    {
        char* dir = strdup(path);
        bool made = dir && strrchr(dir, '/') && (*strrchr(dir, '/') = '\0', ms_store_mkdir_p(dir));
        free(dir);
        if (!made)
            goto done;
    }
    if (!(temp = malloc(strlen(path) + sizeof(".metalsharp"))))
        goto done;
    snprintf(temp, strlen(path) + sizeof(".metalsharp"), "%s.metalsharp", path);
    {
        /* Owner-only, as the launcher's sign-in in it is. */
        int fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (fd < 0 || !(file = fdopen(fd, "wb"))) {
            if (fd >= 0)
                close(fd);
            goto done;
        }
    }
    {
        const char* body = text ? text : "";
        const char* at = strstr(body, section);
        bool ok;
        if (at && (at == body || at[-1] == '\n')) {
            /* Right after the section's line. */
            const char* end = strchr(at, '\n');
            size_t head = end ? (size_t)(end + 1 - body) : strlen(body);
            ok = fwrite(body, 1, head, file) == head && fprintf(file, "%s%sY:\\\r\n", end ? "" : "\r\n", key) > 0 &&
                 fputs(body + head, file) >= 0;
        } else {
            ok = fprintf(file, "%s\r\n%sY:\\\r\n", section, key) > 0 && fputs(body, file) >= 0;
        }
        if (fclose(file) != 0)
            ok = false;
        file = NULL;
        if (!ok || rename(temp, path) != 0)
            (void)unlink(temp);
    }
done:
    if (file)
        fclose(file);
    free(temp);
    free(text);
    free(path);
}

static bool epic_launcher_initialize_prefix(const char* home, char* error, size_t error_size) {
    char* prefix = epic_launcher_prefix(home);
    /* "epic": the Epic games folder's saved location (library_locations.c) maps the prefix's Y:. */
    bool ok = prefix && ms_store_initialize_prefix(home, prefix, "epic", "the Epic Games Launcher", error, error_size);
    free(prefix);
    if (ok)
        epic_launcher_default_install_folder(home);
    return ok;
}

static bool epic_launcher_wait_for_client(const char* home, unsigned seconds) {
    for (unsigned i = 0; i < seconds * 2; i++) {
        if (epic_launcher_wine_client_pid(home) > 0)
            return true;
        usleep(500000);
    }
    return false;
}

/* Runs EpicGamesLauncher.exe with extra (a launch URI, or nothing to open the launcher). The launcher is one
 * instance: run again with a URI, it hands the URI to the running one and exits. */
static bool epic_launcher_run(const char* home, const char* extra, ms_store_apply_env apply_env, const void* env,
                              const char* pipeline, unsigned appid, const char* program, pid_t* pid, char* log,
                              size_t log_size) {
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
        ok = ms_store_start_wine_logged(home, prefix, dir, argv, apply_env, env, appid, program, pipeline, pid, log,
                                        log_size);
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
    char text[32];
    /* A client left from the prefix's earlier session can stall, as Battle.net's did: it starts fresh. The Linux
     * engine's launcher (an EAC game's) goes too: the two share the user's folders, the launcher's sign-in there. */
    if (ms_wine_is_fex())
        (void)epic_launcher_stop_prefix(home);
    else
        epic_launcher_stop_linuxhost(home);
    epic_launcher_hide_eos_overlay(home);
    if (!epic_launcher_run(home, NULL, epic_launcher_apply_env, epic_launcher_lane(), epic_launcher_lane(),
                           ms_launch_log_program_id("Epic Games Launcher"), "Epic Games Launcher", &pid, log,
                           sizeof(log)))
        return false;
    snprintf(text, sizeof(text), "%ld", (long)pid);
    (void)epic_launcher_write_cache(home, EPIC_LAUNCHER_CLIENT_PID, text);
    return true;
}

/* --- The Linux engine (a game's EAC switch) ------------------------------------------------------ */

/* Runs a tool (cp, rm) to its end; true when it exits 0. */
static bool epic_launcher_run_tool(char* const argv[]) {
    int status = 0;
    pid_t pid = fork(), waited;
    if (pid == 0) {
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) {
            (void)dup2(null, STDOUT_FILENO);
            (void)dup2(null, STDERR_FILENO);
        }
        execv(argv[0], argv);
        _exit(127);
    }
    if (pid < 0)
        return false;
    do
        waited = waitpid(pid, &status, 0);
    while (waited < 0 && errno == EINTR);
    return waited == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

/* source cloned to target (APFS clones, a copy elsewhere); target's parent is made. */
static bool epic_launcher_clone(const char* source, const char* target) {
    char* parent = strdup(target);
    bool ok = parent && strrchr(parent, '/') && (*strrchr(parent, '/') = '\0', ms_store_mkdir_p(parent));
    if (ok) {
        char* clone[] = {"/bin/cp", "-cR", (char*)source, parent, NULL};
        char* copy[] = {"/bin/cp", "-R", (char*)source, parent, NULL};
        ok = epic_launcher_run_tool(clone) || epic_launcher_run_tool(copy);
    }
    free(parent);
    return ok;
}

/* A folder of the twin's drive_c, removed; nothing outside it. */
static bool epic_launcher_remove_twin_folder(const char* twin, const char* path) {
    char* drive_c = ms_store_path_join(twin, "drive_c/");
    bool inside = drive_c && !strncmp(path, drive_c, strlen(drive_c)) && path[strlen(drive_c)] && !strstr(path, "/..");
    free(drive_c);
    if (!inside)
        return false;
    char* argv[] = {"/bin/rm", "-rf", (char*)path, NULL};
    return epic_launcher_run_tool(argv) && !ms_store_is_dir(path);
}

/* The twin's drive letter is the prefix's: Y:, the Epic games folder (or the drive mapped there). */
static void epic_launcher_mirror_drive(const char* prefix, const char* twin) {
    char *source = ms_store_path_join(prefix, "dosdevices/y:"), *dosdevices = ms_store_path_join(twin, "dosdevices");
    char *target = dosdevices ? ms_store_path_join(dosdevices, "y:") : NULL, link[PATH_MAX], current[PATH_MAX];
    ssize_t length = source ? readlink(source, link, sizeof(link) - 1) : -1;
    if (length > 0 && target && ms_store_mkdir_p(dosdevices)) {
        ssize_t have = readlink(target, current, sizeof(current) - 1);
        link[length] = '\0';
        if (have >= 0)
            current[have] = '\0';
        if (have < 0 || strcmp(current, link)) {
            (void)unlink(target);
            (void)symlink(link, target);
        }
    }
    free(source);
    free(dosdevices);
    free(target);
}

/* The twin, before an EAC game starts there. The engine gives a new twin what the prefix has installed, but a
 * folder only when the twin lacks it: the game, installed or updated in the prefix since, and the launcher's list of
 * games (its manifests and LauncherInstalled.dat) are brought over here. A game in the Epic games folder (Y:) is the
 * same folder in both. */
static bool epic_launcher_sync_twin(const char* home, const epic_launcher_game* game) {
    static const char* const lists[] = {EPIC_LAUNCHER_MANIFESTS,
                                        "drive_c/ProgramData/Epic/UnrealEngineLauncher/LauncherInstalled.dat"};
    char* prefix = epic_launcher_prefix(home);
    char* twin = ms_store_path_join(home, EPIC_LAUNCHER_TWIN);
    char* reg = twin ? ms_store_path_join(twin, "system.reg") : NULL;
    char* drive_c = prefix ? ms_store_path_join(prefix, "drive_c/") : NULL;
    bool ok = prefix && twin && reg && drive_c;
    if (ok)
        epic_launcher_mirror_drive(prefix, twin);
    /* A twin the engine has not made yet gets everything when it is made. */
    if (!ok || !ms_store_is_file(reg))
        goto done;
    if (!strncmp(game->game.path, drive_c, strlen(drive_c))) {
        const char* relative = game->game.path + strlen(prefix);
        char* copy = ms_store_path_join(twin, relative + 1);
        char* name = strrchr(game->manifest, '/');
        char* twin_manifests = ms_store_path_join(twin, EPIC_LAUNCHER_MANIFESTS);
        char* twin_manifest = twin_manifests && name ? ms_store_path_join(twin_manifests, name + 1) : NULL;
        char* had = twin_manifest ? ms_store_read_text(twin_manifest, 4 * 1024 * 1024) : NULL;
        char* has = ms_store_read_text(game->manifest, 4 * 1024 * 1024);
        /* Updated in the prefix since the twin's copy: its manifest says so. */
        bool stale = !had || !has || strcmp(had, has);
        ok = copy != NULL;
        if (ok && ms_store_is_dir(copy) && stale)
            ok = epic_launcher_remove_twin_folder(twin, copy);
        if (ok && !ms_store_is_dir(copy))
            ok = epic_launcher_clone(game->game.path, copy);
        free(copy);
        free(twin_manifests);
        free(twin_manifest);
        free(had);
        free(has);
    }
    for (size_t i = 0; ok && i < sizeof(lists) / sizeof(lists[0]); i++) {
        char* source = ms_store_path_join(prefix, lists[i]);
        char* target = ms_store_path_join(twin, lists[i]);
        ok = source && target;
        if (ok && (ms_store_is_dir(target) || ms_store_is_file(target)))
            ok = epic_launcher_remove_twin_folder(twin, target);
        if (ok && (ms_store_is_dir(source) || ms_store_is_file(source)))
            ok = epic_launcher_clone(source, target);
        free(source);
        free(target);
    }
done:
    free(prefix);
    free(twin);
    free(reg);
    free(drive_c);
    return ok;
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
    char* prefix = epic_launcher_prefix(home);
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
    if (epic_launcher_wine_client_pid(home) <= 0) {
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
    epic_launcher_game_env env = {NULL, NULL};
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
    env.game_id = game->id;
    pipeline = ms_store_canonical_pipeline(requested)
                   ? strdup(ms_store_canonical_pipeline(requested))
                   : ms_store_pipeline_for_game(home, &EPIC_LAUNCHER_PROVIDER, appid);
    code = 500;
    if (!pipeline)
        goto done;
    env.pipeline = pipeline;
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
        char* tuning_prefix = epic_launcher_prefix(home);
        if (tuning_prefix)
            ms_game_tuning_prepare_launch(home, "epiclauncher", game->id, tuning_prefix, game->path, executable);
        free(tuning_prefix);
    }
    if (ms_game_tuning_eac(home, EPIC_LAUNCHER_PROVIDER.source, game->id)) {
        /* The EAC switch: the launcher starts the game on the Linux engine, in the prefix's twin. The launcher on
         * Wine stops first (the two share the user's folders, the launcher's sign-in there); a Linux engine session
         * already running takes the link itself. */
        bool running = epic_launcher_linuxhost_session(home) > 0;
        const epic_launcher_game* found = NULL;
        for (size_t i = 0; i < count && !found; i++)
            if (!strcmp(games[i].game.id, game->id))
                found = &games[i];
        if (!found || !epic_launcher_stop_wine(home) || !epic_launcher_sync_twin(home, found)) {
            snprintf(failure, sizeof(failure), "Could not prepare the Linux engine's prefix for %s", game->name);
            goto done;
        }
        if (!epic_launcher_run(home, uri, epic_launcher_apply_game_env, &env, pipeline, appid, NULL, &pid, launch_log,
                               sizeof(launch_log))) {
            snprintf(failure, sizeof(failure), "Could not start %s on the Linux engine", game->name);
            goto done;
        }
        if (!running) {
            char text[32];
            snprintf(text, sizeof(text), "%ld", (long)pid);
            (void)epic_launcher_write_cache(home, EPIC_LAUNCHER_LINUXHOST_PID, text);
        }
    } else {
        /* The game takes its sign-in from the launcher, so the launcher runs first. */
        if (epic_launcher_wine_client_pid(home) <= 0) {
            if (!epic_launcher_start_client(home)) {
                snprintf(failure, sizeof(failure), "Could not start the Epic Games Launcher for %s", game->name);
                goto done;
            }
            (void)epic_launcher_wait_for_client(home, 30);
        }
        if (!epic_launcher_run(home, uri, epic_launcher_apply_game_env, &env, pipeline, appid, NULL, &pid, launch_log,
                               sizeof(launch_log))) {
            snprintf(failure, sizeof(failure), "Could not hand %s to the Epic Games Launcher", game->name);
            goto done;
        }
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
