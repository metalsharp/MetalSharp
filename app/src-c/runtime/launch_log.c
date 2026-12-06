/* Per-launch game logs (#834); see launch_log.h. */
#define _DARWIN_C_SOURCE
#include "metalsharp_backend/launch_log.h"
#include "metalsharp_backend/logs.h"
#include "metalsharp_backend/wine_runtime.h"

#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/event.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef MS_BACKEND_VERSION
#define MS_BACKEND_VERSION "dev"
#endif

/* The most of a log that is grouped; a longer one keeps its end, where the problem is. */
#define GROUP_MOST_BYTES (32u << 20)
/* Distinct lines remembered while grouping; past that, lines are kept as they are. */
#define GROUP_MOST_DISTINCT 4096u
/* Slots of the table that finds a line's distinct line: a power of two, at least twice GROUP_MOST_DISTINCT. */
#define GROUP_SLOTS 16384u

static bool make_directory(const char* path) {
    char partial[PATH_MAX];
    size_t length = strlen(path);
    if (length == 0 || length >= sizeof(partial))
        return false;
    memcpy(partial, path, length + 1);
    for (char* at = partial + 1; *at; at++) {
        if (*at != '/')
            continue;
        *at = '\0';
        if (mkdir(partial, 0755) != 0 && errno != EEXIST)
            return false;
        *at = '/';
    }
    return mkdir(partial, 0755) == 0 || errno == EEXIST;
}

/* A route name for a file name: letters, digits, dashes and underscores. */
static void file_word(const char* input, char* output, size_t capacity) {
    size_t i = 0;
    for (; input && *input && i + 1 < capacity; input++)
        output[i++] = isalnum((unsigned char)*input) || *input == '_' ? *input : '-';
    output[i] = '\0';
    if (i == 0 && capacity > 1)
        snprintf(output, capacity, "game");
}

static void sysctl_text(const char* name, char* out, size_t out_size) {
    size_t length = out_size;
    if (out_size == 0)
        return;
    if (sysctlbyname(name, out, &length, NULL, 0) != 0)
        out[0] = '\0';
    else
        out[length < out_size ? length : out_size - 1] = '\0';
}

/* The first line of a file, trimmed; empty when there is none. */
static void first_line(const char* path, char* out, size_t out_size) {
    FILE* file = fopen(path, "r");
    out[0] = '\0';
    if (!file)
        return;
    if (fgets(out, (int)out_size, file)) {
        size_t length = strlen(out);
        while (length && isspace((unsigned char)out[length - 1]))
            out[--length] = '\0';
    }
    fclose(file);
}

/* The value of `name` under the registry key `key` (as Wine writes it: [Software\\Wine]) in a .reg file. */
static bool reg_value(const char* file_path, const char* key, const char* name, char* out, size_t out_size) {
    FILE* file = fopen(file_path, "r");
    char line[4096], quoted[256];
    bool in_key = false, found = false;
    size_t key_length = strlen(key);
    if (!file)
        return false;
    snprintf(quoted, sizeof(quoted), "\"%s\"=", name);
    while (!found && fgets(line, sizeof(line), file)) {
        if (line[0] == '[') {
            in_key = !strncmp(line + 1, key, key_length) && line[1 + key_length] == ']';
            continue;
        }
        if (in_key && !strncmp(line, quoted, strlen(quoted))) {
            char* value = line + strlen(quoted);
            size_t length = strlen(value);
            while (length && isspace((unsigned char)value[length - 1]))
                value[--length] = '\0';
            if (length >= 2 && value[0] == '"' && value[length - 1] == '"') {
                value[length - 1] = '\0';
                value++;
            }
            snprintf(out, out_size, "%s", value);
            found = true;
        }
    }
    fclose(file);
    return found;
}

void ms_launch_log_prefix_settings(const char* prefix, char* windows, size_t windows_size, char* dpi, size_t dpi_size) {
    char system_reg[PATH_MAX], user_reg[PATH_MAX], product[256] = "", build[64] = "", pixels[64] = "";
    if (windows_size)
        windows[0] = '\0';
    if (dpi_size)
        dpi[0] = '\0';
    if (!prefix)
        return;
    snprintf(system_reg, sizeof(system_reg), "%s/system.reg", prefix);
    snprintf(user_reg, sizeof(user_reg), "%s/user.reg", prefix);
    (void)reg_value(system_reg, "Software\\\\Microsoft\\\\Windows NT\\\\CurrentVersion", "ProductName", product,
                    sizeof(product));
    (void)reg_value(system_reg, "Software\\\\Microsoft\\\\Windows NT\\\\CurrentVersion", "CurrentBuild", build,
                    sizeof(build));
    if (product[0] && windows_size)
        snprintf(windows, windows_size, build[0] ? "%s (build %s)" : "%s", product, build);
    if (reg_value(user_reg, "Control Panel\\\\Desktop", "LogPixels", pixels, sizeof(pixels)) &&
        !strncmp(pixels, "dword:", 6) && dpi_size) {
        unsigned long value = strtoul(pixels + 6, NULL, 16);
        if (value)
            snprintf(dpi, dpi_size, "%lu (%lu %%)", value, value * 100 / 96);
    }
}

