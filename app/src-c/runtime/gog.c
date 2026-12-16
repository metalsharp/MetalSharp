#include "metalsharp_backend/gog.h"
#include "metalsharp_backend/curl_config.h"
#include "metalsharp_backend/game_executable.h"
#include "metalsharp_backend/game_tuning.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/json_writer.h"
#include "metalsharp_backend/launch_log.h"
#include "metalsharp_backend/library_locations.h"
#include "metalsharp_backend/logs.h"
#include "metalsharp_backend/setup.h"
#include "metalsharp_backend/steam_actions.h"
#include "metalsharp_backend/store_launcher.h"
#include "metalsharp_backend/wine_runtime.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    char product_id[181];
    pid_t pid;
} gog_pid_entry;
static gog_pid_entry gog_pids[32];
static size_t gog_pid_count;
static pthread_mutex_t gog_pids_mutex = PTHREAD_MUTEX_INITIALIZER;
static bool remove_tree(const char* path);

static void gog_track_pid(const char* product_id, pid_t pid) {
    pthread_mutex_lock(&gog_pids_mutex);
    for (size_t i = 0; i < gog_pid_count; i++)
        if (!strcmp(gog_pids[i].product_id, product_id)) {
            gog_pids[i].pid = pid;
            pthread_mutex_unlock(&gog_pids_mutex);
            return;
        }
    if (gog_pid_count < sizeof(gog_pids) / sizeof(gog_pids[0])) {
        snprintf(gog_pids[gog_pid_count].product_id, sizeof(gog_pids[gog_pid_count].product_id), "%s", product_id);
        gog_pids[gog_pid_count++].pid = pid;
    }
    pthread_mutex_unlock(&gog_pids_mutex);
}

static pid_t gog_tracked_pid(const char* product_id) {
    pid_t pid = 0;
    pthread_mutex_lock(&gog_pids_mutex);
    for (size_t i = 0; i < gog_pid_count; i++)
        if (!strcmp(gog_pids[i].product_id, product_id)) {
            pid = gog_pids[i].pid;
            break;
        }
    pthread_mutex_unlock(&gog_pids_mutex);
    return pid;
}

static void gog_clear_tracked_pid(const char* product_id) {
    pthread_mutex_lock(&gog_pids_mutex);
    for (size_t i = 0; i < gog_pid_count; i++)
        if (!strcmp(gog_pids[i].product_id, product_id)) {
            gog_pids[i].pid = 0;
            break;
        }
    pthread_mutex_unlock(&gog_pids_mutex);
}

static void gog_clear_pid(pid_t pid) {
    pthread_mutex_lock(&gog_pids_mutex);
    for (size_t i = 0; i < gog_pid_count; i++)
        if (gog_pids[i].pid == pid) {
            gog_pids[i].pid = 0;
            break;
        }
    pthread_mutex_unlock(&gog_pids_mutex);
}

typedef struct {
    pid_t pid;
    char* log_path;
} gog_reap_job;

static void* gog_reap_worker(void* raw) {
    gog_reap_job* job = raw;
    int wait_status;
    pid_t waited = waitpid(job->pid, &wait_status, 0);
    gog_clear_pid(job->pid);
    FILE* log = fopen(job->log_path, "a");
    if (log) {
        if (waited == job->pid && WIFEXITED(wait_status))
            fprintf(log, "gogdl exited with Some(%d)\\n", WEXITSTATUS(wait_status));
        else if (waited == job->pid && WIFSIGNALED(wait_status))
            fprintf(log, "gogdl exited with None\\n");
        fclose(log);
    }
    free(job->log_path);
    free(job);
    return NULL;
}

static void gog_watch_child(pid_t pid, const char* log_path) {
    gog_reap_job* job = malloc(sizeof(*job));
    pthread_t thread;
    if (!job)
        return;
    job->pid = pid;
    job->log_path = strdup(log_path ? log_path : "");
    if (!job->log_path || pthread_create(&thread, NULL, gog_reap_worker, job) != 0) {
        free(job->log_path);
        free(job);
        return;
    }
    pthread_detach(thread);
}

static char* err(const char* s) {
    ms_json_writer w;
    char* o;
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, false);
    ms_json_writer_key(&w, "error");
    ms_json_writer_string(&w, s);
    ms_json_writer_object_end(&w);
    o = ms_json_writer_take(&w);
    return o;
}
static char* join(const char* a, const char* b) {
    size_t x = strlen(a), y = strlen(b);
    int slash = x && a[x - 1] != '/' ? 1 : 0;
    char* p = malloc(x + y + slash + 1);
    if (p)
        snprintf(p, x + y + slash + 1, "%s%s%s", a, slash ? "/" : "", b);
    return p;
}
static bool mkdir_p(const char* path) {
    char* p = strdup(path);
    size_t i;
    if (!p)
        return false;
    for (i = 1; p[i]; i++)
        if (p[i] == '/') {
            p[i] = 0;
            mkdir(p, 0755);
            p[i] = '/';
        }
    if (mkdir(p, 0755) != 0 && errno != EEXIST) {
        free(p);
        return false;
    }
    free(p);
    return true;
}
static char* read_text(const char* p) {
    FILE* f = fopen(p, "rb");
    long n;
    char* s;
    size_t got;
    if (!f || fseek(f, 0, SEEK_END) != 0) {
        if (f)
            fclose(f);
        return NULL;
    }
    n = ftell(f);
    if (n < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    s = malloc((size_t)n + 1);
    if (!s) {
        fclose(f);
        return NULL;
    }
    got = fread(s, 1, (size_t)n, f);
    fclose(f);
    s[got] = 0;
    return s;
}
static char* library_path(const char* home) {
    char *d = join(home, "gog"), *p = d ? join(d, "library.json") : NULL;
    free(d);
    return p;
}
static char* auth_path(const char* home) {
    char *d = join(home, "gog_store"), *p = d ? join(d, "auth.json") : NULL;
    free(d);
    return p;
}
static ms_json* load_games(const char* home) {
    char *p = library_path(home), *raw = p ? read_text(p) : NULL;
    char e[64];
    ms_json* j;
    const ms_json* games;
    char* copy;
    if (!raw) {
        free(p);
        return ms_json_parse("[]", 2, e, sizeof(e));
    }
    j = ms_json_parse(raw, strlen(raw), e, sizeof(e));
    free(raw);
    free(p);
    if (!j)
        return ms_json_parse("[]", 2, e, sizeof(e));
    if (ms_json_type_of(j) == MS_JSON_ARRAY)
        return j;
    games = ms_json_type_of(j) == MS_JSON_OBJECT ? (ms_json*)ms_json_object_get(j, "games") : NULL;
    copy = games ? ms_json_stringify(games) : NULL;
    ms_json_free(j);
    if (!copy)
        return ms_json_parse("[]", 2, e, sizeof(e));
    j = ms_json_parse(copy, strlen(copy), e, sizeof(e));
    free(copy);
    return j && ms_json_type_of(j) == MS_JSON_ARRAY ? j : (ms_json_free(j), ms_json_parse("[]", 2, e, sizeof(e)));
}

static bool load_last_sync(const char* home, unsigned long long* value) {
    char *p = library_path(home), *raw = p ? read_text(p) : NULL;
    char e[64];
    double number;
    ms_json* j;
    const ms_json* stamp;
    free(p);
    if (value)
        *value = 0;
    if (!raw)
        return false;
    j = ms_json_parse(raw, strlen(raw), e, sizeof(e));
    free(raw);
    stamp = j && ms_json_type_of(j) == MS_JSON_OBJECT ? ms_json_object_get(j, "lastSyncAt") : NULL;
    if (!stamp || !ms_json_as_number(stamp, &number) || number < 0) {
        ms_json_free(j);
        return false;
    }
    if (value)
        *value = (unsigned long long)number;
    ms_json_free(j);
    return true;
}

static bool save_games_at(const char* home, const ms_json* a, unsigned long long last_sync_at) {
    char *d = join(home, "gog"), *p, *games_raw, *raw;
    FILE* f;
    ms_json_writer writer;
    if (!d || !mkdir_p(d)) {
        free(d);
        return false;
    }
    p = join(d, "library.json");
    games_raw = ms_json_stringify(a);
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "games");
    ms_json_writer_raw(&writer, games_raw ? games_raw : "[]");
    ms_json_writer_key(&writer, "lastSyncAt");
    if (last_sync_at)
        ms_json_writer_u64(&writer, last_sync_at);
    else
        ms_json_writer_null(&writer);
    ms_json_writer_object_end(&writer);
    raw = ms_json_writer_take(&writer);
    f = p ? fopen(p, "wb") : NULL;
    if (!f || !raw || fputs(raw, f) < 0) {
        if (f)
            fclose(f);
        free(d);
        free(p);
        free(games_raw);
        free(raw);
        return false;
    }
    fclose(f);
    free(d);
    free(p);
    free(games_raw);
    free(raw);
    return true;
}

static bool save_games(const char* home, const ms_json* a) {
    unsigned long long last_sync_at = 0;
    (void)load_last_sync(home, &last_sync_at);
    return save_games_at(home, a, last_sync_at);
}
static bool valid_product_id(const char* value) {
    size_t length = value ? strlen(value) : 0;
    if (length == 0 || length > 180)
        return false;
    for (size_t i = 0; i < length; i++)
        if (!(isalnum((unsigned char)value[i]) || value[i] == '_' || value[i] == '-' || value[i] == '.'))
            return false;
    return true;
}

static char* field(const ms_json* j, const char* key, const char* fallback) {
    char* s = NULL;
    if (j)
        ms_json_as_string(ms_json_object_get(j, key), &s);
    if (!s)
        s = strdup(fallback ? fallback : "");
    return s;
}
static bool authenticated(const char* home) {
    char* p = auth_path(home);
    struct stat st;
    bool yes = p && stat(p, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
    free(p);
    return yes;
}

static char* gog_access_token(const char* home) {
    char *path = auth_path(home), *raw = path ? read_text(path) : NULL, *token = NULL;
    char error[128];
    ms_json* value;
    free(path);
    if (!raw)
        return NULL;
    value = ms_json_parse(raw, strlen(raw), error, sizeof(error));
    free(raw);
    if (value) {
        ms_json_as_string(ms_json_object_get(value, "access_token"), &token);
        /* gogdl persists auth.json keyed by its client id, while `gogdl
         * auth` prints the inner credential object. Accept both forms so a
         * successful OAuth flow remains usable after the app restarts. */
        if (!token && ms_json_type_of(value) == MS_JSON_OBJECT) {
            for (size_t i = 0; i < ms_json_object_length(value) && !token; i++) {
                const ms_json* credential = ms_json_object_value_at(value, i);
                if (credential && ms_json_type_of(credential) == MS_JSON_OBJECT)
                    ms_json_as_string(ms_json_object_get(credential, "access_token"), &token);
            }
        }
    }
    ms_json_free(value);
    return token;
}

static char* fetch_gog_url(const char* home, const char* url, bool with_token, char* error, size_t error_size) {
    char *token = with_token ? gog_access_token(home) : NULL, header[1024],
         output_path[] = "/tmp/metalsharp-gog-sync-XXXXXX", *body = NULL;
    int fd;
    pid_t pid, waited;
    int status;
    if (with_token && (!token || !*token)) {
        free(token);
        snprintf(error, error_size, "GOG credentials missing access token");
        return NULL;
    }
    header[0] = 0;
    if (with_token && snprintf(header, sizeof(header), "Authorization: Bearer %s", token) >= (int)sizeof(header)) {
        free(token);
        snprintf(error, error_size, "GOG access token is too long");
        return NULL;
    }
    /* the token goes to curl on its standard input, not its command line (issue 857) */
    int config_fd = -1;
    if (with_token) {
        ms_curl_config config;
        ms_curl_config_init(&config);
        (void)ms_curl_config_add(&config, "header", header);
        config_fd = ms_curl_config_take_fd(&config);
        ms_curl_secret_wipe(header, sizeof(header));
        ms_curl_secret_wipe(token, strlen(token));
    }
    free(token);
    if (with_token && config_fd < 0) {
        snprintf(error, error_size, "failed to pass the GOG access token to curl");
        return NULL;
    }
    fd = mkstemp(output_path);
    if (fd < 0) {
        if (config_fd >= 0)
            close(config_fd);
        snprintf(error, error_size, "failed to create GOG sync output");
        return NULL;
    }
    pid = fork();
    if (pid == 0) {
        dup2(fd, STDOUT_FILENO);
        close(fd);
        if (with_token) {
            dup2(config_fd, STDIN_FILENO);
            execlp("curl", "curl", "--fail", "--location", "--silent", "--show-error", "--config", "-", url,
                   (char*)NULL);
        } else {
            execlp("curl", "curl", "--fail", "--location", "--silent", "--show-error", url, (char*)NULL);
        }
        _exit(127);
    }
    close(fd);
    if (config_fd >= 0)
        close(config_fd);
    do
        waited = waitpid(pid, &status, 0);
    while (waited < 0 && errno == EINTR);
    if (waited != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        unlink(output_path);
        snprintf(error, error_size, "GOG library request failed");
        return NULL;
    }
    body = read_text(output_path);
    unlink(output_path);
    if (!body)
        snprintf(error, error_size, "GOG library response was empty");
    return body;
}

static char* fetch_gog_owned(const char* home, char* error, size_t error_size) {
    return fetch_gog_url(home, "https://embed.gog.com/user/data/games", true, error, error_size);
}

/* tools/gogdl is MetalSharp's wrapper for tools/gogdl-venv/bin/gogdl. A failed install (pip refused
 * the Python) can leave the wrapper without its gogdl: that is not gogdl. */
static bool gogdl_wrapper_broken(const char* home, const char* wrapper) {
    char text[1024], target[PATH_MAX];
    size_t n;
    FILE* file = fopen(wrapper, "rb");
    if (!file)
        return false;
    n = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[n] = '\0';
    snprintf(target, sizeof(target), "%s/tools/gogdl-venv/bin/gogdl", home);
    return strstr(text, target) && access(target, X_OK) != 0;
}

static char* gogdl_path(const char* home) {
    const char* explicit_path = getenv("METALSHARP_GOGDL_BIN");
    const char* path_env = getenv("PATH");
    char* path_copy;
    if (explicit_path && *explicit_path && access(explicit_path, X_OK) == 0)
        return strdup(explicit_path);
    char* candidates[] = {join(home, "tools/gogdl"), join(home, "runtime/gogdl")};
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        bool found =
            candidates[i] && access(candidates[i], X_OK) == 0 && !(i == 0 && gogdl_wrapper_broken(home, candidates[i]));
        if (found) {
            for (size_t j = i + 1; j < sizeof(candidates) / sizeof(candidates[0]); j++)
                free(candidates[j]);
            return candidates[i];
        }
        free(candidates[i]);
    }
    if (!path_env)
        return NULL;
    path_copy = strdup(path_env);
    if (!path_copy)
        return NULL;
    for (char* dir = strtok(path_copy, ":"); dir; dir = strtok(NULL, ":")) {
        char* candidate = join(dir, "gogdl");
        if (candidate && access(candidate, X_OK) == 0) {
            free(path_copy);
            return candidate;
        }
        free(candidate);
    }
    free(path_copy);
    return NULL;
}

