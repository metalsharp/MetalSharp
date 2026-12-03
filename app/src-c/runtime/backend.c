#include "metalsharp_backend/backend.h"

#include "metalsharp_backend/antidebug.h"
#include "metalsharp_backend/battlenet.h"
#include "metalsharp_backend/bottle_actions.h"
#include "metalsharp_backend/bottles.h"
#include "metalsharp_backend/cache.h"
#include "metalsharp_backend/config.h"
#include "metalsharp_backend/d3dmetal.h"
#include "metalsharp_backend/diagnostics.h"
#include "metalsharp_backend/epic.h"
#include "metalsharp_backend/epic_launcher.h"
#include "metalsharp_backend/es_bridge.h"
#include "metalsharp_backend/frame_rate.h"
#include "metalsharp_backend/game.h"
#include "metalsharp_backend/gamejolt.h"
#include "metalsharp_backend/gog.h"
#include "metalsharp_backend/integration.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/json_writer.h"
#include "metalsharp_backend/kernel_apc.h"
#include "metalsharp_backend/kernel_driver.h"
#include "metalsharp_backend/kernel_extra.h"
#include "metalsharp_backend/kernel_handles.h"
#include "metalsharp_backend/kernel_integrity.h"
#include "metalsharp_backend/launcher_uninstall.h"
#include "metalsharp_backend/library_locations.h"
#include "metalsharp_backend/local_socket.h"
#include "metalsharp_backend/logs.h"
#include "metalsharp_backend/metalfx.h"
#include "metalsharp_backend/migration.h"
#include "metalsharp_backend/mono.h"
#include "metalsharp_backend/mtsp.h"
#include "metalsharp_backend/ob_callbacks.h"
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
#include "metalsharp_backend/thread.h"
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
    if (quoted_version == NULL || quoted_home == NULL) {
        free(quoted_version);
        free(quoted_home);
        return NULL;
    }
    needed = snprintf(NULL, 0, "{\"ok\":true,\"version\":%s,\"variant\":\"%s\",\"app_variant\":\"%s\",\"linuxhost\":%s,\"linuxhost_available\":%s,\"pid\":%ld,\"dev_mode\":%s,\"metalsharp_home\":%s}",
                      quoted_version, ms_wine_variant(), ms_wine_app_variant(), linuxhost ? "true" : "false",
                      linuxhost_available ? "true" : "false", (long)getpid(), dev_mode ? "true" : "false", quoted_home);
    if (needed < 0) {
        free(quoted_version);
        free(quoted_home);
        return NULL;
    }
    body = (char*)malloc((size_t)needed + 1);
    if (body != NULL) {
        (void)snprintf(body, (size_t)needed + 1,
                       "{\"ok\":true,\"version\":%s,\"variant\":\"%s\",\"app_variant\":\"%s\",\"linuxhost\":%s,\"linuxhost_available\":%s,\"pid\":%ld,\"dev_mode\":%s,\"metalsharp_home\":%s}",
                       quoted_version, ms_wine_variant(), ms_wine_app_variant(), linuxhost ? "true" : "false",
                      linuxhost_available ? "true" : "false", (long)getpid(), dev_mode ? "true" : "false", quoted_home);
    }
    free(quoted_version);
    free(quoted_home);
    return body;
}

static char* host_abi_json(const char* home) {
    static const char* const services[] = {"process",  "paths", "logging", "steam",
                                           "graphics", "audio", "input",   "managed_runtime"};
    static const char* const managed_env[] = {"METALSHARP_MONO_LIB", "METALSHARP_MONO_ROOT",
                                              "METALSHARP_MONO_ASSEMBLY_DIR", "METALSHARP_MONO_CONFIG_DIR"};
    char bridge_socket[128];
    ms_json_writer w;
    if (!ms_local_socket_path(home, MS_LOCAL_SOCKET_STEAM_BRIDGE, bridge_socket, sizeof(bridge_socket)))
        bridge_socket[0] = '\0';
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    ms_json_writer_key(&w, "magic");
    ms_json_writer_string(&w, "MSAB");
    ms_json_writer_key(&w, "version");
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "major");
    ms_json_writer_u64(&w, 2);
    ms_json_writer_key(&w, "minor");
    ms_json_writer_u64(&w, 0);
    ms_json_writer_object_end(&w);
    ms_json_writer_key(&w, "services");
    ms_json_writer_array_begin(&w);
    for (size_t i = 0; i < sizeof(services) / sizeof(services[0]); i++)
        ms_json_writer_string(&w, services[i]);
    ms_json_writer_array_end(&w);
    ms_json_writer_key(&w, "steam_bridge");
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "socket");
    ms_json_writer_string(&w, bridge_socket);
    ms_json_writer_object_end(&w);
    ms_json_writer_key(&w, "managed_runtime_env");
    ms_json_writer_array_begin(&w);
    for (size_t i = 0; i < sizeof(managed_env) / sizeof(managed_env[0]); i++)
        ms_json_writer_string(&w, managed_env[i]);
    ms_json_writer_array_end(&w);
    ms_json_writer_object_end(&w);
    return ms_json_writer_take(&w);
}