/* logs/launches/last/<appid>: the route and end of a game's last launch, read by its next one. */
static void last_launch_path(const char* home, unsigned appid, char* out, size_t out_size) {
    snprintf(out, out_size, "%s/logs/launches/last/%u", home, appid);
}

static void append_text(const char* path, const char* text) {
    FILE* file = fopen(path, "a");
    if (!file)
        return;
    fputs(text, file);
    fclose(file);
}

/* The Mac's displays, from CoreGraphics (opened here, so the backend links no framework): each one's size in points,
 * its scale and pixels, refresh rate, and which is built in and which is main. */
static void write_displays(FILE* file) {
    typedef uint32_t display_id;
    void* graphics = dlopen("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics", RTLD_LAZY | RTLD_LOCAL);
    int32_t (*active_list)(uint32_t, display_id*, uint32_t*) = NULL;
    display_id (*main_display)(void) = NULL;
    int (*built_in)(display_id) = NULL;
    void* (*copy_mode)(display_id) = NULL;
    size_t (*mode_width)(void*) = NULL;
    size_t (*mode_height)(void*) = NULL;
    size_t (*pixel_width)(void*) = NULL;
    size_t (*pixel_height)(void*) = NULL;
    double (*refresh_rate)(void*) = NULL;
    void (*release_mode)(void*) = NULL;
/* dlsym's pointer as a function pointer, which ISO C does not convert to directly */
#define LOAD_SYMBOL(variable, name)                                                                                    \
    do {                                                                                                               \
        void* symbol = graphics ? dlsym(graphics, name) : NULL;                                                        \
        memcpy(&(variable), &symbol, sizeof(variable));                                                                \
    } while (0)
    LOAD_SYMBOL(active_list, "CGGetActiveDisplayList");
    LOAD_SYMBOL(main_display, "CGMainDisplayID");
    LOAD_SYMBOL(built_in, "CGDisplayIsBuiltin");
    LOAD_SYMBOL(copy_mode, "CGDisplayCopyDisplayMode");
    LOAD_SYMBOL(mode_width, "CGDisplayModeGetWidth");
    LOAD_SYMBOL(mode_height, "CGDisplayModeGetHeight");
    LOAD_SYMBOL(pixel_width, "CGDisplayModeGetPixelWidth");
    LOAD_SYMBOL(pixel_height, "CGDisplayModeGetPixelHeight");
    LOAD_SYMBOL(refresh_rate, "CGDisplayModeGetRefreshRate");
    LOAD_SYMBOL(release_mode, "CGDisplayModeRelease");
#undef LOAD_SYMBOL
    display_id displays[8];
    uint32_t count = 0;
    if (!active_list || !main_display || !built_in || !copy_mode || !mode_width || !mode_height || !pixel_width ||
        !pixel_height || !refresh_rate || !release_mode || active_list(8, displays, &count) != 0 || count == 0) {
        fputs("Displays: not known\n", file);
        return;
    }
    for (uint32_t i = 0; i < count; i++) {
        void* mode = copy_mode(displays[i]);
        size_t width, height, pixels_wide, pixels_high;
        double hertz;
        if (!mode)
            continue;
        width = mode_width(mode);
        height = mode_height(mode);
        pixels_wide = pixel_width(mode);
        pixels_high = pixel_height(mode);
        hertz = refresh_rate(mode);
        release_mode(mode);
        fprintf(file, "%s %zux%zu points at %gx (%zux%zu pixels)", i ? "         " : "Displays:", width, height,
                width ? (double)pixels_wide / (double)width : 1.0, pixels_wide, pixels_high);
        if (hertz > 0)
            fprintf(file, ", %.0f Hz", hertz);
        fprintf(file, "%s%s\n", built_in(displays[i]) ? ", built in" : "",
                displays[i] == main_display() ? ", main" : "");
    }
}

unsigned ms_launch_log_program_id(const char* name) {
    uint64_t hash = 1469598103934665603ULL;
    for (const unsigned char* at = (const unsigned char*)(name ? name : ""); *at; at++)
        hash = (hash ^ *at) * 1099511628211ULL;
    return (unsigned)hash | 0x80000000u;
}

bool ms_launch_log_begin(const char* home, unsigned appid, const char* route, const char* runtime, char* path,
                         size_t path_size) {
    return ms_launch_log_begin_program(home, appid, NULL, route, runtime, NULL, NULL, path, path_size);
}

static bool launch_log_begin(const char* home, unsigned appid, const char* program, const char* route,
                             const char* runtime, const char* prefix_path, const char* bottle, const char* title,
                             const char* executable, char* path, size_t path_size);

void ms_launch_log_title_word(const char* title, char* output, size_t capacity) {
    size_t length = 0;
    if (!output || capacity == 0)
        return;
    /* 48 characters at most: the name is for telling the folder's logs apart */
    if (capacity > 49)
        capacity = 49;
    for (const char* at = title ? title : ""; *at && length + 1 < capacity; at++) {
        if (isalnum((unsigned char)*at))
            output[length++] = *at;
        else if (length > 0 && output[length - 1] != '-')
            output[length++] = '-';
    }
    while (length > 0 && output[length - 1] == '-')
        length--;
    output[length] = '\0';
}

