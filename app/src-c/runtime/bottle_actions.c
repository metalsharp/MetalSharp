#include "metalsharp_backend/bottle_actions.h"
#include "metalsharp_backend/bottles.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/json_writer.h"
#include "metalsharp_backend/setup.h"
#include "metalsharp_backend/steam.h"
#include "metalsharp_backend/steam_actions.h"
#include "metalsharp_backend/wine_runtime.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char* fail(const char* s) {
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
    char* p = malloc(x + y + 2);
    if (p)
        snprintf(p, x + y + 2, "%s/%s", a, b);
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
static char* id_from(const unsigned char* b, size_t n) {
    char e[64];
    ms_json* j = ms_json_parse(b ? (const char*)b : "", b ? n : 0, e, sizeof(e));
    char* s = NULL;
    const ms_json* v = j ? ms_json_object_get(j, "id") : NULL;
    if (v)
        ms_json_as_string(v, &s);
    ms_json_free(j);
    return s;
}
static char* manifest(const char* home, const char* id) {
    char *dir, *p, *raw;
    FILE* f;
    long n;
    size_t got;
    if (!id || strstr(id, "..") || strchr(id, '/'))
        return NULL;
    dir = join(home, "bottles");
    p = dir ? join(dir, id) : NULL;
    free(dir);
    dir = p ? p : NULL;
    p = dir ? join(dir, "bottle.json") : NULL;
    free(dir);
    f = p ? fopen(p, "rb") : NULL;
    if (!f || fseek(f, 0, SEEK_END) != 0) {
        if (f)
            fclose(f);
        free(p);
        return NULL;
    }
    n = ftell(f);
    if (n < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        free(p);
        return NULL;
    }
    raw = malloc((size_t)n + 1);
    if (!raw) {
        fclose(f);
        free(p);
        return NULL;
    }
    got = fread(raw, 1, (size_t)n, f);
    fclose(f);
    free(p);
    raw[got] = 0;
    return raw;
}
static const char* profile_arch(const char* profile) {
    if (!strcmp(profile, "dxmt_32") || !strcmp(profile, "dxvk_32") || !strcmp(profile, "d3d9_32") ||
        !strcmp(profile, "m10_32") ||
        !strcmp(profile, "m11_32") || !strcmp(profile, "win32_dotnet"))
        return "win32";
    if (!strcmp(profile, "dxmt") || !strcmp(profile, "m10") ||
        !strcmp(profile, "m11") || !strcmp(profile, "vkd3d") ||
        !strcmp(profile, "d3dmetal") || !strcmp(profile, "dotnet") || !strcmp(profile, "fna_arm64") ||
        !strcmp(profile, "fna_x86"))
        return "win64";
    return "wow64";
}
static const char* pipeline_profile(const char* pipeline) {
    if (!strcmp(pipeline, "m9") || !strcmp(pipeline, "dxvk") || !strcmp(pipeline, "d3d9"))
        return "d3d9";
    if (!strcmp(pipeline, "dxvk_32") || !strcmp(pipeline, "d3d9_32"))
        return "d3d9";
    if (!strcmp(pipeline, "m10") || !strcmp(pipeline, "m11") || !strcmp(pipeline, "dxmt"))
        return "dxmt";
    if (!strcmp(pipeline, "m10_32") || !strcmp(pipeline, "m11_32") || !strcmp(pipeline, "dxmt_32"))
        return "dxmt_32";
    if (!strcmp(pipeline, "vkd3d"))
        return "vkd3d";
    if (!strcmp(pipeline, "d3dmetal"))
        return "d3dmetal";
    if (!strcmp(pipeline, "fna_arm64"))
        return "fna_arm64";
    return "plain";
}
static char* rewrite_manifest(const char* home, const char* id, const ms_json* request) {
    char *old = manifest(home, id), *path, *dir, *serial;
    char e[96];
    ms_json* j;
    ms_json_writer w;
    FILE* f;
    if (!old)
        return NULL;
    j = ms_json_parse(old, strlen(old), e, sizeof(e));
    free(old);
    if (!j || ms_json_type_of(j) != MS_JSON_OBJECT) {
        ms_json_free(j);
        return NULL;
    }
    char *name = NULL, *preferred = NULL, *detected_game_dir = NULL;
    long long appid = 0;
    bool wrote_game_dir = false;
    if (ms_json_as_i64(ms_json_object_get(j, "steam_app_id"), &appid) && appid > 0 && appid <= 0xffffffffLL)
        detected_game_dir = ms_steam_game_dir(home, (unsigned)appid);
    ms_json_as_string(ms_json_object_get(request, "name"), &name);
    ms_json_as_string(ms_json_object_get(request, "preferredPipeline"), &preferred);
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    for (size_t k = 0; k < ms_json_object_length(j); k++) {
        const char* key = ms_json_object_key_at(j, k);
        ms_json_writer_key(&w, key);
        if (!strcmp(key, "game_install_path") && detected_game_dir) {
            ms_json_writer_string(&w, detected_game_dir);
            wrote_game_dir = true;
        } else if (name && !strcmp(key, "name")) {
            ms_json_writer_string(&w, name);
        } else if (preferred && !strcmp(key, "preferred_pipeline")) {
            ms_json_writer_string(&w, preferred);
        } else if (preferred && !strcmp(key, "runtime_profile")) {
            ms_json_writer_string(&w, pipeline_profile(preferred));
        } else if (preferred && !strcmp(key, "arch")) {
            ms_json_writer_string(&w, profile_arch(pipeline_profile(preferred)));
        } else if (preferred && !strcmp(key, "health")) {
            ms_json_writer_string(&w, "needs_repair");
        } else if (!strcmp(key, "updated_at")) {
            char stamp[32];
            snprintf(stamp, sizeof(stamp), "%llu", (unsigned long long)time(NULL));
            ms_json_writer_string(&w, stamp);
        } else {
            char* v = ms_json_stringify(ms_json_object_value_at(j, k));
            ms_json_writer_raw(&w, v ? v : "null");
            free(v);
        }
    }
    if (detected_game_dir && !wrote_game_dir) {
        ms_json_writer_key(&w, "game_install_path");
        ms_json_writer_string(&w, detected_game_dir);
    }
    ms_json_writer_object_end(&w);
    serial = ms_json_writer_take(&w);
    dir = join(home, "bottles");
    path = dir ? join(dir, id) : NULL;
    free(dir);
    dir = path ? join(path, "bottle.json") : NULL;
    free(path);
    if (dir) {
        f = fopen(dir, "wb");
        if (f && serial && fputs(serial, f) >= 0)
            fclose(f);
        else {
            if (f)
                fclose(f);
            free(serial);
            serial = NULL;
        }
        free(dir);
    }
    free(name);
    free(preferred);
    free(detected_game_dir);
    ms_json_free(j);
    return serial;
}
static bool copy_component_file(const char* source, const char* target) {
    FILE *in = fopen(source, "rb"), *out = NULL;
    unsigned char buffer[8192];
    size_t n;
    bool ok = false;
    if (!in)
        return false;
    out = fopen(target, "wb");
    if (!out)
        goto done;
    while ((n = fread(buffer, 1, sizeof(buffer), in)) > 0)
        if (fwrite(buffer, 1, n, out) != n)
            goto done;
    ok = ferror(in) == 0;
done:
    if (out)
        fclose(out);
    fclose(in);
    return ok;
}