static bool gogdl_available(const char* home) {
    char* path = gogdl_path(home);
    bool found = path != NULL;
    free(path);
    return found;
}
static void deploy_gog_oauth_helper(const char* home) {
    char* dir = join(home, "tools/gog-oauth-helper");
    char* marker;
    FILE* file;
    if (!dir || !mkdir_p(dir)) {
        free(dir);
        return;
    }
    marker = join(dir, ".inline-helper");
    file = marker ? fopen(marker, "ab") : NULL;
    if (file)
        fclose(file);
    free(marker);
    free(dir);
}

static bool run_bootstrap_argv(const char* const argv[], const char* context, char* error, size_t error_size) {
    pid_t pid = fork();
    int wait_status = 0;
    pid_t waited;
    if (pid < 0) {
        snprintf(error, error_size, "%s failed to start: %s", context, strerror(errno));
        return false;
    }
    if (pid == 0) {
        execv(argv[0], (char* const*)argv);
        _exit(127);
    }
    do
        waited = waitpid(pid, &wait_status, 0);
    while (waited < 0 && errno == EINTR);
    if (waited == pid && WIFEXITED(wait_status) && WEXITSTATUS(wait_status) == 0)
        return true;
    snprintf(error, error_size, "%s failed", context);
    return false;
}

static const char* bootstrap_tool(const char* name, char* path, size_t path_size) {
    const char* fixed[] = {"/usr/bin", "/opt/homebrew/bin", "/usr/local/bin"};
    for (size_t i = 0; i < sizeof(fixed) / sizeof(fixed[0]); i++) {
        snprintf(path, path_size, "%s/%s", fixed[i], name);
        if (access(path, X_OK) == 0)
            return path;
    }
    const char* env_path = getenv("PATH");
    char* copy = env_path ? strdup(env_path) : NULL;
    char* save = NULL;
    for (char* dir = copy ? strtok_r(copy, ":", &save) : NULL; dir; dir = strtok_r(NULL, ":", &save)) {
        snprintf(path, path_size, "%s/%s", dir, name);
        if (access(path, X_OK) == 0) {
            free(copy);
            return path;
        }
    }
    free(copy);
    return NULL;
}

/* Whether python runs and is 3.10 or newer (heroic-gogdl's requires-python). */
static bool python_new_enough(const char* python) {
    char ignored[128];
    const char* argv[] = {python, "-c", "import sys; sys.exit(0 if sys.version_info >= (3, 10) else 1)", NULL};
    return access(python, X_OK) == 0 && run_bootstrap_argv(argv, "python", ignored, sizeof(ignored));
}

/* A python3 for gogdl: Homebrew's and /usr/local's first, then PATH; macOS's /usr/bin/python3 is 3.9. */
static bool find_gogdl_python(char* path, size_t path_size) {
    static const char* const names[] = {"python3",    "python3.15", "python3.14", "python3.13",
                                        "python3.12", "python3.11", "python3.10"};
    const char* env_path = getenv("PATH");
    size_t dirs_size = 64 + (env_path ? strlen(env_path) : 0);
    char* dirs = malloc(dirs_size);
    char* save = NULL;
    bool found = false;
    if (!dirs)
        return false;
    snprintf(dirs, dirs_size, "/opt/homebrew/bin:/usr/local/bin:%s:/usr/bin", env_path ? env_path : "");
    for (char* dir = strtok_r(dirs, ":", &save); dir && !found; dir = strtok_r(NULL, ":", &save)) {
        if (!*dir)
            continue;
        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]) && !found; i++) {
            snprintf(path, path_size, "%s/%s", dir, names[i]);
            found = python_new_enough(path);
        }
    }
    free(dirs);
    return found;
}

static bool write_gogdl_wrapper(const char* home, char* error, size_t error_size) {
    char* wrapper = join(home, "tools/gogdl");
    char* target = join(home, "tools/gogdl-venv/bin/gogdl");
    char* tools = join(home, "tools");
    FILE* file;
    bool tools_ok = tools && mkdir_p(tools);
    free(tools);
    if (!wrapper || !target || !tools_ok) {
        snprintf(error, error_size, "failed to prepare GOG support wrapper");
        free(wrapper);
        free(target);
        return false;
    }
    file = fopen(wrapper, "wb");
    if (!file) {
        snprintf(error, error_size, "failed to write GOG support wrapper");
        free(wrapper);
        free(target);
        return false;
    }
    fprintf(file, "#!/bin/sh\nexec '%s' \"$@\"\n", target);
    fclose(file);
    chmod(wrapper, 0755);
    free(wrapper);
    free(target);
    return true;
}

static bool ensure_gogdl_available(const char* home, char* error, size_t error_size) {
    char venv[PATH_MAX], venv_python[PATH_MAX], venv_gogdl[PATH_MAX], source[PATH_MAX], git_dir[PATH_MAX];
    if (gogdl_available(home)) {
        deploy_gog_oauth_helper(home);
        return true;
    }
    snprintf(venv, sizeof(venv), "%s/tools/gogdl-venv", home);
    snprintf(venv_python, sizeof(venv_python), "%s/bin/python", venv);
    snprintf(venv_gogdl, sizeof(venv_gogdl), "%s/bin/gogdl", venv);
    if (access(venv_gogdl, X_OK) == 0) {
        if (!write_gogdl_wrapper(home, error, error_size) || !gogdl_available(home))
            return false;
        deploy_gog_oauth_helper(home);
        return true;
    }
    char python[PATH_MAX], git[PATH_MAX];
    if (!find_gogdl_python(python, sizeof(python))) {
        snprintf(error, error_size,
                 "GOG support needs Python 3.10 or newer (the one built into macOS is 3.9). Install it with "
                 "Homebrew (brew install python), then try again");
        return false;
    }
    if (!bootstrap_tool("git", git, sizeof(git))) {
        snprintf(error, error_size, "git is required to prepare GOG support");
        return false;
    }
    char* tools = join(home, "tools");
    bool tools_ok = tools && mkdir_p(tools);
    free(tools);
    if (!tools_ok) {
        snprintf(error, error_size, "failed to create GOG tools dir");
        return false;
    }
    /* An environment left by an earlier try with an older Python can't take gogdl: start it again. */
    if (access(venv_python, X_OK) == 0 && !python_new_enough(venv_python) && !remove_tree(venv)) {
        snprintf(error, error_size, "failed to reset the GOG support environment");
        return false;
    }
    if (access(venv_python, X_OK) != 0) {
        const char* argv[] = {python, "-m", "venv", venv, NULL};
        if (!run_bootstrap_argv(argv, "GOG support environment setup", error, error_size))
            return false;
    }
    snprintf(source, sizeof(source), "%s/tools/heroic-gogdl", home);
    snprintf(git_dir, sizeof(git_dir), "%s/.git", source);
    if (access(git_dir, F_OK) != 0) {
        if (access(source, F_OK) == 0 && !remove_tree(source)) {
            snprintf(error, error_size, "failed to reset GOG support source");
            return false;
        }
        const char* argv[] = {git,
                              "clone",
                              "--depth",
                              "1",
                              "--recurse-submodules",
                              "https://github.com/Heroic-Games-Launcher/heroic-gogdl.git",
                              source,
                              NULL};
        if (!run_bootstrap_argv(argv, "GOG support source setup", error, error_size))
            return false;
    } else {
        const char* argv[] = {git, "-C", source, "submodule", "update", "--init", "--recursive", NULL};
        if (!run_bootstrap_argv(argv, "GOG support source refresh", error, error_size))
            return false;
    }
    const char* pip_argv[] = {venv_python, "-m", "pip", "install", "--upgrade", source, NULL};
    if (!run_bootstrap_argv(pip_argv, "GOG support install", error, error_size))
        return false;
    if (!write_gogdl_wrapper(home, error, error_size))
        return false;
    char* wrapper = join(home, "tools/gogdl");
    const char* verify_argv[] = {wrapper, "--version", NULL};
    bool verified = wrapper && run_bootstrap_argv(verify_argv, "GOG support verification", error, error_size);
    free(wrapper);
    if (!verified)
        return false;
    deploy_gog_oauth_helper(home);
    return true;
}