bool ms_launch_log_begin_program(const char* home, unsigned appid, const char* program, const char* route,
                                 const char* runtime, const char* prefix_path, const char* bottle, char* path,
                                 size_t path_size) {
    return launch_log_begin(home, appid, program, route, runtime, prefix_path, bottle, NULL, NULL, path, path_size);
}

bool ms_launch_log_begin_titled(const char* home, unsigned appid, const char* title, const char* program,
                                const char* route, const char* runtime, const char* prefix_path, const char* bottle,
                                char* path, size_t path_size) {
    return launch_log_begin(home, appid, program, route, runtime, prefix_path, bottle, title, NULL, path, path_size);
}

static void executable_word(const char* executable, char* output, size_t capacity);

bool ms_launch_log_begin_named(const char* home, unsigned appid, const char* executable, const char* route,
                               const char* runtime, char* path, size_t path_size) {
    char name[64];
    executable_word(executable, name, sizeof(name));
    return launch_log_begin(home, appid, NULL, route, runtime, NULL, NULL, NULL, name, path, path_size);
}

/* The executable's name without its folder or .exe, for the launch log's name: "Frickbear3", "hl2". */
static void executable_word(const char* executable, char* output, size_t capacity) {
    const char* name = executable ? executable : "";
    const char *slash = strrchr(name, '/'), *backslash = strrchr(name, '\\');
    char stem[64];
    size_t length;
    if (slash && (!backslash || slash > backslash))
        name = slash + 1;
    else if (backslash)
        name = backslash + 1;
    snprintf(stem, sizeof(stem), "%s", name);
    length = strlen(stem);
    if (length > 4 && !strcasecmp(stem + length - 4, ".exe"))
        stem[length - 4] = '\0';
    snprintf(output, capacity, "%s", stem);
}

