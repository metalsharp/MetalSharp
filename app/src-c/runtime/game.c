#include "metalsharp_backend/game.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/json_writer.h"
#include "metalsharp_backend/steam.h"
#include <dirent.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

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
static bool parse_appid(const unsigned char* body, size_t len, unsigned long long* id, ms_json** parsed) {
    char e[64];
    ms_json* j = ms_json_parse(body ? (const char*)body : "", body ? len : 0, e, sizeof(e));
    long long n;
    bool ok = j && ms_json_type_of(j) == MS_JSON_OBJECT && ms_json_as_i64(ms_json_object_get(j, "appid"), &n) && n > 0;
    if (ok)
        *id = (unsigned long long)n;
    if (parsed)
        *parsed = j;
    else
        ms_json_free(j);
    return ok;
}
static bool copy_file(const char* src, const char* dst) {
    FILE *in = fopen(src, "rb"), *out;
    unsigned char buf[16384];
    size_t n;
    struct stat st;
    bool ok = true;
    if (!in || stat(src, &st) != 0 || !S_ISREG(st.st_mode)) {
        if (in)
            fclose(in);
        return false;
    }
    out = fopen(dst, "wb");
    if (!out) {
        fclose(in);
        return false;
    }
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            ok = false;
            break;
        }
    }
    if (ferror(in))
        ok = false;
    fclose(in);
    fclose(out);
    return ok;
}
static bool goldberg_active(const char* home, unsigned long long id) {
    char p[2048];
    snprintf(p, sizeof(p), "%s/goldberg/%llu/active", home, id);
    return access(p, F_OK) == 0;
}
static char* goldberg_source(const char* home) {
    char p[2048];
    snprintf(p, sizeof(p), "%s/runtime/goldberg/x64/steam_api64.dll", home);
    if (access(p, R_OK) == 0)
        return strdup(p);
    snprintf(p, sizeof(p), "%s/assets/goldberg/x64/steam_api64.dll", home);
    if (access(p, R_OK) == 0)
        return strdup(p);
    snprintf(p, sizeof(p), "%s/Assets/goldberg/x64/steam_api64.dll", home);
    if (access(p, R_OK) == 0)
        return strdup(p);
    return NULL;
}
static char* goldberg_status_json(const char* home, unsigned long long id, int* status) {
    bool active = goldberg_active(home, id);
    ms_json_writer w;
    char* o;
    if (status)
        *status = 200;
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    ms_json_writer_key(&w, "appid");
    ms_json_writer_u64(&w, id);
    ms_json_writer_key(&w, "goldberg_active");
    ms_json_writer_bool(&w, active);
    ms_json_writer_key(&w, "persisted_active");
    ms_json_writer_bool(&w, active);
    ms_json_writer_key(&w, "cache_files_ok");
    ms_json_writer_bool(&w, active);
    ms_json_writer_key(&w, "backed_up_at");
    ms_json_writer_null(&w);
    ms_json_writer_key(&w, "cache_files");
    ms_json_writer_array_begin(&w);
    if (active)
        ms_json_writer_string(&w, "steam_api64.dll");
    ms_json_writer_array_end(&w);
    ms_json_writer_key(&w, "pipeline");
    ms_json_writer_string(&w, "vkd3d");
    ms_json_writer_object_end(&w);
    o = ms_json_writer_take(&w);
    return o;
}
char* ms_goldberg_json(const char* home, const char* query, int* status) {
    const char* p = query ? strstr(query, "appid=") : NULL;
    unsigned long long id = p ? strtoull(p + 6, NULL, 10) : 0;
    if (!id)
        return goldberg_status_json(home, 0, status);
    return goldberg_status_json(home, id, status);
}
char* ms_goldberg_toggle_json(const char* home, const unsigned char* body, size_t len, int* status) {
    unsigned long long id;
    ms_json* j = NULL;
    bool enable = true;
    char game_dir[2048], marker_dir[2048], marker[2048];
    char* discovered_game_dir = NULL;
    FILE* f;
    if (!parse_appid(body, len, &id, &j)) {
        if (status)
            *status = 400;
        return bad("appid required");
    }
    ms_json_as_bool(ms_json_object_get(j, "enable"), &enable);
    discovered_game_dir = ms_steam_game_dir(home, (unsigned)id);
    if (discovered_game_dir) {
        snprintf(game_dir, sizeof(game_dir), "%s", discovered_game_dir);
        free(discovered_game_dir);
    } else
        snprintf(game_dir, sizeof(game_dir), "%s/games/%llu", home, id);
    if (access(game_dir, F_OK) != 0) {
        ms_json_free(j);
        if (status)
            *status = 404;
        return bad("game directory not found");
    }
    snprintf(marker_dir, sizeof(marker_dir), "%s/goldberg/%llu", home, id);
    snprintf(marker, sizeof(marker), "%s/active", marker_dir);
    if (enable) {
        char goldberg_root[2048], target[2048], backup[2048];
        char* source;
        snprintf(goldberg_root, sizeof(goldberg_root), "%s/goldberg", home);
        snprintf(target, sizeof(target), "%s/steam_api64.dll", game_dir);
        snprintf(backup, sizeof(backup), "%s/steam_api64.dll.original", marker_dir);
        source = goldberg_source(home);
        if (!source) {
            free(source);
            ms_json_free(j);
            if (status)
                *status = 500;
            return bad("Goldberg steam_api64.dll source not found");
        }
        mkdir(goldberg_root, 0755);
        mkdir(marker_dir, 0755);
        if (access(backup, F_OK) != 0 && access(target, F_OK) == 0 && !copy_file(target, backup)) {
            free(source);
            ms_json_free(j);
            if (status)
                *status = 500;
            return bad("failed to back up steam_api64.dll");
        }
        if (!copy_file(source, target)) {
            free(source);
            ms_json_free(j);
            if (status)
                *status = 500;
            return bad("failed to deploy Goldberg steam_api64.dll");
        }
        free(source);
        f = fopen(marker, "wb");
        if (f) {
            fputs("active", f);
            fclose(f);
        }
    } else {
        char target[2048], backup[2048];
        snprintf(target, sizeof(target), "%s/steam_api64.dll", game_dir);
        snprintf(backup, sizeof(backup), "%s/steam_api64.dll.original", marker_dir);
        if (access(backup, F_OK) == 0) {
            unlink(target);
            copy_file(backup, target);
        } else
            unlink(target);
        unlink(marker);
    }
    ms_json_free(j);
    return goldberg_status_json(home, id, status);
}