static bool spawn_gogdl_download(const char* home, const char* product_id, const char* platform,
                                 const char* install_root, const char* language, pid_t* pid_out, char** log_out) {
    char* binary = gogdl_path(home);
    char* log_dir = join(home, "logs/gog");
    char log_path[2048];
    pid_t pid;
    if (!binary || !log_dir || !mkdir_p(log_dir)) {
        free(binary);
        free(log_dir);
        return false;
    }
    snprintf(log_path, sizeof(log_path), "%s/install-%s-%llu.log", log_dir, product_id, (unsigned long long)time(NULL));
    pid = fork();
    if (pid < 0) {
        free(binary);
        free(log_dir);
        return false;
    }
    if (pid == 0) {
        int log_fd = open(log_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (log_fd >= 0) {
            dup2(log_fd, STDOUT_FILENO);
            dup2(log_fd, STDERR_FILENO);
            close(log_fd);
        }
        char* support = join(home, "gogdl/gog-support");
        char* config = join(home, "gogdl");
        char* auth = auth_path(home);
        if (support)
            mkdir_p(support);
        if (config)
            setenv("GOGDL_CONFIG_PATH", config, 1);
        if (support)
            setenv("GOGDL_SUPPORT_PATH", support, 1);
        char* args[20];
        int n = 0;
        args[n++] = binary;
        args[n++] = "--auth-config-path";
        args[n++] = auth ? auth : (char*)"";
        args[n++] = "download";
        args[n++] = (char*)product_id;
        args[n++] = "--platform";
        args[n++] = (char*)platform;
        args[n++] = "--path";
        args[n++] = (char*)install_root;
        args[n++] = "--support";
        args[n++] = support ? support : (char*)"";
        args[n++] = "--with-dlcs";
        if (language && *language) {
            args[n++] = "--lang";
            args[n++] = (char*)language;
        }
        args[n] = NULL;
        execv(binary, args);
        _exit(127);
    }
    *pid_out = pid;
    *log_out = strdup(log_path);
    if (*log_out)
        gog_watch_child(pid, *log_out);
    free(binary);
    free(log_dir);
    return *log_out != NULL;
}

static bool spawn_gogdl_launch(const char* home, const char* product_id, const char* platform, const char* folder,
                               const char* engine, const char* override_exe, pid_t* pid_out, char** log_out) {
    char *binary = gogdl_path(home), *log_dir = join(home, "logs/gog"), *wine = ms_steam_wine_launch_wrapper_path(home);
    if (!wine)
        wine = join(home, "runtime/wine/bin/metalsharp-wine");
    char* prefix = join(home, "bottles/gog-prefix/prefix");
    char log_path[2048];
    pid_t pid;
    if (!binary || !log_dir || !wine || !prefix || !mkdir_p(log_dir)) {
        free(binary);
        free(log_dir);
        free(wine);
        free(prefix);
        return false;
    }
    snprintf(log_path, sizeof(log_path), "%s/launch-%s-%llu.log", log_dir, product_id, (unsigned long long)time(NULL));
    if (!ms_setup_wine_wrapper_ensure(home))
        fprintf(stderr, "warning: could not update MetalSharp Wine wrapper before GOG launch\n");
    /* The launch's own log (#834): the Mac, versions, Wine settings, the summary and how it ended; gogdl's and Wine's
     * output stay in log_path, which it names. */
    char launch_log[PATH_MAX] = "", launch_stamp[64] = "", launch_key[256];
    const char* launch_route = engine && *engine ? engine : "auto";
    snprintf(launch_key, sizeof(launch_key), "gog:%s", product_id);
    unsigned launch_id = ms_launch_log_program_id(launch_key);
    /* named after the game's folder, as gogdl installed it */
    const char* launch_title = folder ? strrchr(folder, '/') : NULL;
    launch_title = launch_title && launch_title[1] ? launch_title + 1 : folder;
    if (!ms_log_stamp(launch_stamp, sizeof(launch_stamp)) ||
        !ms_launch_log_begin_titled(home, launch_id, launch_title, NULL, launch_route,
                                    ms_wine_is_fex() ? "fex" : "regular", prefix, NULL, launch_log, sizeof(launch_log)))
        launch_log[0] = '\0';
    pid = fork();
    if (pid < 0) {
        free(binary);
        free(log_dir);
        free(wine);
        free(prefix);
        return false;
    }
    if (pid == 0) {
        (void)setpgid(0, 0);
        int fd = open(log_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) {
            dup2(fd, STDOUT_FILENO);
            dup2(fd, STDERR_FILENO);
            close(fd);
        }
        char* auth = auth_path(home);
        char* config = join(home, "gogdl");
        char* support = join(home, "gogdl/gog-support");
        if (config)
            setenv("GOGDL_CONFIG_PATH", config, 1);
        if (support)
            setenv("GOGDL_SUPPORT_PATH", support, 1);
        ms_steam_apply_graphics_route(home, engine && *engine ? engine : "auto");
        ms_game_tuning_apply_child(home, "gog", product_id);
        /* The launch options through the wrapper gogdl runs: gogdl would take one it knows itself for its own. */
        {
            char* arguments = ms_game_tuning_shell_launch_args(home, "gog", product_id);
            if (arguments)
                setenv("METALSHARP_GAME_ARGUMENTS", arguments, 1);
            else
                unsetenv("METALSHARP_GAME_ARGUMENTS");
            free(arguments);
        }
        char* args[18];
        int count = 0;
        args[count++] = binary;
        args[count++] = "--auth-config-path";
        args[count++] = auth ? auth : (char*)"";
        args[count++] = "launch";
        args[count++] = (char*)folder;
        args[count++] = (char*)product_id;
        args[count++] = "--platform";
        args[count++] = (char*)platform;
        args[count++] = "--wine";
        args[count++] = wine;
        args[count++] = "--wine-prefix";
        args[count++] = prefix;
        if (override_exe) {
            args[count++] = "--override-exe";
            args[count++] = (char*)override_exe;
        }
        args[count] = NULL;
        ms_launch_log_child_summary(launch_log, launch_stamp, ms_wine_is_fex() ? "fex" : "regular", launch_id,
                                    launch_route, override_exe ? override_exe : folder, folder, args, log_path);
        execv(binary, args);
        _exit(127);
    }
    if (launch_log[0])
        ms_launch_log_watch(home, launch_log, launch_id, launch_route, pid);
    *pid_out = pid;
    *log_out = strdup(log_path);
    if (*log_out)
        gog_watch_child(pid, *log_out);
    free(binary);
    free(log_dir);
    free(wine);
    free(prefix);
    return *log_out != NULL;
}
static char* gog_import_folder(const char* root, const char* product_id) {
    char info_name[256];
    struct stat st;
    DIR* dir;
    struct dirent* entry;
    snprintf(info_name, sizeof(info_name), "goggame-%s.info", product_id);
    char* direct = join(root, info_name);
    if (direct && stat(direct, &st) == 0 && S_ISREG(st.st_mode)) {
        char* result = strdup(root);
        free(direct);
        return result;
    }
    free(direct);
    dir = opendir(root);
    if (!dir)
        return NULL;
    while ((entry = readdir(dir)) != NULL) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
        char* child = join(root, entry->d_name);
        char* info = child ? join(child, info_name) : NULL;
        bool found = info && stat(info, &st) == 0 && S_ISREG(st.st_mode);
        free(info);
        if (found) {
            closedir(dir);
            return child;
        }
        free(child);
    }
    closedir(dir);
    return NULL;
}

/* Resolve launch inputs from MetalSharp's persisted library rather than from
 * renderer-supplied paths.  The renderer intentionally sends only a product
 * ID, and accepting an arbitrary gameFolder here would also let a local IPC
 * caller redirect gogdl outside the registered installation. */
static bool gog_launch_record(const char* home, const char* product_id, char** title_out, char** platform_out,
                              char** install_root_out, char** game_folder_out) {
    ms_json* games = load_games(home);
    bool found = false;
    if (title_out)
        *title_out = NULL;
    if (platform_out)
        *platform_out = NULL;
    if (install_root_out)
        *install_root_out = NULL;
    if (game_folder_out)
        *game_folder_out = NULL;
    if (!games)
        return false;
    for (size_t i = 0; i < ms_json_array_length(games); i++) {
        const ms_json* game = ms_json_array_get(games, i);
        char *candidate = field(game, "productId", ""), *stored_folder = NULL, *resolved_folder = NULL;
        if (strcmp(candidate, product_id)) {
            free(candidate);
            continue;
        }
        free(candidate);
        if (title_out)
            *title_out = field(game, "title", product_id);
        if (platform_out)
            *platform_out = field(game, "platform", "windows");
        if (install_root_out)
            *install_root_out = field(game, "installRoot", "");
        stored_folder = field(game, "gameFolder", "");
        if (*stored_folder)
            resolved_folder = gog_import_folder(stored_folder, product_id);
        if (!resolved_folder && install_root_out && *install_root_out && **install_root_out)
            resolved_folder = gog_import_folder(*install_root_out, product_id);
        if (game_folder_out)
            *game_folder_out = resolved_folder;
        else
            free(resolved_folder);
        free(stored_folder);
        found = resolved_folder != NULL;
        break;
    }
    ms_json_free(games);
    if (!found) {
        free(title_out ? *title_out : NULL);
        free(platform_out ? *platform_out : NULL);
        free(install_root_out ? *install_root_out : NULL);
        if (title_out)
            *title_out = NULL;
        if (platform_out)
            *platform_out = NULL;
        if (install_root_out)
            *install_root_out = NULL;
        if (game_folder_out)
            *game_folder_out = NULL;
    }
    return found;
}

static bool run_gogdl_auth(const char* home, const char* code) {
    char *binary = gogdl_path(home), *auth = auth_path(home), *auth_dir = join(home, "gog_store");
    char *config = join(home, "gogdl"), *support = join(home, "gogdl/gog-support");
    pid_t pid;
    int wait_status;
    if (!binary || !auth || !auth_dir || !mkdir_p(auth_dir) || !mkdir_p(config ? config : home)) {
        free(binary);
        free(auth);
        free(auth_dir);
        free(config);
        free(support);
        return false;
    }
    pid = fork();
    if (pid < 0) {
        free(binary);
        free(auth);
        free(auth_dir);
        free(config);
        free(support);
        return false;
    }
    if (pid == 0) {
        if (config)
            setenv("GOGDL_CONFIG_PATH", config, 1);
        if (support) {
            mkdir_p(support);
            setenv("GOGDL_SUPPORT_PATH", support, 1);
        }
        char* args[] = {binary, "--auth-config-path", auth, "auth", "--code", (char*)code, NULL};
        execv(binary, args);
        _exit(127);
    }
    free(binary);
    free(auth);
    free(auth_dir);
    free(config);
    free(support);
    if (waitpid(pid, &wait_status, 0) < 0)
        return false;
    return WIFEXITED(wait_status) && WEXITSTATUS(wait_status) == 0;
}

static bool run_gogdl_import(const char* home, const char* product_id, const char* folder) {
    char *binary = gogdl_path(home), *log_dir = join(home, "logs/gog");
    char log_path[2048];
    pid_t pid;
    int wait_status;
    if (!binary || !log_dir || !mkdir_p(log_dir)) {
        free(binary);
        free(log_dir);
        return false;
    }
    snprintf(log_path, sizeof(log_path), "%s/import-%s-%llu.log", log_dir, product_id, (unsigned long long)time(NULL));
    pid = fork();
    if (pid < 0) {
        free(binary);
        free(log_dir);
        return false;
    }
    if (pid == 0) {
        int fd = open(log_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) {
            dup2(fd, STDOUT_FILENO);
            dup2(fd, STDERR_FILENO);
            close(fd);
        }
        char* auth = auth_path(home);
        char* config = join(home, "gogdl");
        char* support = join(home, "gogdl/gog-support");
        if (config)
            setenv("GOGDL_CONFIG_PATH", config, 1);
        if (support)
            setenv("GOGDL_SUPPORT_PATH", support, 1);
        char* args[] = {binary, "--auth-config-path", auth ? auth : (char*)"", "import", (char*)folder, NULL};
        execv(binary, args);
        _exit(127);
    }
    free(binary);
    free(log_dir);
    if (waitpid(pid, &wait_status, 0) < 0)
        return false;
    return WIFEXITED(wait_status) && WEXITSTATUS(wait_status) == 0;
}

static bool remove_tree(const char* path) {
    struct stat st;
    if (lstat(path, &st) != 0)
        return errno == ENOENT;
    if (S_ISDIR(st.st_mode)) {
        DIR* d = opendir(path);
        struct dirent* e;
        if (!d)
            return false;
        while ((e = readdir(d)) != NULL) {
            char* child;
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
                continue;
            child = join(path, e->d_name);
            if (!child || !remove_tree(child)) {
                free(child);
                closedir(d);
                return false;
            }
            free(child);
        }
        closedir(d);
        return rmdir(path) == 0;
    }
    return unlink(path) == 0;
}

static bool clear_gogdl_manifest(const char* home, const char* product_id) {
    char* manifests = join(home, "gogdl/heroic_gogdl/manifests");
    char* manifest = manifests ? join(manifests, product_id) : NULL;
    bool ok = !manifest || unlink(manifest) == 0 || errno == ENOENT;
    free(manifest);
    free(manifests);
    return ok;
}