static bool launch_log_begin(const char* home, unsigned appid, const char* program, const char* route,
                             const char* runtime, const char* prefix_path, const char* bottle, const char* title,
                             const char* executable, char* path, size_t path_size) {
    char directory[PATH_MAX], stamp[64], word[64], chip[256], os_version[64], os_build[64], text[8192];
    char windows[256], dpi[64], prefix[PATH_MAX], last_path[PATH_MAX], last[1024] = "";
    uint64_t memory = 0;
    size_t memory_size = sizeof(memory);
    time_t now = time(NULL);
    struct tm local;
    FILE* file;
    int length;
    if (!home || !path || path_size == 0)
        return false;
    path[0] = '\0';
    snprintf(directory, sizeof(directory), "%s/logs/launches", home);
    if (!make_directory(directory) || !localtime_r(&now, &local) ||
        !strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S", &local))
        return false;
    file_word(route, word, sizeof(word));
    {
        /* #834: the game's name at the end (else its executable's, or what a launcher or program is), so the folder
         * says whose each log is (the id stays where the report's matching reads it). */
        char name[64];
        ms_launch_log_title_word(title && title[0]             ? title
                                 : executable && executable[0] ? executable
                                                               : program,
                                 name, sizeof(name));
        length = name[0] ? snprintf(path, path_size, "%s/%s-%u-%s-%s.log", directory, stamp, appid, word, name)
                         : snprintf(path, path_size, "%s/%s-%u-%s.log", directory, stamp, appid, word);
    }
    if (length <= 0 || (size_t)length >= path_size || !(file = fopen(path, "w"))) {
        path[0] = '\0';
        return false;
    }
    sysctl_text("machdep.cpu.brand_string", chip, sizeof(chip));
    sysctl_text("kern.osproductversion", os_version, sizeof(os_version));
    sysctl_text("kern.osversion", os_build, sizeof(os_build));
    if (sysctlbyname("hw.memsize", &memory, &memory_size, NULL, 0) != 0)
        memory = 0;
    (void)!strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S %Z", &local);
    fprintf(file, "MetalSharp launch log: appid %u%s%s%s, route %s, %s runtime, %s\n", appid, program ? " (" : "",
            program ? program : "", program ? ")" : "", route ? route : "?", runtime ? runtime : "?", stamp);
    if (title && title[0])
        fprintf(file, "Name: %s\n", title);
    fprintf(file, "Mac: %s, macOS %s (%s), %llu GB memory\n", chip[0] ? chip : "unknown chip",
            os_version[0] ? os_version : "?", os_build[0] ? os_build : "?",
            (unsigned long long)(memory / (1024ULL * 1024ULL * 1024ULL)));
    write_displays(file);
    fprintf(file, "MetalSharp %s, MetalSharp Wine %s\n", MS_BACKEND_VERSION, ms_wine_release_version());
    {
        static const char* const renderers[] = {"mullion",      "dxmt",        "dxvk",
                                                "vkd3d-proton", "winemetalgl", "wine-opengl"};
        for (size_t i = 0; i < sizeof(renderers) / sizeof(renderers[0]); i++) {
            char version_path[PATH_MAX], version[512];
            snprintf(version_path, sizeof(version_path), "%s/runtime/wine/lib/%s/VERSION", home, renderers[i]);
            first_line(version_path, version, sizeof(version));
            if (version[0])
                fprintf(file, "  %s: %s\n", renderers[i], version);
        }
    }
    if (prefix_path && prefix_path[0])
        snprintf(prefix, sizeof(prefix), "%s", prefix_path);
    else
        snprintf(prefix, sizeof(prefix), "%s/prefix-steam", home);
    if (bottle && bottle[0])
        fprintf(file, "Bottle: %s, prefix %s\n", bottle, prefix);
    ms_launch_log_prefix_settings(prefix, windows, sizeof(windows), dpi, sizeof(dpi));
    fprintf(file, "Wine settings: Windows %s, DPI %s (sync, DLL overrides and the rest in the summary's env lines)\n",
            windows[0] ? windows : "not set", dpi[0] ? dpi : "96 (100 %, Wine's default)");
    /* the game's last launch, when it was on another route: how that one ended */
    last_launch_path(home, appid, last_path, sizeof(last_path));
    {
        FILE* record = fopen(last_path, "r");
        char last_route[128] = "", line[1024];
        if (record) {
            while (fgets(line, sizeof(line), record)) {
                if (!strncmp(line, "route=", 6)) {
                    snprintf(last_route, sizeof(last_route), "%s", line + 6);
                    last_route[strcspn(last_route, "\n")] = '\0';
                } else if (!strncmp(line, "ended=", 6)) {
                    snprintf(last, sizeof(last), "%s", line + 6);
                    last[strcspn(last, "\n")] = '\0';
                }
            }
            fclose(record);
        }
        if (last_route[0] && route && strcmp(last_route, route) && last[0]) {
            char today[PATH_MAX], day_stamp[64];
            snprintf(text, sizeof(text), "Route changed from %s to %s. The last launch, on %s: %s\n", last_route, route,
                     last_route, last);
            fputs(text, file);
            if (ms_log_today_path(home, today, sizeof(today)) && ms_log_stamp(day_stamp, sizeof(day_stamp))) {
                char line_text[sizeof(text) + 160];
                snprintf(line_text, sizeof(line_text), "[%s] appid=%u %s", day_stamp, appid, text);
                append_text(today, line_text);
            }
        }
    }
    fputs("\n", file);
    fclose(file);
    return true;
}

/* Wine's thread id at the start of its lines ("0124:err:..."), which differs between repeats of a line. */
static const char* without_thread(const char* line) {
    size_t i = 0;
    while (isxdigit((unsigned char)line[i]) && i < 8)
        i++;
    return i >= 4 && line[i] == ':' ? line + i + 1 : line;
}

typedef struct {
    const char* text; /* without its thread id */
    size_t first;     /* the line it first appears at */
    unsigned long count;
} distinct_line;

static uint64_t text_hash(const char* text) {
    uint64_t hash = 1469598103934665603ULL;
    for (; *text; text++)
        hash = (hash ^ (unsigned char)*text) * 1099511628211ULL;
    return hash;
}

static bool read_whole(const char* path, char** data, size_t* length, size_t* skipped) {
    FILE* file = fopen(path, "rb");
    long size;
    *data = NULL;
    *length = *skipped = 0;
    if (!file)
        return false;
    if (fseek(file, 0, SEEK_END) != 0 || (size = ftell(file)) < 0) {
        fclose(file);
        return false;
    }
    if ((size_t)size > GROUP_MOST_BYTES) {
        *skipped = (size_t)size - GROUP_MOST_BYTES;
        size = GROUP_MOST_BYTES;
    }
    if (fseek(file, (long)*skipped, SEEK_SET) != 0 || !(*data = malloc((size_t)size + 1))) {
        fclose(file);
        return false;
    }
    *length = fread(*data, 1, (size_t)size, file);
    (*data)[*length] = '\0';
    fclose(file);
    return true;
}

bool ms_launch_log_group_repeats(const char* path) {
    char *data, *at, temp[PATH_MAX];
    size_t length, skipped, lines = 0, capacity = 1024, distinct_count = 0;
    char** line_list;
    distinct_line* distinct;
    size_t* owner;
    unsigned* slots;
    FILE* out;
    if (!path || !read_whole(path, &data, &length, &skipped))
        return false;
    line_list = malloc(capacity * sizeof(*line_list));
    distinct = calloc(GROUP_MOST_DISTINCT, sizeof(*distinct));
    slots = calloc(GROUP_SLOTS, sizeof(*slots)); /* a distinct line's index + 1; 0 for an empty slot */
    if (!line_list || !distinct || !slots) {
        free(line_list);
        free(distinct);
        free(slots);
        free(data);
        return false;
    }
    for (at = data; *at;) {
        char* end = strchr(at, '\n');
        if (lines == capacity) {
            char** grown = realloc(line_list, (capacity *= 2) * sizeof(*line_list));
            if (!grown)
                break;
            line_list = grown;
        }
        line_list[lines++] = at;
        if (!end)
            break;
        *end = '\0';
        at = end + 1;
    }
    owner = malloc((lines ? lines : 1) * sizeof(*owner));
    if (!owner) {
        free(line_list);
        free(distinct);
        free(slots);
        free(data);
        return false;
    }
    /* owner[i]: the distinct line line i repeats, or SIZE_MAX for a line kept as it is */
    for (size_t i = 0; i < lines; i++) {
        const char* text = without_thread(line_list[i]);
        size_t found = SIZE_MAX;
        owner[i] = SIZE_MAX;
        size_t slot;
        if (!*text)
            continue;
        for (slot = (size_t)(text_hash(text) & (GROUP_SLOTS - 1)); slots[slot]; slot = (slot + 1) & (GROUP_SLOTS - 1))
            if (!strcmp(distinct[slots[slot] - 1].text, text)) {
                found = slots[slot] - 1;
                break;
            }
        if (found == SIZE_MAX && distinct_count < GROUP_MOST_DISTINCT) {
            distinct[distinct_count] = (distinct_line){text, i, 0};
            found = distinct_count++;
            slots[slot] = (unsigned)found + 1;
        }
        if (found != SIZE_MAX) {
            distinct[found].count++;
            owner[i] = found;
        }
    }
    snprintf(temp, sizeof(temp), "%s.grouping", path);
    out = fopen(temp, "w");
    if (out) {
        if (skipped)
            fprintf(out, "[the first %zu bytes are left out]\n", skipped);
        for (size_t i = 0; i < lines; i++) {
            if (owner[i] == SIZE_MAX) {
                fprintf(out, "%s\n", line_list[i]);
                continue;
            }
            if (distinct[owner[i]].first != i)
                continue;
            if (distinct[owner[i]].count > 1)
                fprintf(out, "%s  [repeated %lu times]\n", line_list[i], distinct[owner[i]].count);
            else
                fprintf(out, "%s\n", line_list[i]);
        }
    }
    free(owner);
    free(line_list);
    free(distinct);
    free(slots);
    free(data);
    if (!out || fclose(out) != 0 || rename(temp, path) != 0) {
        (void)unlink(temp);
        return false;
    }
    return true;
}

/* Whether the log shows Wine reporting a crash: an unhandled exception, or its crash dialog's text. */
static bool log_shows_crash(const char* path) {
    FILE* file = fopen(path, "r");
    char line[4096];
    bool crashed = false;
    if (!file)
        return false;
    while (!crashed && fgets(line, sizeof(line), file))
        crashed = strstr(line, "Unhandled exception") || strstr(line, "unhandled exception") ||
                  strstr(line, "Unhandled page fault") || strstr(line, "wine: Assertion failed");
    fclose(file);
    return crashed;
}

typedef struct {
    char home[PATH_MAX];
    char path[PATH_MAX];
    char route[128];
    unsigned appid;
    bool exited;
    int status;
    bool stopped;
    unsigned long long ran_ms;
} launch_end;

static void* launch_end_worker(void* raw) {
    launch_end* end = raw;
    char ending[512], ran[64], text[1024], today[PATH_MAX], stamp[64], last_path[PATH_MAX];
    unsigned long long seconds = end->ran_ms / 1000ULL;
    bool crashed = false;
    if (seconds >= 3600)
        snprintf(ran, sizeof(ran), "%lluh %llum", seconds / 3600, seconds % 3600 / 60);
    else if (seconds >= 60)
        snprintf(ran, sizeof(ran), "%llum %llus", seconds / 60, seconds % 60);
    else
        snprintf(ran, sizeof(ran), "%llus", seconds);
    if (end->stopped)
        snprintf(ending, sizeof(ending), "stopped from MetalSharp after %s", ran);
    else if (end->exited && WIFSIGNALED(end->status)) {
        int signal_number = WTERMSIG(end->status);
        crashed =
            signal_number != SIGTERM && signal_number != SIGKILL && signal_number != SIGINT && signal_number != SIGHUP;
        snprintf(ending, sizeof(ending), "killed by signal %d (%s) after %s", signal_number, strsignal(signal_number),
                 ran);
    } else if (end->exited && WIFEXITED(end->status)) {
        crashed = WEXITSTATUS(end->status) != 0;
        snprintf(ending, sizeof(ending), "exit code %d after %s", WEXITSTATUS(end->status), ran);
    } else
        snprintf(ending, sizeof(ending), "ended after about %s (its exit code isn't known)", ran);
    if (!end->stopped && end->path[0] && log_shows_crash(end->path))
        crashed = true;
    if (crashed)
        strncat(ending, "; it looks like a crash", sizeof(ending) - strlen(ending) - 1);
    if (end->path[0]) {
        (void)ms_launch_log_group_repeats(end->path);
        snprintf(text, sizeof(text), "\nLaunch ended: %s\n", ending);
        append_text(end->path, text);
    }
    if (ms_log_today_path(end->home, today, sizeof(today)) && ms_log_stamp(stamp, sizeof(stamp))) {
        snprintf(text, sizeof(text), "[%s] Launch ended: appid=%u route=%s, %s%s%s\n", stamp, end->appid, end->route,
                 ending, end->path[0] ? ". Log: " : "", end->path[0] ? end->path : "");
        append_text(today, text);
    }
    last_launch_path(end->home, end->appid, last_path, sizeof(last_path));
    {
        char directory[PATH_MAX];
        snprintf(directory, sizeof(directory), "%s/logs/launches/last", end->home);
        if (make_directory(directory)) {
            FILE* record = fopen(last_path, "w");
            if (record) {
                fprintf(record, "route=%s\nended=%s\n", end->route, ending);
                fclose(record);
            }
        }
    }
    free(end);
    return NULL;
}

void ms_launch_log_end(const char* home, const char* path, unsigned appid, const char* route, bool exited, int status,
                       bool stopped, unsigned long long ran_ms) {
    launch_end* end;
    pthread_t thread;
    pthread_attr_t attributes;
    if (!home || !appid || !(end = calloc(1, sizeof(*end))))
        return;
    snprintf(end->home, sizeof(end->home), "%s", home);
    snprintf(end->path, sizeof(end->path), "%s", path ? path : "");
    snprintf(end->route, sizeof(end->route), "%s", route ? route : "?");
    end->appid = appid;
    end->exited = exited;
    end->status = status;
    end->stopped = stopped;
    end->ran_ms = ran_ms;
    if (pthread_attr_init(&attributes) != 0) {
        launch_end_worker(end);
        return;
    }
    (void)pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&thread, &attributes, launch_end_worker, end) != 0)
        launch_end_worker(end);
    pthread_attr_destroy(&attributes);
}

