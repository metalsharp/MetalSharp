#include "metalsharp_backend/backend.h"

#include "metalsharp_backend/battlenet.h"
#include "metalsharp_backend/bottle_actions.h"
#include "metalsharp_backend/bottles.h"
#include "metalsharp_backend/cache.h"
#include "metalsharp_backend/config.h"
#include "metalsharp_backend/d3dmetal.h"
#include "metalsharp_backend/epic_launcher.h"
#include "metalsharp_backend/frame_rate.h"
#include "metalsharp_backend/game.h"
#include "metalsharp_backend/gamejolt.h"
#include "metalsharp_backend/gog.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/launcher_uninstall.h"
#include "metalsharp_backend/library_locations.h"
#include "metalsharp_backend/logs.h"
#include "metalsharp_backend/metalfx.h"
#include "metalsharp_backend/migration.h"
#include "metalsharp_backend/metalvr.h"
#include "metalsharp_backend/packed_app.h"
#include "metalsharp_backend/process.h"
#include "metalsharp_backend/rockstar.h"
#include "metalsharp_backend/rosetta.h"
#include "metalsharp_backend/scan.h"
#include "metalsharp_backend/setup.h"
#include "metalsharp_backend/sharp.h"
#include "metalsharp_backend/steam.h"
#include "metalsharp_backend/steam_actions.h"
#include "metalsharp_backend/steamcmd.h"
#include "metalsharp_backend/streaming.h"
#include "metalsharp_backend/ubisoft.h"
#include "metalsharp_backend/updater.h"
#include "metalsharp_backend/wine_runtime.h"

#include "metalsharp_backend/game_tuning.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0x00000100
#endif

static char* home_path(void) {
    const char* configured = getenv("METALSHARP_HOME");
    const char* home = getenv("HOME");
    size_t length;
    char* path;
    if (configured != NULL) {
        const char* start = configured;
        const char* end = configured + strlen(configured);
        while (start < end && isspace((unsigned char)*start))
            start++;
        while (end > start && isspace((unsigned char)end[-1]))
            end--;
        if (end > start)
            return strndup(start, (size_t)(end - start));
    }
    if (home == NULL || home[0] == '\0')
        home = ".";
    length = strlen(home) + strlen("/.metalsharp") + 1;
    path = (char*)malloc(length);
    if (path != NULL)
        (void)snprintf(path, length, "%s/.metalsharp", home);
    return path;
}

void ms_backend_context_init(ms_backend_context* context, const char* version) {
    if (context == NULL)
        return;
    memset(context, 0, sizeof(*context));
    context->version = version == NULL ? MS_BACKEND_DEFAULT_VERSION : version;
    context->metalsharp_home = home_path();
    context->dev_mode = getenv("METALSHARP_DEV") != NULL && strcmp(getenv("METALSHARP_DEV"), "1") == 0;
}

static char* make_json(const char* version, const char* home, bool dev_mode) {
    char* quoted_version = ms_json_quote(version == NULL ? MS_BACKEND_DEFAULT_VERSION : version);
    char* quoted_home = ms_json_quote(home == NULL ? "" : home);
    char* body;
    int needed;
    /* LinuxHost (the runtime toggle's third place) */
    bool linuxhost = ms_wine_linuxhost_on(home), linuxhost_available = ms_wine_linuxhost_available(home);
    /* MetalSharp Wine's D3DMetal lane */
    bool d3dmetal = ms_wine_fex_d3dmetal_available(home);
    /* and its CrossArchitecture, in place of FEX for a game */
    bool crossarchitecture = ms_wine_crossarchitecture_available(home);
    /* and what it can keep of a D3DMetal game between launches */
    bool d3dmetal_cache = ms_wine_d3dmetal_cache_available(home);
    bool d3dmetal_cache_native = ms_wine_d3dmetal_cache_native_available(home);
    /* and whether its Vulkan has Metal Reflex */
    bool metal_reflex = ms_wine_metal_reflex_available(home);
    if (quoted_version == NULL || quoted_home == NULL) {
        free(quoted_version);
        free(quoted_home);
        return NULL;
    }
    needed = snprintf(NULL, 0, "{\"ok\":true,\"version\":%s,\"variant\":\"%s\",\"app_variant\":\"%s\",\"linuxhost\":%s,\"linuxhost_available\":%s,\"d3dmetal_available\":%s,\"crossarchitecture_available\":%s,\"d3dmetal_cache_available\":%s,\"d3dmetal_cache_native_available\":%s,\"metal_reflex_available\":%s,\"pid\":%ld,\"dev_mode\":%s,\"metalsharp_home\":%s}",
                      quoted_version, ms_wine_variant(), ms_wine_app_variant(), linuxhost ? "true" : "false",
                      linuxhost_available ? "true" : "false", d3dmetal ? "true" : "false", crossarchitecture ? "true" : "false", d3dmetal_cache ? "true" : "false", d3dmetal_cache_native ? "true" : "false", metal_reflex ? "true" : "false", (long)getpid(), dev_mode ? "true" : "false", quoted_home);
    if (needed < 0) {
        free(quoted_version);
        free(quoted_home);
        return NULL;
    }
    body = (char*)malloc((size_t)needed + 1);
    if (body != NULL) {
        (void)snprintf(body, (size_t)needed + 1,
                       "{\"ok\":true,\"version\":%s,\"variant\":\"%s\",\"app_variant\":\"%s\",\"linuxhost\":%s,\"linuxhost_available\":%s,\"d3dmetal_available\":%s,\"crossarchitecture_available\":%s,\"d3dmetal_cache_available\":%s,\"d3dmetal_cache_native_available\":%s,\"metal_reflex_available\":%s,\"pid\":%ld,\"dev_mode\":%s,\"metalsharp_home\":%s}",
                       quoted_version, ms_wine_variant(), ms_wine_app_variant(), linuxhost ? "true" : "false",
                      linuxhost_available ? "true" : "false", d3dmetal ? "true" : "false", crossarchitecture ? "true" : "false", d3dmetal_cache ? "true" : "false", d3dmetal_cache_native ? "true" : "false", metal_reflex ? "true" : "false", (long)getpid(), dev_mode ? "true" : "false", quoted_home);
    }
    free(quoted_version);
    free(quoted_home);
    return body;
}