static bool vcpp_prefix_ready(const char* prefix) {
    const char* x64[] = {"vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll"};
    const char* x86[] = {"vcruntime140.dll", "msvcp140.dll"};
    char* system32 = join(prefix, "drive_c/windows/system32");
    char* syswow64 = join(prefix, "drive_c/windows/syswow64");
    bool ready = system32 && syswow64;
    for (size_t i = 0; ready && i < sizeof(x64) / sizeof(x64[0]); i++) {
        char* path = join(system32, x64[i]);
        struct stat info;
        ready = path && stat(path, &info) == 0 && info.st_size > 10000;
        free(path);
    }
    for (size_t i = 0; ready && i < sizeof(x86) / sizeof(x86[0]); i++) {
        char* path = join(syswow64, x86[i]);
        struct stat info;
        ready = path && stat(path, &info) == 0 && info.st_size > 10000;
        free(path);
    }
    free(system32);
    free(syswow64);
    return ready;
}

static bool seed_vcpp_runtime_dlls(const char* home, const char* prefix) {
    const char* x64_required[] = {"vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll"};
    const char* x86_required[] = {"vcruntime140.dll", "msvcp140.dll"};
    const char* seed_names[] = {"concrt140.dll",       "msvcp140.dll",       "msvcp140_1.dll",
                                "msvcp140_2.dll",       "msvcp140_atomic_wait.dll", "msvcp140_codecvt_ids.dll",
                                "vcomp140.dll",         "vcruntime140.dll",   "vcruntime140_1.dll"};
    char *x64_source = join(home, "runtime/wine/lib/wine/x86_64-windows"),
         *x86_source = join(home, "runtime/wine/lib/wine/i386-windows"),
         *system32 = join(prefix, "drive_c/windows/system32"), *syswow64 = join(prefix, "drive_c/windows/syswow64");
    bool ok = x64_source && x86_source && system32 && syswow64 && mkdir_p(system32) && mkdir_p(syswow64);
    for (size_t i = 0; ok && i < sizeof(x64_required) / sizeof(x64_required[0]); i++) {
        char* source = join(x64_source, x64_required[i]);
        ok = source && access(source, R_OK) == 0;
        free(source);
    }
    for (size_t i = 0; ok && i < sizeof(x86_required) / sizeof(x86_required[0]); i++) {
        char* source = join(x86_source, x86_required[i]);
        ok = source && access(source, R_OK) == 0;
        free(source);
    }
    for (size_t i = 0; ok && i < sizeof(seed_names) / sizeof(seed_names[0]); i++) {
        char *source = join(x64_source, seed_names[i]), *target = join(system32, seed_names[i]);
        if (source && access(source, R_OK) == 0)
            ok = copy_component_file(source, target);
        free(source);
        free(target);
        source = join(x86_source, seed_names[i]);
        target = join(syswow64, seed_names[i]);
        if (source && access(source, R_OK) == 0)
            ok = ok && copy_component_file(source, target);
        free(source);
        free(target);
    }
    free(x64_source);
    free(x86_source);
    free(system32);
    free(syswow64);
    return ok;
}