bool ms_launch_log_summary_variable(const char* entry) {
    static const char* const prefixes[] = {"WINE",   "MS_",   "METALSHARP_", "DXMT_",       "MULLION_", "DXVK_",
                                           "VKD3D_", "MTL_",  "MVK_",        "MOLTENVK_",   "D3DM_",    "ROSETTA_",
                                           "FEX_",   "DYLD_", "SteamAppId=", "SteamGameId="};
    static const char* const secrets[] = {"TOKEN", "SECRET", "PASSWORD",   "PASSWD",
                                          "AUTH",  "COOKIE", "CREDENTIAL", "KEY"};
    const char* equals = strchr(entry, '=');
    size_t name_length;
    bool wanted = false;
    if (!equals)
        return false;
    name_length = (size_t)(equals - entry);
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]) && !wanted; i++)
        wanted = !strncmp(entry, prefixes[i], strlen(prefixes[i]));
    for (size_t i = 0; wanted && i < sizeof(secrets) / sizeof(secrets[0]); i++) {
        size_t length = strlen(secrets[i]);
        for (size_t at = 0; wanted && at + length <= name_length; at++)
            wanted = strncasecmp(entry + at, secrets[i], length) != 0;
    }
    return wanted;
}

/* Secrets in what a program prints: a value of 16 or more characters after a name ending in token, code, password,
 * secret, auth or bearer (`access_token=…`, `"refresh_token": "…"`, `-AUTH_PASSWORD=…`, `Bearer …`), an Epic
 * session token (`eg1~…`) and a JSON web token (`eyJ…`). Each becomes "[redacted]", so the output is never longer
 * than the input. Async-signal-safe: it runs in a forked child of the threaded backend. */