static bool safe_gog_install_path(const char* path, const char* home) {
    char* resolved;
    char resolved_home[PATH_MAX];
    bool safe;
    if (!path || !*path || !strcmp(path, "/") || !strcmp(path, ".") || !strcmp(path, ".."))
        return false;
    resolved = realpath(path, NULL);
    if (!resolved)
        return false;
    /* nor the data folder, as written or resolved (it can be a link to a folder on another drive) */
    safe = strcmp(resolved, "/") != 0 && strcmp(resolved, home) != 0 &&
           !(realpath(home, resolved_home) && !strcmp(resolved, resolved_home)) &&
           strcmp(resolved, "/Applications") != 0 && strcmp(resolved, "/Users") != 0 &&
           strcmp(resolved, "/Volumes") != 0 &&
           /* nor <user home>/Games or a MetalSharp launcher folder, which hold other games */
           !ms_library_is_managed_root(resolved);
    free(resolved);
    return safe;
}
static char* status_json(const char* home) {
    char prefix[1024], wine_path[1024];
    char *auth = join(home, "gog_store/auth.json"), *config = join(home, "gogdl"),
         *support = join(home, "gogdl/gog-support"), *oauth = join(home, "tools/gog-oauth-helper"), *gogdl = NULL,
         *drive_c;
    ms_json_writer w;
    char* o;
    struct stat prefix_stat;
    bool prefix_initialized;
    const char* state;
    snprintf(prefix, sizeof(prefix), "%s/bottles/gog-prefix/prefix", home);
    snprintf(wine_path, sizeof(wine_path), "%s/runtime/wine/bin/metalsharp-wine", home);
    if (access(wine_path, X_OK) != 0)
        snprintf(wine_path, sizeof(wine_path), "%s/runtime/wine/bin/wine", home);
    gogdl = gogdl_path(home);
    drive_c = join(prefix, "drive_c");
    prefix_initialized = stat(prefix, &prefix_stat) == 0 && S_ISDIR(prefix_stat.st_mode) && drive_c != NULL &&
                         access(drive_c, F_OK) == 0 && (!ms_wine_is_fex() || ms_wine_fex_prefix_ready(prefix));
    free(drive_c);
    if (!gogdl)
        state = "missing_gogdl";
    else if (!prefix_initialized)
        state = "needs_prefix";
    else if (!authenticated(home))
        state = "needs_login";
    else
        state = "ready";
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "id");
    ms_json_writer_string(&w, "gog");
    ms_json_writer_key(&w, "name");
    ms_json_writer_string(&w, "GOG");
    ms_json_writer_key(&w, "status");
    ms_json_writer_string(&w, state);
    ms_json_writer_key(&w, "ready");
    ms_json_writer_bool(&w, !strcmp(state, "ready"));
    ms_json_writer_key(&w, "authUrl");
    ms_json_writer_string(&w, "https://auth.gog.com/"
                              "auth?client_id=46899977096215655&redirect_uri=https%3A%2F%2Fembed.gog.com%2Fon_login_"
                              "success%3Forigin%3Dclient&response_type=code&layout=galaxy");
    ms_json_writer_key(&w, "authenticated");
    ms_json_writer_bool(&w, authenticated(home));
    ms_json_writer_key(&w, "gogdlAvailable");
    ms_json_writer_bool(&w, gogdl != NULL);
    ms_json_writer_key(&w, "gogdlPath");
    if (gogdl)
        ms_json_writer_string(&w, gogdl);
    else
        ms_json_writer_null(&w);
    ms_json_writer_key(&w, "authConfigPath");
    ms_json_writer_string(&w, auth ? auth : "");
    ms_json_writer_key(&w, "configPath");
    ms_json_writer_string(&w, config ? config : "");
    ms_json_writer_key(&w, "supportPath");
    ms_json_writer_string(&w, support ? support : "");
    ms_json_writer_key(&w, "oauthHelperPath");
    ms_json_writer_string(&w, oauth ? oauth : "");
    ms_json_writer_key(&w, "oauthHelperAvailable");
    {
        char* marker = oauth ? join(oauth, ".inline-helper") : NULL;
        ms_json_writer_bool(&w, marker && access(marker, F_OK) == 0);
        free(marker);
    }
    ms_json_writer_key(&w, "oauthHelperScript");
    ms_json_writer_string(&w, "(inline Electron BrowserWindow)");
    ms_json_writer_key(&w, "bottleId");
    ms_json_writer_string(&w, "gog-prefix");
    ms_json_writer_key(&w, "winePrefix");
    ms_json_writer_string(&w, prefix);
    ms_json_writer_key(&w, "prefixInitialized");
    ms_json_writer_bool(&w, prefix_initialized);
    ms_json_writer_key(&w, "winePath");
    ms_json_writer_string(&w, wine_path);
    ms_json_writer_object_end(&w);
    o = ms_json_writer_take(&w);
    free(auth);
    free(config);
    free(support);
    free(oauth);
    free(gogdl);
    return o;
}
static bool gog_initialize_prefix(const char* home, char* error, size_t error_size) {
    char* prefix = join(home, "bottles/gog-prefix/prefix");
    char* drive_c;
    char* wine;
    struct stat st;
    pid_t pid, waited;
    int wait_status;
    if (!prefix || !mkdir_p(prefix)) {
        snprintf(error, error_size, "failed to create GOG prefix");
        free(prefix);
        return false;
    }
    /* MetalSharp Wine's prefixes get wineboot, VC++ 2022 and the core fonts before first use. */
    if (ms_wine_is_fex()) {
        bool ready = ms_wine_fex_convert_prefix(home, prefix, error, error_size);
        free(prefix);
        return ready;
    }
    drive_c = join(prefix, "drive_c");
    if (drive_c && stat(drive_c, &st) == 0 && S_ISDIR(st.st_mode)) {
        free(drive_c);
        free(prefix);
        return true;
    }
    free(drive_c);
    wine = join(home, "runtime/wine/bin/metalsharp-wine");
    if (!wine || access(wine, X_OK) != 0) {
        free(wine);
        wine = join(home, "runtime/wine/bin/wine");
    }
    if (!wine || access(wine, X_OK) != 0) {
        snprintf(error, error_size, "MetalSharp Wine not found: %s/runtime/wine/bin/metalsharp-wine", home);
        free(wine);
        free(prefix);
        return false;
    }
    pid = fork();
    if (pid < 0) {
        snprintf(error, error_size, "failed to initialize GOG prefix");
        free(wine);
        free(prefix);
        return false;
    }
    if (pid == 0) {
        char* args[] = {wine, "wineboot", "-u", NULL};
        setenv("WINEPREFIX", prefix, 1);
        setenv("WINEMSYNC", "0", 1);
        setenv("WINEDEBUG", "-all", 1);
        setenv("MS_FWD_COMPAT_GL_CTX", "1", 1);
        execv(wine, args);
        _exit(127);
    }
    do
        waited = waitpid(pid, &wait_status, 0);
    while (waited < 0 && errno == EINTR);
    free(wine);
    free(prefix);
    if (waited == pid && WIFEXITED(wait_status) && WEXITSTATUS(wait_status) == 0)
        return true;
    snprintf(error, error_size, "wineboot failed with %d",
             waited == pid && WIFEXITED(wait_status) ? WEXITSTATUS(wait_status) : -1);
    return false;
}

static char* gog_error_with_status(const char* home, const char* message) {
    ms_json_writer w;
    char* status = status_json(home);
    char* out;
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, false);
    ms_json_writer_key(&w, "error");
    ms_json_writer_string(&w, message);
    ms_json_writer_key(&w, "status");
    ms_json_writer_raw(&w, status ? status : "{}");
    ms_json_writer_object_end(&w);
    out = ms_json_writer_take(&w);
    free(status);
    return out;
}

char* ms_gog_status_json(const char* home) {
    ms_json_writer w;
    char *o, *s = status_json(home);
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    ms_json_writer_key(&w, "status");
    ms_json_writer_raw(&w, s ? s : "{}");
    ms_json_writer_object_end(&w);
    o = ms_json_writer_take(&w);
    free(s);
    return o;
}
static char* refresh_game_json(const char* home, const ms_json* game);
static char* with_gamesdb_art(const char* home, const char* raw_game, const char* id);
/* Games looked up in GOG's games database per listing, so a large library fills in over a few. */
#define GAMESDB_LOOKUPS_PER_LISTING 12

char* ms_gog_games_json(const char* home) {
    ms_json *a = load_games(home), *refreshed = NULL;
    char *raw, *refresh_serialized = NULL;
    ms_json_writer refresh_writer, w;
    char* o;
    char error[128];
    if (!a)
        return err("failed to read GOG library");
    ms_json_writer_init(&refresh_writer);
    ms_json_writer_array_begin(&refresh_writer);
    for (size_t i = 0, lookups = 0; i < ms_json_array_length(a); i++) {
        const ms_json* entry = ms_json_array_get(a, i);
        char* game = refresh_game_json(home, entry);
        /* Card and hero art come from GOG's games database: a library synced before it was used
         * gets it here, without waiting for the next sync. */
        if (game && !ms_json_object_get(entry, "coverUrl") && lookups < GAMESDB_LOOKUPS_PER_LISTING) {
            char* id = field(entry, "productId", "");
            char* with_art = valid_product_id(id) ? with_gamesdb_art(home, game, id) : NULL;
            lookups++;
            if (with_art) {
                free(game);
                game = with_art;
            }
            free(id);
        }
        ms_json_writer_raw(&refresh_writer, game ? game : "{}");
        free(game);
    }
    ms_json_writer_array_end(&refresh_writer);
    refresh_serialized = ms_json_writer_take(&refresh_writer);
    refreshed =
        refresh_serialized ? ms_json_parse(refresh_serialized, strlen(refresh_serialized), error, sizeof(error)) : NULL;
    if (refreshed && ms_json_type_of(refreshed) == MS_JSON_ARRAY) {
        (void)save_games(home, refreshed);
        raw = ms_json_stringify(refreshed);
    } else {
        raw = ms_json_stringify(a);
    }
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    ms_json_writer_key(&w, "games");
    ms_json_writer_raw(&w, raw ? raw : "[]");
    ms_json_writer_key(&w, "status");
    {
        char* s = status_json(home);
        ms_json_writer_raw(&w, s ? s : "{}");
        free(s);
    }
    ms_json_writer_key(&w, "lastSyncAt");
    {
        unsigned long long last_sync_at = 0;
        if (load_last_sync(home, &last_sync_at) && last_sync_at)
            ms_json_writer_u64(&w, last_sync_at);
        else
            ms_json_writer_null(&w);
    }
    ms_json_writer_object_end(&w);
    o = ms_json_writer_take(&w);
    free(raw);
    free(refresh_serialized);
    ms_json_free(refreshed);
    ms_json_free(a);
    return o;
}
static char* game_json_ex(const char* id, const char* title, const char* status, const char* platform,
                          const char* install_root, const char* game_folder, pid_t install_pid, pid_t launch_pid,
                          const char* log_path) {
    ms_json_writer w;
    char* o;
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "productId");
    ms_json_writer_string(&w, id);
    ms_json_writer_key(&w, "title");
    ms_json_writer_string(&w, title);
    ms_json_writer_key(&w, "platform");
    ms_json_writer_string(&w, platform && *platform ? platform : "windows");
    ms_json_writer_key(&w, "slug");
    ms_json_writer_null(&w);
    ms_json_writer_key(&w, "imageUrl");
    ms_json_writer_null(&w);
    ms_json_writer_key(&w, "iconUrl");
    ms_json_writer_null(&w);
    ms_json_writer_key(&w, "installRoot");
    if (install_root && *install_root)
        ms_json_writer_string(&w, install_root);
    else
        ms_json_writer_null(&w);
    ms_json_writer_key(&w, "gameFolder");
    if (game_folder && *game_folder)
        ms_json_writer_string(&w, game_folder);
    else
        ms_json_writer_null(&w);
    ms_json_writer_key(&w, "primaryExe");
    ms_json_writer_null(&w);
    ms_json_writer_key(&w, "primaryTaskName");
    ms_json_writer_null(&w);
    ms_json_writer_key(&w, "installed");
    ms_json_writer_bool(&w, !strcmp(status, "installed") || !strcmp(status, "running"));
    ms_json_writer_key(&w, "running");
    ms_json_writer_bool(&w, !strcmp(status, "running"));
    ms_json_writer_key(&w, "status");
    ms_json_writer_string(&w, status);
    ms_json_writer_key(&w, "downloadSizeBytes");
    ms_json_writer_null(&w);
    ms_json_writer_key(&w, "diskSizeBytes");
    ms_json_writer_null(&w);
    ms_json_writer_key(&w, "lastInstallPid");
    if (install_pid > 0)
        ms_json_writer_u64(&w, (unsigned)install_pid);
    else
        ms_json_writer_null(&w);
    ms_json_writer_key(&w, "lastLaunchPid");
    if (launch_pid > 0)
        ms_json_writer_u64(&w, (unsigned)launch_pid);
    else
        ms_json_writer_null(&w);
    ms_json_writer_key(&w, "lastLogPath");
    if (log_path && *log_path)
        ms_json_writer_string(&w, log_path);
    else
        ms_json_writer_null(&w);
    ms_json_writer_key(&w, "lastError");
    ms_json_writer_null(&w);
    ms_json_writer_object_end(&w);
    o = ms_json_writer_take(&w);
    return o;
}