static _Thread_local const char* ms_current_request_path;

static void set_json_response(ms_http_response* response, int status, char* body) {
    if (ms_current_request_path && strncmp(ms_current_request_path, "/kernel-translation/", 20) == 0)
        status = 200;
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
    ms_current_request_path = request->path;
    ms_bottle_poll();
    memset(response, 0, sizeof(*response));
    if (strcmp(request->method, "GET") != 0 && strcmp(request->method, "POST") != 0) {
        body = strdup("{\"ok\":false,\"error\":\"method not allowed\"}");
        if (body == NULL)
            return false;
        set_json_response(response, 405, body);
        return true;
    }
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
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/runtime/host-abi") == 0) {
        body = host_abi_json(context->metalsharp_home);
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
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/setup/installing") == 0) {
        body = ms_setup_installing_json();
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
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/setup/agility-versions") == 0) {
        body = ms_setup_agility_versions_json();
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/setup/install-deps") == 0) {
        int status = 500;
        body = ms_setup_install_dependencies_json(request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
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
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/setup/vcpp-status") == 0) {
        body = ms_setup_vcpp_status_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/setup/install-vcpp-x64") == 0) {
        int status = 500;
        body = ms_setup_install_vcpp_json(context->metalsharp_home, false, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/setup/install-vcpp-x86") == 0) {
        int status = 500;
        body = ms_setup_install_vcpp_json(context->metalsharp_home, true, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/handle/create") == 0) {
        body = ms_kernel_handle_create((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/handle/close") == 0) {
        body = ms_kernel_handle_close((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/handle/duplicate") == 0) {
        body = ms_kernel_handle_duplicate((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/handle/query") == 0) {
        body = ms_kernel_handle_query((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/handle/enumerate") == 0) {
        body = ms_kernel_handle_enumerate((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/handle/system-info") == 0) {
        body = ms_kernel_handle_system_info((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/handle/table-status") == 0) {
        body = ms_kernel_handle_table_status((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/handle/seed-demo") == 0) {
        body = ms_kernel_handle_seed_demo((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/apc/queue") == 0) {
        body = ms_kernel_apc_queue((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/apc/test-alert") == 0) {
        body = ms_kernel_apc_test_alert((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/apc/wait-alertable") == 0) {
        body = ms_kernel_apc_wait_alertable((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/apc/allocate-trampoline") == 0) {
        body = ms_kernel_apc_allocate_trampoline((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/apc/suspend-thread") == 0) {
        body = ms_kernel_apc_suspend_thread((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/apc/get-thread-context") == 0) {
        body = ms_kernel_apc_get_context((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/apc/set-thread-context") == 0) {
        body = ms_kernel_apc_set_context((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/apc/inject-sequence") == 0) {
        body = ms_kernel_apc_inject((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/apc/queue-status") == 0) {
        body = ms_kernel_apc_queue_status((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/apc/trampoline-status") == 0) {
        body = ms_kernel_apc_trampoline_status((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/integrity/query-signing-level") == 0) {
        body = ms_integrity_query_signing_level((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/integrity/query-process-signing") == 0) {
        body = ms_integrity_query_process_signing((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/integrity/register-pe-module") == 0) {
        body = ms_integrity_register_pe((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/integrity/register-macho-module") == 0) {
        body = ms_integrity_register_macho((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/integrity/set-cached-signing-level") == 0) {
        body = ms_integrity_set_cached_level((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/integrity/list-modules") == 0) {
        body = ms_integrity_list_modules((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/integrity/seed-demo") == 0) {
        body = ms_integrity_seed_demo((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/driver/load") == 0) {
        body = ms_driver_load((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/driver/unload") == 0) {
        body = ms_driver_unload((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/driver/list") == 0) {
        body = ms_driver_list((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/driver/create-device") == 0) {
        body = ms_driver_create_device((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/driver/list-devices") == 0) {
        body = ms_driver_list_devices((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/driver/dispatch-irp") == 0) {
        body = ms_driver_dispatch_irp((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/driver/list-irps") == 0) {
        body = ms_driver_list_irps((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/driver/register-ioctl") == 0) {
        body = ms_driver_register_ioctl((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/driver/decode-ioctl") == 0) {
        body = ms_driver_decode_ioctl((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/driver/list-ioctls") == 0) {
        body = ms_driver_list_ioctls((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/driver/type-mapping-survey") == 0) {
        body = ms_driver_type_survey((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/driver/extension-template") == 0) {
        body = ms_driver_extension_template((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/kernel-translation/driver/seed-demo") == 0) {
        body = ms_driver_seed_demo((const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/setup/agility-versions") == 0) {
        body = ms_setup_agility_versions_json();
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
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/mtsp/default-rules") == 0) {
        body = ms_mtsp_default_rules_json();
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/mtsp/launch-shape") == 0) {
        body = ms_mtsp_launch_shape_json(request->query);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/mtsp/pipelines") == 0) {
        body = ms_mtsp_pipelines_json(request->query);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/cache/clear") == 0) {
        body = ms_cache_clear_json(context->metalsharp_home, request->body, request->body_length);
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
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/update/migrate/report") == 0) {
        body = ms_migration_report_json(context->metalsharp_home);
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
        body = ms_update_dmg_path_json(
            context->metalsharp_home,
            request->query == NULL                     ? ms_wine_app_variant()
            : strcmp(request->query, "variant=fex") == 0 ? "fex"
            : strcmp(request->query, "variant=regular") == 0 ? "regular"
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
        body = ms_library_locations_set_json(context->metalsharp_home, (const char*)request->body,
                                             request->body_length, &status);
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
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/steam/library") == 0) {
        /* logged once in ten minutes, and on a refresh (#834): the app asks for the library often */
        static time_t library_logged;
        bool refresh = request->query != NULL && strcmp(request->query, "refresh=1") == 0;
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
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/steam/is-running") == 0) {
        body = ms_steam_is_running_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/steam/bridge-status") == 0) {
        body = ms_steam_bridge_status_json(context->metalsharp_home);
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
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/mtsp/pipelines") == 0) {
        body = ms_mtsp_pipelines_json(request->query);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/mtsp/default-rules") == 0) {
        body = ms_mtsp_default_rules_json();
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/mtsp/launch-shape") == 0) {
        body = ms_mtsp_launch_shape_json(request->query);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/mtsp/prepare") == 0) {
        int status = 500;
        body = ms_mtsp_prepare_json(request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/mtsp/recipe") == 0) {
        int status = 500;
        body = ms_mtsp_recipe_json(request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/mtsp/doctor") == 0) {
        int status = 500;
        body = ms_mtsp_doctor_json(request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/game/resolve-routing") == 0) {
        int status = 500;
        body = ms_game_resolve_json(context->metalsharp_home, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/game/dual-info") == 0) {
        int status = 500;
        body = ms_game_dual_json(context->metalsharp_home, request->query, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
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
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/anti-debug/simulate-check") == 0) {
        int status = 500;
        body = ms_antidebug_json("simulate-check", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/anti-debug/run-all-checks") == 0) {
        int status = 500;
        body = ms_antidebug_json("run-all-checks", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/anti-debug/check-results") == 0) {
        int status = 500;
        body = ms_antidebug_json("check-results", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/anti-debug/hw-breakpoint-map") == 0) {
        int status = 500;
        body = ms_antidebug_json("hw-breakpoint-map", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/anti-debug/full-breakpoint-map") == 0) {
        int status = 500;
        body = ms_antidebug_json("full-breakpoint-map", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/anti-debug/module-sanitize") == 0) {
        int status = 500;
        body = ms_antidebug_json("module-sanitize", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/anti-debug/add-sanitize-rule") == 0) {
        int status = 500;
        body = ms_antidebug_json("add-sanitize-rule", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/anti-debug/timing-analysis") == 0) {
        int status = 500;
        body = ms_antidebug_json("timing-analysis", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/anti-debug/filesystem-check") == 0) {
        int status = 500;
        body = ms_antidebug_json("filesystem-check", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/anti-debug/status-survey") == 0) {
        int status = 500;
        body = ms_antidebug_json("status-survey", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 &&
        strcmp(request->path, "/kernel-translation/anti-debug/seed-demo") == 0) {
        int status = 500;
        body = ms_antidebug_json("seed-demo", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/diagnostics/cache-doctor") == 0) {
        int status = 500;
        body = ms_diagnostics_json("cache-doctor", request->query, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/diagnostics/fna/classify") == 0) {
        int status = 500;
        body = ms_diagnostics_json("fna-classify", request->query, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/diagnostics/fna/explain") == 0) {
        int status = 500;
        body = ms_diagnostics_json("fna-explain", request->query, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/diagnostics/fna/signals") == 0) {
        int status = 500;
        body = ms_diagnostics_json("fna-signals", request->query, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/diagnostics/launch") == 0) {
        int status = 500;
        body = ms_diagnostics_json("launch", request->query, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/diagnostics/launch/timing") == 0) {
        int status = 500;
        body = ms_diagnostics_json("launch-timing", request->query, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/diagnostics/pipeline/dry-run") == 0) {
        int status = 500;
        body = ms_diagnostics_json("pipeline-dry-run", request->query, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/diagnostics/pso-manifests") == 0) {
        int status = 500;
        body = ms_diagnostics_json("pso-manifests", request->query, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/diagnostics/runtime-artifacts") == 0) {
        int status = 500;
        body = ms_diagnostics_json("runtime-artifacts", request->query, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/diagnostics/wineboot-state") == 0) {
        int status = 500;
        body = ms_diagnostics_json("wineboot-state", request->query, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/diagnostics/binding-contract/validate") == 0) {
        int status = 500;
        body = ms_diagnostics_json("binding-contract", request->query, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/diagnostics/command-replay/validate") == 0) {
        int status = 500;
        body = ms_diagnostics_json("command-replay", request->query, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/launcher/evidence") == 0) {
        int status = 500;
        body = ms_diagnostics_json("launcher-evidence", request->query, request->body, request->body_length, &status);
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steamcmd/stop-all") == 0) {
        body = ms_steamcmd_stop_all_json();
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/remove-prefix") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "remove-prefix", request->body, request->body_length);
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/gog/import") == 0) {
        body = ms_gog_action_json(context->metalsharp_home, "import", request->body, request->body_length);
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/gamejolt/status") == 0) {
        body = ms_gamejolt_pid_status_json(request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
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
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/sharp-library/epic/status") == 0) {
        body = ms_epic_status_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/sharp-library/epic/games") == 0) {
        body = ms_epic_games_json(context->metalsharp_home, 0);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/sharp-library/epic/running") == 0) {
        body = ms_epic_running_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/install-tool") == 0) {
        body = ms_epic_install_tool_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/auth") == 0) {
        body = ms_epic_auth_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/sharp-library/epic/thegamesdb-api-key") == 0) {
        body = ms_epic_thegamesdb_api_key_status_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/thegamesdb-api-key") == 0) {
        int status = 500;
        body = ms_epic_save_thegamesdb_api_key_json(context->metalsharp_home, request->body, request->body_length,
                                                    &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/logout") == 0) {
        body = ms_epic_logout_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/sync") == 0) {
        body = ms_epic_games_json(context->metalsharp_home, 1);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/install") == 0) {
        /* Without an installPath, the game goes into the Epic library location. */
        int status = 200;
        size_t install_length = 0;
        char* failure = NULL;
        char* install = ms_library_install_request(context->metalsharp_home, "epic", (const char*)request->body,
                                                   request->body_length, &install_length, &status, &failure);
        if (!install) {
            if (failure == NULL)
                return false;
            set_json_response(response, status, failure);
            return true;
        }
        body = ms_epic_install_json(context->metalsharp_home, (const unsigned char*)install, install_length);
        free(install);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/progress") == 0) {
        body = ms_epic_progress_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/cancel") == 0) {
        body = ms_epic_cancel_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/initialize") == 0) {
        body = ms_epic_initialize_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/save-executable") == 0) {
        body = ms_epic_save_executable_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/play") == 0) {
        body = ms_epic_launch_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/stop") == 0) {
        body = ms_epic_stop_json(context->metalsharp_home, request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/stop-all") == 0) {
        body = ms_epic_stop_all_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/epic/uninstall") == 0) {
        body = ms_epic_uninstall_json(context->metalsharp_home, request->body, request->body_length);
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/import-bottle-app") == 0) {
        body = ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "import");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/bottles/relaunch-installer") == 0) {
        body = ms_bottle_relaunch_installer_json(context->metalsharp_home, request->body, request->body_length, NULL);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/sharp-library/set-engine") == 0) {
        body = ms_sharp_action_json(context->metalsharp_home, request->body, request->body_length, "set-engine");
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/wine-mono/status") == 0) {
        const char* kind = strstr(request->query, "prefix=steam") != NULL ? "steam" : "gog";
        body = ms_mono_status_json(context->metalsharp_home, kind);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/wine-mono/install") == 0) {
        body = ms_mono_install_json(context->metalsharp_home, (const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/wine-mono/reset") == 0) {
        body = ms_mono_reset_json(context->metalsharp_home, (const char*)request->body, request->body_length);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/bottles") == 0) {
        ms_bottle_poll();
        body = ms_bottles_list_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/bottles/profiles") == 0) {
        body = ms_bottles_profiles_json();
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/bottles/compatibility-matrix") == 0) {
        body = ms_bottles_matrix_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/bottles/redist-sources") == 0) {
        body = ms_bottles_redist_json(context->metalsharp_home);
        if (body == NULL)
            return false;
        set_json_response(response, 200, body);
        return true;
    }
    if (strcmp(request->method, "GET") == 0 && strcmp(request->path, "/bottles/route-contracts") == 0) {
        body = ms_bottles_contracts_json();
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/bridge-start") == 0) {
        int status = 500;
        body = ms_steam_misc_json("bridge-start", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/compatdata") == 0) {
        int status = 500;
        body = ms_steam_misc_json("compatdata", request->body, request->body_length, &status);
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/uninstall-game") == 0) {
        int status = 500;
        body = ms_steam_uninstall_game_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                            &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/launch-offline") == 0) {
        int status = 500;
        body = ms_steam_launch_offline_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                            &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/runtime-doctor") == 0) {
        int status = 500;
        body = ms_steam_misc_json("runtime-doctor", request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/d3d12-runtime-doctor") == 0) {
        int status = 500;
        body = ms_steam_misc_json("d3d12-runtime-doctor", request->body, request->body_length, &status);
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/mac-launch") == 0) {
        int status = 500;
        ms_log_event(context->metalsharp_home, "Launching macOS Steam...");
        body = ms_steam_mac_launch_json(context->metalsharp_home, &status);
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/view-game") == 0) {
        int status = 500;
        body = ms_steam_view_game_json(context->metalsharp_home, (const char*)request->body, request->body_length,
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/game/prepare") == 0) {
        int status = 500;
        body = ms_process_prepare_json(context->metalsharp_home, (const char*)request->body, request->body_length,
                                       &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/launch") == 0) {
        int status = 500;
        body =
            ms_process_launch_json(context->metalsharp_home, (const char*)request->body, request->body_length, &status);
        if (body == NULL)
            return false;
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
    if (strcmp(request->method, "POST") == 0 && strcmp(request->path, "/steam/install-recipe-deps") == 0) {
        int status = 500;
        body = ms_steam_misc_json("install-recipe-deps", request->body, request->body_length, &status);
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
    if (strcmp(request->method, "POST") == 0 && strncmp(request->path, "/kernel-translation/integration/", 32) == 0) {
        const char* action = strrchr(request->path, '/');
        int status = 500;
        body = ms_integration_json(action == NULL ? "integration" : action + 1, request->body, request->body_length,
                                   &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strncmp(request->path, "/kernel-translation/thread/", 27) == 0) {
        const char* action = strrchr(request->path, '/');
        int status = 500;
        body = ms_thread_json(action == NULL ? "thread" : action + 1, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if ((strcmp(request->method, "GET") == 0 || strcmp(request->method, "POST") == 0) &&
        strncmp(request->path, "/kernel-translation/es-live/", 28) == 0) {
        const char* action = strrchr(request->path, '/');
        int status = 500;
        char live_action[64];
        if (action == NULL)
            snprintf(live_action, sizeof(live_action), "live-status");
        else
            snprintf(live_action, sizeof(live_action), "live-%s", action + 1);
        body = ms_es_bridge_json(live_action, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strncmp(request->path, "/kernel-translation/es/", 23) == 0) {
        const char* action = strrchr(request->path, '/');
        int status = 500;
        body =
            ms_es_bridge_json(action == NULL ? "es-status" : action + 1, request->body, request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strncmp(request->path, "/kernel-translation/ob/", 23) == 0) {
        const char* action = strrchr(request->path, '/');
        int status = 500;
        body = ms_ob_callback_json(action == NULL ? "object-callback" : action + 1, request->body, request->body_length,
                                   &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    if (strcmp(request->method, "POST") == 0 && strncmp(request->path, "/kernel-translation/", 20) == 0 &&
        strncmp(request->path, "/kernel-translation/ipc/", 24) != 0) {
        const char* action = strrchr(request->path, '/');
        int status = 500;
        body = ms_kernel_extra_json(action == NULL ? "kernel-translation" : action + 1, request->body,
                                    request->body_length, &status);
        if (body == NULL)
            return false;
        set_json_response(response, status, body);
        return true;
    }
    body = strdup("{\"ok\":false,\"error\":\"not found\"}");
    if (body == NULL)
        return false;
    set_json_response(response, 404, body);
    return true;
}