#define REDACTED       "[redacted]"
#define REDACT_MINIMUM 16

static bool redact_value_char(char c) {
    return c && c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '&' && c != '"' && c != '\'' && c != ',' &&
           c != ';' && c != '<' && c != '>' && c != ')' && c != ']' && c != '}';
}

static bool redact_token_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
           c == '-' || c == '~' || c == '+' || c == '/' || c == '=';
}

static bool redact_name_end(const char* in, size_t at) {
    if (at > 0 && (in[at - 1] == '"' || in[at - 1] == '\'')) /* a JSON key: "access_token": */
        at--;
    static const char* const names[] = {"token", "code", "password", "passwd", "secret", "auth"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        size_t length = 0;
        while (names[i][length])
            length++;
        if (at >= length && !strncasecmp(in + at - length, names[i], length))
            return true;
    }
    return false;
}

static size_t redact_run(const char* in, size_t length, size_t at, bool (*member)(char)) {
    size_t end = at;
    while (end < length && member(in[end]))
        end++;
    return end - at;
}

size_t ms_launch_log_redact(const char* in, size_t length, char* out) {
    size_t read = 0, written = 0;
    while (read < length) {
        size_t value = 0, keep = 0;
        if (length - read > 4 && !strncmp(in + read, "eg1~", 4)) {
            keep = 4;
            value = redact_run(in, length, read + keep, redact_token_char);
        } else if (length - read > 3 && !strncmp(in + read, "eyJ", 3) &&
                   (read == 0 || !redact_token_char(in[read - 1]))) {
            value = redact_run(in, length, read, redact_token_char);
        } else if (((in[read] == '=' || in[read] == ':') && redact_name_end(in, read)) ||
                   (in[read] == ' ' && read >= 6 && !strncasecmp(in + read - 6, "bearer", 6))) {
            /* the separator and any quote or space after it stay */
            keep = 1;
            while (read + keep < length &&
                   (in[read + keep] == ' ' || in[read + keep] == '"' || in[read + keep] == '\''))
                keep++;
            value = redact_run(in, length, read + keep, redact_value_char);
        }
        if (value >= REDACT_MINIMUM) {
            for (size_t i = 0; i < keep; i++)
                out[written++] = in[read + i];
            for (size_t i = 0; i < sizeof(REDACTED) - 1; i++)
                out[written++] = REDACTED[i];
            read += keep + value;
            continue;
        }
        out[written++] = in[read++];
    }
    return written;
}