static char* game_json(const char* id, const char* title, const char* status) {
    return game_json_ex(id, title, status, "windows", NULL, NULL, 0, 0, NULL);
}

/* GOG's games database art: game.<kind>.url_format with {formatter} and {ext} filled in (malloc'd). */
static char* gamesdb_image_url(const ms_json* gamesdb, const char* kind) {
    const ms_json* game = gamesdb ? ms_json_object_get(gamesdb, "game") : NULL;
    const ms_json* image = game ? ms_json_object_get(game, kind) : NULL;
    char *format = NULL, *url = NULL, *formatter, *ext;
    if (!image || !ms_json_as_string(ms_json_object_get(image, "url_format"), &format) ||
        strncmp(format, "https://", 8) || !(formatter = strstr(format, "{formatter}")) ||
        !(ext = strstr(formatter, "{ext}"))) {
        free(format);
        return NULL;
    }
    url = malloc(strlen(format) + 4);
    if (url) {
        size_t head = (size_t)(formatter - format), middle = (size_t)(ext - formatter) - strlen("{formatter}");
        memcpy(url, format, head);
        memcpy(url + head, formatter + strlen("{formatter}"), middle);
        strcpy(url + head + middle, "jpg");
        strcat(url, ext + strlen("{ext}"));
    }
    free(format);
    return url;
}

/* metadata: api.gog.com/products/<id>. gamesdb (may be NULL): gamesdb.gog.com's release, whose
 * vertical cover (cards) and background (hero) are the full art; the product's own background is
 * the store page's faded backdrop. */
static char* gog_metadata_game_json(const char* raw_game, const ms_json* metadata, const ms_json* gamesdb) {
    char error[96];
    ms_json* game = ms_json_parse(raw_game ? raw_game : "{}", raw_game ? strlen(raw_game) : 2, error, sizeof(error));
    const ms_json* images = metadata ? ms_json_object_get(metadata, "images") : NULL;
    char *background = NULL, *icon = NULL, *slug = NULL, *cover = gamesdb_image_url(gamesdb, "vertical_cover"),
         *hero = gamesdb_image_url(gamesdb, "background");
    ms_json_writer writer;
    char* result;
    if (!game || ms_json_type_of(game) != MS_JSON_OBJECT) {
        ms_json_free(game);
        free(cover);
        free(hero);
        return strdup(raw_game ? raw_game : "{}");
    }
    if (images && ms_json_type_of(images) == MS_JSON_OBJECT) {
        (void)ms_json_as_string(ms_json_object_get(images, "background"), &background);
        (void)ms_json_as_string(ms_json_object_get(images, "icon"), &icon);
    }
    (void)ms_json_as_string(metadata ? ms_json_object_get(metadata, "slug") : NULL, &slug);
    if (background && background[0] == '/' && background[1] == '/') {
        char* normalized = malloc(strlen(background) + 7);
        if (normalized) {
            sprintf(normalized, "https:%s", background);
            free(background);
            background = normalized;
        }
    }
    if (icon && icon[0] == '/' && icon[1] == '/') {
        char* normalized = malloc(strlen(icon) + 7);
        if (normalized) {
            sprintf(normalized, "https:%s", icon);
            free(icon);
            icon = normalized;
        }
    }
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    for (size_t i = 0; i < ms_json_object_length(game); i++) {
        const char* key = ms_json_object_key_at(game, i);
        const ms_json* value = ms_json_object_value_at(game, i);
        /* New art replaces what an earlier sync saved: written after the loop. */
        if ((!strcmp(key, "coverUrl") && cover) || (!strcmp(key, "heroUrl") && hero))
            continue;
        ms_json_writer_key(&writer, key);
        if (!strcmp(key, "imageUrl") && background)
            ms_json_writer_string(&writer, background);
        else if (!strcmp(key, "iconUrl") && icon)
            ms_json_writer_string(&writer, icon);
        else if (!strcmp(key, "slug") && slug)
            ms_json_writer_string(&writer, slug);
        else {
            char* encoded = ms_json_stringify(value);
            ms_json_writer_raw(&writer, encoded ? encoded : "null");
            free(encoded);
        }
    }
    if (cover) {
        ms_json_writer_key(&writer, "coverUrl");
        ms_json_writer_string(&writer, cover);
    }
    if (hero) {
        ms_json_writer_key(&writer, "heroUrl");
        ms_json_writer_string(&writer, hero);
    }
    ms_json_writer_object_end(&writer);
    result = ms_json_writer_take(&writer);
    free(background);
    free(icon);
    free(slug);
    free(cover);
    free(hero);
    ms_json_free(game);
    return result;
}

/* raw_game with coverUrl and heroUrl from GOG's games database ("" when it has none, so the game
 * isn't looked up again). NULL when the database can't be reached: the next listing tries again. */
static char* with_gamesdb_art(const char* home, const char* raw_game, const char* id) {
    char url[160], error[160], parse_error[96];
    char *raw, *cover = NULL, *hero = NULL, *result = NULL;
    ms_json *gamesdb, *game;
    ms_json_writer writer;
    snprintf(url, sizeof(url), "https://gamesdb.gog.com/platforms/gog/external_releases/%s", id);
    raw = fetch_gog_url(home, url, false, error, sizeof(error));
    gamesdb = raw ? ms_json_parse(raw, strlen(raw), parse_error, sizeof(parse_error)) : NULL;
    free(raw);
    game = ms_json_parse(raw_game, strlen(raw_game), parse_error, sizeof(parse_error));
    if (!gamesdb || !game || ms_json_type_of(game) != MS_JSON_OBJECT) {
        ms_json_free(gamesdb);
        ms_json_free(game);
        return NULL;
    }
    cover = gamesdb_image_url(gamesdb, "vertical_cover");
    hero = gamesdb_image_url(gamesdb, "background");
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    for (size_t i = 0; i < ms_json_object_length(game); i++) {
        const char* key = ms_json_object_key_at(game, i);
        char* value;
        if (!strcmp(key, "coverUrl") || !strcmp(key, "heroUrl"))
            continue;
        value = ms_json_stringify(ms_json_object_value_at(game, i));
        ms_json_writer_key(&writer, key);
        ms_json_writer_raw(&writer, value ? value : "null");
        free(value);
    }
    ms_json_writer_key(&writer, "coverUrl");
    ms_json_writer_string(&writer, cover ? cover : "");
    ms_json_writer_key(&writer, "heroUrl");
    ms_json_writer_string(&writer, hero ? hero : "");
    ms_json_writer_object_end(&writer);
    result = ms_json_writer_take(&writer);
    free(cover);
    free(hero);
    ms_json_free(gamesdb);
    ms_json_free(game);
    return result;
}

static char* refresh_game_json(const char* home, const ms_json* game) {
    char *id = field(game, "productId", ""), *root = field(game, "installRoot", ""), *folder = NULL,
         *status = field(game, "status", ""), *platform = field(game, "platform", "windows"), *serialized;
    char* executable = NULL;
    long long pid_value = 0;
    bool installed, running, has_executable_path = false;
    ms_json_writer writer;
    if (!*root) {
        root = join(home, "gog-games");
        if (root) {
            char* with_id = join(root, id);
            free(root);
            root = with_id;
        }
    }
    if (root && *id)
        folder = gog_import_folder(root, id);
    installed = folder != NULL;
    if (installed && !strcmp(platform, "windows")) {
        int override_status = ms_game_executable_override_load(home, "gog", id, folder, &executable);
        if (override_status == 0) {
            executable = ms_witcher3_game_executable(folder);
            if (!executable)
                executable = ms_game_find_executable_in_directory(folder);
        }
    }
    (void)ms_json_as_i64(ms_json_object_get(game, "lastLaunchPid"), &pid_value);
    /* The fex build: lastLaunchPid leads gogdl's process group, which the game and what it starts
     * (a GOG "launcher" playTask's real game) stay in after gogdl itself exits. */
    if (ms_wine_metalsharp_launch_model())
        running = pid_value > 0 && (kill(-(pid_t)pid_value, 0) == 0 || errno == EPERM);
    else
        running = pid_value > 0 && kill((pid_t)pid_value, 0) == 0;
    if (running) {
        free(status);
        status = strdup("running");
    } else if (installed && (!*status || !strcmp(status, "not_installed") || !strcmp(status, "downloading") ||
                             !strcmp(status, "running"))) {
        free(status);
        status = strdup("installed");
    } else if (!*status) {
        free(status);
        status = strdup("not_installed");
    }
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    for (size_t i = 0; i < ms_json_object_length(game); i++) {
        const char* key = ms_json_object_key_at(game, i);
        const ms_json* value = ms_json_object_value_at(game, i);
        ms_json_writer_key(&writer, key);
        if (!strcmp(key, "installRoot") && installed)
            ms_json_writer_string(&writer, root);
        else if (!strcmp(key, "gameFolder") && installed)
            ms_json_writer_string(&writer, folder);
        else if (!strcmp(key, "executablePath")) {
            has_executable_path = true;
            if (executable)
                ms_json_writer_string(&writer, executable);
            else
                ms_json_writer_null(&writer);
        } else if (!strcmp(key, "installed"))
            ms_json_writer_bool(&writer, installed);
        else if (!strcmp(key, "running"))
            ms_json_writer_bool(&writer, running);
        else if (!strcmp(key, "status"))
            ms_json_writer_string(&writer, status);
        else {
            char* raw = ms_json_stringify(value);
            ms_json_writer_raw(&writer, raw ? raw : "null");
            free(raw);
        }
    }
    if (!has_executable_path) {
        ms_json_writer_key(&writer, "executablePath");
        if (executable)
            ms_json_writer_string(&writer, executable);
        else
            ms_json_writer_null(&writer);
    }
    ms_json_writer_object_end(&writer);
    serialized = ms_json_writer_take(&writer);
    free(id);
    free(root);
    free(folder);
    free(status);
    free(platform);
    free(executable);
    return serialized;
}