static void set_json_response(ms_http_response* response, int status, char* body) {
    response->status = status;
    response->content_type = "application/json";
    response->body = (const unsigned char*)body;
    response->body_length = body == NULL ? 0 : strlen(body);
    response->owns_body = body != NULL;
}

/* Record a failed action under the "error" text of its JSON result, so the
 * issue log names the real cause instead of a fixed guess. */
static void issue_log_json_error(const char* home, const char* kind, const char* subject, const char* body,
                                 const char* fallback) {
    ms_json* parsed = body ? ms_json_parse(body, strlen(body), NULL, 0) : NULL;
    char* error = NULL;
    if (!parsed || !ms_json_as_string(ms_json_object_get(parsed, "error"), &error) || !error || !*error) {
        free(error);
        error = NULL;
    }
    ms_issue_log(home, kind, subject, error ? error : fallback);
    free(error);
    ms_json_free(parsed);
}
static unsigned char* read_binary(const char* path, size_t* length) {
    struct stat st;
    unsigned char* data;
    size_t used = 0;
    if (!path || !length)
        return NULL;
    int fd = open(path, O_RDONLY | O_NOFOLLOW);
    if (fd < 0 || fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        st.st_size > (off_t)MS_HTTP_MAX_BODY_BYTES) {
        if (fd >= 0)
            close(fd);
        return NULL;
    }
    data = malloc((size_t)st.st_size);
    if (!data) {
        close(fd);
        return NULL;
    }
    while (used < (size_t)st.st_size) {
        ssize_t got = read(fd, data + used, (size_t)st.st_size - used);
        if (got < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (got == 0)
            break;
        used += (size_t)got;
    }
    close(fd);
    if (used != (size_t)st.st_size) {
        free(data);
        return NULL;
    }
    *length = used;
    return data;
}
/* Extensions Steam Art Manager can leave in config/grid: it keeps the source
 * file's extension (and renames .webp to .jpg without converting it), so
 * clients sniff the bytes rather than trusting the name. */
static const struct {
    const char* extension;
    const char* content_type;
} grid_art_types[] = {
    {".png", "image/png"},    {".jpg", "image/jpeg"},  {".jpeg", "image/jpeg"},   {".gif", "image/gif"},
    {".webp", "image/webp"},  {".apng", "image/apng"}, {".svg", "image/svg+xml"}, {".bmp", "image/bmp"},
    {".ico", "image/x-icon"}, {".avif", "image/avif"}, {".heic", "image/heic"},   {".tif", "image/tiff"},
    {".tiff", "image/tiff"},
};

static const char* known_image_type(const char* path) {
    const char* dot = strrchr(path, '.');
    if (dot == NULL)
        return NULL;
    for (size_t i = 0; i < sizeof(grid_art_types) / sizeof(grid_art_types[0]); i++) {
        if (!strcasecmp(dot, grid_art_types[i].extension))
            return grid_art_types[i].content_type;
    }
    return NULL;
}

static const char* image_type(const char* path) {
    const char* type = known_image_type(path);
    return type ? type : "image/jpeg";
}

/* The newest image matching a grid art glob pattern (<appid>.* also matches the <appid>.json logo-position file). */
/* Whether a request body contains text (bodies are not NUL-terminated). */
static bool body_mentions(const void* body, size_t length, const char* text) {
    size_t text_length = strlen(text);
    const char* bytes = body;
    for (size_t i = 0; bytes && text_length && i + text_length <= length; i++)
        if (!memcmp(bytes + i, text, text_length))
            return true;
    return false;
}

static bool newest_grid_art(const char* pattern, char* newest, size_t newest_size, struct stat* newest_stat) {
    glob_t results;
    bool found = false;
    memset(&results, 0, sizeof(results));
    memset(newest_stat, 0, sizeof(*newest_stat));
    newest[0] = '\0';
    if (glob(pattern, GLOB_NOSORT, NULL, &results) == 0) {
        for (size_t m = 0; m < (size_t)results.gl_pathc; m++) {
            struct stat st;
            if (known_image_type(results.gl_pathv[m]) == NULL)
                continue;
            if (stat(results.gl_pathv[m], &st) != 0 || !S_ISREG(st.st_mode))
                continue;
            if (!found || st.st_mtime > newest_stat->st_mtime) {
                snprintf(newest, newest_size, "%s", results.gl_pathv[m]);
                *newest_stat = st;
                found = true;
            }
        }
    }
    globfree(&results);
    return found;
}

/* MetalSharp's copy of a custom grid image Steam has (custom-art/steam-grid/<its name>), replacing a copy of the same
 * art kind under another extension; nothing is written when the copy is already as new. */
static void keep_grid_art(const char* home, const char* stem_pattern, const char* source,
                          const struct stat* source_stat, const unsigned char* data, size_t length) {
    char dir[PATH_MAX], kept[PATH_MAX], old_pattern[PATH_MAX], temp[PATH_MAX];
    const char* name = strrchr(source, '/');
    struct stat kept_stat;
    glob_t old;
    FILE* file;
    name = name ? name + 1 : source;
    if (snprintf(dir, sizeof(dir), "%s/custom-art/steam-grid", home) >= (int)sizeof(dir) ||
        snprintf(kept, sizeof(kept), "%s/%s", dir, name) >= (int)sizeof(kept) ||
        snprintf(temp, sizeof(temp), "%s.tmp", kept) >= (int)sizeof(temp))
        return;
    if (stat(kept, &kept_stat) == 0 && kept_stat.st_mtime >= source_stat->st_mtime &&
        kept_stat.st_size == source_stat->st_size)
        return;
    {
        char parent[PATH_MAX];
        snprintf(parent, sizeof(parent), "%s/custom-art", home);
        (void)mkdir(parent, 0700);
        (void)mkdir(dir, 0700);
    }
    memset(&old, 0, sizeof(old));
    if (snprintf(old_pattern, sizeof(old_pattern), "%s/%s", dir, stem_pattern) < (int)sizeof(old_pattern) &&
        glob(old_pattern, GLOB_NOSORT, NULL, &old) == 0) {
        for (size_t i = 0; i < (size_t)old.gl_pathc; i++)
            if (strcmp(old.gl_pathv[i], kept) && known_image_type(old.gl_pathv[i]))
                (void)unlink(old.gl_pathv[i]);
    }
    globfree(&old);
    file = fopen(temp, "wb");
    if (!file)
        return;
    if (fwrite(data, 1, length, file) != length) {
        fclose(file);
        (void)unlink(temp);
        return;
    }
    if (fclose(file) != 0 || rename(temp, kept) != 0) {
        (void)unlink(temp);
        return;
    }
    {
        struct timeval times[2] = {{source_stat->st_atime, 0}, {source_stat->st_mtime, 0}};
        (void)utimes(kept, times);
    }
}

/* Serve user-authored Steam grid artwork for the library UI. Steam Art
 * Manager (and Steam's own "Set Custom Image") writes custom art to
 * <userdata>/<account>/config/grid/ using Steam's grid file naming:
 *   hero:   <appid>_hero.<ext>
 *   poster: <appid>p.<ext>
 *   header: <appid>.<ext> (wide capsule)
 * where <ext> is any image type in grid_art_types. When present, these
 * override fetched CDN artwork. */
static bool handle_grid_art(const ms_http_request* request, ms_http_response* response, const char* metalsharp_home) {
    long appid = 0;
    char kind[16] = {0};
    /* Non-Steam shortcuts have appids above 2^31; Steam names their grid art the same way. */
    if (sscanf(request->path, "/art/grid/%ld/%15s", &appid, kind) != 2 || appid <= 0 || appid > 4294967295L) {
        set_json_response(response, 404, strdup("{\"ok\":false,\"error\":\"invalid grid art request\"}"));
        return true;
    }
    const char* stem_format = NULL;
    if (!strcmp(kind, "hero"))
        stem_format = "%ld_hero.*";
    else if (!strcmp(kind, "poster"))
        stem_format = "%ldp.*";
    else if (!strcmp(kind, "header"))
        stem_format = "%ld.*";
    if (!stem_format) {
        set_json_response(response, 404, strdup("{\"ok\":false,\"error\":\"unknown grid art kind\"}"));
        return true;
    }
    char filename[64];
    snprintf(filename, sizeof(filename), stem_format, appid);
    char pattern[PATH_MAX];
    snprintf(pattern, sizeof(pattern), "%s/prefix-steam/drive_c/Program Files (x86)/Steam/userdata/*/config/grid/%s",
             metalsharp_home, filename);
    char newest[PATH_MAX] = {0};
    struct stat newest_stat;
    bool from_steam = newest_grid_art(pattern, newest, sizeof(newest), &newest_stat);
    /* MetalSharp keeps its own copy of the custom art it serves (custom-art/steam-grid), so it stays through updates
     * and anything that replaces Steam's userdata: Steam's file when there is one, else the copy. */
    char kept_pattern[PATH_MAX];
    snprintf(kept_pattern, sizeof(kept_pattern), "%s/custom-art/steam-grid/%s", metalsharp_home, filename);
    if (!from_steam && !newest_grid_art(kept_pattern, newest, sizeof(newest), &newest_stat)) {
        set_json_response(response, 404, strdup("{\"ok\":false,\"error\":\"no custom grid art\"}"));
        return true;
    }
    size_t length = 0;
    unsigned char* data = read_binary(newest, &length);
    if (!data) {
        set_json_response(response, 500, strdup("{\"ok\":false,\"error\":\"failed to read grid art\"}"));
        return true;
    }
    if (from_steam)
        keep_grid_art(metalsharp_home, filename, newest, &newest_stat, data, length);
    response->status = 200;
    response->content_type = image_type(newest);
    response->body = data;
    response->body_length = length;
    response->owns_body = true;
    return true;
}

/* Serve the library art the Steam client downloaded for a game (Steam/appcache/librarycache/<appid>/). Newer games
 * keep it in content-hashed folders (<hash>/library_capsule.jpg) and have none at the fixed CDN URLs the library
 * tries, so without this their cards fell back to the store page's background. Kinds: poster (the portrait cover),
 * hero, header; the newest file of the kind wins. */
static bool handle_library_art(const ms_http_request* request, ms_http_response* response,
                               const char* metalsharp_home) {
    long appid = 0;
    char kind[16] = {0};
    if (sscanf(request->path, "/art/library/%ld/%15s", &appid, kind) != 2 || appid <= 0 || appid > 4294967295L) {
        set_json_response(response, 404, strdup("{\"ok\":false,\"error\":\"invalid library art request\"}"));
        return true;
    }
    static const char* const poster[] = {"library_600x900_2x.jpg",
                                         "library_600x900.jpg",
                                         "*/library_600x900_2x.jpg",
                                         "*/library_600x900.jpg",
                                         "*/library_capsule_2x.jpg",
                                         "*/library_capsule.jpg",
                                         NULL};
    static const char* const hero[] = {"library_hero.jpg", "*/library_hero.jpg", NULL};
    static const char* const header[] = {"library_header.jpg", "header.jpg", "*/library_header.jpg", "*/header.jpg",
                                         NULL};
    const char* const* names = !strcmp(kind, "poster")   ? poster
                               : !strcmp(kind, "hero")   ? hero
                               : !strcmp(kind, "header") ? header
                                                         : NULL;
    if (!names) {
        set_json_response(response, 404, strdup("{\"ok\":false,\"error\":\"unknown library art kind\"}"));
        return true;
    }
    char newest[PATH_MAX] = {0};
    struct stat newest_stat;
    bool found = false;
    memset(&newest_stat, 0, sizeof(newest_stat));
    for (size_t i = 0; names[i]; i++) {
        char pattern[PATH_MAX], match[PATH_MAX];
        struct stat match_stat;
        snprintf(pattern, sizeof(pattern),
                 "%s/prefix-steam/drive_c/Program Files (x86)/Steam/appcache/librarycache/%ld/%s", metalsharp_home,
                 appid, names[i]);
        if (newest_grid_art(pattern, match, sizeof(match), &match_stat) &&
            (!found || match_stat.st_mtime > newest_stat.st_mtime)) {
            snprintf(newest, sizeof(newest), "%s", match);
            newest_stat = match_stat;
            found = true;
        }
    }
    if (!found) {
        set_json_response(response, 404, strdup("{\"ok\":false,\"error\":\"no library art\"}"));
        return true;
    }
    size_t length = 0;
    unsigned char* data = read_binary(newest, &length);
    if (!data) {
        set_json_response(response, 500, strdup("{\"ok\":false,\"error\":\"failed to read library art\"}"));
        return true;
    }
    response->status = 200;
    response->content_type = image_type(newest);
    response->body = data;
    response->body_length = length;
    response->owns_body = true;
    return true;
}

bool ms_backend_handle(const ms_http_request* request, ms_http_response* response, void* context_ptr) {
    ms_backend_context* context = (ms_backend_context*)context_ptr;
    char* body;
    if (request == NULL || response == NULL || context == NULL)
        return false;
    memset(response, 0, sizeof(*response));
    if (strcmp(request->method, "GET") != 0 && strcmp(request->method, "POST") != 0) {
        body = strdup("{\"ok\":false,\"error\":\"method not allowed\"}");
        if (body == NULL)
            return false;
        set_json_response(response, 405, body);
        return true;
    }
    /* A library rescan may have discovered a new install. Also discard overrides
     * before a launch, uninstall or executable change, even without a UI reload. */
    if (!strcmp(request->path, "/ubisoft/library") || !strcmp(request->path, "/rockstar/library") ||
        !strcmp(request->path, "/battlenet/library") || !strcmp(request->path, "/epiclauncher/library") ||
        !strcmp(request->path, "/launchers/uninstall") || !strcmp(request->path, "/library-locations/set") ||
        strstr(request->path, "/save-executable") || strstr(request->path, "/launch-game"))
        ms_game_index_invalidate();
    /* the app's health check, every few seconds: not logged (#834) */
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/status") == 0) {
        body = make_json(context->version, context->metalsharp_home, context->dev_mode);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strncmp(request->path, "/art/grid/", 10) == 0) {
        return handle_grid_art(request, response, context->metalsharp_home);
    }
    if (strcmp(request->method, "GET") == 0 && strncmp(request->path, "/art/library/", 13) == 0) {
        return handle_library_art(request, response, context->metalsharp_home);
    }
    /* the two Wine runtimes (FEX | x86_64): which is active and installed, and the switch between them, after which
     * the frontend restarts the backend on the other one */
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/runtime/state") == 0) {
        body = ms_wine_runtimes_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/runtime/linuxhost") == 0) {
        ms_log_event(context->metalsharp_home, "LinuxHost change requested");
        body = ms_wine_linuxhost_json(context->metalsharp_home, (const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/runtime/download") == 0) {
        body = ms_wine_runtime_download_json(context->metalsharp_home, (const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/runtime/download/progress") == 0) {
        body = ms_wine_runtime_download_progress_json();
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/runtime/switch") == 0) {
        ms_log_event(context->metalsharp_home, "Wine runtime switch requested");
        /* The x86_64 runtime runs under Rosetta 2: a FEX install's first switch to it (and one after a macOS
         * upgrade removed Rosetta) installs Rosetta first. */
        if (request->body && request->body_length &&
            body_mentions(request->body, request->body_length, "\"regular\"") &&
            !ms_rosetta_ensure(context->metalsharp_home)) {
            set_json_response(response, 200,
                              strdup("{\"ok\":false,\"error\":\"Rosetta 2 could not be installed, and the x86_64 "
                                     "runtime needs it. See ~/.metalsharp/logs/rosetta.log.\"}"));
            return true;
        }
        body = ms_wine_switch_runtime_json(context->metalsharp_home, (const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/runtime/vcrun/repair") == 0) {
        ms_log_event(context->metalsharp_home, "VC++ runtime repair requested");
        body = ms_wine_repair_vcrun_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/runtime/uninstall") == 0) {
        ms_log_event(context->metalsharp_home, "Wine runtime uninstall requested");
        body = ms_wine_uninstall_runtime_json(context->metalsharp_home, (const char*)request->body,
                                              request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/config") == 0) {
        body = ms_config_get_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/config") == 0) {
        int status = 500;
        body = ms_config_set_json(context->metalsharp_home, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/metalfx/state") == 0) {
        body = ms_metalfx_get_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/metalfx/toggle") == 0) {
        body = ms_metalfx_set_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    /* The fex build's frame rate limit; the regular build has no such route. */
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/framerate") == 0) {
        body = ms_frame_rate_get_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/framerate") == 0) {
        int status = 500;
        body = ms_frame_rate_set_json(context->metalsharp_home, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/setup/state") == 0) {
        body = ms_setup_state_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/setup/save") == 0) {
        int status = 500;
        body = ms_setup_save_json(context->metalsharp_home, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/setup/device-name") == 0) {
        body = ms_setup_device_name_json();
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/setup/install-progress") == 0) {
        body = ms_setup_install_progress_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/setup/dependencies") == 0) {
        body = ms_setup_dependencies_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/setup/install-all") == 0) {
        int status = 500;
        body = ms_setup_install_all_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/streaming/status") == 0) {
        body = ms_streaming_status_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/streaming/install") == 0) {
        int status = 200;
        body = ms_streaming_install_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/streaming/launch") == 0) {
        int status = 200;
        body = ms_streaming_launch_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/streaming/stop") == 0) {
        int status = 200;
        body = ms_streaming_stop_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/streaming/pin") == 0) {
        int status = 200;
        body = ms_streaming_pin_json(context->metalsharp_home, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/streaming/unpair-all") == 0) {
        int status = 200;
        body = ms_streaming_unpair_all_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/cache/clear") == 0) {
        body = ms_cache_clear_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    /* Game Settings > Storage: one game's caches per graphics route, and their removal. */
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/cache/game-size") == 0) {
        body = ms_cache_game_size_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/cache/game-clear") == 0) {
        body = ms_cache_game_clear_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/cache/size") == 0) {
        body = ms_cache_size_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/logs") == 0) {
        body = ms_logs_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/logs/stream") == 0) {
        body = ms_logs_stream_json(context->metalsharp_home, request->query);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/logs/crash-reports") == 0) {
        body = ms_crash_reports_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/update/check") == 0) {
        body = ms_update_check_json();
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/update/start") == 0) {
        body = ms_update_start_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/update/progress") == 0) {
        body = ms_update_progress_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/update/migrate/check") == 0) {
        body = ms_migration_check_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/update/migrate/progress") == 0) {
        body = ms_migration_progress_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    /* The FEX build's one-time welcome after an x86_64 install moved to it. */
    if (ms_wine_is_fex() && strcmp(request->method, "GET") == 0 && strcmp(request->path, "/welcome/fex") == 0) {
        body = ms_migration_fex_welcome_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (ms_wine_is_fex() && strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/welcome/fex/dismiss") == 0) {
        body = ms_migration_fex_welcome_dismiss_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/update/migrate/start") == 0) {
        body = ms_migration_start_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/update/dmg-path") == 0) {
        body = ms_update_dmg_path_json(context->metalsharp_home, request->query == NULL ? ms_wine_app_variant()
                                                                 : strcmp(request->query, "variant=fex") == 0 ? "fex"
                                                                 : strcmp(request->query, "variant=regular") == 0
                                                                     ? "regular"
                                                                     : ms_wine_app_variant());
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/update/cleanup") == 0) {
        body = ms_update_cleanup_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/scan") == 0) {
        ms_log_event(context->metalsharp_home, "Scanning for installed games...");
        body = ms_scan_all_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/ensure-launch-ready") == 0) {
        int status = 500;
        body = ms_steam_ensure_launch_ready_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/steam/status") == 0) {
        body = ms_steam_status_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/library-locations") == 0) {
        body = ms_library_locations_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/library-locations/set") == 0) {
        int status = 500;
        body = ms_library_locations_set_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                             &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/launchers/uninstall") == 0) {
        int status = 500;
        ms_log_event(context->metalsharp_home, "Uninstalling a launcher...");
        body = ms_launcher_uninstall_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                          &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/ubisoft/status") == 0) {
        body = ms_ubisoft_status_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/ubisoft/library") == 0) {
        body = ms_ubisoft_library_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/rockstar/status") == 0) {
        body = ms_rockstar_status_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/rockstar/library") == 0) {
        body = ms_rockstar_library_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/battlenet/status") == 0) {
        body = ms_battlenet_status_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/battlenet/library") == 0) {
        body = ms_battlenet_library_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/epiclauncher/status") == 0) {
        body = ms_epic_launcher_status_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/epiclauncher/library") == 0) {
        body = ms_epic_launcher_library_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/steam/library") == 0) {
        /* logged once in ten minutes, and on a refresh (#834): the app asks for the library often */
        static time_t library_logged;
        bool refresh = request->query != NULL && strcmp(request->query, "refresh=1") == 0;
        time_t now = time(NULL);
        if (refresh || now - library_logged >= 600) {
            library_logged = now;
            ms_log_event(context->metalsharp_home,
                         refresh ? "Refreshing Steam library..." : "Loading Steam library...");
        }
        body = request->query != NULL && strcmp(request->query, "refresh=1") == 0
                   ? ms_steam_library_refresh_json(context->metalsharp_home)
                   : ms_steam_library_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        ms_log_event(context->metalsharp_home, "Loaded Steam library");
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/steam/api-key") == 0) {
        body = ms_steam_api_key_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/steam/watch-steamapps") == 0) {
        body = ms_steam_watch_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    /* Game Settings > Advanced: a game's variables, DLL overrides, Windows version, CPU cores and priority. */
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/game-tuning") == 0) {
        int status = 500;
        body = ms_game_tuning_get_json(context->metalsharp_home, request->query, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    /* Game Settings > Advanced > Wine tools */
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/game-tuning/tool") == 0) {
        int status = 500;
        body = ms_game_tuning_tool_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                        &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/game-tuning") == 0) {
        int status = 500;
        body = ms_game_tuning_save_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                        &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/metalvr/status") == 0) {
        body = ms_metalvr_status_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        (strcmp(request->path, "/metalvr/start") == 0 || strcmp(request->path, "/metalvr/stop") == 0)) {
        int status = 500;
        body = strcmp(request->path, "/metalvr/start") == 0 ? ms_metalvr_start_json(context->metalsharp_home, &status)
                                                            : ms_metalvr_stop_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/metalvr/headset") == 0) {
        body = ms_metalvr_headset_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        (strcmp(request->path, "/metalvr/headset") == 0 || strcmp(request->path, "/metalvr/setup") == 0)) {
        int status = 500;
        body = strcmp(request->path, "/metalvr/headset") == 0
                   ? ms_metalvr_set_headset_json(context->metalsharp_home, (const char*)request->body,
                                                 request->body_length, &status)
                   : ms_metalvr_setup_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                           &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/goldberg/status") == 0) {
        int status = 500;
        body = ms_goldberg_json(context->metalsharp_home, request->query, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/goldberg/toggle") == 0) {
        int status = 500;
        body = ms_goldberg_toggle_json(context->metalsharp_home, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/steamcmd/status") == 0) {
        body = ms_steamcmd_status_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/steamcmd/libraries") == 0) {
        body = ms_steamcmd_libraries_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steamcmd/login") == 0) {
        body = ms_steamcmd_login_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steamcmd/login-code") == 0) {
        body = ms_steamcmd_login_code_json(request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steamcmd/login-cancel") == 0) {
        body = ms_steamcmd_login_cancel_json();
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steamcmd/install") == 0) {
        body = ms_steamcmd_install_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/steamcmd/installs") == 0) {
        body = ms_steamcmd_installs_json();
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steamcmd/cancel") == 0) {
        body = ms_steamcmd_cancel_json(request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/sharp-library/gog/status") == 0) {
        body = ms_gog_status_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/sharp-library/gog/games") == 0) {
        body = ms_gog_games_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/initialize-prefix") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "initialize-prefix", request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/auth-code") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "auth-code", request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/logout") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "logout", request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/sync") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "sync", request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/install") == 0) {
        /* Without an installPath, the game goes into the GOG library location. */
        int status = 200;
        size_t install_length = 0;
        char* failure = NULL;
        char* install = ms_library_install_request(context->metalsharp_home, "gog", (const char*)request->body,
                                                   request->body_length, &install_length, &status, &failure);
        if (!install) {
            if (failure == NULL)
                return false;
            set_json_response(response, status, failure);
            return true;
        }
        body = ms_gog_action_json(context->metalsharp_home, "install", (const unsigned char*)install, install_length);
        free(install);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/progress") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "progress", request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/set-engine") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "set-engine", request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/save-executable") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "save-executable", request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/play") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "play", request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/stop") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "stop", request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/stop-all") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "stop-all", request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/uninstall") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "uninstall", request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/gamejolt/storage") == 0) {
        body = ms_gamejolt_storage_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/gamejolt/storage") == 0) {
        body = ms_gamejolt_set_storage_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/gamejolt/name") == 0) {
        body = ms_gamejolt_set_name_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/gamejolt/save-executable") == 0) {
        body = ms_gamejolt_save_executable_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/gamejolt/engine") == 0) {
        body = ms_gamejolt_set_engine_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/gamejolt/uninstall") == 0) {
        body = ms_gamejolt_uninstall_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/gamejolt") == 0) {
        body = ms_gamejolt_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/gamejolt/sync") == 0) {
        body = ms_gamejolt_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/gamejolt/launch") == 0) {
        body = ms_gamejolt_launch_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/gamejolt/running") == 0) {
        body = ms_gamejolt_running_json();
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/gamejolt/stop") == 0) {
        int status = 500;
        body = ms_gamejolt_stop_json(request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/gamejolt/stop-all") == 0) {
        int status = 500;
        body = ms_gamejolt_stop_all_json(&status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/gamejolt/cover") == 0) {
        const char* query = request->query == NULL ? "" : request->query;
        const char* q = strstr(query, "id=");
        char id[129];
        size_t id_len = 0, bytes = 0;
        char* cover_path;
        unsigned char* image;
        if (!q) {
            body = strdup("{\"ok\":false,\"error\":\"cover not found\"}");
            if (body == NULL)
                return false;
            set_json_response(response, 404, body);
            return true;
        }
        q += 3;
        while (q[id_len] && q[id_len] != '&' && id_len < sizeof(id) - 1)
            id_len++;
        memcpy(id, q, id_len);
        id[id_len] = '\0';
        cover_path = ms_gamejolt_cover_path(context->metalsharp_home, id);
        image = cover_path ? read_binary(cover_path, &bytes) : NULL;
        if (!image) {
            free(cover_path);
            body = strdup("{\"ok\":false,\"error\":\"cover not found\"}");
            if (body == NULL)
                return false;
            set_json_response(response, 404, body);
            return true;
        }
        response->status = 200;
        response->content_type = image_type(cover_path);
        response->body = image;
        response->body_length = bytes;
        response->owns_body = true;
        free(cover_path);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/sharp-library/cover") == 0) {
        const char* query = request->query == NULL ? "" : request->query;
        const char* q = strstr(query, "id=");
        char id[129];
        size_t id_len = 0, bytes = 0;
        char* cover_path;
        unsigned char* image;
        if (!q) {
            body = strdup("{\"ok\":false,\"error\":\"cover not found\"}");
            if (body == NULL)
                return false;
            set_json_response(response, 404, body);
            return true;
        }
        q += 3;
        while (q[id_len] && q[id_len] != '&' && id_len < sizeof(id) - 1)
            id_len++;
        memcpy(id, q, id_len);
        id[id_len] = '\0';
        cover_path = ms_sharp_cover_path(context->metalsharp_home, id);
        image = cover_path ? read_binary(cover_path, &bytes) : NULL;
        if (!image) {
            free(cover_path);
            body = strdup("{\"ok\":false,\"error\":\"cover not found\"}");
            if (body == NULL)
                return false;
            set_json_response(response, 404, body);
            return true;
        }
        response->status = 200;
        response->content_type = image_type(cover_path);
        response->body = image;
        response->body_length = bytes;
        response->owns_body = true;
        free(cover_path);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/sharp-library") == 0) {
        body = ms_sharp_library_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/install") == 0) {
        body = ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "install");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/sharp-library/running") == 0) {
        body = ms_sharp_running_json();
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/track-running") == 0) {
        body = ms_sharp_track_running_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/stop") == 0) {
        int status = 500;
        body = ms_sharp_stop_json(request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/stop-all") == 0) {
        int status = 500;
        body = ms_sharp_stop_all_json(&status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/uninstall") == 0) {
        body = ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "uninstall");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/launch") == 0) {
        body = ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "launch");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/doctor") == 0) {
        body = ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "doctor");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/rename") == 0) {
        body = ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "rename");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/set-cover") == 0) {
        body = ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "set-cover");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/set-cover-position") == 0) {
        body =
            ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "set-cover-position");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/set-launch-args") == 0) {
        body = ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "set-launch-args");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/set-preferences") == 0) {
        body = ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "set-preferences");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/save-executable") == 0) {
        body = ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "save-executable");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/set-engine") == 0) {
        body = ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "set-engine");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/bottles") == 0) {
        body = ms_bottles_list_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/install") == 0) {
        int status = 500;
        body = ms_steam_install_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/steam/stop-targets") == 0) {
        int status = 500;
        body = ms_steam_stop_targets_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/install-game") == 0) {
        int status = 500;
        body = ms_steam_install_game_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                          &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/launch") == 0) {
        int status = 500;
        ms_log_event(context->metalsharp_home, "Launching Wine Steam...");
        body = ms_steam_launch_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        if (status >= 400)
            issue_log_json_error(context->metalsharp_home, "steam-launch", "wine-steam", body,
                                 "Wine Steam launch failed");
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/stop") == 0) {
        int status = 500;
        ms_log_event(context->metalsharp_home, "Stopping Wine Steam...");
        body = ms_steam_stop_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/ubisoft/launch") == 0) {
        int status = 500;
        body = ms_ubisoft_launch_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/ubisoft/stop") == 0) {
        int status = 500;
        body = ms_ubisoft_stop_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/ubisoft/launch-game") == 0) {
        int status = 500;
        body = ms_ubisoft_launch_game_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                           &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/ubisoft/save-executable") == 0) {
        int status = 500;
        body = ms_ubisoft_save_executable_json(context->metalsharp_home, (const char*)request->body,
                                               request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/ubisoft/save-pipeline") == 0) {
        int status = 500;
        body = ms_ubisoft_save_pipeline_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                             &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/rockstar/launch") == 0) {
        int status = 500;
        body = ms_rockstar_launch_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/rockstar/stop") == 0) {
        int status = 500;
        body = ms_rockstar_stop_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/rockstar/launch-game") == 0) {
        int status = 500;
        body = ms_rockstar_launch_game_json(context->metalsharp_home, (const char*)request->body,
                                            request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/rockstar/save-executable") == 0) {
        int status = 500;
        body = ms_rockstar_save_executable_json(context->metalsharp_home, (const char*)request->body,
                                                request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/rockstar/save-pipeline") == 0) {
        int status = 500;
        body = ms_rockstar_save_pipeline_json(context->metalsharp_home, (const char*)request->body,
                                              request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/battlenet/launch") == 0) {
        int status = 500;
        body = ms_battlenet_launch_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/battlenet/stop") == 0) {
        int status = 500;
        body = ms_battlenet_stop_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/battlenet/launch-game") == 0) {
        int status = 500;
        body = ms_battlenet_launch_game_json(context->metalsharp_home, (const char*)request->body,
                                             request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/battlenet/save-executable") == 0) {
        int status = 500;
        body = ms_battlenet_save_executable_json(context->metalsharp_home, (const char*)request->body,
                                                 request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/battlenet/save-pipeline") == 0) {
        int status = 500;
        body = ms_battlenet_save_pipeline_json(context->metalsharp_home, (const char*)request->body,
                                               request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/epiclauncher/launch") == 0) {
        int status = 500;
        body = ms_epic_launcher_launch_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/epiclauncher/stop") == 0) {
        int status = 500;
        body = ms_epic_launcher_stop_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/epiclauncher/launch-game") == 0) {
        int status = 500;
        body = ms_epic_launcher_launch_game_json(context->metalsharp_home, (const char*)request->body,
                                                 request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/epiclauncher/save-executable") == 0) {
        int status = 500;
        body = ms_epic_launcher_save_executable_json(context->metalsharp_home, (const char*)request->body,
                                                     request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/epiclauncher/save-pipeline") == 0) {
        int status = 500;
        body = ms_epic_launcher_save_pipeline_json(context->metalsharp_home, (const char*)request->body,
                                                   request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/mac-launch") == 0) {
        int status = 500;
        ms_log_event(context->metalsharp_home, "Launching macOS Steam...");
        body = ms_steam_mac_launch_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        if (status >= 400)
            ms_issue_log(context->metalsharp_home, "steam-launch", "macos-steam", "macOS Steam is not installed");
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/mac-install") == 0) {
        int status = 500;
        ms_log_event(context->metalsharp_home, "Opening macOS Steam installer...");
        body = ms_steam_mac_install_json(&status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/mac-stop") == 0) {
        int status = 500;
        ms_log_event(context->metalsharp_home, "Stopping macOS Steam...");
        body = ms_steam_mac_stop_json(&status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/save-executable") == 0) {
        int status = 500;
        body = ms_steam_save_executable_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                             &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/launch-game") == 0) {
        int status = 500;
        body = ms_steam_launch_game_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                         &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/mac-launch-game") == 0) {
        int status = 500;
        body = ms_steam_mac_launch_game_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                             &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/save-api-key") == 0) {
        int status = 500;
        ms_log_event(context->metalsharp_home, "Steam API key saved");
        body = ms_steam_save_api_key_json(context->metalsharp_home, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        if (status < 400)
            ms_log_event(context->metalsharp_home, "Steam API key sync loaded 0 games");
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/game/launch-auto") == 0) {
        int status = 500;
        body = ms_process_launch_auto_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                           &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/pack-app/create") == 0) {
        int status = 500;
        body = ms_packed_app_create_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                         &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if ((strcmp(request->method, "GET") == 0 || strcmp(request->method, "POST") == 0) &&
        strcmp(request->path, "/pack-app/status") == 0) {
        int status = 500;
        body = ms_packed_app_status_json(context->metalsharp_home, request->query, (const char*)request->body,
                                         request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/pack-app/remove") == 0) {
        int status = 500;
        body = ms_packed_app_remove_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                         &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/pack-app/launch") == 0) {
        int status = 500;
        body = ms_packed_app_launch_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                         &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if ((strcmp(request->method, "GET") == 0 || strcmp(request->method, "POST") == 0) &&
        strcmp(request->path, "/pack-app/running") == 0) {
        int status = 500;
        body = ms_packed_app_running_json(context->metalsharp_home, request->query, (const char*)request->body,
                                          request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/pack-app/stop") == 0) {
        int status = 500;
        body = ms_packed_app_stop_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                       &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/game/running") == 0) {
        ms_sharp_note_exits();
        body = ms_process_running_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kill") == 0) {
        int status = 500;
        body =
            ms_process_kill_json(context->metalsharp_home, (const char*)request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/games/force-quit") == 0) {
        int status = 500;
        body = ms_process_force_quit_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/processes/force-kill") == 0) {
        int status = 500;
        body = ms_process_force_kill_json(context->metalsharp_home, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strncmp(request->path, "/bottles/", 9) == 0) {
        const char* action = strrchr(request->path, '/');
        int status = 200;
        body = ms_bottle_action_json(context->metalsharp_home, action == NULL ? "bottle-action" : action + 1,
                                     request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strncmp(request->path, "/d3dmetal/bottles/", 18) == 0) {
        const char* action = strrchr(request->path, '/');
        int status = 200;
        body = ms_d3dmetal_json(context->metalsharp_home, action == NULL ? "status" : action + 1, request->body,
                                request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    body = strdup("{\"ok\":false,\"error\":\"not found\"}");
    if (body == NULL)
        return false;
    set_json_response(response, 404, body);
    return true;
}