static void write_redacted(int fd, const char* text, size_t length) {
    char clean[4096];
    while (length > 0) {
        size_t chunk = length < sizeof(clean) ? length : sizeof(clean);
        (void)!write(fd, clean, ms_launch_log_redact(text, chunk, clean));
        text += chunk;
        length -= chunk;
    }
}

/* Copies the pipe into the log a line at a time, redacted, until every writer has closed it. It outlives a signal to
 * the game's process group, so a Wine process still writing never meets a closed pipe. */
static void redact_filter(int input, int log) {
    char buffer[16384];
    size_t used = 0;
    for (int signal_number = 1; signal_number < NSIG; signal_number++)
        if (signal_number != SIGKILL && signal_number != SIGSTOP)
            (void)signal(signal_number, signal_number == SIGCHLD ? SIG_DFL : SIG_IGN);
    for (;;) {
        ssize_t received = read(input, buffer + used, sizeof(buffer) - used);
        size_t line_end;
        if (received < 0 && errno == EINTR)
            continue;
        if (received <= 0)
            break;
        used += (size_t)received;
        line_end = used;
        while (line_end > 0 && buffer[line_end - 1] != '\n')
            line_end--;
        if (line_end == 0 && used < sizeof(buffer))
            continue; /* the line is not done */
        if (line_end == 0)
            line_end = used; /* a line longer than the buffer goes in parts */
        write_redacted(log, buffer, line_end);
        memmove(buffer, buffer + line_end, used - line_end);
        used -= line_end;
    }
    write_redacted(log, buffer, used);
    _exit(0);
}

/* Output to the log through a redacting filter process; false leaves the descriptors as they were. The filter is
 * forked twice, so it is no child of the program (launchd reaps it), and sits in its own process group, out of the
 * game's: stopping a game, or waiting for its group to empty, never counts it. */
static bool child_output_redacted(int log) {
    int pipe_ends[2], status;
    pid_t middle, waited;
    if (pipe(pipe_ends) != 0)
        return false;
    middle = fork();
    if (middle < 0) {
        close(pipe_ends[0]);
        close(pipe_ends[1]);
        return false;
    }
    if (middle == 0) {
        pid_t filter = fork();
        if (filter != 0)
            _exit(filter < 0 ? 1 : 0);
        (void)setpgid(0, 0);
        long maximum = sysconf(_SC_OPEN_MAX);
        if (maximum < 0 || maximum > 65536)
            maximum = 65536;
        for (int fd = 0; fd < (int)maximum; fd++)
            if (fd != pipe_ends[0] && fd != log)
                close(fd);
        redact_filter(pipe_ends[0], log);
    }
    do
        waited = waitpid(middle, &status, 0);
    while (waited < 0 && errno == EINTR);
    close(pipe_ends[0]);
    /* with SIGCHLD ignored the middle process is reaped for us (ECHILD) */
    if (waited < 0 ? errno != ECHILD : !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        close(pipe_ends[1]);
        return false;
    }
    (void)dup2(pipe_ends[1], STDERR_FILENO);
    (void)dup2(pipe_ends[1], STDOUT_FILENO);
    if (pipe_ends[1] != STDERR_FILENO && pipe_ends[1] != STDOUT_FILENO)
        close(pipe_ends[1]);
    return true;
}

extern char** environ;

void ms_launch_log_write_summary(int fd, const char* stamp, const char* runtime, unsigned id, const char* pipeline,
                                 const char* env_pipeline, const char* executable, const char* cwd,
                                 char* const argv[]) {
    char line[1024];
    int length;
    if (fd < 0)
        return;
    if (!pipeline)
        pipeline = "?";
    if (!env_pipeline)
        env_pipeline = pipeline;
    length = snprintf(line, sizeof(line),
                      "[%s] Launch summary: appid=%u route=%s%s%s runtime=%s MetalSharp %s, MetalSharp Wine %s\n",
                      stamp ? stamp : "", id, pipeline, strcmp(pipeline, env_pipeline) ? " environment=" : "",
                      strcmp(pipeline, env_pipeline) ? env_pipeline : "", runtime ? runtime : "?", MS_BACKEND_VERSION,
                      ms_wine_release_version());
    if (length > 0)
        (void)!write(fd, line, (size_t)length < sizeof(line) ? (size_t)length : sizeof(line) - 1);
    length = snprintf(line, sizeof(line), "  executable: %s\n  folder: %s\n  command:", executable ? executable : "",
                      cwd ? cwd : "");
    if (length > 0)
        (void)!write(fd, line, (size_t)length < sizeof(line) ? (size_t)length : sizeof(line) - 1);
    for (size_t i = 0; argv && argv[i]; i++) {
        length = snprintf(line, sizeof(line), " %s", argv[i]);
        if (length > 0)
            write_redacted(fd, line, (size_t)length < sizeof(line) ? (size_t)length : sizeof(line) - 1);
    }
    (void)!write(fd, "\n", 1);
    for (char** entry = environ; entry && *entry; entry++) {
        if (!ms_launch_log_summary_variable(*entry))
            continue;
        length = snprintf(line, sizeof(line), "  env: %s\n", *entry);
        if (length > 0 && (size_t)length >= sizeof(line)) {
            /* a long value is cut, its line kept */
            line[sizeof(line) - 2] = '\n';
            length = (int)sizeof(line) - 1;
        }
        if (length > 0)
            (void)!write(fd, line, (size_t)length);
    }
}