static char* seed_vcpp_for_steam_bottle(const char* home, const char* id) {
    char *raw = manifest(home, id), *prefix = NULL, *pipeline = NULL;
    char error[96];
    ms_json* j;
    if (!raw)
        return NULL;
    j = ms_json_parse(raw, strlen(raw), error, sizeof(error));
    free(raw);
    if (!j || ms_json_type_of(j) != MS_JSON_OBJECT)
        goto done;
    ms_json_as_string(ms_json_object_get(j, "prefix_path"), &prefix);
    ms_json_as_string(ms_json_object_get(j, "preferred_pipeline"), &pipeline);
    /* MetalSharp Wine runs the VC++ 2022 installers in the prefix instead of copying x86_64 DLLs
     * into its ARM64X system32. A prefix the x86_64 Wine built is backed up first. */
    if (prefix && ms_wine_is_fex()) {
        char error_text[512];
        if (!ms_wine_fex_convert_prefix(home, prefix, error_text, sizeof(error_text))) {
            free(prefix);
            free(pipeline);
            ms_json_free(j);
            return strdup(error_text);
        }
        goto done;
    }
    if (!prefix || (pipeline && !strcmp(pipeline, "d3dmetal")) || vcpp_prefix_ready(prefix))
        goto done;
    if (!seed_vcpp_runtime_dlls(home, prefix)) {
        char* failure = strdup("VC++ x64/x86 runtime DLLs were not available while saving the bottle");
        free(prefix);
        free(pipeline);
        ms_json_free(j);
        return failure;
    }
done:
    free(prefix);
    free(pipeline);
    ms_json_free(j);
    return NULL;
}

