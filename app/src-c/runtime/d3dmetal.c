#include "metalsharp_backend/d3dmetal.h"
#include "metalsharp_backend/host_os.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/json_writer.h"
#include "metalsharp_backend/steam.h"
#include "metalsharp_backend/steam_actions.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* GPTK 4.0 beta 3's D3DMetal (MetalSharp-Wine-x86_64.app) on macOS 27 and later, GPTK 3.0's (the same app) below
 * macOS 27; beta 2's from the bundles before them */
#define D3DMETAL_RUNTIME_GPTK3 "runtime/d3dmetal-gptk3"
#define D3DMETAL_RUNTIME_BETA3 "runtime/d3dmetal-gptk4-beta3"
#define D3DMETAL_RUNTIME_BETA2 "runtime/d3dmetal-gptk4-beta2"
#define D3DMETAL_RUNTIME       ms_d3dmetal_runtime(home)

static const char* gptk_route_dlls[] = {"d3d10.dll", "d3d11.dll",   "d3d12.dll",
                                        "dxgi.dll",  "nvapi64.dll", "nvngx-on-metalfx.dll"};
/* Staged with them where the runtime has it: GPTK 4.0 beta 3's D3D12 core */
static const char* gptk_optional_route_dlls[] = {"d3d12core.dll"};