void ms_launch_log_child_output(const char* path, const char* stamp, const char* runtime, unsigned id,
                                const char* pipeline, const char* executable, const char* cwd, char* const argv[],
                                bool wine_errors) {
    int fd;
    const char* debug;
    if (!path || !path[0] || (fd = open(path, O_WRONLY | O_APPEND | O_CREAT, 0644)) < 0)
        return;
    debug = getenv("WINEDEBUG");
    if (wine_errors && (!debug || !strcmp(debug, "-all")))
        setenv("WINEDEBUG", "fixme-all,warn-all", 1);
    ms_launch_log_write_summary(fd, stamp, runtime, id, pipeline, pipeline, executable, cwd, argv);
    (void)!write(fd, "\n--- Wine ---\n", 14);
    if (!child_output_redacted(fd)) {
        (void)dup2(fd, STDERR_FILENO);
        (void)dup2(fd, STDOUT_FILENO);
    }
    close(fd);
}

void ms_launch_log_child_summary(const char* path, const char* stamp, const char* runtime, unsigned id,
                                 const char* pipeline, const char* executable, const char* cwd, char* const argv[],
                                 const char* output_log) {
    char line[PATH_MAX + 32];
    int fd, length;
    if (!path || !path[0] || (fd = open(path, O_WRONLY | O_APPEND | O_CREAT, 0644)) < 0)
        return;
    ms_launch_log_write_summary(fd, stamp, runtime, id, pipeline, pipeline, executable, cwd, argv);
    if (output_log && output_log[0]) {
        length = snprintf(line, sizeof(line), "  output: %s\n", output_log);
        if (length > 0)
            (void)!write(fd, line, (size_t)length < sizeof(line) ? (size_t)length : sizeof(line) - 1);
    }
    close(fd);
}

typedef struct {
    char home[PATH_MAX];
    char path[PATH_MAX];
    char route[128];
    unsigned appid;
    int queue;
    struct timespec started;
} launch_watch;

static unsigned long long millis_since(const struct timespec* started) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (unsigned long long)(now.tv_sec - started->tv_sec) * 1000ULL +
           (unsigned long long)((now.tv_nsec - started->tv_nsec) / 1000000L);
}

static void* launch_watch_worker(void* raw) {
    launch_watch* watch = raw;
    struct kevent event;
    int received;
    bool exited = false;
    int status = 0;
    do
        received = kevent(watch->queue, NULL, 0, &event, 1, NULL);
    while (received < 0 && errno == EINTR);
    if (received == 1 && (event.fflags & NOTE_EXIT) && !(event.flags & EV_ERROR)) {
        exited = (event.fflags & NOTE_EXITSTATUS) != 0;
        status = (int)event.data;
    }
    close(watch->queue);
    ms_launch_log_end(watch->home, watch->path, watch->appid, watch->route, exited, status, false,
                      millis_since(&watch->started));
    free(watch);
    return NULL;
}

void ms_launch_log_watch(const char* home, const char* path, unsigned appid, const char* route, pid_t pid) {
    launch_watch* watch;
    struct kevent change;
    pthread_t thread;
    pthread_attr_t attributes;
    if (!home || !path || !path[0] || !appid || pid <= 0 || !(watch = calloc(1, sizeof(*watch))))
        return;
    snprintf(watch->home, sizeof(watch->home), "%s", home);
    snprintf(watch->path, sizeof(watch->path), "%s", path);
    snprintf(watch->route, sizeof(watch->route), "%s", route ? route : "?");
    watch->appid = appid;
    (void)clock_gettime(CLOCK_MONOTONIC, &watch->started);
    /* registered here, before the thread, so a program that exits at once is still seen */
    watch->queue = kqueue();
    EV_SET(&change, pid, EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT | NOTE_EXITSTATUS, 0, NULL);
    if (watch->queue < 0 || kevent(watch->queue, &change, 1, NULL, 0, NULL) != 0) {
        /* already gone and reaped: how it ended isn't known */
        if (watch->queue >= 0)
            close(watch->queue);
        ms_launch_log_end(home, path, appid, route, false, 0, false, 0);
        free(watch);
        return;
    }
    if (pthread_attr_init(&attributes) != 0) {
        close(watch->queue);
        free(watch);
        return;
    }
    (void)pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&thread, &attributes, launch_watch_worker, watch) != 0) {
        close(watch->queue);
        free(watch);
    }
    pthread_attr_destroy(&attributes);
}