static char* gog_sync_library(const char* home) {
    char error[160], *body = fetch_gog_owned(home, error, sizeof(error)), parse_error[128];
    ms_json *response = NULL, *existing = NULL, *games = NULL, *result = NULL;
    ms_json_writer writer;
    char* serialized = NULL;
    unsigned long long now = (unsigned long long)time(NULL);
    if (!body)
        return err(error);
    response = ms_json_parse(body, strlen(body), parse_error, sizeof(parse_error));
    free(body);
    games = response && ms_json_type_of(response) == MS_JSON_OBJECT ? (ms_json*)ms_json_object_get(response, "owned")
                                                                    : NULL;
    if (!games || ms_json_type_of(games) != MS_JSON_ARRAY) {
        ms_json_free(response);
        return err("failed to parse GOG library response");
    }
    existing = load_games(home);
    ms_json_writer_init(&writer);
    ms_json_writer_array_begin(&writer);
    for (size_t i = 0; i < ms_json_array_length(games); i++) {
        const ms_json* id_value = ms_json_array_get(games, i);
        char id[181];
        double number;
        char* text = NULL;
        const ms_json* previous = NULL;
        if (ms_json_as_string(id_value, &text)) {
            snprintf(id, sizeof(id), "%s", text);
            free(text);
        } else if (ms_json_as_number(id_value, &number) && number >= 0)
            snprintf(id, sizeof(id), "%.0f", number);
        else
            continue;
        if (!valid_product_id(id))
            continue;
        for (size_t j = 0; j < ms_json_array_length(existing); j++) {
            char* old_id = field(ms_json_array_get(existing, j), "productId", "");
            if (!strcmp(old_id, id))
                previous = ms_json_array_get(existing, j);
            free(old_id);
            if (previous)
                break;
        }
        {
            char title[190];
            char url[256];
            char metadata_error[160];
            char* metadata_raw;
            char* metadata_title = NULL;
            char* base = NULL;
            char* enriched = NULL;
            ms_json* metadata = NULL;
            ms_json* gamesdb = NULL;
            snprintf(title, sizeof(title), "GOG %s", id);
            snprintf(url, sizeof(url), "https://api.gog.com/products/%s", id);
            metadata_raw = fetch_gog_url(home, url, false, metadata_error, sizeof(metadata_error));
            if (metadata_raw) {
                metadata = ms_json_parse(metadata_raw, strlen(metadata_raw), parse_error, sizeof(parse_error));
                free(metadata_raw);
                if (metadata) {
                    metadata_title = field(metadata, "title", "");
                    if (metadata_title && *metadata_title)
                        snprintf(title, sizeof(title), "%s", metadata_title);
                }
            }
            snprintf(url, sizeof(url), "https://gamesdb.gog.com/platforms/gog/external_releases/%s", id);
            metadata_raw = fetch_gog_url(home, url, false, metadata_error, sizeof(metadata_error));
            if (metadata_raw) {
                gamesdb = ms_json_parse(metadata_raw, strlen(metadata_raw), parse_error, sizeof(parse_error));
                free(metadata_raw);
            }
            if (previous)
                base = ms_json_stringify(previous);
            else
                base = game_json(id, title, "not_installed");
            enriched = metadata ? gog_metadata_game_json(base, metadata, gamesdb) : NULL;
            ms_json_writer_raw(&writer, enriched ? enriched : (base ? base : "{}"));
            free(enriched);
            free(base);
            free(metadata_title);
            ms_json_free(metadata);
            ms_json_free(gamesdb);
        }
    }
    ms_json_writer_array_end(&writer);
    serialized = ms_json_writer_take(&writer);
    result = serialized ? ms_json_parse(serialized, strlen(serialized), parse_error, sizeof(parse_error)) : NULL;
    if (!result || !save_games_at(home, result, now)) {
        free(serialized);
        ms_json_free(result);
        ms_json_free(existing);
        ms_json_free(response);
        return err("failed to write GOG library cache");
    }
    free(serialized);
    ms_json_free(result);
    ms_json_free(existing);
    ms_json_free(response);
    return ms_gog_games_json(home);
}

static bool append_game(const char* home, const char* raw) {
    ms_json *a = load_games(home), *newa, *incoming;
    ms_json_writer w;
    char *serial, *incoming_id;
    char e[64];
    bool ok, replaced = false;
    if (!a)
        return false;
    incoming = ms_json_parse(raw ? raw : "{}", raw ? strlen(raw) : 2, e, sizeof(e));
    incoming_id = field(incoming, "productId", "");
    ms_json_writer_init(&w);
    ms_json_writer_array_begin(&w);
    for (size_t i = 0; i < ms_json_array_length(a); i++) {
        const ms_json* old_game = ms_json_array_get(a, i);
        char* old_id = field(old_game, "productId", "");
        if (strcmp(old_id, incoming_id) != 0) {
            char* old = ms_json_stringify(old_game);
            ms_json_writer_raw(&w, old ? old : "{}");
            free(old);
        } else if (incoming && old_game) {
            if (replaced) {
                free(old_id);
                continue;
            }
            replaced = true;
            ms_json_writer_object_begin(&w);
            for (size_t j = 0; j < ms_json_object_length(incoming); j++) {
                const char* key = ms_json_object_key_at(incoming, j);
                const ms_json* value = ms_json_object_value_at(incoming, j);
                const ms_json* preserved = value;
                if ((!strcmp(key, "title") && ms_json_type_of(value) == MS_JSON_STRING) ||
                    ((!strcmp(key, "slug") || !strcmp(key, "imageUrl") || !strcmp(key, "iconUrl") ||
                      !strcmp(key, "primaryExe") || !strcmp(key, "primaryTaskName") ||
                      !strcmp(key, "downloadSizeBytes") || !strcmp(key, "diskSizeBytes")) &&
                     ms_json_type_of(value) == MS_JSON_NULL)) {
                    char* incoming_value = NULL;
                    if (!strcmp(key, "title") && ms_json_as_string(value, &incoming_value) &&
                        !strcmp(incoming_value, incoming_id))
                        preserved = ms_json_object_get(old_game, key);
                    else if (ms_json_type_of(value) == MS_JSON_NULL && ms_json_object_get(old_game, key))
                        preserved = ms_json_object_get(old_game, key);
                    free(incoming_value);
                }
                ms_json_writer_key(&w, key);
                {
                    char* serialized_value = ms_json_stringify(preserved ? preserved : value);
                    ms_json_writer_raw(&w, serialized_value ? serialized_value : "null");
                    free(serialized_value);
                }
            }
            /* Sync's art (gamesdb) stays when an install or launch rewrites the entry without it. */
            for (size_t j = 0; j < 2; j++) {
                const char* key = j ? "heroUrl" : "coverUrl";
                const ms_json* kept = ms_json_object_get(old_game, key);
                if (!ms_json_object_get(incoming, key) && kept && ms_json_type_of(kept) == MS_JSON_STRING) {
                    char* serialized_value = ms_json_stringify(kept);
                    ms_json_writer_key(&w, key);
                    ms_json_writer_raw(&w, serialized_value ? serialized_value : "null");
                    free(serialized_value);
                }
            }
            ms_json_writer_object_end(&w);
        }
        free(old_id);
    }
    if (!replaced)
        ms_json_writer_raw(&w, raw ? raw : "{}");
    ms_json_writer_array_end(&w);
    serial = ms_json_writer_take(&w);
    newa = serial ? ms_json_parse(serial, strlen(serial), e, sizeof(e)) : NULL;
    ok = newa && save_games(home, newa);
    free(serial);
    free(incoming_id);
    ms_json_free(incoming);
    ms_json_free(newa);
    ms_json_free(a);
    return ok;
}
/* The owned game id, kept in the library as not installed (its title, art and engine stay): its
 * install fields are cleared. Returns the updated entry (malloc'd), NULL when it isn't listed. */
static char* mark_game_uninstalled(const char* home, const char* id) {
    ms_json *a = load_games(home), *newa;
    ms_json_writer w;
    char *serial, *updated = NULL;
    char e[64];
    bool ok = false;
    if (!a)
        return NULL;
    ms_json_writer_init(&w);
    ms_json_writer_array_begin(&w);
    for (size_t i = 0; i < ms_json_array_length(a); i++) {
        const ms_json* game = ms_json_array_get(a, i);
        char* game_id = field(game, "productId", "");
        if (strcmp(game_id, id) || updated) {
            char* old = ms_json_stringify(game);
            ms_json_writer_raw(&w, old ? old : "{}");
            free(old);
        } else {
            ms_json_writer entry;
            ms_json_writer_init(&entry);
            ms_json_writer_object_begin(&entry);
            for (size_t k = 0; k < ms_json_object_length(game); k++) {
                const char* key = ms_json_object_key_at(game, k);
                ms_json_writer_key(&entry, key);
                if (!strcmp(key, "installed") || !strcmp(key, "running"))
                    ms_json_writer_bool(&entry, false);
                else if (!strcmp(key, "status"))
                    ms_json_writer_string(&entry, "not_installed");
                else if (!strcmp(key, "installRoot") || !strcmp(key, "gameFolder") || !strcmp(key, "executablePath") ||
                         !strcmp(key, "primaryExe") || !strcmp(key, "lastLaunchPid") ||
                         !strcmp(key, "lastInstallPid") || !strcmp(key, "diskSizeBytes"))
                    ms_json_writer_null(&entry);
                else {
                    char* value = ms_json_stringify(ms_json_object_value_at(game, k));
                    ms_json_writer_raw(&entry, value ? value : "null");
                    free(value);
                }
            }
            ms_json_writer_object_end(&entry);
            updated = ms_json_writer_take(&entry);
            ms_json_writer_raw(&w, updated ? updated : "{}");
        }
        free(game_id);
    }
    ms_json_writer_array_end(&w);
    serial = ms_json_writer_take(&w);
    newa = serial ? ms_json_parse(serial, strlen(serial), e, sizeof(e)) : NULL;
    ok = updated && newa && save_games(home, newa);
    free(serial);
    ms_json_free(newa);
    ms_json_free(a);
    if (!ok) {
        free(updated);
        return NULL;
    }
    return updated;
}

static char* single_game_json(const char* home, const char* id) {
    ms_json* games = load_games(home);
    ms_json_writer w;
    char* result = NULL;
    size_t i;
    if (!games)
        return err("failed to read GOG library");
    for (i = 0; i < ms_json_array_length(games); i++) {
        char* candidate = field(ms_json_array_get(games, i), "productId", "");
        if (!strcmp(candidate, id)) {
            char* raw = ms_json_stringify(ms_json_array_get(games, i));
            ms_json_writer_init(&w);
            ms_json_writer_object_begin(&w);
            ms_json_writer_key(&w, "ok");
            ms_json_writer_bool(&w, true);
            ms_json_writer_key(&w, "game");
            ms_json_writer_raw(&w, raw ? raw : "{}");
            ms_json_writer_object_end(&w);
            result = ms_json_writer_take(&w);
            free(raw);
            free(candidate);
            break;
        }
        free(candidate);
    }
    ms_json_free(games);
    return result ? result : err("game not found");
}

static char* gog_progress_json(const char* home, const char* id) {
    ms_json* games = load_games(home);
    ms_json_writer w;
    char* result = NULL;
    for (size_t i = 0; games && i < ms_json_array_length(games); i++) {
        char* candidate = field(ms_json_array_get(games, i), "productId", "");
        if (!strcmp(candidate, id)) {
            const ms_json* game = ms_json_array_get(games, i);
            bool installed = false;
            long long pid_value = 0;
            char* log_path = field(game, "lastLogPath", "");
            char* log = *log_path ? read_text(log_path) : NULL;
            double percent = installed ? 100.0 : 0.0;
            ms_json_as_bool(ms_json_object_get(game, "installed"), &installed);
            percent = installed ? 100.0 : 0.0;
            ms_json_as_i64(ms_json_object_get(game, "lastInstallPid"), &pid_value);
            if (log) {
                char* cursor = log;
                while ((cursor = strstr(cursor, "Progress:")) != NULL) {
                    char* end;
                    double value = strtod(cursor + 9, &end);
                    if (end != cursor + 9)
                        percent = value;
                    cursor = end;
                }
            }
            long long exit_code = 0;
            bool has_exit_code = false;
            if (log) {
                char* marker = strstr(log, "gogdl exited with Some(");
                if (marker) {
                    char* end;
                    exit_code = strtoll(marker + 23, &end, 10);
                    has_exit_code = end != marker + 23;
                }
            }
            bool active = pid_value > 0 && (kill((pid_t)pid_value, 0) == 0 || errno == EPERM);
            char* response_game = NULL;
            char* current_status = field(game, "status", "");
            if (!active && has_exit_code && !strcmp(current_status, "downloading")) {
                char* root = field(game, "installRoot", "");
                char* title = field(game, "title", id);
                char* folder = *root ? gog_import_folder(root, id) : NULL;
                if (exit_code == 0 && folder && gogdl_available(home) && run_gogdl_import(home, id, folder))
                    response_game =
                        game_json_ex(id, title, "installed", "windows", root, folder, (pid_t)pid_value, 0, log_path);
                else
                    response_game = game_json_ex(id, title, "install_failed", "windows", root, folder, 0, 0, log_path);
                if (response_game)
                    append_game(home, response_game);
                free(folder);
                free(root);
                free(title);
            }
            free(current_status);
            ms_json_writer_init(&w);
            ms_json_writer_object_begin(&w);
            ms_json_writer_key(&w, "ok");
            ms_json_writer_bool(&w, true);
            ms_json_writer_key(&w, "productId");
            ms_json_writer_string(&w, id);
            ms_json_writer_key(&w, "percent");
            ms_json_writer_double(&w, percent);
            ms_json_writer_key(&w, "active");
            ms_json_writer_bool(&w, active);
            ms_json_writer_key(&w, "exitCode");
            if (has_exit_code)
                ms_json_writer_i64(&w, exit_code);
            else
                ms_json_writer_null(&w);
            ms_json_writer_key(&w, "logPath");
            if (*log_path)
                ms_json_writer_string(&w, log_path);
            else
                ms_json_writer_null(&w);
            ms_json_writer_key(&w, "game");
            char* raw = response_game ? strdup(response_game) : ms_json_stringify(game);
            ms_json_writer_raw(&w, raw ? raw : "{}");
            ms_json_writer_object_end(&w);
            result = ms_json_writer_take(&w);
            free(raw);
            free(response_game);
            free(log);
            free(log_path);
            free(candidate);
            break;
        }
        free(candidate);
    }
    ms_json_free(games);
    return result ? result : err("game not found");
}