static bool d3dmetal_runtime_installed(const char* home, const char* runtime) {
    char path[PATH_MAX];
    struct stat info;
    return home &&
           snprintf(path, sizeof(path), "%s/%s/external/D3DMetal.framework", home, runtime) < (int)sizeof(path) &&
           stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

const char* ms_d3dmetal_runtime(const char* home) {
    /* GPTK 4.0 beta 3's D3DMetal is macOS 27's; below it, GPTK 3.0's where the app carries it */
    if (ms_host_before_macos27() && d3dmetal_runtime_installed(home, D3DMETAL_RUNTIME_GPTK3))
        return D3DMETAL_RUNTIME_GPTK3;
    if (d3dmetal_runtime_installed(home, D3DMETAL_RUNTIME_BETA3))
        return D3DMETAL_RUNTIME_BETA3;
    return D3DMETAL_RUNTIME_BETA2;
}
typedef struct dstate {
    char id[129], name[256], game_dir[1024], game_exe[1024], error[256], last_launch_log[1024], last_launch_status[32],
        step[9][20];
    unsigned appid;
    unsigned last_launch_pid;
    bool ready;
    unsigned long long updated;
    struct dstate* next;
} dstate;
static dstate* states;
static void refresh_d3dmetal_state(const char* home, dstate* s);
static bool framework_ready(const char* framework);
static void step(ms_json_writer* w, const char* key, const char* value);
static unsigned long long now_ms(void) {
    return (unsigned long long)time(NULL) * 1000ULL;
}
static ms_json* parse(const unsigned char* b, size_t n) {
    char e[64];
    return ms_json_parse(b ? (const char*)b : "", b ? n : 0, e, sizeof(e));
}
static bool num(const ms_json* j, const char* k, unsigned long long* o) {
    long long n;
    bool ok = ms_json_as_i64(ms_json_object_get(j, k), &n) && n > 0;
    if (ok)
        *o = (unsigned long long)n;
    return ok;
}
static char* text(const ms_json* j, const char* a, const char* b) {
    char* s = NULL;
    if (!ms_json_as_string(ms_json_object_get(j, a), &s) && b)
        ms_json_as_string(ms_json_object_get(j, b), &s);
    return s;
}
static char* bad(const char* s) {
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
static dstate* find_state_memory(const char* id) {
    dstate* s;
    for (s = states; s; s = s->next)
        if (!strcmp(s->id, id))
            return s;
    return NULL;
}
static char* path_join(const char* a, const char* b) {
    size_t x = strlen(a), y = strlen(b);
    char* p = malloc(x + y + 2);
    if (!p)
        return NULL;
    snprintf(p, x + y + 2, "%s/%s", a, b);
    return p;
}

static bool mkdirs(const char* path) {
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

static bool file_ready(const char* path) {
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}

static bool framework_ready(const char* framework) {
    char* binary = framework ? path_join(framework, "Versions/A/D3DMetal") : NULL;
    char* resources = framework ? path_join(framework, "Resources") : NULL;
    char* version_resources = framework ? path_join(framework, "Versions/A/Resources") : NULL;
    {
        bool binary_ready = file_ready(binary);
        bool resources_ready = resources && access(resources, R_OK) == 0;
        bool version_resources_ready = version_resources && access(version_resources, R_OK) == 0;
        free(binary);
        free(resources);
        free(version_resources);
        return binary_ready && (resources_ready || version_resources_ready);
    }
}

static bool copy_file_checked(const char* source, const char* target) {
    FILE *in = fopen(source, "rb"), *out;
    unsigned char buffer[16384];
    size_t n;
    bool ok = false;
    if (!in)
        return false;
    out = fopen(target, "wb");
    if (!out)
        goto done;
    while ((n = fread(buffer, 1, sizeof(buffer), in)) > 0)
        if (fwrite(buffer, 1, n, out) != n)
            goto close_out;
    ok = ferror(in) == 0;
close_out:
    fclose(out);
done:
    fclose(in);
    return ok;
}

static char* read_file(const char* path) {
    FILE* f = fopen(path, "rb");
    long n;
    size_t got;
    char* s;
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
static void copy_field(char* dst, size_t n, const ms_json* j, const char* key, const char* fallback) {
    char* s = NULL;
    if (!ms_json_as_string(ms_json_object_get(j, key), &s))
        s = strdup(fallback);
    snprintf(dst, n, "%s", s ? s : "");
    free(s);
}
static dstate* load_state(const char* home, const char* id) {
    char *d = path_join(home, "d3dmetal-gptk/bottles"), *p, *raw;
    char e[64];
    ms_json* j;
    dstate* s;
    long long appid;
    bool ready;
    if (!d)
        return NULL;
    p = path_join(d, id);
    free(d);
    if (!p)
        return NULL;
    d = path_join(p, "state.json");
    free(p);
    raw = d ? read_file(d) : NULL;
    free(d);
    if (!raw)
        return NULL;
    j = ms_json_parse(raw, strlen(raw), e, sizeof(e));
    free(raw);
    if (!j || ms_json_type_of(j) != MS_JSON_OBJECT) {
        ms_json_free(j);
        return NULL;
    }
    s = calloc(1, sizeof(*s));
    if (!s) {
        ms_json_free(j);
        return NULL;
    }
    copy_field(s->id, sizeof(s->id), j, "bottle_id", id);
    copy_field(s->name, sizeof(s->name), j, "name", "D3DMetal Game");
    copy_field(s->game_dir, sizeof(s->game_dir), j, "game_dir", "");
    copy_field(s->game_exe, sizeof(s->game_exe), j, "game_exe", "");
    copy_field(s->error, sizeof(s->error), j, "last_error", "");
    copy_field(s->step[0], 20, j, "gptk_homebrew", "missing");
    copy_field(s->step[1], 20, j, "rosetta", "missing");
    copy_field(s->step[2], 20, j, "gptk_payload", "missing");
    copy_field(s->step[3], 20, j, "x64_redist", "missing");
    copy_field(s->step[4], 20, j, "seed", "missing");
    copy_field(s->step[5], 20, j, "gptk3", "missing");
    copy_field(s->last_launch_log, sizeof(s->last_launch_log), j, "last_launch_log", "");
    copy_field(s->last_launch_status, sizeof(s->last_launch_status), j, "last_launch_status", "");
    {
        long long launch_pid;
        if (ms_json_as_i64(ms_json_object_get(j, "last_launch_pid"), &launch_pid) && launch_pid > 0)
            s->last_launch_pid = (unsigned)launch_pid;
    }
    if (ms_json_as_i64(ms_json_object_get(j, "appid"), &appid) && appid > 0)
        s->appid = (unsigned)appid;
    if (ms_json_as_bool(ms_json_object_get(j, "play_ready"), &ready))
        s->ready = ready;
    if (ms_json_as_i64(ms_json_object_get(j, "updated_at"), &appid) && appid > 0)
        s->updated = (unsigned long long)appid;
    ms_json_free(j);
    s->next = states;
    states = s;
    return s;
}
static void step(ms_json_writer* w, const char* key, const char* value) {
    ms_json_writer_key(w, key);
    ms_json_writer_string(w, value);
}
static void state_json(ms_json_writer* w, const dstate* s) {
    ms_json_writer_object_begin(w);
    ms_json_writer_key(w, "schema");
    ms_json_writer_u64(w, 1);
    step(w, "bottle_id", s->id);
    ms_json_writer_key(w, "appid");
    ms_json_writer_u64(w, s->appid);
    step(w, "name", s->name);
    step(w, "game_dir", s->game_dir);
    ms_json_writer_key(w, "game_exe");
    if (s->game_exe[0])
        ms_json_writer_string(w, s->game_exe);
    else
        ms_json_writer_null(w);
    step(w, "gptk_homebrew", s->step[0]);
    step(w, "rosetta", s->step[1]);
    step(w, "gptk_payload", s->step[2]);
    step(w, "x64_redist", s->step[3]);
    step(w, "seed", s->step[4]);
    step(w, "gptk3", s->step[5]);
    ms_json_writer_key(w, "play_ready");
    ms_json_writer_bool(w, s->ready);
    ms_json_writer_key(w, "last_error");
    if (s->error[0])
        ms_json_writer_string(w, s->error);
    else
        ms_json_writer_null(w);
    ms_json_writer_key(w, "last_launch_pid");
    if (s->last_launch_pid)
        ms_json_writer_u64(w, s->last_launch_pid);
    else
        ms_json_writer_null(w);
    ms_json_writer_key(w, "last_launch_log");
    if (s->last_launch_log[0])
        ms_json_writer_string(w, s->last_launch_log);
    else
        ms_json_writer_null(w);
    ms_json_writer_key(w, "last_launch_status");
    if (s->last_launch_status[0])
        ms_json_writer_string(w, s->last_launch_status);
    else
        ms_json_writer_null(w);
    ms_json_writer_key(w, "updated_at");
    ms_json_writer_u64(w, s->updated);
    ms_json_writer_object_end(w);
}
static bool save_state(const char* home, const dstate* s) {
    char *d = path_join(home, "d3dmetal-gptk/bottles"), *p, *raw;
    FILE* f;
    ms_json_writer w;
    if (!d || !mkdirs(d)) {
        free(d);
        return false;
    }
    p = path_join(d, s->id);
    free(d);
    if (!p || !mkdirs(p)) {
        free(p);
        return false;
    }
    d = path_join(p, "state.json");
    free(p);
    if (!d)
        return false;
    ms_json_writer_init(&w);
    state_json(&w, s);
    raw = ms_json_writer_take(&w);
    f = fopen(d, "wb");
    if (!f || !raw || fputs(raw, f) < 0) {
        if (f)
            fclose(f);
        free(d);
        free(raw);
        return false;
    }
    fclose(f);
    free(d);
    free(raw);
    return true;
}

static bool persist_d3dmetal_manifest(const char* home, const dstate* s) {
    char* bottles = path_join(home, "bottles");
    char* directory = bottles ? path_join(bottles, s->id) : NULL;
    char* path = directory ? path_join(directory, "bottle.json") : NULL;
    char* raw = path ? read_file(path) : NULL;
    char error[64];
    ms_json* manifest = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    ms_json_writer writer;
    char* serialized = NULL;
    FILE* file = NULL;
    bool ok = false;
    if (!manifest || ms_json_type_of(manifest) != MS_JSON_OBJECT)
        goto done;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    for (size_t i = 0; i < ms_json_object_length(manifest); i++) {
        const char* key = ms_json_object_key_at(manifest, i);
        ms_json_writer_key(&writer, key);
        if (!strcmp(key, "runtime_profile"))
            ms_json_writer_string(&writer, "d3dmetal");
        else if (!strcmp(key, "preferred_pipeline"))
            ms_json_writer_string(&writer, "d3dmetal");
        else if (!strcmp(key, "arch"))
            ms_json_writer_string(&writer, "win64");
        else if (!strcmp(key, "game_install_path")) {
            if (s->game_dir[0])
                ms_json_writer_string(&writer, s->game_dir);
            else
                ms_json_writer_null(&writer);
        } else if (!strcmp(key, "health"))
            ms_json_writer_string(&writer, s->ready ? "ready" : "needs_repair");
        else if (!strcmp(key, "last_launch_pid")) {
            if (s->last_launch_pid)
                ms_json_writer_u64(&writer, s->last_launch_pid);
            else
                ms_json_writer_null(&writer);
        } else if (!strcmp(key, "last_launch_status")) {
            if (s->last_launch_status[0])
                ms_json_writer_string(&writer, s->last_launch_status);
            else
                ms_json_writer_null(&writer);
        } else {
            char* value = ms_json_stringify(ms_json_object_value_at(manifest, i));
            ms_json_writer_raw(&writer, value ? value : "null");
            free(value);
        }
    }
    if (s->game_dir[0] && !ms_json_object_get(manifest, "game_install_path")) {
        ms_json_writer_key(&writer, "game_install_path");
        ms_json_writer_string(&writer, s->game_dir);
    }
    ms_json_writer_object_end(&writer);
    serialized = ms_json_writer_take(&writer);
    file = path ? fopen(path, "wb") : NULL;
    if (file && serialized && fputs(serialized, file) >= 0)
        ok = true;
done:
    if (file)
        fclose(file);
    free(serialized);
    ms_json_free(manifest);
    free(raw);
    free(bottles);
    free(directory);
    free(path);
    return ok;
}
static dstate* state_for(const char* home, const char* id) {
    dstate* s = find_state_memory(id);
    if (s)
        return s;
    s = load_state(home, id);
    if (s) {
        /* Executable-discovery rules can be corrected after a bottle was saved.
         * Refresh persisted Steam bottles rather than retaining a stale
         * recursive fallback (such as an anti-cheat service executable). */
        char* detected = s->appid ? ms_steam_d3dmetal_game_executable(home, s->appid) : NULL;
        if (detected && strcmp(s->game_exe, detected)) {
            snprintf(s->game_exe, sizeof(s->game_exe), "%s", detected);
            (void)save_state(home, s);
        }
        free(detected);
        return s;
    }
    {
        char* bottles = path_join(home, "bottles");
        char* directory = bottles ? path_join(bottles, id) : NULL;
        char* path = directory ? path_join(directory, "bottle.json") : NULL;
        char* raw = path ? read_file(path) : NULL;
        char error[64];
        ms_json* manifest = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
        char* profile = NULL;
        char* preferred = NULL;
        long long appid = 0;
        if (manifest && ms_json_type_of(manifest) == MS_JSON_OBJECT &&
            ms_json_as_i64(ms_json_object_get(manifest, "steam_app_id"), &appid) && appid > 0 &&
            ((ms_json_as_string(ms_json_object_get(manifest, "runtime_profile"), &profile) &&
              !strcmp(profile, "d3dmetal")) ||
             (ms_json_as_string(ms_json_object_get(manifest, "preferred_pipeline"), &preferred) &&
              !strcmp(preferred, "d3dmetal")))) {
            s = calloc(1, sizeof(*s));
            if (s) {
                snprintf(s->id, sizeof(s->id), "%s", id);
                s->appid = (unsigned)appid;
                copy_field(s->name, sizeof(s->name), manifest, "name", "D3DMetal Game");
                copy_field(s->game_dir, sizeof(s->game_dir), manifest, "game_install_path", "");
                if (!s->game_dir[0]) {
                    char* detected_dir = ms_steam_game_dir(home, (unsigned)appid);
                    if (detected_dir) {
                        snprintf(s->game_dir, sizeof(s->game_dir), "%s", detected_dir);
                        free(detected_dir);
                    }
                }
                {
                    char* detected = ms_steam_d3dmetal_game_executable(home, s->appid);
                    snprintf(s->game_exe, sizeof(s->game_exe), "%s", detected ? detected : "");
                    free(detected);
                }
                refresh_d3dmetal_state(home, s);
                s->next = states;
                states = s;
            }
        }
        free(profile);
        free(preferred);
        ms_json_free(manifest);
        free(raw);
        free(bottles);
        free(directory);
        free(path);
    }
    return s;
}

static dstate* state_from_steam_app(const char* home, unsigned long long appid, const char* id) {
    char* game_dir = ms_steam_game_dir(home, (unsigned)appid);
    dstate* s;
    if (!game_dir)
        return NULL;
    s = calloc(1, sizeof(*s));
    if (!s) {
        free(game_dir);
        return NULL;
    }
    snprintf(s->id, sizeof(s->id), "%s", id);
    s->appid = (unsigned)appid;
    snprintf(s->name, sizeof(s->name), "Game %llu", appid);
    snprintf(s->game_dir, sizeof(s->game_dir), "%s", game_dir);
    {
        char* detected = ms_steam_d3dmetal_game_executable(home, s->appid);
        snprintf(s->game_exe, sizeof(s->game_exe), "%s", detected ? detected : "");
        free(detected);
    }
    free(game_dir);
    refresh_d3dmetal_state(home, s);
    s->next = states;
    states = s;
    save_state(home, s);
    return s;
}

static bool d3dmetal_game_local_ready(const char* home, const dstate* s) {
    char* slash;
    char* dir;
    char* local_exe;
    bool ok = false;
    if (!s || !s->game_exe[0])
        return false;
    local_exe = s->appid == 8500 ? ms_steam_d3dmetal_game_local_executable(home, s->appid) : strdup(s->game_exe);
    /* EVE's launcher is 32-bit and only bootstraps the separately downloaded
     * 64-bit client. Before that client exists, the Steam handoff can still
     * start the launcher without local D3DMetal DLL staging. */
    if (!local_exe)
        return s->appid == 8500 && file_ready(s->game_exe);
    dir = strdup(local_exe);
    free(local_exe);
    if (!dir)
        return false;
    slash = strrchr(dir, '/');
    if (!slash)
        goto done;
    *slash = '\0';
    ok = true;
    for (size_t i = 0; ok && i < sizeof(gptk_route_dlls) / sizeof(gptk_route_dlls[0]); i++) {
        char* path = path_join(dir, gptk_route_dlls[i]);
        ok = file_ready(path);
        free(path);
    }
done:
    free(dir);
    return ok;
}

static bool stage_d3dmetal_game_local(const char* home, dstate* s) {
    char* local_exe;
    char* dir;
    char* slash;
    bool ok = false;
    /* A bottle can be saved before Steam finishes library discovery. Resolve
     * the path at the staging boundary so save/reopen never loses its route. */
    if (s && !s->game_exe[0] && s->appid) {
        char* detected_dir = ms_steam_game_dir(home, s->appid);
        if (detected_dir) {
            char* detected_exe = ms_steam_d3dmetal_game_executable(home, s->appid);
            snprintf(s->game_dir, sizeof(s->game_dir), "%s", detected_dir);
            snprintf(s->game_exe, sizeof(s->game_exe), "%s", detected_exe ? detected_exe : "");
            free(detected_exe);
            free(detected_dir);
        }
    }
    if (!s || !s->game_exe[0])
        return false;
    local_exe = s->appid == 8500 ? ms_steam_d3dmetal_game_local_executable(home, s->appid) : strdup(s->game_exe);
    if (!local_exe)
        return s->appid == 8500 && file_ready(s->game_exe);
    dir = strdup(local_exe);
    if (!dir) {
        free(local_exe);
        return false;
    }
    /* Match normal Steam route changes: remove only exact MetalSharp artifacts
     * from the previous pipeline before deploying this route. */
    ms_steam_cleanup_route_dlls(home, "d3dmetal", s->game_dir, local_exe);
    free(local_exe);
    slash = strrchr(dir, '/');
    if (!slash)
        goto done;
    *slash = '\0';
    ok = true;
    for (size_t i = 0; ok && i < sizeof(gptk_route_dlls) / sizeof(gptk_route_dlls[0]); i++) {
        char source[PATH_MAX];
        char* target;
        snprintf(source, sizeof(source), "%s/%s/wine/x86_64-windows/%s", home, D3DMETAL_RUNTIME, gptk_route_dlls[i]);
        target = path_join(dir, gptk_route_dlls[i]);
        ok = file_ready(source) && target && copy_file_checked(source, target);
        free(target);
    }
    for (size_t i = 0; ok && i < sizeof(gptk_optional_route_dlls) / sizeof(gptk_optional_route_dlls[0]); i++) {
        char source[PATH_MAX];
        char* target;
        snprintf(source, sizeof(source), "%s/%s/wine/x86_64-windows/%s", home, D3DMETAL_RUNTIME,
                 gptk_optional_route_dlls[i]);
        target = file_ready(source) ? path_join(dir, gptk_optional_route_dlls[i]) : NULL;
        if (target)
            ok = copy_file_checked(source, target);
        free(target);
    }
done:
    free(dir);
    return ok;
}

static bool d3dmetal_runtime_ready(const char* home) {
    char framework_relative[PATH_MAX];
    char* framework;
    snprintf(framework_relative, sizeof(framework_relative), "%s/external/D3DMetal.framework", D3DMETAL_RUNTIME);
    framework = path_join(home, framework_relative);
    bool ok = framework_ready(framework);
    for (size_t i = 0; ok && i < sizeof(gptk_route_dlls) / sizeof(gptk_route_dlls[0]); i++) {
        char relative[PATH_MAX];
        char* payload;
        snprintf(relative, sizeof(relative), "%s/wine/x86_64-windows/%s", D3DMETAL_RUNTIME, gptk_route_dlls[i]);
        payload = path_join(home, relative);
        ok = file_ready(payload);
        free(payload);
    }
    free(framework);
    return ok;
}

static void refresh_d3dmetal_state(const char* home, dstate* s) {
    bool runtime = d3dmetal_runtime_ready(home);
    snprintf(s->step[0], 20, "%s", runtime ? "installed" : "missing");
    snprintf(s->step[1], 20, "%s", runtime && d3dmetal_game_local_ready(home, s) ? "seeded" : "missing");
    s->ready = runtime && !strcmp(s->step[1], "seeded");
}

static void actions_json(ms_json_writer* w, const dstate* s) {
    const char* ids[] = {"repair_gptk_payload", "seed_prefix", "play_d3dmetal"};
    const char* labels[] = {"Verify bundled D3DMetal payload", "Stage D3DMetal DLLs", "Play D3DMetal"};
    const char* steps[] = {"bundled_payload", "game_local_dlls", "play_ready"};
    ms_json_writer_array_begin(w);
    for (size_t i = 0; i < 3; i++) {
        const char* sv = i < 2 ? s->step[i] : (s->ready ? "installed" : "missing");
        ms_json_writer_object_begin(w);
        step(w, "id", ids[i]);
        step(w, "label", labels[i]);
        ms_json_writer_key(w, "enabled");
        ms_json_writer_bool(w, i == 2 ? s->ready : strcmp(sv, "installed") != 0 && strcmp(sv, "seeded") != 0);
        step(w, "state", sv);
        step(w, "detail", steps[i]);
        ms_json_writer_object_end(w);
    }
    ms_json_writer_array_end(w);
}
static bool resolve_id(const ms_json* j, char* id, size_t n, unsigned long long* appid) {
    char* s = NULL;
    const ms_json* v = ms_json_object_get(j, "bottleId");
    if (!v)
        v = ms_json_object_get(j, "bottle_id");
    if (v)
        ms_json_as_string(v, &s);
    if (s && s[0])
        snprintf(id, n, "%s", s);
    else if (num(j, "appid", appid))
        snprintf(id, n, "steam_%llu", *appid);
    else {
        free(s);
        return false;
    }
    if (!*appid) {
        const ms_json* a = ms_json_object_get(j, "appid");
        if (a)
            num(j, "appid", appid);
    }
    free(s);
    return id[0] && strlen(id) <= 128;
}

static bool ensure_d3dmetal_bottle_manifest(const char* home, const char* id, unsigned long long appid,
                                            const char* name, const char* game_dir) {
    char* bottles = path_join(home, "bottles");
    char* directory = bottles ? path_join(bottles, id) : NULL;
    char* path = directory ? path_join(directory, "bottle.json") : NULL;
    bool ok = false;
    FILE* file;
    ms_json_writer writer;
    char* serialized;
    if (!home || !id || strstr(id, "..") || strchr(id, '/') || !directory || !path)
        goto done;
    if (access(path, R_OK) == 0) {
        ok = true;
        goto done;
    }
    if (!mkdirs(directory))
        goto done;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    step(&writer, "id", id);
    step(&writer, "name", name && name[0] ? name : "D3DMetal Game");
    ms_json_writer_key(&writer, "custom_name");
    ms_json_writer_null(&writer);
    step(&writer, "bottle_type", "steam");
    ms_json_writer_key(&writer, "steam_app_id");
    ms_json_writer_u64(&writer, appid);
    {
        char* prefix = path_join(home, "prefix-steam");
        step(&writer, "prefix_path", prefix ? prefix : "");
        free(prefix);
    }
    step(&writer, "arch", "win64");
    step(&writer, "runtime_profile", "d3dmetal");
    step(&writer, "preferred_pipeline", "d3dmetal");
    ms_json_writer_key(&writer, "installed_components");
    ms_json_writer_array_begin(&writer);
    ms_json_writer_array_end(&writer);
    ms_json_writer_key(&writer, "game_install_path");
    ms_json_writer_string(&writer, game_dir ? game_dir : "");
    ms_json_writer_key(&writer, "runtime_assets");
    ms_json_writer_array_begin(&writer);
    ms_json_writer_array_end(&writer);
    ms_json_writer_key(&writer, "installed_app_detections");
    ms_json_writer_array_begin(&writer);
    ms_json_writer_array_end(&writer);
    step(&writer, "health", "needs_repair");
    ms_json_writer_key(&writer, "last_launch_log");
    ms_json_writer_null(&writer);
    ms_json_writer_key(&writer, "last_launch_pid");
    ms_json_writer_null(&writer);
    ms_json_writer_key(&writer, "last_launch_status");
    ms_json_writer_null(&writer);
    ms_json_writer_object_end(&writer);
    serialized = ms_json_writer_take(&writer);
    file = serialized ? fopen(path, "wb") : NULL;
    if (file && fputs(serialized, file) >= 0)
        ok = true;
    if (file)
        fclose(file);
    free(serialized);
done:
    free(bottles);
    free(directory);
    free(path);
    return ok;
}

char* ms_d3dmetal_json(const char* home, const char* action, const unsigned char* body, size_t len, int* status) {
    ms_json* j = parse(body, len);
    char id[129] = {0}, *s, *game;
    unsigned long long appid = 0;
    dstate* st;
    ms_json_writer w;
    char* o;
    if (status)
        *status = 200;
    if (!j || ms_json_type_of(j) != MS_JSON_OBJECT) {
        ms_json_free(j);
        return bad("invalid JSON body");
    }
    if (!strcmp(action, "save")) {
        if (!num(j, "appid", &appid)) {
            ms_json_free(j);
            return bad("appid required");
        }
        if (!resolve_id(j, id, sizeof(id), &appid)) {
            ms_json_free(j);
            return bad("appid or bottleId required");
        }
        game = text(j, "gameDir", "game_dir");
        if (!game || !game[0]) {
            free(game);
            game = ms_steam_game_dir(home, (unsigned)appid);
        }
        /* Library discovery can lag behind a bottle edit. Save the requested
         * pipeline now and leave staging pending; status/play will resolve the
         * Steam install path when it becomes available. */
        if (!game)
            game = strdup("");
        if (!game) {
            ms_json_free(j);
            return bad("out of memory while saving D3DMetal bottle");
        }
        s = text(j, "name", NULL);
        if (!ensure_d3dmetal_bottle_manifest(home, id, appid, s, game)) {
            free(s);
            free(game);
            ms_json_free(j);
            return bad("D3DMetal bottle manifest could not be created");
        }
        free(s);
        st = state_for(home, id);
        if (!st) {
            st = calloc(1, sizeof(*st));
            st->next = states;
            states = st;
        }
        snprintf(st->id, sizeof(st->id), "%s", id);
        st->appid = (unsigned)appid;
        s = text(j, "name", NULL);
        snprintf(st->name, sizeof(st->name), "%s", s && s[0] ? s : "D3DMetal Game");
        free(s);
        snprintf(st->game_dir, sizeof(st->game_dir), "%s", game);
        if (game[0]) {
            char* detected = ms_steam_d3dmetal_game_executable(home, st->appid);
            snprintf(st->game_exe, sizeof(st->game_exe), "%s", detected ? detected : "");
            free(detected);
        } else {
            st->game_exe[0] = '\0';
        }
        /* Saving a resolved bottle performs the same route staging as play.
         * This makes the saved override immediately durable instead of leaving
         * a surprise "Stage D3DMetal DLLs" action after reopening it. */
        if (d3dmetal_runtime_ready(home) && st->game_exe[0])
            (void)stage_d3dmetal_game_local(home, st);
        refresh_d3dmetal_state(home, st);
        st->updated = now_ms();
        save_state(home, st);
        persist_d3dmetal_manifest(home, st);
        free(game);
        ms_json_free(j);
        goto respond_state;
    }
    if (!resolve_id(j, id, sizeof(id), &appid)) {
        ms_json_free(j);
        return bad("appid or bottleId required");
    }
    st = state_for(home, id);
    if (!st && appid > 0) {
        char canonical_id[129];
        snprintf(canonical_id, sizeof(canonical_id), "steam_%llu", appid);
        st = state_for(home, canonical_id);
        if (!st)
            st = state_from_steam_app(home, appid, canonical_id);
        if (st)
            snprintf(id, sizeof(id), "%s", canonical_id);
    }
    if (!st) {
        ms_json_free(j);
        {
            char e[220];
            snprintf(e, sizeof(e), "D3DMetal GPTK state not found for %s", id);
            return bad(e);
        }
    }
    if (!strcmp(action, "status")) {
        refresh_d3dmetal_state(home, st);
        st->updated = now_ms();
        save_state(home, st);
        persist_d3dmetal_manifest(home, st);
        ms_json_free(j);
        goto respond_state;
    }
    if (!strcmp(action, "repair-gptk-payload")) {
        if (!d3dmetal_runtime_ready(home)) {
            ms_json_free(j);
            return bad("The bundled D3DMetal payload is incomplete; repair the MetalSharp runtime installation");
        }
        snprintf(st->step[0], 20, "installed");
    } else if (!strcmp(action, "seed-prefix")) {
        if (!d3dmetal_runtime_ready(home) || !stage_d3dmetal_game_local(home, st)) {
            ms_json_free(j);
            return bad("Could not stage the bundled D3DMetal DLLs beside the game executable");
        }
        snprintf(st->step[1], 20, "seeded");
    } else if (!strcmp(action, "play")) {
        /* Refresh game-local payloads on every launch, so runtime updates take
         * effect without leaving a stale GPTK/Homebrew dependency behind. */
        if (!d3dmetal_runtime_ready(home) || !stage_d3dmetal_game_local(home, st)) {
            ms_json_free(j);
            return bad("Could not update the D3DMetal DLLs beside the game executable");
        }
        refresh_d3dmetal_state(home, st);
        if (!st->ready) {
            free(j);
            return bad("D3DMetal bottle is not ready to play");
        }
        free(j);
        {
            int launch_status = 500;
            o = ms_steam_launch_d3dmetal_json(home, st->appid, st->id, st->game_exe, &launch_status);
            if (status)
                *status = launch_status;
            if (!o)
                return bad("D3DMetal launch failed");
            if (launch_status < 400) {
                char launch_error[64];
                ms_json* launch = ms_json_parse(o, strlen(o), launch_error, sizeof(launch_error));
                long long launch_pid = 0;
                if (launch && ms_json_as_i64(ms_json_object_get(launch, "pid"), &launch_pid) && launch_pid > 0) {
                    st->last_launch_pid = (unsigned)launch_pid;
                    snprintf(st->last_launch_status, sizeof(st->last_launch_status), "running");
                    st->updated = now_ms();
                    save_state(home, st);
                    persist_d3dmetal_manifest(home, st);
                }
                ms_json_free(launch);
            }
            ms_json_writer_init(&w);
            ms_json_writer_object_begin(&w);
            ms_json_writer_key(&w, "ok");
            ms_json_writer_bool(&w, launch_status < 400);
            ms_json_writer_key(&w, "launch");
            if (launch_status < 400)
                ms_json_writer_raw(&w, o);
            else
                ms_json_writer_null(&w);
            ms_json_writer_object_end(&w);
            free(o);
            return ms_json_writer_take(&w);
        }
    } else {
        free(j);
        return bad("unknown D3DMetal action");
    }
    st->ready = !strcmp(st->step[0], "installed") && !strcmp(st->step[1], "installed") &&
                !strcmp(st->step[2], "updated") && !strcmp(st->step[3], "installed") && !strcmp(st->step[4], "seeded");
    st->updated = now_ms();
    save_state(home, st);
    persist_d3dmetal_manifest(home, st);
    free(j);
respond_state:
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    ms_json_writer_key(&w, "state");
    state_json(&w, st);
    ms_json_writer_key(&w, "actions");
    actions_json(&w, st);
    ms_json_writer_object_end(&w);
    o = ms_json_writer_take(&w);
    return o;
}