static bool valid_bottle_id(const char* id) {
    size_t n;
    if (!id || (n = strlen(id)) == 0 || n > 128)
        return false;
    for (size_t i = 0; i < n; i++)
        if (!(isalnum((unsigned char)id[i]) || id[i] == '_' || id[i] == '-'))
            return false;
    return true;
}

/* The Steam library can expose an installed game before its per-game bottle
 * manifest exists.  Route edits use the stable steam_<appid> id, so create
 * that manifest on first save instead of requiring a launch first. */
static bool steam_appid_from_bottle_id(const char* id, unsigned* appid) {
    const char* number;
    char* end;
    unsigned long value;
    if (!id || strncmp(id, "steam_", 6) != 0 || !id[6])
        return false;
    number = id + 6;
    errno = 0;
    value = strtoul(number, &end, 10);
    if (errno || end == number || *end || value == 0 || value > 0xffffffffUL)
        return false;
    *appid = (unsigned)value;
    return true;
}
char* ms_bottle_action_json(const char* home, const char* action, const unsigned char* body, size_t len, int* status) {
    char *id, *o, *updated, *existing, *vcpp_error, *route_error;
    char e[96];
    ms_json* j;
    ms_json_writer rw;
    unsigned appid;
    if (status)
        *status = 200;
    id = id_from(body, len);
    if (!id || !id[0]) {
        free(id);
        if (status)
            *status = 400;
        return fail("id required");
    }
    if (!valid_bottle_id(id)) {
        free(id);
        if (status)
            *status = 400;
        return fail("invalid bottle id");
    }
    if (strcmp(action, "edit")) {
        free(id);
        if (status)
            *status = 404;
        return fail("unsupported bottle action");
    }
    j = ms_json_parse(body ? (const char*)body : "", body ? len : 0, e, sizeof(e));
    if (!j || (!ms_json_object_get(j, "name") && !ms_json_object_get(j, "preferredPipeline"))) {
        ms_json_free(j);
        free(id);
        return fail("name or preferredPipeline required");
    }
    existing = manifest(home, id);
    if (!existing && steam_appid_from_bottle_id(id, &appid) && !ms_steam_ensure_bottle_manifest(home, appid, "auto")) {
        ms_json_free(j);
        free(id);
        if (status)
            *status = 500;
        return fail("failed to prepare Steam bottle manifest");
    }
    free(existing);
    updated = rewrite_manifest(home, id, j);
    if (!updated) {
        ms_json_free(j);
        free(id);
        return fail("bottle not found");
    }
    vcpp_error = seed_vcpp_for_steam_bottle(home, id);
    route_error = ms_steam_prepare_bottle_route_json(home, id);
    ms_json_writer_init(&rw);
    ms_json_writer_object_begin(&rw);
    ms_json_writer_key(&rw, "ok");
    ms_json_writer_bool(&rw, true);
    ms_json_writer_key(&rw, "bottle");
    ms_json_writer_raw(&rw, updated);
    ms_json_writer_key(&rw, "preflight");
    ms_json_writer_object_begin(&rw);
    ms_json_writer_key(&rw, "ok");
    ms_json_writer_bool(&rw, vcpp_error == NULL && route_error == NULL);
    if (vcpp_error || route_error) {
        ms_json_writer_key(&rw, "error");
        ms_json_writer_string(&rw, vcpp_error ? vcpp_error : route_error);
    } else {
        ms_json_writer_key(&rw, "skipped");
        ms_json_writer_bool(&rw, true);
        ms_json_writer_key(&rw, "reason");
        ms_json_writer_string(&rw, "VC++ runtime already seeded or not applicable");
    }
    ms_json_writer_object_end(&rw);
    ms_json_writer_object_end(&rw);
    o = ms_json_writer_take(&rw);
    free(vcpp_error);
    free(route_error);
    free(updated);
    ms_json_free(j);
    free(id);
    return o;
}