/* wineserver -k on the GOG prefix. With no game running there is no server, and -k exits 1: the shared
 * helper counts that as stopped once the prefix has no server. */
static bool stop_gog_wineserver(const char* home) {
    char* prefix = join(home, "bottles/gog-prefix/prefix");
    bool stopped = prefix && ms_store_stop_prefix(home, prefix);
    free(prefix);
    return stopped;
}

bool ms_gog_game_running(const char* home, const char* product_id) {
    ms_json* games = product_id && valid_product_id(product_id) ? load_games(home) : NULL;
    bool running = false;
    for (size_t i = 0; games && i < ms_json_array_length(games); i++) {
        const ms_json* game = ms_json_array_get(games, i);
        char* candidate = field(game, "productId", "");
        if (!strcmp(candidate, product_id)) {
            long long pid_value = 0;
            pid_t tracked = gog_tracked_pid(product_id);
            (void)ms_json_as_i64(ms_json_object_get(game, "lastLaunchPid"), &pid_value);
            if (pid_value <= 0)
                pid_value = tracked;
            /* As the library has it (refresh_game_json): the fex build by gogdl's process group. */
            if (ms_wine_metalsharp_launch_model())
                running = pid_value > 0 && (kill(-(pid_t)pid_value, 0) == 0 || errno == EPERM);
            else
                running = pid_value > 0 && kill((pid_t)pid_value, 0) == 0;
        }
        free(candidate);
    }
    ms_json_free(games);
    return running;
}

static char* gog_stop_json(const char* home, const char* id) {
    ms_json* games = load_games(home);
    for (size_t i = 0; games && i < ms_json_array_length(games); i++) {
        char* candidate = field(ms_json_array_get(games, i), "productId", "");
        if (!strcmp(candidate, id)) {
            pid_t tracked = gog_tracked_pid(id);
            bool wine_stopped;
            /* gogdl's own pid is gone once it exits; its group (the game) is not. */
            if (tracked <= 0 && ms_wine_metalsharp_launch_model()) {
                long long recorded = 0;
                (void)ms_json_as_i64(ms_json_object_get(ms_json_array_get(games, i), "lastLaunchPid"), &recorded);
                tracked = recorded > 1 ? (pid_t)recorded : 0;
            }
            char *title = NULL, *platform = NULL, *install_root = NULL, *game_folder = NULL;
            bool installed = gog_launch_record(home, id, &title, &platform, &install_root, &game_folder);
            if (tracked > 0 && kill(-tracked, SIGTERM) != 0 && errno == ESRCH)
                (void)kill(tracked, SIGTERM);
            wine_stopped = stop_gog_wineserver(home);
            gog_clear_tracked_pid(id);
            if (!wine_stopped) {
                free(title);
                free(platform);
                free(install_root);
                free(game_folder);
                free(candidate);
                ms_json_free(games);
                return err("could not stop GOG Wine processes");
            }
            if (!title)
                title = field(ms_json_array_get(games, i), "title", id);
            if (!platform)
                platform = field(ms_json_array_get(games, i), "platform", "windows");
            char* stopped_game = game_json_ex(id, title, installed ? "installed" : "not_installed", platform,
                                              install_root, game_folder, 0, 0, NULL);
            if (stopped_game)
                append_game(home, stopped_game);
            ms_json_writer w;
            ms_json_writer_init(&w);
            ms_json_writer_object_begin(&w);
            ms_json_writer_key(&w, "ok");
            ms_json_writer_bool(&w, true);
            ms_json_writer_key(&w, "killedPids");
            ms_json_writer_array_begin(&w);
            if (tracked > 0)
                ms_json_writer_u64(&w, (unsigned)tracked);
            ms_json_writer_array_end(&w);
            ms_json_writer_key(&w, "game");
            if (stopped_game)
                ms_json_writer_raw(&w, stopped_game);
            else
                ms_json_writer_null(&w);
            ms_json_writer_object_end(&w);
            free(stopped_game);
            free(title);
            free(platform);
            free(install_root);
            free(game_folder);
            free(candidate);
            ms_json_free(games);
            return ms_json_writer_take(&w);
        }
        free(candidate);
    }
    ms_json_free(games);
    return err("game not found");
}

static char* gog_stop_all_json(const char* home) {
    ms_json* games = load_games(home);
    size_t stopped = 0;
    bool ok = true;
    for (size_t i = 0; games && i < ms_json_array_length(games); i++) {
        const ms_json* game = ms_json_array_get(games, i);
        char* id = field(game, "productId", "");
        bool running = false;
        (void)ms_json_as_bool(ms_json_object_get(game, "running"), &running);
        if (id[0] && (running || gog_tracked_pid(id) > 0)) {
            char* result = gog_stop_json(home, id);
            if (result && strstr(result, "\"ok\":true"))
                stopped++;
            else
                ok = false;
            free(result);
        }
        free(id);
    }
    ms_json_free(games);
    /* Catch live prefix processes even when a previous backend process lost
     * its in-memory gogdl PID and the library status was stale. */
    if (stopped == 0 && !stop_gog_wineserver(home))
        ok = false;
    {
        ms_json_writer writer;
        ms_json_writer_init(&writer);
        ms_json_writer_object_begin(&writer);
        ms_json_writer_key(&writer, "ok");
        ms_json_writer_bool(&writer, ok);
        ms_json_writer_key(&writer, "stopped");
        ms_json_writer_u64(&writer, stopped);
        ms_json_writer_object_end(&writer);
        return ms_json_writer_take(&writer);
    }
}

/* Put the chosen graphics route's DLLs next to the game's exe (the same staging
 * Steam games get), or clear MetalSharp's route DLLs for Auto/Wine. */
/* A stable id for a GOG game's per-game settings (caches, launch.env), with the top bit set like
 * the other launchers' synthetic ids so it is never taken for a Steam app. */
static unsigned gog_game_id(const char* product_id) {
    unsigned hash = 5381;
    for (const unsigned char* c = (const unsigned char*)product_id; c && *c; c++)
        hash = hash * 33 + *c;
    return hash | 0x80000000u;
}

/* launching: the game starts next, so its Game Settings are prepared too (game_tuning.h). */
static bool gog_stage_route(const char* home, const char* product_id, const char* engine, const char* known_executable,
                            bool launching) {
    char *title = NULL, *platform = NULL, *install_root = NULL, *folder = NULL, *executable = NULL;
    bool ok = false;
    if (!gog_launch_record(home, product_id, &title, &platform, &install_root, &folder) || !platform ||
        strcmp(platform, "windows"))
        goto done;
    if (known_executable && known_executable[0])
        executable = strdup(known_executable);
    else if (ms_game_executable_override_load(home, "gog", product_id, folder, &executable) == 0) {
        executable = ms_witcher3_game_executable(folder);
        if (!executable)
            executable = ms_game_find_executable_in_directory(folder);
    }
    if (!executable)
        goto done;
    if (!engine || !engine[0] || !strcmp(engine, "auto") || !strcmp(engine, "wine_bare")) {
        ms_steam_cleanup_route_dlls(home, engine && engine[0] ? engine : "auto", folder, executable);
        ok = true;
    } else
        ok = ms_steam_stage_route_for_executable(home, engine, folder, executable);
    /* The fex build: the game takes its route from launch.env when gogdl (or the game's own
     * launcher exe, a GOG "launcher" playTask) starts it. */
    if (ok)
        ok = ms_steam_write_game_launch_env(home, gog_game_id(product_id), engine, folder, executable);
    if (launching) {
        char* prefix = join(home, "bottles/gog-prefix/prefix");
        if (prefix)
            ms_game_tuning_prepare_launch(home, "gog", product_id, prefix, folder, executable);
        free(prefix);
    }
done:
    free(executable);
    free(title);
    free(platform);
    free(install_root);
    free(folder);
    return ok;
}

char* ms_gog_action_json(const char* home, const char* action, const unsigned char* body, size_t len) {
    char e[96];
    ms_json* j = NULL;
    const ms_json* v;
    char *s = NULL, *title = NULL, *raw = NULL;
    if (!strcmp(action, "auth-code")) {
        j = ms_json_parse(body ? (const char*)body : "", body ? len : 0, e, sizeof(e));
        v = j ? ms_json_object_get(j, "code") : NULL;
        if (!v || !ms_json_as_string(v, &s) || !s[0]) {
            free(s);
            ms_json_free(j);
            return gog_error_with_status(home, "missing authorization code");
        }
        if (!gogdl_available(home)) {
            free(s);
            ms_json_free(j);
            return gog_error_with_status(home, "gogdl binary not found; install it or set METALSHARP_GOGDL_BIN");
        }
        if (!run_gogdl_auth(home, s)) {
            free(s);
            ms_json_free(j);
            return gog_error_with_status(home, "gogdl auth failed");
        }
        free(s);
        ms_json_free(j);
        char* auth_file = auth_path(home);
        bool auth_written = auth_file && access(auth_file, F_OK) == 0;
        free(auth_file);
        if (!auth_written)
            return gog_error_with_status(home, "gogdl auth did not write auth.json");
        {
            ms_json_writer w;
            char* status_value = status_json(home);
            ms_json_writer_init(&w);
            ms_json_writer_object_begin(&w);
            ms_json_writer_key(&w, "ok");
            ms_json_writer_bool(&w, true);
            ms_json_writer_key(&w, "authenticated");
            ms_json_writer_bool(&w, true);
            ms_json_writer_key(&w, "status");
            ms_json_writer_raw(&w, status_value ? status_value : "{}");
            ms_json_writer_object_end(&w);
            free(status_value);
            return ms_json_writer_take(&w);
        }
    }
    if (!strcmp(action, "logout")) {
        char* p = auth_path(home);
        if (p)
            unlink(p);
        free(p);
        return ms_gog_status_json(home);
    }
    if (!strcmp(action, "initialize-prefix")) {
        char error[256];
        if (!ensure_gogdl_available(home, error, sizeof(error)))
            return gog_error_with_status(home, error);
        if (!gog_initialize_prefix(home, error, sizeof(error)))
            return gog_error_with_status(home, error);
        return ms_gog_status_json(home);
    }
    if (!strcmp(action, "stop-all"))
        return gog_stop_all_json(home);
    if (!strcmp(action, "remove-prefix")) {
        char* p = join(home, "bottles/gog-prefix");
        bool ok = p && remove_tree(p);
        free(p);
        if (!ok)
            return err("failed to remove GOG prefix");
        return ms_gog_status_json(home);
    }
    if (!strcmp(action, "sync")) {
        if (!gogdl_available(home))
            return gog_error_with_status(home, "gogdl binary not found; install it or set METALSHARP_GOGDL_BIN");
        if (!authenticated(home))
            return gog_error_with_status(home, "GOG is not authenticated");
        return gog_sync_library(home);
    }
    if (!strcmp(action, "games"))
        return ms_gog_games_json(home);
    bool needs_id = !strcmp(action, "install") || !strcmp(action, "import") || !strcmp(action, "progress") ||
                    !strcmp(action, "play") || !strcmp(action, "stop") || !strcmp(action, "uninstall") ||
                    !strcmp(action, "save-executable") || !strcmp(action, "set-engine");
    if (needs_id) {
        j = ms_json_parse(body ? (const char*)body : "", body ? len : 0, e, sizeof(e));
        v = j ? ms_json_object_get(j, "productId") : NULL;
        if (!v)
            v = j ? ms_json_object_get(j, "id") : NULL;
        if (!v || !ms_json_as_string(v, &s) || !s[0]) {
            free(s);
            ms_json_free(j);
            return err("missing productId");
        }
        if (!strcmp(action, "set-engine")) {
            char* engine = field(j, "engine", "auto");
            bool staged = gog_stage_route(home, s, engine, NULL, false);
            free(engine);
            free(s);
            ms_json_free(j);
            if (!staged)
                return err("could not stage the graphics route for this game");
            return strdup("{\"ok\":true}");
        }
        if (!strcmp(action, "save-executable")) {
            char *title = NULL, *platform = NULL, *install_root = NULL, *folder = NULL;
            char* selected = field(j, "executablePath", "");
            char error[256] = "Could not save GOG game executable";
            ms_json_writer response;
            if (!selected[0] || !gog_launch_record(home, s, &title, &platform, &install_root, &folder) || !platform ||
                strcmp(platform, "windows")) {
                free(title);
                free(platform);
                free(install_root);
                free(folder);
                free(selected);
                free(s);
                ms_json_free(j);
                return err("The installed Windows GOG game could not be resolved");
            }
            if (!ms_game_executable_override_save(home, "gog", s, folder, selected, error, sizeof(error))) {
                free(title);
                free(platform);
                free(install_root);
                free(folder);
                free(selected);
                free(s);
                ms_json_free(j);
                return err(error);
            }
            ms_json_writer_init(&response);
            ms_json_writer_object_begin(&response);
            ms_json_writer_key(&response, "ok");
            ms_json_writer_bool(&response, true);
            ms_json_writer_key(&response, "executablePath");
            ms_json_writer_string(&response, selected);
            ms_json_writer_object_end(&response);
            free(title);
            free(platform);
            free(install_root);
            free(folder);
            free(selected);
            free(s);
            ms_json_free(j);
            return ms_json_writer_take(&response);
        }
        if (!strcmp(action, "uninstall")) {
            char *root = NULL, *folder = NULL;
            ms_json* games = load_games(home);
            if (games) {
                for (size_t i = 0; i < ms_json_array_length(games); i++) {
                    char* candidate = field(ms_json_array_get(games, i), "productId", "");
                    if (!strcmp(candidate, s)) {
                        root = field(ms_json_array_get(games, i), "installRoot", "");
                        break;
                    }
                    free(candidate);
                }
            }
            if (root && *root)
                folder = gog_import_folder(root, s);
            if (folder && !safe_gog_install_path(folder, home)) {
                free(folder);
                free(root);
                ms_json_free(games);
                free(s);
                ms_json_free(j);
                return err("refusing to remove unsafe GOG install path");
            }
            if (folder && !remove_tree(folder)) {
                free(folder);
                free(root);
                ms_json_free(games);
                free(s);
                ms_json_free(j);
                return err("failed to remove GOG install folder");
            }
            if (!clear_gogdl_manifest(home, s)) {
                free(folder);
                free(root);
                ms_json_free(games);
                free(s);
                ms_json_free(j);
                return err("failed to clear GOG download manifest");
            }
            /* Only the game goes: the prefix, saves, sign-in and the library entry stay. */
            char* removed_game = mark_game_uninstalled(home, s);
            char* removed_path = folder ? strdup(folder) : NULL;
            free(folder);
            free(root);
            ms_json_free(games);
            if (!removed_game) {
                free(s);
                ms_json_free(j);
                free(removed_path);
                return err("game not found");
            }
            ms_json_writer response;
            free(s);
            ms_json_free(j);
            ms_json_writer_init(&response);
            ms_json_writer_object_begin(&response);
            ms_json_writer_key(&response, "ok");
            ms_json_writer_bool(&response, true);
            ms_json_writer_key(&response, "removedPath");
            if (removed_path)
                ms_json_writer_string(&response, removed_path);
            else
                ms_json_writer_null(&response);
            ms_json_writer_key(&response, "game");
            ms_json_writer_raw(&response, removed_game ? removed_game : "{}");
            ms_json_writer_object_end(&response);
            free(removed_game);
            free(removed_path);
            return ms_json_writer_take(&response);
        }
        if (!strcmp(action, "progress")) {
            char* result = gog_progress_json(home, s);
            free(s);
            ms_json_free(j);
            return result;
        }
        if (!strcmp(action, "stop")) {
            char* result = gog_stop_json(home, s);
            free(s);
            ms_json_free(j);
            return result;
        }
        if (!valid_product_id(s)) {
            free(s);
            ms_json_free(j);
            return err("invalid productId");
        }
        title = field(j, "title", s);
        if (!strcmp(action, "play") && !gogdl_available(home)) {
            free(s);
            free(title);
            ms_json_free(j);
            return err("gogdl binary not found; install it or set METALSHARP_GOGDL_BIN");
        }
        if (!strcmp(action, "play")) {
            char *folder = NULL, *install_root = NULL, *platform = NULL, *stored_title = NULL;
            char *engine = field(j, "engine", "auto"), *override_exe = NULL;
            pid_t launch_pid;
            char* log_path = NULL;
            if (!gog_launch_record(home, s, &stored_title, &platform, &install_root, &folder)) {
                free(stored_title);
                free(folder);
                free(install_root);
                free(platform);
                free(engine);
                free(s);
                free(title);
                ms_json_free(j);
                return err("game is not installed or imported");
            }
            free(title);
            title = stored_title;
            if (!platform || (strcmp(platform, "windows") && strcmp(platform, "osx") && strcmp(platform, "linux"))) {
                free(folder);
                free(install_root);
                free(platform);
                free(engine);
                free(s);
                free(title);
                ms_json_free(j);
                return err("platform must be windows, osx, or linux");
            }
            char* prefix = join(home, "bottles/gog-prefix/prefix");
            if (!strcmp(platform, "windows")) {
                int override_status;
                ms_steam_deploy_controller_input_shims(home, folder);
                override_status = ms_game_executable_override_load(home, "gog", s, folder, &override_exe);
                if (override_status < 0) {
                    free(prefix);
                    free(folder);
                    free(install_root);
                    free(platform);
                    free(engine);
                    free(s);
                    free(title);
                    ms_json_free(j);
                    return err("the saved game executable is no longer valid; choose it again");
                }
                if (override_status == 0)
                    override_exe = ms_witcher3_game_executable(folder);
            }
            if (!strcmp(platform, "windows"))
                (void)gog_stage_route(home, s, engine, override_exe, true);
            bool started = prefix && mkdir_p(prefix) &&
                           spawn_gogdl_launch(home, s, platform, folder, engine, override_exe, &launch_pid, &log_path);
            free(override_exe);
            if (!started) {
                free(prefix);
                free(folder);
                free(install_root);
                free(platform);
                free(engine);
                free(log_path);
                free(s);
                free(title);
                ms_json_free(j);
                return err("failed to start GOG launch");
            }
            gog_track_pid(s, launch_pid);
            raw = game_json_ex(s, title, "running", platform, install_root, folder, 0, launch_pid, log_path);
            bool ok = raw && append_game(home, raw);
            free(raw);
            if (!ok) {
                free(prefix);
                free(folder);
                free(install_root);
                free(platform);
                free(engine);
                free(log_path);
                free(s);
                free(title);
                ms_json_free(j);
                return err("failed to save GOG library");
            }
            ms_json_writer response;
            char* game = game_json_ex(s, title, "running", platform, install_root, folder, 0, launch_pid, log_path);
            ms_json_writer_init(&response);
            ms_json_writer_object_begin(&response);
            ms_json_writer_key(&response, "ok");
            ms_json_writer_bool(&response, true);
            ms_json_writer_key(&response, "pid");
            ms_json_writer_u64(&response, (unsigned)launch_pid);
            ms_json_writer_key(&response, "logPath");
            ms_json_writer_string(&response, log_path);
            ms_json_writer_key(&response, "winePrefix");
            ms_json_writer_string(&response, prefix);
            ms_json_writer_key(&response, "game");
            ms_json_writer_raw(&response, game ? game : "{}");
            ms_json_writer_object_end(&response);
            free(game);
            free(prefix);
            free(folder);
            free(install_root);
            free(platform);
            free(engine);
            free(log_path);
            free(s);
            free(title);
            ms_json_free(j);
            return ms_json_writer_take(&response);
        }
        if (!strcmp(action, "import")) {
            char* import_root = field(j, "installPath", "");
            if (*import_root) {
                char* folder = gog_import_folder(import_root, s);
                if (!folder) {
                    char message[512];
                    snprintf(message, sizeof(message), "goggame-%s.info not found under %s", s, import_root);
                    free(import_root);
                    free(s);
                    free(title);
                    ms_json_free(j);
                    return err(message);
                }
                if (!gogdl_available(home) || !run_gogdl_import(home, s, folder)) {
                    free(folder);
                    free(import_root);
                    free(s);
                    free(title);
                    ms_json_free(j);
                    return err("gogdl import failed");
                }
                raw = game_json_ex(s, title, "installed", "windows", import_root, folder, 0, 0, NULL);
                bool imported_ok = raw && append_game(home, raw);
                free(raw);
                if (!imported_ok) {
                    free(folder);
                    free(import_root);
                    free(s);
                    free(title);
                    ms_json_free(j);
                    return err("failed to save GOG library");
                }
                char* game = game_json_ex(s, title, "installed", "windows", import_root, folder, 0, 0, NULL);
                ms_json_writer response;
                ms_json_writer_init(&response);
                ms_json_writer_object_begin(&response);
                ms_json_writer_key(&response, "ok");
                ms_json_writer_bool(&response, true);
                ms_json_writer_key(&response, "game");
                ms_json_writer_raw(&response, game ? game : "{}");
                ms_json_writer_object_end(&response);
                free(game);
                free(folder);
                free(import_root);
                free(s);
                free(title);
                ms_json_free(j);
                return ms_json_writer_take(&response);
            }
            free(import_root);
            raw = game_json(s, title, "not_installed");
            bool ok = raw && append_game(home, raw);
            free(raw);
            if (!ok) {
                free(s);
                free(title);
                ms_json_free(j);
                return err("failed to save GOG library");
            }
        }
        if (!strcmp(action, "install")) {
            char* platform = field(j, "platform", "windows");
            char* install_root = field(j, "installPath", "");
            char default_root[2048];
            pid_t install_pid;
            char* log_path = NULL;
            if (!*install_root) {
                snprintf(default_root, sizeof(default_root), "%s/gog-games/%s", home, s);
                free(install_root);
                install_root = strdup(default_root);
            }
            char* language = field(j, "language", "");
            if (!platform || (strcmp(platform, "windows") && strcmp(platform, "osx") && strcmp(platform, "linux"))) {
                free(platform);
                free(install_root);
                free(language);
                free(s);
                free(title);
                ms_json_free(j);
                return err("platform must be windows, osx, or linux");
            }
            if (!gogdl_available(home)) {
                free(platform);
                free(install_root);
                free(language);
                free(s);
                free(title);
                ms_json_free(j);
                return err("gogdl binary not found; install it or set METALSHARP_GOGDL_BIN");
            }
            bool started = false;
            if (install_root && mkdir_p(install_root)) {
                char* existing_folder = gog_import_folder(install_root, s);
                /* A previous uninstall could have removed the files but left gogdl's
                 * product manifest behind.  Let gogdl build a fresh manifest when
                 * there is no intact installation to resume. */
                if (!existing_folder)
                    clear_gogdl_manifest(home, s);
                free(existing_folder);
                started = spawn_gogdl_download(home, s, platform, install_root, language, &install_pid, &log_path);
            }
            free(language);
            if (!started) {
                free(platform);
                free(install_root);
                free(log_path);
                free(s);
                free(title);
                ms_json_free(j);
                return err("failed to start GOG download");
            }
            gog_track_pid(s, install_pid);
            raw = game_json_ex(s, title, "downloading", platform, install_root, NULL, install_pid, 0, log_path);
            bool ok = raw && append_game(home, raw);
            free(raw);
            if (!ok) {
                free(platform);
                free(install_root);
                free(log_path);
                free(s);
                free(title);
                ms_json_free(j);
                return err("failed to save GOG library");
            }
            ms_json_writer response;
            char* game = game_json_ex(s, title, "downloading", platform, install_root, NULL, install_pid, 0, log_path);
            ms_json_writer_init(&response);
            ms_json_writer_object_begin(&response);
            ms_json_writer_key(&response, "ok");
            ms_json_writer_bool(&response, true);
            ms_json_writer_key(&response, "pid");
            ms_json_writer_u64(&response, (unsigned)install_pid);
            ms_json_writer_key(&response, "logPath");
            ms_json_writer_string(&response, log_path);
            ms_json_writer_key(&response, "game");
            ms_json_writer_raw(&response, game ? game : "{}");
            ms_json_writer_object_end(&response);
            free(game);
            free(platform);
            free(install_root);
            free(log_path);
            free(s);
            free(title);
            ms_json_free(j);
            return ms_json_writer_take(&response);
        }
        {
            char* result = single_game_json(home, s);
            free(s);
            free(title);
            ms_json_free(j);
            return result;
        }
    }
    ms_json_free(j);
    return strdup("{\"ok\":true}");
}
