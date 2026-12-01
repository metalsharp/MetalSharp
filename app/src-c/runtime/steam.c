#include "metalsharp_backend/steam.h"

#include "metalsharp_backend/config.h"
#include "metalsharp_backend/curl_config.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/json_writer.h"
#include "metalsharp_backend/local_socket.h"
#include "metalsharp_backend/mtsp.h"
#include "metalsharp_backend/steam_actions.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char* join_path(const char* left, const char* right) {
    size_t a = strlen(left), b = strlen(right);
    bool slash = a > 0 && left[a - 1] != '/';
    char* path = (char*)malloc(a + b + (slash ? 2 : 1));
    if (path != NULL)
        (void)snprintf(path, a + b + (slash ? 2 : 1), "%s%s%s", left, slash ? "/" : "", right);
    return path;
}

static bool mkdir_p(const char* path);
static bool contains_ci(const char* text, const char* needle);

static bool steam_regular_file(const char* path) {
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static unsigned long long icon_png_area(const char* name) {
    for (const char* p = name; p && *p; p++) {
        char* width_end = NULL;
        char* height_end = NULL;
        unsigned long long width, height;
        if (!isdigit((unsigned char)*p))
            continue;
        errno = 0;
        width = strtoull(p, &width_end, 10);
        if (errno || width_end == p || *width_end != 'x' || !isdigit((unsigned char)width_end[1]))
            continue;
        errno = 0;
        height = strtoull(width_end + 1, &height_end, 10);
        if (errno || height_end == width_end + 1 || (*height_end != '_' && *height_end != '.') || !height ||
            width > ULLONG_MAX / height)
            continue;
        return width * height;
    }
    return 1;
}

static bool has_app_extension(const char* name) {
    size_t length = name ? strlen(name) : 0;
    return length > 4 && strcasecmp(name + length - 4, ".app") == 0;
}

static char* steam_native_app_bundle(const char* game_directory) {
    struct stat st;
    if (!game_directory || stat(game_directory, &st) != 0 || !S_ISDIR(st.st_mode))
        return NULL;
    if (has_app_extension(game_directory))
        return strdup(game_directory);
    DIR* directory = opendir(game_directory);
    struct dirent* entry;
    if (!directory)
        return NULL;
    char* result = NULL;
    while ((entry = readdir(directory)) != NULL) {
        if (!has_app_extension(entry->d_name))
            continue;
        char* candidate = join_path(game_directory, entry->d_name);
        if (candidate && stat(candidate, &st) == 0 && S_ISDIR(st.st_mode)) {
            result = candidate;
            break;
        }
        free(candidate);
    }
    closedir(directory);
    return result;
}

static bool steam_exe_name_allowed(const char* name) {
    return name && strcasecmp(name, "unitycrashhandler64.exe") != 0 && !contains_ci(name, "crashreport") &&
           !contains_ci(name, "uninstall") && !contains_ci(name, "setup") && !contains_ci(name, "d3dconfig");
}

static void find_steam_executable(const char* directory, unsigned depth, char** result, int* score) {
    DIR* dir;
    struct dirent* entry;
    if (!directory || depth > 6 || !result || !score)
        return;
    dir = opendir(directory);
    if (!dir)
        return;
    while ((entry = readdir(dir)) != NULL) {
        char* path;
        struct stat st;
        int candidate_score;
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
        path = join_path(directory, entry->d_name);
        if (!path || stat(path, &st) != 0) {
            free(path);
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            find_steam_executable(path, depth + 1, result, score);
            free(path);
            continue;
        }
        if (!S_ISREG(st.st_mode) ||
            strcasecmp(entry->d_name + strlen(entry->d_name) - (strlen(entry->d_name) >= 4 ? 4 : 0), ".exe") != 0 ||
            !steam_exe_name_allowed(entry->d_name)) {
            free(path);
            continue;
        }
        candidate_score = 100 - (int)depth * 10;
        if (contains_ci(entry->d_name, "shipping"))
            candidate_score -= 5;
        if (*result == NULL || candidate_score > *score) {
            free(*result);
            *result = path;
            *score = candidate_score;
        } else {
            free(path);
        }
    }
    closedir(dir);
}

static const char* steam_icon_tool(const char* name) {
    static const char* prefixes[] = {"/opt/homebrew/bin/", "/usr/local/bin/", "/usr/bin/"};
    static char paths[2][PATH_MAX];
    const char* bundled =
        !strcmp(name, "icotool") ? getenv("METALSHARP_ICOTOOL_PATH") : getenv("METALSHARP_WRESTOOL_PATH");
    size_t slot = !strcmp(name, "icotool");
    if (bundled && access(bundled, X_OK) == 0)
        return bundled;
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        snprintf(paths[slot], sizeof(paths[slot]), "%s%s", prefixes[i], name);
        if (access(paths[slot], X_OK) == 0)
            return paths[slot];
    }
    return NULL;
}

static char* steam_embedded_icon(const char* game_directory, bool refresh) {
    const char* wrestool;
    const char* icotool;
    char* cache = game_directory ? join_path(game_directory, ".metalsharp/steam-embedded-icon.png") : NULL;
    char* output;
    char* resource;
    char* executable = NULL;
    char* best_image = NULL;
    unsigned long long best_area = 0;
    int score = -1;
    DIR* dir;
    struct dirent* entry;
    int status = 0;
    pid_t pid;
    if (!cache)
        return NULL;
    if (steam_regular_file(cache))
        return cache;
    if (!refresh) {
        free(cache);
        return NULL;
    }
    wrestool = steam_icon_tool("wrestool");
    icotool = steam_icon_tool("icotool");
    output = join_path(game_directory, ".metalsharp/steam-icon");
    resource = output ? join_path(output, "resource.ico") : NULL;
    if (!wrestool || !icotool || !output || !resource) {
        free(cache);
        free(output);
        free(resource);
        return NULL;
    }
    {
        char* cache_directory = join_path(game_directory, ".metalsharp");
        if (cache_directory) {
            (void)mkdir_p(cache_directory);
            free(cache_directory);
        }
    }
    find_steam_executable(game_directory, 0, &executable, &score);
    if (!executable || !mkdir_p(output))
        goto fail;
    pid = fork();
    if (pid == 0) {
        int fd = open(resource, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        char* const args[] = {(char*)wrestool, "-x", "--type=14", executable, NULL};
        if (fd < 0 || dup2(fd, STDOUT_FILENO) < 0)
            _exit(127);
        close(fd);
        execv(wrestool, args);
        _exit(127);
    }
    if (pid <= 0)
        goto fail;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        goto fail;
    pid = fork();
    if (pid == 0) {
        char* const args[] = {(char*)icotool, "-x", "-o", output, resource, NULL};
        execv(icotool, args);
        _exit(127);
    }
    if (pid <= 0)
        goto fail;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        goto fail;
    dir = opendir(output);
    if (!dir)
        goto fail;
    while ((entry = readdir(dir)) != NULL) {
        char* image;
        size_t length = strlen(entry->d_name);
        if (length < 4 || strcasecmp(entry->d_name + length - 4, ".png") != 0)
            continue;
        image = join_path(output, entry->d_name);
        if (image) {
            unsigned long long area = icon_png_area(entry->d_name);
            if (area > best_area) {
                free(best_image);
                best_image = image;
                best_area = area;
            } else {
                free(image);
            }
        }
    }
    closedir(dir);
    if (best_image && rename(best_image, cache) == 0) {
        free(best_image);
        unlink(resource);
        rmdir(output);
        free(executable);
        free(output);
        free(resource);
        return cache;
    }
    free(best_image);
fail:
    free(executable);
    unlink(resource);
    if (output)
        rmdir(output);
    free(output);
    free(resource);
    free(cache);
    return NULL;
}

char* ms_steam_extract_executable_icon(const char* home, const char* executable, unsigned cache_key) {
    const char* wrestool = NULL;
    const char* icotool = NULL;
    char relative[128], temp_relative[128];
    char *art_dir = NULL, *cache = NULL, *temp = NULL, *resource = NULL, *png_dir = NULL;
    DIR* dir = NULL;
    struct dirent* entry;
    char* best_image = NULL;
    unsigned long long best_area = 0;
    char* result = NULL;
    int status = 0;
    pid_t pid, waited;
    if (!home || !executable)
        return NULL;
    snprintf(relative, sizeof(relative), "cache/ubisoft-connect/artwork/%u.png", cache_key);
    snprintf(temp_relative, sizeof(temp_relative), "cache/ubisoft-connect/artwork/.%u-extract", cache_key);
    cache = join_path(home, relative);
    if (!cache)
        goto done;
    if (steam_regular_file(cache)) {
        result = cache;
        cache = NULL;
        goto done;
    }
    wrestool = steam_icon_tool("wrestool");
    icotool = steam_icon_tool("icotool");
    if (!wrestool || !icotool)
        goto done;
    art_dir = join_path(home, "cache/ubisoft-connect/artwork");
    temp = join_path(home, temp_relative);
    resource = temp ? join_path(temp, "resource.ico") : NULL;
    png_dir = temp ? join_path(temp, "png") : NULL;
    if (!art_dir || !temp || !resource || !png_dir || !mkdir_p(art_dir))
        goto done;
    (void)mkdir(temp, 0700);
    (void)mkdir(png_dir, 0700);
    pid = fork();
    if (pid == 0) {
        int fd = open(resource, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        int null_fd = open("/dev/null", O_WRONLY);
        char* const args[] = {(char*)wrestool, "-x", "--type=14", (char*)executable, NULL};
        if (null_fd >= 0) {
            (void)dup2(null_fd, STDERR_FILENO);
            close(null_fd);
        }
        if (fd < 0 || dup2(fd, STDOUT_FILENO) < 0)
            _exit(127);
        close(fd);
        execv(wrestool, args);
        _exit(127);
    }
    if (pid <= 0)
        goto done;
    do
        waited = waitpid(pid, &status, 0);
    while (waited < 0 && errno == EINTR);
    if (waited != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        goto done;
    pid = fork();
    if (pid == 0) {
        int null_fd = open("/dev/null", O_WRONLY);
        char* const args[] = {(char*)icotool, "-x", "-o", png_dir, resource, NULL};
        if (null_fd >= 0) {
            (void)dup2(null_fd, STDERR_FILENO);
            close(null_fd);
        }
        execv(icotool, args);
        _exit(127);
    }
    if (pid <= 0)
        goto done;
    do
        waited = waitpid(pid, &status, 0);
    while (waited < 0 && errno == EINTR);
    if (waited != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        goto done;
    dir = opendir(png_dir);
    if (dir) {
        while ((entry = readdir(dir)) != NULL) {
            size_t n = strlen(entry->d_name);
            char* image;
            if (n < 4 || strcasecmp(entry->d_name + n - 4, ".png"))
                continue;
            image = join_path(png_dir, entry->d_name);
            if (image) {
                unsigned long long area = icon_png_area(entry->d_name);
                if (area > best_area) {
                    free(best_image);
                    best_image = image;
                    best_area = area;
                } else {
                    free(image);
                }
            }
        }
        closedir(dir);
        dir = NULL;
    }
    if (best_image && rename(best_image, cache) == 0)
        result = strdup(cache);
done:
    free(best_image);
    if (dir)
        closedir(dir);
    if (resource)
        unlink(resource);
    if (png_dir) {
        DIR* cleanup = opendir(png_dir);
        if (cleanup) {
            while ((entry = readdir(cleanup)) != NULL) {
                if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
                    continue;
                char* image = join_path(png_dir, entry->d_name);
                if (image) {
                    unlink(image);
                    free(image);
                }
            }
            closedir(cleanup);
        }
        rmdir(png_dir);
    }
    if (temp)
        rmdir(temp);
    free(art_dir);
    free(cache);
    free(temp);
    free(resource);
    free(png_dir);
    return result;
}

static bool mkdir_p(const char* path) {
    char* copy = strdup(path);
    size_t i;
    if (copy == NULL)
        return false;
    for (i = 1; copy[i] != '\0'; ++i) {
        if (copy[i] == '/') {
            copy[i] = '\0';
            if (mkdir(copy, 0755) != 0 && errno != EEXIST) {
                free(copy);
                return false;
            }
            copy[i] = '/';
        }
    }
    if (mkdir(copy, 0755) != 0 && errno != EEXIST) {
        free(copy);
        return false;
    }
    free(copy);
    return true;
}

static char* read_file(const char* path, size_t* length_out) {
    FILE* file = fopen(path, "rb");
    long size;
    char* data;
    size_t length;
    if (file == NULL || fseek(file, 0, SEEK_END) != 0) {
        if (file != NULL)
            fclose(file);
        return NULL;
    }
    size = ftell(file);
    if (size < 0 || size > 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    data = (char*)malloc((size_t)size + 1);
    if (data == NULL) {
        fclose(file);
        return NULL;
    }
    length = fread(data, 1, (size_t)size, file);
    fclose(file);
    data[length] = '\0';
    if (length_out != NULL)
        *length_out = length;
    return data;
}

static char* saved_key(const char* home) {
    char* path = join_path(home, "cache/steam_config.json");
    char* text;
    size_t length;
    char error[128];
    ms_json* json;
    char* key = NULL;
    if (path == NULL)
        return NULL;
    text = read_file(path, &length);
    free(path);
    if (text == NULL)
        return strdup("");
    json = ms_json_parse(text, length, error, sizeof(error));
    free(text);
    if (json != NULL)
        (void)ms_json_as_string(ms_json_object_get(json, "steam_api_key"), &key);
    ms_json_free(json);
    return key == NULL ? strdup("") : key;
}

static char* steam_id_from_loginusers(const char* path) {
    char* text = read_file(path, NULL);
    char* line;
    if (text == NULL)
        return NULL;
    line = text;
    while (line != NULL && *line != '\0') {
        char* end = strchr(line, '\n');
        char* start = line;
        char* quote;
        size_t length;
        while (*start == ' ' || *start == '\t' || *start == '\r')
            start++;
        quote = *start == '"' ? strchr(start + 1, '"') : NULL;
        length = quote == NULL ? 0 : (size_t)(quote - start - 1);
        if (quote != NULL && length == 17 && !strncmp(start + 1, "7656", 4)) {
            bool digits = true;
            for (size_t i = 0; i < length; i++) {
                if (!isdigit((unsigned char)start[1 + i])) {
                    digits = false;
                    break;
                }
            }
            if (digits) {
                char* result = strndup(start + 1, length);
                free(text);
                return result;
            }
        }
        line = end == NULL ? NULL : end + 1;
    }
    free(text);
    return NULL;
}

static char* detected_steam_id(const char* metalsharp_home) {
    const char* home = getenv("HOME");
    char* native = home == NULL ? NULL : join_path(home, "Library/Application Support/Steam/config/loginusers.vdf");
    char* wine = join_path(metalsharp_home, "prefix-steam/drive_c/Program Files (x86)/Steam/config/loginusers.vdf");
    char* result = native == NULL ? NULL : steam_id_from_loginusers(native);
    if (result == NULL && wine != NULL)
        result = steam_id_from_loginusers(wine);
    free(native);
    free(wine);
    return result;
}

char* ms_steam_api_key_json(const char* metalsharp_home) {
    char* key = saved_key(metalsharp_home);
    ms_json_writer writer;
    char* result;
    if (key == NULL)
        return NULL;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "key");
    ms_json_writer_string(&writer, key);
    ms_json_writer_object_end(&writer);
    result = ms_json_writer_take(&writer);
    free(key);
    return result;
}

typedef struct {
    unsigned appid;
    char* name;
    /* The native install directory when one exists, otherwise the Wine install directory. */
    char* game_dir;
    char* native_app_path;
    /* The Wine install directory, when the game is installed both ways (a Wine-only install is game_dir). */
    char* wine_game_dir;
    bool native_installed;
    bool wine_installed;
    bool installed;
    /* Steam finished downloading it: the manifest's StateFlags has 4 (fully installed). */
    bool fully_installed;
    /* When MetalSharp first saw it fully installed (epoch seconds), 0 when that is unknown: see stamp_install_times. */
    long long installed_at;
} steam_game;

static char* acf_field(const char* text, const char* key) {
    char prefix[64];
    const char* line = text;
    (void)snprintf(prefix, sizeof(prefix), "\"%s\"", key);
    while (line != NULL && *line != '\0') {
        const char* end = strchr(line, '\n');
        size_t length = end == NULL ? strlen(line) : (size_t)(end - line);
        while (length > 0 && isspace((unsigned char)line[0])) {
            line++;
            length--;
        }
        if (length > strlen(prefix) && strncmp(line, prefix, strlen(prefix)) == 0) {
            const char* first = strchr(line + strlen(prefix), '\"');
            const char* last = first == NULL ? NULL : strchr(first + 1, '\"');
            if (first != NULL && last != NULL && last > first)
                return strndup(first + 1, (size_t)(last - first - 1));
        }
        line = end == NULL ? NULL : end + 1;
    }
    return NULL;
}

static steam_game* find_game(steam_game* games, size_t count, unsigned appid) {
    size_t i;
    for (i = 0; i < count; ++i)
        if (games[i].appid == appid)
            return &games[i];
    return NULL;
}

static bool game_seen(const steam_game* games, size_t count, unsigned appid) {
    size_t i;
    for (i = 0; i < count; ++i)
        if (games[i].appid == appid)
            return true;
    return false;
}

static void collect_steam_games(const char* steamapps, bool wine_library, steam_game** games, size_t* count,
                                size_t* capacity) {
    DIR* dir = opendir(steamapps);
    struct dirent* entry;
    if (dir == NULL)
        return;
    while ((entry = readdir(dir)) != NULL) {
        size_t n = strlen(entry->d_name);
        char *manifest, *text, *id_text, *name, *install, *common, *game_dir;
        char* end;
        unsigned long id;
        steam_game* existing;
        if (n < 17 || strncmp(entry->d_name, "appmanifest_", 12) != 0 || strcmp(entry->d_name + n - 4, ".acf") != 0)
            continue;
        manifest = join_path(steamapps, entry->d_name);
        text = manifest == NULL ? NULL : read_file(manifest, NULL);
        free(manifest);
        if (text == NULL)
            continue;
        id_text = acf_field(text, "appid");
        name = acf_field(text, "name");
        install = acf_field(text, "installdir");
        char* state_text = acf_field(text, "StateFlags");
        unsigned long state_flags = state_text == NULL ? 0 : strtoul(state_text, NULL, 10);
        free(state_text);
        id = id_text == NULL ? 0 : strtoul(id_text, &end, 10);
        free(id_text);
        if (id == 0 || id > 0xffffffffUL || name == NULL || install == NULL) {
            free(text);
            free(name);
            free(install);
            continue;
        }
        common = join_path(steamapps, "common");
        game_dir = common == NULL ? NULL : join_path(common, install);
        free(common);
        existing = find_game(*games, *count, (unsigned)id);
        if (existing != NULL) {
            /* The same appid in another Steam library: remember both installs. The native install stays the
             * library entry by default; enabling Exclude native selects the Wine one instead. */
            existing->fully_installed = existing->fully_installed || (state_flags & 4) != 0;
            if (wine_library) {
                if (!existing->wine_installed) {
                    existing->wine_installed = true;
                    if (existing->native_installed) {
                        existing->wine_game_dir = game_dir;
                        game_dir = NULL;
                    } else if (existing->game_dir == NULL) {
                        existing->game_dir = game_dir;
                        game_dir = NULL;
                    }
                }
            } else {
                char* native_app = steam_native_app_bundle(game_dir);
                if (!existing->native_installed) {
                    existing->native_installed = true;
                    if (existing->wine_installed) {
                        existing->wine_game_dir = existing->game_dir;
                        existing->game_dir = game_dir;
                        game_dir = NULL;
                    }
                }
                if (existing->native_app_path == NULL)
                    existing->native_app_path = native_app;
                else
                    free(native_app);
            }
            free(game_dir);
            free(name);
            free(install);
            free(text);
            continue;
        }
        if (*count == *capacity) {
            size_t next = *capacity == 0 ? 16 : *capacity * 2;
            steam_game* p = realloc(*games, next * sizeof(*p));
            if (p == NULL) {
                free(game_dir);
                free(name);
                free(install);
                free(text);
                continue;
            }
            *games = p;
            *capacity = next;
        }
        (*games)[*count].appid = (unsigned)id;
        (*games)[*count].name = name;
        (*games)[*count].game_dir = game_dir;
        (*games)[*count].native_app_path = wine_library ? NULL : steam_native_app_bundle(game_dir);
        (*games)[*count].wine_game_dir = NULL;
        (*games)[*count].native_installed = !wine_library;
        (*games)[*count].wine_installed = wine_library;
        (*games)[*count].installed = true;
        (*games)[*count].fully_installed = (state_flags & 4) != 0;
        (*games)[*count].installed_at = 0;
        (*count)++;
        free(install);
        free(text);
    }
    closedir(dir);
}

char* ms_steam_library_host_path(const char* steamapps, const char* value, size_t length) {
    char* path = malloc(length + 1);
    char *drive_c, *prefix, *drive_link, *result;
    size_t used = 0;
    if (path == NULL)
        return NULL;
    /* VDF escapes backslashes, so Z:\\Volumes arrives doubled; collapse each run to one separator. */
    for (size_t i = 0; i < length; i++) {
        if (value[i] == '\\') {
            if (used == 0 || path[used - 1] != '/')
                path[used++] = '/';
        } else {
            path[used++] = value[i];
        }
    }
    path[used] = '\0';
    if (!isalpha((unsigned char)path[0]) || path[1] != ':' || (path[2] != '\0' && path[2] != '/'))
        return path;
    /* Wine drive letters live in <prefix>/dosdevices, next to the drive_c that holds steamapps. */
    drive_c = steamapps ? strstr(steamapps, "/drive_c/") : NULL;
    prefix = drive_c ? strndup(steamapps, (size_t)(drive_c - steamapps)) : NULL;
    if (prefix != NULL) {
        char device[4] = {(char)tolower((unsigned char)path[0]), ':', '\0', '\0'};
        char* dosdevices = join_path(prefix, "dosdevices");
        drive_link = dosdevices ? join_path(dosdevices, device) : NULL;
        free(dosdevices);
        free(prefix);
    } else if (tolower((unsigned char)path[0]) == 'z') {
        drive_link = strdup("/");
    } else {
        drive_link = NULL;
    }
    result = drive_link && path[2] == '/' ? join_path(drive_link, path + 3) : drive_link;
    if (result != drive_link)
        free(drive_link);
    free(path);
    return result;
}

/* Binary VDF: a type byte (0x00 map, 0x01 string, 0x02 int32, 0x03 float,
 * 0x04 pointer, 0x06 color, 0x07 uint64, 0x0A int64, 0x08 end of map), a
 * NUL-terminated key, then the value. */
typedef struct {
    const unsigned char* at;
    const unsigned char* end;
} binary_vdf;

static const char* binary_vdf_string(binary_vdf* vdf) {
    const unsigned char* nul = memchr(vdf->at, '\0', (size_t)(vdf->end - vdf->at));
    const char* text = (const char*)vdf->at;
    if (!nul)
        return NULL;
    vdf->at = nul + 1;
    return text;
}

static bool binary_vdf_skip_value(binary_vdf* vdf, unsigned char type, int depth) {
    size_t width = 0;
    switch (type) {
    case 0x00:
        if (depth > 8)
            return false;
        for (;;) {
            unsigned char inner;
            if (vdf->at >= vdf->end)
                return false;
            inner = *vdf->at++;
            if (inner == 0x08)
                return true;
            if (!binary_vdf_string(vdf) || !binary_vdf_skip_value(vdf, inner, depth + 1))
                return false;
        }
    case 0x01:
        return binary_vdf_string(vdf) != NULL;
    case 0x02:
    case 0x03:
    case 0x04:
    case 0x06:
        width = 4;
        break;
    case 0x07:
    case 0x0A:
        width = 8;
        break;
    default:
        return false;
    }
    if ((size_t)(vdf->end - vdf->at) < width)
        return false;
    vdf->at += width;
    return true;
}

static char* shortcut_host_path(const char* steamapps, const char* value) {
    size_t length = value ? strlen(value) : 0;
    if (length >= 2 && value[0] == '"' && value[length - 1] == '"') {
        value++;
        length -= 2;
    }
    return length ? ms_steam_library_host_path(steamapps, value, length) : NULL;
}

size_t ms_steam_shortcuts_parse(const unsigned char* data, size_t length, const char* steamapps,
                                ms_steam_shortcut** shortcuts, size_t* count) {
    binary_vdf vdf = {data, data + length};
    const char* root;
    size_t added = 0;
    if (!data || length < 2 || *vdf.at++ != 0x00 || !(root = binary_vdf_string(&vdf)) ||
        strcasecmp(root, "shortcuts") != 0)
        return 0;
    while (vdf.at < vdf.end) {
        unsigned char type = *vdf.at++;
        unsigned appid = 0;
        unsigned hidden = 0;
        const char *name = NULL, *exe = NULL, *start_dir = NULL, *options = NULL;
        if (type == 0x08)
            break;
        if (!binary_vdf_string(&vdf))
            break;
        if (type != 0x00) {
            if (!binary_vdf_skip_value(&vdf, type, 1))
                break;
            continue;
        }
        for (;;) {
            unsigned char field;
            const char* key;
            if (vdf.at >= vdf.end)
                return added;
            field = *vdf.at++;
            if (field == 0x08)
                break;
            if (!(key = binary_vdf_string(&vdf)))
                return added;
            if (field == 0x01 && (!strcasecmp(key, "AppName") || !strcasecmp(key, "Exe") ||
                                  !strcasecmp(key, "StartDir") || !strcasecmp(key, "LaunchOptions"))) {
                const char* value = binary_vdf_string(&vdf);
                if (!value)
                    return added;
                if (!strcasecmp(key, "AppName"))
                    name = value;
                else if (!strcasecmp(key, "Exe"))
                    exe = value;
                else if (!strcasecmp(key, "StartDir"))
                    start_dir = value;
                else
                    options = value;
            } else if (field == 0x02 && (!strcasecmp(key, "appid") || !strcasecmp(key, "IsHidden"))) {
                unsigned value;
                if (vdf.end - vdf.at < 4)
                    return added;
                value = (unsigned)vdf.at[0] | (unsigned)vdf.at[1] << 8 | (unsigned)vdf.at[2] << 16 |
                        (unsigned)vdf.at[3] << 24;
                vdf.at += 4;
                if (!strcasecmp(key, "appid"))
                    appid = value;
                else
                    hidden = value;
            } else if (!binary_vdf_skip_value(&vdf, field, 2)) {
                return added;
            }
        }
        if (!ms_steam_appid_is_shortcut(appid) || hidden || !name || !name[0] || !exe || !exe[0])
            continue;
        {
            ms_steam_shortcut* grown = realloc(*shortcuts, (*count + 1) * sizeof(**shortcuts));
            ms_steam_shortcut* shortcut;
            if (!grown)
                break;
            *shortcuts = grown;
            shortcut = &grown[*count];
            memset(shortcut, 0, sizeof(*shortcut));
            shortcut->appid = appid;
            shortcut->name = strdup(name);
            shortcut->executable = shortcut_host_path(steamapps, exe);
            shortcut->start_dir = start_dir ? shortcut_host_path(steamapps, start_dir) : NULL;
            shortcut->launch_options = strdup(options ? options : "");
            if (!shortcut->name || !shortcut->executable || !shortcut->launch_options) {
                ms_steam_shortcuts_free(shortcut, 1);
                continue;
            }
            (*count)++;
            added++;
        }
    }
    return added;
}

void ms_steam_shortcuts_free(ms_steam_shortcut* shortcuts, size_t count) {
    for (size_t i = 0; shortcuts && i < count; i++) {
        free(shortcuts[i].name);
        free(shortcuts[i].executable);
        free(shortcuts[i].start_dir);
        free(shortcuts[i].launch_options);
    }
}

size_t ms_steam_shortcuts_load(const char* metalsharp_home, ms_steam_shortcut** shortcuts) {
    char* steam = join_path(metalsharp_home, "prefix-steam/drive_c/Program Files (x86)/Steam");
    char* steamapps = steam ? join_path(steam, "steamapps") : NULL;
    char* userdata = steam ? join_path(steam, "userdata") : NULL;
    DIR* dir = userdata ? opendir(userdata) : NULL;
    struct dirent* entry;
    size_t count = 0;
    *shortcuts = NULL;
    while (dir && (entry = readdir(dir)) != NULL) {
        char relative[NAME_MAX + 32];
        char* path;
        unsigned char* data;
        size_t length = 0;
        if (entry->d_name[0] == '.')
            continue;
        snprintf(relative, sizeof(relative), "%s/config/shortcuts.vdf", entry->d_name);
        path = join_path(userdata, relative);
        data = path ? (unsigned char*)read_file(path, &length) : NULL;
        if (data) {
            size_t before = count;
            (void)ms_steam_shortcuts_parse(data, length, steamapps, shortcuts, &count);
            /* The same shortcut can exist in two accounts: keep the first. */
            for (size_t i = before; i < count;) {
                bool duplicate = false;
                for (size_t j = 0; j < before && !duplicate; j++)
                    duplicate = (*shortcuts)[j].appid == (*shortcuts)[i].appid;
                if (duplicate) {
                    ms_steam_shortcuts_free(&(*shortcuts)[i], 1);
                    memmove(&(*shortcuts)[i], &(*shortcuts)[i + 1], (count - i - 1) * sizeof(**shortcuts));
                    count--;
                } else {
                    i++;
                }
            }
        }
        free(data);
        free(path);
    }
    if (dir)
        closedir(dir);
    free(userdata);
    free(steamapps);
    free(steam);
    return count;
}

char* ms_steam_shortcut_executable(const char* metalsharp_home, unsigned appid) {
    ms_steam_shortcut* shortcuts = NULL;
    size_t count;
    char* result = NULL;
    if (!ms_steam_appid_is_shortcut(appid))
        return NULL;
    count = ms_steam_shortcuts_load(metalsharp_home, &shortcuts);
    for (size_t i = 0; i < count && !result; i++)
        if (shortcuts[i].appid == appid)
            result = strdup(shortcuts[i].executable);
    ms_steam_shortcuts_free(shortcuts, count);
    free(shortcuts);
    return result;
}

/* The directory a shortcut starts in: its StartDir, else its executable's. */
static char* shortcut_game_dir(const char* metalsharp_home, unsigned appid) {
    ms_steam_shortcut* shortcuts = NULL;
    size_t count = ms_steam_shortcuts_load(metalsharp_home, &shortcuts);
    char* result = NULL;
    for (size_t i = 0; i < count && !result; i++) {
        if (shortcuts[i].appid != appid)
            continue;
        if (shortcuts[i].start_dir && access(shortcuts[i].start_dir, R_OK) == 0) {
            result = strdup(shortcuts[i].start_dir);
        } else {
            char* slash = strrchr(shortcuts[i].executable, '/');
            if (slash)
                result = strndup(shortcuts[i].executable, (size_t)(slash - shortcuts[i].executable));
        }
    }
    ms_steam_shortcuts_free(shortcuts, count);
    free(shortcuts);
    return result;
}

static char* vdf_path_value(const char* steamapps, const char* line) {
    const char* value;
    const char* end;
    while (*line != '\0' && isspace((unsigned char)*line))
        line++;
    if (strncmp(line, "\"path\"", 6) != 0)
        return NULL;
    value = line + 6;
    while (*value != '\0' && isspace((unsigned char)*value))
        value++;
    if (*value != '\"')
        return NULL;
    value++;
    end = value;
    while (*end != '\0' && *end != '\"')
        end++;
    if (*end != '\"')
        return NULL;
    return ms_steam_library_host_path(steamapps, value, (size_t)(end - value));
}

static void collect_steam_library_tree(const char* steamapps, bool wine_library, steam_game** games, size_t* count,
                                       size_t* capacity) {
    char* folders_path = join_path(steamapps, "libraryfolders.vdf");
    char* folders = folders_path == NULL ? NULL : read_file(folders_path, NULL);
    const char* line;
    if (folders_path != NULL)
        free(folders_path);

    collect_steam_games(steamapps, wine_library, games, count, capacity);
    if (folders == NULL)
        return;

    line = folders;
    while (*line != '\0') {
        const char* next = strchr(line, '\n');
        size_t line_length = next == NULL ? strlen(line) : (size_t)(next - line);
        char* line_copy = strndup(line, line_length);
        char* library_path = line_copy == NULL ? NULL : vdf_path_value(steamapps, line_copy);
        char* library_steamapps = library_path == NULL ? NULL : join_path(library_path, "steamapps");
        if (library_steamapps != NULL && strcmp(library_steamapps, steamapps) != 0 &&
            access(library_steamapps, F_OK) == 0)
            collect_steam_games(library_steamapps, wine_library, games, count, capacity);
        free(library_steamapps);
        free(library_path);
        free(line_copy);
        if (next == NULL)
            break;
        line = next + 1;
    }
    free(folders);
}

static bool append_owned_game(steam_game** games, size_t* count, size_t* capacity, unsigned appid, const char* name) {
    steam_game* resized;
    if (appid == 0 || !name || !name[0] || game_seen(*games, *count, appid))
        return true;
    if (*count == *capacity) {
        size_t next = *capacity == 0 ? 16 : *capacity * 2;
        resized = realloc(*games, next * sizeof(**games));
        if (!resized)
            return false;
        *games = resized;
        *capacity = next;
    }
    (*games)[*count].appid = appid;
    (*games)[*count].name = strdup(name);
    (*games)[*count].game_dir = NULL;
    (*games)[*count].native_app_path = NULL;
    (*games)[*count].wine_game_dir = NULL;
    (*games)[*count].native_installed = false;
    (*games)[*count].wine_installed = false;
    (*games)[*count].installed = false;
    (*games)[*count].fully_installed = false;
    (*games)[*count].installed_at = 0;
    if (!(*games)[*count].name)
        return false;
    (*count)++;
    return true;
}

static void append_owned_array(const ms_json* array, steam_game** games, size_t* count, size_t* capacity) {
    if (!array || ms_json_type_of(array) != MS_JSON_ARRAY)
        return;
    for (size_t i = 0; i < ms_json_array_length(array); i++) {
        const ms_json* item = ms_json_array_get(array, i);
        long long appid;
        char* name = NULL;
        if (!ms_json_as_i64(ms_json_object_get(item, "appid"), &appid) || appid <= 0 || appid > 0xffffffffLL ||
            !ms_json_as_string(ms_json_object_get(item, "name"), &name)) {
            free(name);
            continue;
        }
        (void)append_owned_game(games, count, capacity, (unsigned)appid, name);
        free(name);
    }
}

static bool steam_query_value_safe(const char* value) {
    if (!value || !value[0])
        return false;
    for (const unsigned char* p = (const unsigned char*)value; *p; p++)
        if (!isalnum(*p))
            return false;
    return true;
}

static char* fetch_owned_games_json(const char* key, const char* steam_id) {
    char url[512];
    char* output;
    size_t length = 0, capacity = 65536;
    int status, pipe_fds[2], config_fd;
    pid_t child, waited;
    ms_curl_config config;
    if (!steam_query_value_safe(key) || !steam_query_value_safe(steam_id))
        return NULL;
    /* the URL carries the API key: curl reads it from its standard input, not its command line (issue 857) */
    snprintf(url, sizeof(url),
             "https://api.steampowered.com/IPlayerService/GetOwnedGames/v0001/"
             "?key=%s&steamid=%s&include_appinfo=1&include_played_free_games=1&format=json",
             key, steam_id);
    ms_curl_config_init(&config);
    (void)ms_curl_config_add(&config, "url", url);
    config_fd = ms_curl_config_take_fd(&config);
    ms_curl_secret_wipe(url, sizeof(url));
    if (config_fd < 0)
        return NULL;
    if (pipe(pipe_fds) != 0) {
        close(config_fd);
        return NULL;
    }
    child = fork();
    if (child == 0) {
        dup2(config_fd, STDIN_FILENO);
        dup2(pipe_fds[1], STDOUT_FILENO);
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        execl("/usr/bin/curl", "curl", "-sL", "-m", "15", "--config", "-", (char*)NULL);
        _exit(127);
    }
    close(config_fd);
    close(pipe_fds[1]);
    if (child < 0) {
        close(pipe_fds[0]);
        return NULL;
    }
    output = malloc(capacity);
    while (output && length + 1 < capacity) {
        ssize_t read_count = read(pipe_fds[0], output + length, capacity - length - 1);
        if (read_count < 0 && errno == EINTR)
            continue;
        if (read_count <= 0)
            break;
        length += (size_t)read_count;
        if (length + 1 == capacity) {
            char* resized;
            capacity *= 2;
            resized = realloc(output, capacity);
            if (!resized) {
                free(output);
                output = NULL;
                break;
            }
            output = resized;
        }
    }
    close(pipe_fds[0]);
    do
        waited = waitpid(child, &status, 0);
    while (waited < 0 && errno == EINTR);
    if (!output || waited != child || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        free(output);
        return NULL;
    }
    output[length] = 0;
    return output;
}

static void save_owned_games_cache(const char* path, const ms_json* array) {
    ms_json_writer writer;
    char* text;
    FILE* file;
    if (!path || !array)
        return;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "timestamp");
    ms_json_writer_u64(&writer, (unsigned long long)time(NULL));
    ms_json_writer_key(&writer, "games");
    ms_json_writer_array_begin(&writer);
    for (size_t i = 0; i < ms_json_array_length(array); i++) {
        const ms_json* item = ms_json_array_get(array, i);
        long long appid;
        char* name = NULL;
        if (!ms_json_as_i64(ms_json_object_get(item, "appid"), &appid) || appid <= 0 || appid > 0xffffffffLL ||
            !ms_json_as_string(ms_json_object_get(item, "name"), &name)) {
            free(name);
            continue;
        }
        ms_json_writer_object_begin(&writer);
        ms_json_writer_key(&writer, "appid");
        ms_json_writer_u64(&writer, (unsigned long long)appid);
        ms_json_writer_key(&writer, "name");
        ms_json_writer_string(&writer, name);
        ms_json_writer_object_end(&writer);
        free(name);
    }
    ms_json_writer_array_end(&writer);
    ms_json_writer_object_end(&writer);
    text = ms_json_writer_take(&writer);
    file = text ? fopen(path, "wb") : NULL;
    if (file) {
        (void)fputs(text, file);
        (void)fclose(file);
    }
    free(text);
}

static bool load_owned_games(const char* home, const char* key, const char* steam_id, bool refresh, steam_game** games,
                             size_t* count, size_t* capacity) {
    char* path = join_path(home, "cache/owned_games.json");
    char* text = path ? read_file(path, NULL) : NULL;
    char error[128];
    ms_json* json = text ? ms_json_parse(text, strlen(text), error, sizeof(error)) : NULL;
    long long timestamp;
    time_t now = time(NULL);
    const ms_json* array = json ? ms_json_object_get(json, "games") : NULL;
    bool valid_cache = json && ms_json_as_i64(ms_json_object_get(json, "timestamp"), &timestamp) && timestamp >= 0 &&
                       now >= (time_t)timestamp && (!refresh || (unsigned long long)(now - (time_t)timestamp) < 3600) &&
                       array && ms_json_type_of(array) == MS_JSON_ARRAY;
    if (valid_cache) {
        append_owned_array(array, games, count, capacity);
        ms_json_free(json);
        free(text);
        free(path);
        return true;
    }
    ms_json_free(json);
    free(text);
    if (!refresh || !path || !steam_query_value_safe(key) || !steam_query_value_safe(steam_id)) {
        free(path);
        return false;
    }
    text = fetch_owned_games_json(key, steam_id);
    if (!text) {
        free(path);
        return false;
    }
    json = ms_json_parse(text, strlen(text), error, sizeof(error));
    array = json ? ms_json_object_get(ms_json_object_get(json, "response"), "games") : NULL;
    if (!array || ms_json_type_of(array) != MS_JSON_ARRAY) {
        ms_json_free(json);
        free(text);
        free(path);
        return false;
    }
    append_owned_array(array, games, count, capacity);
    save_owned_games_cache(path, array);
    ms_json_free(json);
    free(text);
    free(path);
    return true;
}

/* The directory a game runs from when it is not shown as a native macOS app: the Wine install for a game installed
 * both ways, the first install otherwise. */
static const char* windows_game_dir(const steam_game* game) {
    return game->wine_game_dir != NULL ? game->wine_game_dir : game->game_dir;
}

/* Whether the library shows this game as the Windows install in the Wine Steam library. A game installed both ways
 * stays its native macOS app by default, and becomes the Windows install when the user excludes native games. */
static bool game_shows_windows(const steam_game* game, bool exclude_native_mac_games) {
    return game->wine_installed && (game->native_app_path == NULL || exclude_native_mac_games);
}

/* Whether the library entry is the native macOS app (and not the Windows install of the same game). */
static bool game_is_native_entry(const steam_game* game, bool exclude_native_mac_games) {
    return game->native_app_path != NULL && !game_shows_windows(game, exclude_native_mac_games);
}

static bool hidden_library_game(const steam_game* game, bool exclude_native_mac_games) {
    return game->appid == 228980 ||
           (game->name != NULL && strcasecmp(game->name, "Steamworks Common Redistributables") == 0) ||
           (exclude_native_mac_games && game->native_installed && !game->wine_installed);
}

static bool bottle_string_value(const char* home, unsigned appid, const char* key, char* out, size_t out_size) {
    char path[PATH_MAX], raw[1024 * 1024];
    FILE* file;
    size_t length;
    char error[96];
    ms_json* manifest;
    char* value = NULL;
    snprintf(path, sizeof(path), "%s/bottles/steam_%u/bottle.json", home, appid);
    file = fopen(path, "rb");
    if (!file)
        return false;
    length = fread(raw, 1, sizeof(raw) - 1, file);
    fclose(file);
    raw[length] = '\0';
    manifest = ms_json_parse(raw, length, error, sizeof(error));
    if (!manifest || ms_json_type_of(manifest) != MS_JSON_OBJECT) {
        ms_json_free(manifest);
        return false;
    }
    if (!ms_json_as_string(ms_json_object_get(manifest, key), &value) || !value || !value[0]) {
        free(value);
        ms_json_free(manifest);
        return false;
    }
    snprintf(out, out_size, "%s", value);
    free(value);
    ms_json_free(manifest);
    return true;
}

static const ms_json* steam_default_rules(void) {
    static ms_json* root;
    static bool initialized;
    if (!initialized) {
        char error[96];
        char* raw = ms_mtsp_default_rules_json();
        root = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
        free(raw);
        initialized = true;
    }
    return root;
}

static const char* canonical_default_pipeline(const char* pipeline) {
    if (!pipeline || !pipeline[0] || !strcmp(pipeline, "auto"))
        return "vkd3d";
    if (!strcmp(pipeline, "m11") || !strcmp(pipeline, "m10") || !strcmp(pipeline, "dxmt"))
        return "dxmt";
    if (!strcmp(pipeline, "m11_32") || !strcmp(pipeline, "m10_32") || !strcmp(pipeline, "dxmt_32"))
        return "dxmt_32";
    if (!strcmp(pipeline, "m9") || !strcmp(pipeline, "dxvk") || !strcmp(pipeline, "dxvk_32") ||
        !strcmp(pipeline, "d3d9") || !strcmp(pipeline, "d3d9_32"))
        return "d3d9";
    return pipeline;
}

static const char* default_pipeline_for_appid(unsigned appid, const char* game_dir) {
    static char pipeline[64];
    const ms_json* root = steam_default_rules();
    const ms_json* rules = root ? ms_json_object_get(root, "rules") : NULL;
    pipeline[0] = '\0';
    if (rules && ms_json_type_of(rules) == MS_JSON_ARRAY) {
        for (size_t i = 0; i < ms_json_array_length(rules); i++) {
            const ms_json* rule = ms_json_array_get(rules, i);
            long long rule_appid;
            char* value = NULL;
            if (!ms_json_as_i64(ms_json_object_get(rule, "appid"), &rule_appid) || rule_appid != (long long)appid)
                continue;
            if (ms_json_as_string(ms_json_object_get(rule, "default_pipeline"), &value) && value) {
                snprintf(pipeline, sizeof(pipeline), "%s", value);
                free(value);
                break;
            }
            free(value);
        }
    }
    if (!pipeline[0]) {
        const char* detected = ms_steam_detect_graphics_pipeline(game_dir);
        snprintf(pipeline, sizeof(pipeline), "%s", detected ? detected : "vkd3d");
    }
    return canonical_default_pipeline(pipeline);
}

static const char* pipeline_display_name(const char* pipeline) {
    if (!pipeline)
        return "Auto";
    if (!strcmp(pipeline, "auto"))
        return "Auto";
    if (!strcmp(pipeline, "d3dmetal"))
        return "D3DMetal";
    if (!strcmp(pipeline, "d3d9") || !strcmp(pipeline, "d3d9_32") || !strcmp(pipeline, "m9") ||
        !strcmp(pipeline, "dxvk") || !strcmp(pipeline, "dxvk_32"))
        return "D3D9";
    if (!strcmp(pipeline, "dxmt") || !strcmp(pipeline, "m10") || !strcmp(pipeline, "m11"))
        return "DXMT";
    if (!strcmp(pipeline, "dxmt_32") || !strcmp(pipeline, "m10_32") || !strcmp(pipeline, "m11_32"))
        return "DXMT(32)";
    if (!strcmp(pipeline, "m13"))
        return "M13";
    if (!strcmp(pipeline, "wine_bare"))
        return "Wine";
    if (!strcmp(pipeline, "fna_arm64") || !strcmp(pipeline, "fna_x86"))
        return "Mono/FNA";
    if (!strcmp(pipeline, "mac_steam"))
        return "Native macOS";
    if (!strcmp(pipeline, "steam"))
        return "Steam";
    return "VKD3D";
}

/* When each Steam game finished downloading, as far as MetalSharp can tell, so the library can put a newly downloaded
 * game first. Steam keeps no install time (its LastUpdated moves with every game update), so MetalSharp remembers the
 * first scan that sees a game fully installed, in <home>/config/steam-installed-at.json ({"<appid>": seconds}).
 * The first time there is no file, every installed game is recorded as unknown (0): the library keeps its order
 * instead of treating the whole collection as new. A game that is no longer installed is forgotten, so installing it
 * again counts as a new download. */
static void stamp_install_times(const char* home, steam_game* games, size_t count, long long now) {
    char *config = join_path(home, "config"), *path = config ? join_path(config, "steam-installed-at.json") : NULL;
    char *text = path ? read_file(path, NULL) : NULL, *tmp = NULL;
    ms_json* saved = text ? ms_json_parse(text, strlen(text), NULL, 0) : NULL;
    bool first = text == NULL, changed = false;
    ms_json_writer w;
    size_t i, j, kept = 0;
    free(text);
    if (!path) {
        free(config);
        ms_json_free(saved);
        return;
    }
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    for (i = 0; i < count; ++i) {
        char key[16];
        long long when = 0;
        bool duplicate = false;
        if (!games[i].installed || !games[i].fully_installed)
            continue;
        for (j = 0; j < i && !duplicate; ++j)
            duplicate = games[j].appid == games[i].appid && games[j].installed && games[j].fully_installed;
        if (duplicate)
            continue;
        snprintf(key, sizeof(key), "%u", games[i].appid);
        if (!saved || !ms_json_as_i64(ms_json_object_get(saved, key), &when)) {
            when = first ? 0 : now;
            changed = true;
        }
        games[i].installed_at = when;
        ms_json_writer_key(&w, key);
        ms_json_writer_i64(&w, when);
        kept++;
    }
    ms_json_writer_object_end(&w);
    if (saved && ms_json_object_length(saved) != kept)
        changed = true;
    if (first || changed) {
        char* json = ms_json_writer_take(&w);
        size_t length = json ? strlen(json) : 0;
        (void)mkdir(config, 0755);
        tmp = malloc(strlen(path) + 5);
        if (json && tmp) {
            FILE* file;
            sprintf(tmp, "%s.tmp", path);
            if ((file = fopen(tmp, "w")) != NULL) {
                bool ok = fwrite(json, 1, length, file) == length;
                ok = fclose(file) == 0 && ok;
                if (!ok || rename(tmp, path) != 0)
                    unlink(tmp);
            }
        }
        free(json);
        free(tmp);
    } else {
        free(ms_json_writer_take(&w));
    }
    ms_json_free(saved);
    free(path);
    free(config);
}

static void write_library_game(ms_json_writer* w, const char* home, const steam_game* game, bool refresh,
                               bool exclude_native_mac_games) {
    char cover[256], header[256];
    bool native_build = game_is_native_entry(game, exclude_native_mac_games);
    const char* game_dir = native_build ? game->game_dir : windows_game_dir(game);
    char* embedded_icon = game->installed && game_dir && !native_build ? steam_embedded_icon(game_dir, refresh) : NULL;
    char preferred[64] = "";
    const char* recommended = native_build ? "mac_steam" : default_pipeline_for_appid(game->appid, game_dir);
    const char* effective =
        !native_build && bottle_string_value(home, game->appid, "preferred_pipeline", preferred, sizeof(preferred))
            ? preferred
            : recommended;
    char* executable =
        game->installed && !native_build ? ms_steam_resolve_game_executable(home, game->appid, effective) : NULL;
    snprintf(cover, sizeof(cover), "https://steamcdn-a.akamaihd.net/steam/apps/%u/library_600x900.jpg", game->appid);
    snprintf(header, sizeof(header), "https://steamcdn-a.akamaihd.net/steam/apps/%u/header.jpg", game->appid);
    ms_json_writer_object_begin(w);
    ms_json_writer_key(w, "appid");
    ms_json_writer_u64(w, game->appid);
    ms_json_writer_key(w, "name");
    ms_json_writer_string(w, game->name);
    ms_json_writer_key(w, "installed");
    ms_json_writer_bool(w, game->installed);
    ms_json_writer_key(w, "state");
    ms_json_writer_string(w, game->installed ? "installed" : "not_installed");
    ms_json_writer_key(w, "installed_at");
    if (game->installed_at > 0)
        ms_json_writer_i64(w, game->installed_at);
    else
        ms_json_writer_null(w);
    ms_json_writer_key(w, "can_uninstall");
    ms_json_writer_bool(w, game->installed);
    ms_json_writer_key(w, "launch_method");
    ms_json_writer_string(w, effective);
    ms_json_writer_key(w, "launch_method_name");
    ms_json_writer_string(w, pipeline_display_name(effective));
    ms_json_writer_key(w, "preferred_pipeline");
    if (preferred[0])
        ms_json_writer_string(w, preferred);
    else
        ms_json_writer_null(w);
    ms_json_writer_key(w, "executable_path");
    if (executable)
        ms_json_writer_string(w, executable);
    else
        ms_json_writer_null(w);
    ms_json_writer_key(w, "available_pipelines");
    ms_json_writer_array_begin(w);
    if (!native_build) {
        static const char* pipeline_ids[] = {"d3dmetal", "vkd3d", "d3d9", "dxmt", "dxmt_32", "fna_arm64"};
        for (size_t i = 0; i < sizeof(pipeline_ids) / sizeof(pipeline_ids[0]); i++) {
            ms_json_writer_object_begin(w);
            ms_json_writer_key(w, "id");
            ms_json_writer_string(w, pipeline_ids[i]);
            ms_json_writer_key(w, "name");
            ms_json_writer_string(w, pipeline_display_name(pipeline_ids[i]));
            ms_json_writer_key(w, "recommended");
            ms_json_writer_bool(w, !strcmp(pipeline_ids[i], recommended));
            ms_json_writer_object_end(w);
        }
    }
    ms_json_writer_array_end(w);
    ms_json_writer_key(w, "has_native_build");
    ms_json_writer_bool(w, native_build);
    ms_json_writer_key(w, "native_app_path");
    if (game->native_app_path)
        ms_json_writer_string(w, game->native_app_path);
    else
        ms_json_writer_null(w);
    ms_json_writer_key(w, "wine_game_path");
    if (game_dir == NULL || native_build)
        ms_json_writer_null(w);
    else
        ms_json_writer_string(w, game_dir);
    ms_json_writer_key(w, "bottle_id");
    ms_json_writer_null(w);
    ms_json_writer_key(w, "bottle_health");
    ms_json_writer_null(w);
    ms_json_writer_key(w, "bottle_runtime_assets");
    ms_json_writer_u64(w, 0);
    ms_json_writer_key(w, "cover_url");
    ms_json_writer_string(w, cover);
    ms_json_writer_key(w, "header_url");
    ms_json_writer_string(w, header);
    ms_json_writer_key(w, "embedded_icon_path");
    if (embedded_icon)
        ms_json_writer_string(w, embedded_icon);
    else
        ms_json_writer_null(w);
    ms_json_writer_object_end(w);
    free(embedded_icon);
    free(executable);
}

/* A non-Steam game from shortcuts.vdf. It starts through Steam by default,
 * as the user added it there; a route chosen in MetalSharp launches its exe
 * directly. Store artwork does not exist for it, so the app looks its art up
 * by name (SteamGridDB) and Steam's own grid images. */
static void write_library_shortcut(ms_json_writer* w, const char* home, const ms_steam_shortcut* shortcut) {
    static const char* pipeline_ids[] = {"steam", "d3dmetal", "vkd3d", "d3d9", "dxmt", "dxmt_32"};
    char preferred[64] = "";
    char gameid[32];
    bool installed = access(shortcut->executable, R_OK) == 0;
    const char* effective =
        bottle_string_value(home, shortcut->appid, "preferred_pipeline", preferred, sizeof(preferred)) ? preferred
                                                                                                       : "steam";
    char* icon = installed ? ms_steam_extract_executable_icon(home, shortcut->executable, shortcut->appid) : NULL;
    snprintf(gameid, sizeof(gameid), "%llu", ((unsigned long long)shortcut->appid << 32) | 0x02000000ULL);
    ms_json_writer_object_begin(w);
    ms_json_writer_key(w, "appid");
    ms_json_writer_u64(w, shortcut->appid);
    ms_json_writer_key(w, "name");
    ms_json_writer_string(w, shortcut->name);
    ms_json_writer_key(w, "source");
    ms_json_writer_string(w, "steam_shortcut");
    ms_json_writer_key(w, "gameid");
    ms_json_writer_string(w, gameid);
    ms_json_writer_key(w, "installed");
    ms_json_writer_bool(w, installed);
    ms_json_writer_key(w, "state");
    ms_json_writer_string(w, installed ? "installed" : "not_installed");
    ms_json_writer_key(w, "can_uninstall");
    ms_json_writer_bool(w, false);
    ms_json_writer_key(w, "launch_method");
    ms_json_writer_string(w, effective);
    ms_json_writer_key(w, "launch_method_name");
    ms_json_writer_string(w, pipeline_display_name(effective));
    ms_json_writer_key(w, "preferred_pipeline");
    if (preferred[0])
        ms_json_writer_string(w, preferred);
    else
        ms_json_writer_null(w);
    ms_json_writer_key(w, "executable_path");
    ms_json_writer_string(w, shortcut->executable);
    ms_json_writer_key(w, "available_pipelines");
    ms_json_writer_array_begin(w);
    for (size_t i = 0; i < sizeof(pipeline_ids) / sizeof(pipeline_ids[0]); i++) {
        ms_json_writer_object_begin(w);
        ms_json_writer_key(w, "id");
        ms_json_writer_string(w, pipeline_ids[i]);
        ms_json_writer_key(w, "name");
        ms_json_writer_string(w, pipeline_display_name(pipeline_ids[i]));
        ms_json_writer_key(w, "recommended");
        ms_json_writer_bool(w, i == 0);
        ms_json_writer_object_end(w);
    }
    ms_json_writer_array_end(w);
    ms_json_writer_key(w, "has_native_build");
    ms_json_writer_bool(w, false);
    ms_json_writer_key(w, "native_app_path");
    ms_json_writer_null(w);
    ms_json_writer_key(w, "wine_game_path");
    if (shortcut->start_dir)
        ms_json_writer_string(w, shortcut->start_dir);
    else
        ms_json_writer_null(w);
    ms_json_writer_key(w, "bottle_id");
    ms_json_writer_null(w);
    ms_json_writer_key(w, "bottle_health");
    ms_json_writer_null(w);
    ms_json_writer_key(w, "bottle_runtime_assets");
    ms_json_writer_u64(w, 0);
    ms_json_writer_key(w, "cover_url");
    ms_json_writer_null(w);
    ms_json_writer_key(w, "header_url");
    ms_json_writer_null(w);
    ms_json_writer_key(w, "embedded_icon_path");
    if (icon)
        ms_json_writer_string(w, icon);
    else
        ms_json_writer_null(w);
    ms_json_writer_object_end(w);
    free(icon);
}

static char* steam_library_json(const char* metalsharp_home, bool refresh) {
    const char* home = getenv("HOME");
    steam_game* games = NULL;
    size_t count = 0, capacity = 0, i;
    char* path;
    char* api_key = saved_key(metalsharp_home);
    ms_json_writer w;
    char* steam_id = detected_steam_id(metalsharp_home);
    char* result;
    bool exclude_native_mac_games = ms_config_exclude_native_mac_steam_games(metalsharp_home);
    if (home != NULL) {
        const char* suffixes[] = {"Library/Application Support/Steam/steamapps", ".steam/steam/steamapps",
                                  ".local/share/Steam/steamapps"};
        for (i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); ++i) {
            path = join_path(home, suffixes[i]);
            if (path != NULL) {
                collect_steam_library_tree(path, false, &games, &count, &capacity);
                free(path);
            }
        }
    }
    path = join_path(metalsharp_home, "prefix-steam/drive_c/Program Files (x86)/Steam/steamapps");
    if (path != NULL) {
        collect_steam_library_tree(path, true, &games, &count, &capacity);
        free(path);
    }
    if (api_key && steam_id)
        (void)load_owned_games(metalsharp_home, api_key, steam_id, refresh, &games, &count, &capacity);
    /* Materialize the TOML-selected route for installed games on first
     * discovery.  Without this, the library response can display the
     * recommendation while the fresh bottle has no preferred_pipeline and
     * the first launch falls back to a generic route. Existing manifests are
     * intentionally left untouched so explicit user choices remain stable,
     * except for the one-time BG3 migration from its former default DXMT route. */
    for (i = 0; i < count; ++i) {
        if (!games[i].installed || game_is_native_entry(&games[i], exclude_native_mac_games) ||
            hidden_library_game(&games[i], exclude_native_mac_games))
            continue;
        (void)ms_steam_ensure_bottle_manifest(metalsharp_home, games[i].appid,
                                              default_pipeline_for_appid(games[i].appid, windows_game_dir(&games[i])));
        if (games[i].appid == 1086940)
            (void)ms_steam_migrate_baldurs_gate_3_route_default(metalsharp_home);
        ms_steam_stage_route_on_discovery(metalsharp_home, games[i].appid);
        ms_steam_prepare_rockstar_on_discovery(metalsharp_home, games[i].appid);
        (void)ms_steam_ensure_game_audio_fix(metalsharp_home, games[i].appid);
    }
    stamp_install_times(metalsharp_home, games, count, (long long)time(NULL));
    ms_steam_shortcut* shortcuts = NULL;
    size_t shortcut_count = ms_steam_shortcuts_load(metalsharp_home, &shortcuts);
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    size_t visible_count = shortcut_count;
    for (i = 0; i < count; ++i)
        if (!hidden_library_game(&games[i], exclude_native_mac_games))
            visible_count++;
    ms_json_writer_key(&w, "total");
    ms_json_writer_u64(&w, visible_count);
    ms_json_writer_key(&w, "installed_count");
    {
        size_t installed_count = 0;
        for (i = 0; i < count; ++i)
            if (!hidden_library_game(&games[i], exclude_native_mac_games) && games[i].installed)
                installed_count++;
        for (i = 0; i < shortcut_count; ++i)
            if (access(shortcuts[i].executable, R_OK) == 0)
                installed_count++;
        ms_json_writer_u64(&w, installed_count);
    }
    ms_json_writer_key(&w, "sync");
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "api_key_set");
    ms_json_writer_bool(&w, api_key != NULL && api_key[0] != '\0');
    ms_json_writer_key(&w, "steam_id_detected");
    ms_json_writer_bool(&w, steam_id != NULL && steam_id[0] != '\0');
    ms_json_writer_key(&w, "steam_id");
    ms_json_writer_string(&w, steam_id == NULL ? "" : steam_id);
    ms_json_writer_key(&w, "owned_games_cache");
    {
        char* cache_path = join_path(metalsharp_home, "cache/owned_games.json");
        ms_json_writer_bool(&w, cache_path != NULL && access(cache_path, R_OK) == 0);
        free(cache_path);
    }
    ms_json_writer_object_end(&w);
    free(steam_id);
    free(api_key);
    ms_json_writer_key(&w, "games");
    ms_json_writer_array_begin(&w);
    for (i = 0; i < count; ++i)
        if (!hidden_library_game(&games[i], exclude_native_mac_games))
            write_library_game(&w, metalsharp_home, &games[i], refresh, exclude_native_mac_games);
    for (i = 0; i < shortcut_count; ++i)
        write_library_shortcut(&w, metalsharp_home, &shortcuts[i]);
    ms_steam_shortcuts_free(shortcuts, shortcut_count);
    free(shortcuts);
    ms_json_writer_array_end(&w);
    ms_json_writer_object_end(&w);
    result = ms_json_writer_take(&w);
    for (i = 0; i < count; ++i) {
        free(games[i].name);
        free(games[i].game_dir);
        free(games[i].native_app_path);
        free(games[i].wine_game_dir);
    }
    free(games);
    return result;
}

char* ms_steam_library_json(const char* metalsharp_home) {
    return steam_library_json(metalsharp_home, false);
}

char* ms_steam_library_refresh_json(const char* metalsharp_home) {
    return steam_library_json(metalsharp_home, true);
}

char* ms_steam_game_dir(const char* metalsharp_home, unsigned appid) {
    const char* home = getenv("HOME");
    steam_game* games = NULL;
    size_t count = 0, capacity = 0;
    char* result = NULL;
    bool exclude_native_mac_games = ms_config_exclude_native_mac_steam_games(metalsharp_home);
    if (home != NULL) {
        const char* suffixes[] = {"Library/Application Support/Steam/steamapps", ".steam/steam/steamapps",
                                  ".local/share/Steam/steamapps"};
        for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); i++) {
            char* path = join_path(home, suffixes[i]);
            if (path) {
                collect_steam_library_tree(path, false, &games, &count, &capacity);
                free(path);
            }
        }
    }
    {
        char* path = join_path(metalsharp_home, "prefix-steam/drive_c/Program Files (x86)/Steam/steamapps");
        if (path) {
            collect_steam_library_tree(path, true, &games, &count, &capacity);
            free(path);
        }
    }
    for (size_t i = 0; i < count; i++) {
        const char* dir =
            game_is_native_entry(&games[i], exclude_native_mac_games) ? games[i].game_dir : windows_game_dir(&games[i]);
        if (games[i].appid == appid && dir && access(dir, R_OK) == 0) {
            result = strdup(dir);
            break;
        }
    }
    for (size_t i = 0; i < count; i++) {
        free(games[i].name);
        free(games[i].game_dir);
        free(games[i].native_app_path);
        free(games[i].wine_game_dir);
    }
    free(games);
    if (!result && ms_steam_appid_is_shortcut(appid))
        result = shortcut_game_dir(metalsharp_home, appid);
    return result;
}

char* ms_steam_native_app_path(const char* metalsharp_home, unsigned appid) {
    const char* home = getenv("HOME");
    steam_game* games = NULL;
    size_t count = 0, capacity = 0;
    char* result = NULL;
    if (home != NULL) {
        const char* suffixes[] = {"Library/Application Support/Steam/steamapps", ".steam/steam/steamapps",
                                  ".local/share/Steam/steamapps"};
        for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); i++) {
            char* path = join_path(home, suffixes[i]);
            if (path) {
                collect_steam_library_tree(path, false, &games, &count, &capacity);
                free(path);
            }
        }
    }
    {
        char* path = join_path(metalsharp_home, "prefix-steam/drive_c/Program Files (x86)/Steam/steamapps");
        if (path) {
            collect_steam_library_tree(path, true, &games, &count, &capacity);
            free(path);
        }
    }
    for (size_t i = 0; i < count; i++) {
        if (games[i].appid == appid && games[i].native_app_path) {
            result = strdup(games[i].native_app_path);
            break;
        }
    }
    for (size_t i = 0; i < count; i++) {
        free(games[i].name);
        free(games[i].game_dir);
        free(games[i].native_app_path);
        free(games[i].wine_game_dir);
    }
    free(games);
    return result;
}

static bool contains_ci(const char* text, const char* needle) {
    size_t n = strlen(needle);
    if (n == 0)
        return true;
    for (; *text != '\0'; ++text)
        if (strncasecmp(text, needle, n) == 0)
            return true;
    return false;
}

typedef struct {
    bool d3d12;
    bool d3d11;
    bool d3d10;
    bool d3d9;
    bool i386_d3d11;
    bool i386_d3d10;
} graphics_dll_scan;

typedef struct graphics_pipeline_cache_entry {
    char* game_dir;
    char pipeline[16];
    time_t scanned_at;
    struct graphics_pipeline_cache_entry* next;
} graphics_pipeline_cache_entry;

static graphics_pipeline_cache_entry* graphics_pipeline_cache;
static pthread_mutex_t graphics_pipeline_cache_mutex = PTHREAD_MUTEX_INITIALIZER;

static bool directory_is_i386(const char* name) {
    return !strncasecmp(name, "i386", 4);
}

static const char* graphics_pipeline_id(const char* pipeline) {
    if (!strcmp(pipeline, "d3dmetal"))
        return "d3dmetal";
    if (!strcmp(pipeline, "dxmt_32"))
        return "dxmt_32";
    if (!strcmp(pipeline, "dxmt"))
        return "dxmt";
    if (!strcmp(pipeline, "d3d9"))
        return "d3d9";
    return NULL;
}

static void scan_game_graphics_dlls(const char* directory, bool i386_path, unsigned depth, graphics_dll_scan* scan) {
    DIR* dir;
    struct dirent* entry;
    if (!directory || depth > 12 || !(dir = opendir(directory)))
        return;
    while ((entry = readdir(dir)) != NULL) {
        char* path;
        struct stat info;
        bool entry_i386;
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
        path = join_path(directory, entry->d_name);
        if (!path)
            continue;
        if (lstat(path, &info) != 0) {
            free(path);
            continue;
        }
        entry_i386 = i386_path || directory_is_i386(entry->d_name);
        if (S_ISDIR(info.st_mode)) {
            scan_game_graphics_dlls(path, entry_i386, depth + 1, scan);
        } else if (S_ISREG(info.st_mode)) {
            const char* name = entry->d_name;
            bool file_i386 = entry_i386 || contains_ci(name, "i386");
            if (!strcasecmp(name, "d3d12.dll") || !strcasecmp(name, "d3d12core.dll"))
                scan->d3d12 = true;
            else if (!strcasecmp(name, "d3d11.dll")) {
                if (file_i386)
                    scan->i386_d3d11 = true;
                else
                    scan->d3d11 = true;
            } else if (!strcasecmp(name, "d3d10.dll") || !strcasecmp(name, "d3d10core.dll")) {
                if (file_i386)
                    scan->i386_d3d10 = true;
                else
                    scan->d3d10 = true;
            } else if (!strcasecmp(name, "d3d9.dll"))
                scan->d3d9 = true;
        }
        free(path);
    }
    closedir(dir);
}

const char* ms_steam_detect_graphics_pipeline(const char* game_dir) {
    graphics_dll_scan scan = {0};
    graphics_pipeline_cache_entry* cached;
    char pipeline[16] = "";
    time_t now;
    if (!game_dir || !game_dir[0])
        return NULL;
    now = time(NULL);
    pthread_mutex_lock(&graphics_pipeline_cache_mutex);
    for (cached = graphics_pipeline_cache; cached; cached = cached->next) {
        if (strcmp(cached->game_dir, game_dir) == 0 && now >= cached->scanned_at && now - cached->scanned_at < 300) {
            snprintf(pipeline, sizeof(pipeline), "%s", cached->pipeline);
            pthread_mutex_unlock(&graphics_pipeline_cache_mutex);
            return graphics_pipeline_id(pipeline);
        }
    }
    pthread_mutex_unlock(&graphics_pipeline_cache_mutex);
    scan_game_graphics_dlls(game_dir, false, 0, &scan);
    /* Prefer the more specific/newer API; within D3D10/11, an i386 DLL
     * identifies the 32-bit DXMT route even if the folder also has x64 files. */
    if (scan.d3d12)
        snprintf(pipeline, sizeof(pipeline), "%s", "d3dmetal");
    else if (scan.i386_d3d11 || scan.i386_d3d10)
        snprintf(pipeline, sizeof(pipeline), "%s", "dxmt_32");
    else if (scan.d3d11 || scan.d3d10)
        snprintf(pipeline, sizeof(pipeline), "%s", "dxmt");
    else if (scan.d3d9)
        snprintf(pipeline, sizeof(pipeline), "%s", "d3d9");

    pthread_mutex_lock(&graphics_pipeline_cache_mutex);
    for (cached = graphics_pipeline_cache; cached; cached = cached->next)
        if (strcmp(cached->game_dir, game_dir) == 0)
            break;
    if (!cached) {
        cached = calloc(1, sizeof(*cached));
        if (cached) {
            cached->game_dir = strdup(game_dir);
            if (cached->game_dir) {
                cached->next = graphics_pipeline_cache;
                graphics_pipeline_cache = cached;
            } else {
                free(cached);
                cached = NULL;
            }
        }
    }
    if (cached) {
        snprintf(cached->pipeline, sizeof(cached->pipeline), "%s", pipeline);
        cached->scanned_at = now;
    }
    pthread_mutex_unlock(&graphics_pipeline_cache_mutex);
    return graphics_pipeline_id(pipeline);
}

char* ms_steam_is_running_json(const char* metalsharp_home) {
    char prefix[PATH_MAX];
    FILE* pipe = popen("/bin/ps axo command=", "r");
    char line[2048];
    bool running = false;
    ms_json_writer w;
    char* result;
    (void)snprintf(prefix, sizeof(prefix), "%s/prefix-steam", metalsharp_home);
    if (pipe != NULL) {
        while (fgets(line, sizeof(line), pipe) != NULL) {
            if ((strstr(line, prefix) != NULL && contains_ci(line, "steam.exe")) ||
                (contains_ci(line, "c:\\\\program files (x86)\\\\steam") && contains_ci(line, "steam.exe"))) {
                running = true;
                break;
            }
        }
        (void)pclose(pipe);
    }
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    ms_json_writer_key(&w, "running");
    ms_json_writer_bool(&w, running);
    ms_json_writer_object_end(&w);
    result = ms_json_writer_take(&w);
    return result;
}

char* ms_steam_bridge_status_json(const char* metalsharp_home) {
    char socket_path[128];
    ms_json_writer w;
    char* result;
    bool running = false;
    if (ms_local_socket_path(metalsharp_home, MS_LOCAL_SOCKET_STEAM_BRIDGE, socket_path, sizeof(socket_path))) {
        int fd = ms_local_socket_connect(socket_path);
        if (fd >= 0) {
            running = ms_local_socket_peer_is_owner(fd);
            close(fd);
        }
    } else {
        socket_path[0] = '\0';
    }
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    ms_json_writer_key(&w, "running");
    ms_json_writer_bool(&w, running);
    ms_json_writer_key(&w, "socket");
    ms_json_writer_string(&w, socket_path);
    ms_json_writer_object_end(&w);
    result = ms_json_writer_take(&w);
    return result;
}

char* ms_steam_watch_json(const char* metalsharp_home) {
    char* cache = join_path(metalsharp_home, "cache/steam_appids.cache");
    char* old = cache == NULL ? NULL : read_file(cache, NULL);
    unsigned old_ids[1024];
    size_t old_count = 0, i;
    steam_game* games = NULL;
    size_t count = 0, capacity = 0;
    ms_json_writer w;
    char* result;
    const char* home = getenv("HOME");
    if (old != NULL) {
        char* p = strstr(old, "\"appids\"");
        p = p == NULL ? old : strchr(p, '[');
        if (p == NULL)
            p = old;
        while (*p != '\0' && old_count < 1024) {
            while (*p != '\0' && !isdigit((unsigned char)*p))
                p++;
            if (*p == '\0')
                break;
            old_ids[old_count++] = (unsigned)strtoul(p, &p, 10);
        }
    }
    if (home != NULL) {
        const char* suffixes[] = {"Library/Application Support/Steam/steamapps", ".steam/steam/steamapps",
                                  ".local/share/Steam/steamapps"};
        for (i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); ++i) {
            char* path = join_path(home, suffixes[i]);
            if (path != NULL) {
                collect_steam_library_tree(path, false, &games, &count, &capacity);
                free(path);
            }
        }
    }
    {
        char* path = join_path(metalsharp_home, "prefix-steam/drive_c/Program Files (x86)/Steam/steamapps");
        if (path != NULL) {
            collect_steam_library_tree(path, true, &games, &count, &capacity);
            free(path);
        }
    }
    /* Non-Steam games added in Wine Steam count as library changes too. */
    {
        ms_steam_shortcut* shortcuts = NULL;
        size_t shortcut_count = ms_steam_shortcuts_load(metalsharp_home, &shortcuts);
        steam_game* grown = shortcut_count ? realloc(games, (count + shortcut_count) * sizeof(*games)) : games;
        if (grown) {
            games = grown;
            for (i = 0; i < shortcut_count; i++) {
                memset(&games[count], 0, sizeof(games[count]));
                games[count++].appid = shortcuts[i].appid;
            }
        }
        ms_steam_shortcuts_free(shortcuts, shortcut_count);
        free(shortcuts);
    }
    ms_json_writer_init(&w);
    ms_json_writer_object_begin(&w);
    ms_json_writer_key(&w, "ok");
    ms_json_writer_bool(&w, true);
    ms_json_writer_key(&w, "new_appids");
    ms_json_writer_array_begin(&w);
    for (i = 0; i < count; ++i) {
        size_t j;
        bool found = false;
        for (j = 0; j < old_count; ++j)
            if (old_ids[j] == games[i].appid)
                found = true;
        if (!found)
            ms_json_writer_u64(&w, games[i].appid);
    }
    for (i = 0; i < old_count; ++i) {
        size_t j;
        bool found = false;
        for (j = 0; j < count; ++j)
            if (old_ids[i] == games[j].appid)
                found = true;
        if (!found)
            ms_json_writer_u64(&w, old_ids[i]);
    }
    ms_json_writer_array_end(&w);
    ms_json_writer_object_end(&w);
    result = ms_json_writer_take(&w);
    if (cache != NULL) {
        FILE* f;
        char* parent = join_path(metalsharp_home, "cache");
        (void)mkdir_p(parent == NULL ? metalsharp_home : parent);
        free(parent);
        f = fopen(cache, "wb");
        if (f != NULL) {
            fputs("{\"version\":1,\"appids\":[", f);
            for (i = 0; i < count; i++)
                fprintf(f, "%s%u", i ? "," : "", games[i].appid);
            fputs("]}", f);
            fclose(f);
        }
    }
    free(cache);
    free(old);
    for (i = 0; i < count; i++) {
        free(games[i].name);
        free(games[i].game_dir);
        free(games[i].native_app_path);
        free(games[i].wine_game_dir);
    }
    free(games);
    return result;
}

char* ms_steam_save_api_key_json(const char* metalsharp_home, const unsigned char* body, size_t body_length,
                                 int* status) {
    ms_json* request = NULL;
    char error[128];
    char* key = NULL;
    char* cache = join_path(metalsharp_home, "cache");
    char* path = join_path(metalsharp_home, "cache/steam_config.json");
    char* owned = join_path(metalsharp_home, "cache/owned_games.json");
    char* steam_id = NULL;
    FILE* file;
    ms_json_writer writer;
    char* json;
    char* result;
    if (status != NULL)
        *status = 500;
    if (body != NULL && body_length > 0)
        request = ms_json_parse((const char*)body, body_length, error, sizeof(error));
    if (request != NULL)
        (void)ms_json_as_string(ms_json_object_get(request, "key"), &key);
    if (key == NULL)
        key = strdup("");
    steam_id = detected_steam_id(metalsharp_home);
    if (cache == NULL || path == NULL || owned == NULL || !mkdir_p(cache))
        goto fail;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "steam_api_key");
    ms_json_writer_string(&writer, key);
    ms_json_writer_key(&writer, "steam_id");
    ms_json_writer_string(&writer, steam_id == NULL ? "" : steam_id);
    ms_json_writer_object_end(&writer);
    json = ms_json_writer_take(&writer);
    if (json == NULL)
        goto fail;
    file = fopen(path, "wb");
    if (file == NULL || fputs(json, file) < 0 || fclose(file) != 0) {
        if (file != NULL)
            fclose(file);
        free(json);
        goto fail;
    }
    free(json);
    (void)unlink(owned);
    result = ms_steam_library_refresh_json(metalsharp_home);
    if (result != NULL) {
        char* library = result;
        ms_json_writer_init(&writer);
        ms_json_writer_object_begin(&writer);
        ms_json_writer_key(&writer, "ok");
        ms_json_writer_bool(&writer, true);
        ms_json_writer_key(&writer, "library");
        ms_json_writer_raw(&writer, library);
        ms_json_writer_key(&writer, "sync");
        ms_json_writer_object_begin(&writer);
        ms_json_writer_key(&writer, "api_key_set");
        ms_json_writer_bool(&writer, key[0] != '\0');
        ms_json_writer_key(&writer, "steam_id_detected");
        ms_json_writer_bool(&writer, steam_id != NULL && steam_id[0] != '\0');
        ms_json_writer_key(&writer, "steam_id");
        ms_json_writer_string(&writer, steam_id == NULL ? "" : steam_id);
        ms_json_writer_key(&writer, "owned_games_cache");
        ms_json_writer_bool(&writer, false);
        ms_json_writer_object_end(&writer);
        ms_json_writer_object_end(&writer);
        result = ms_json_writer_take(&writer);
        free(library);
    }
    if (status != NULL)
        *status = result == NULL ? 500 : 200;
    free(cache);
    free(path);
    free(owned);
    free(key);
    free(steam_id);
    ms_json_free(request);
    return result;
fail:
    if (status != NULL)
        *status = 500;
    free(cache);
    free(path);
    free(owned);
    free(key);
    free(steam_id);
    ms_json_free(request);
    return strdup("{\"ok\":false,\"error\":\"failed to save Steam API key\"}");
}

char* ms_steam_status_json(const char* metalsharp_home) {
    const char* home = getenv("HOME");
    char* wine_prefix = join_path(metalsharp_home, "prefix-steam/drive_c/Program Files (x86)/Steam");
    char* wine_exe = wine_prefix == NULL ? NULL : join_path(wine_prefix, "Steam.exe");
    char* steam_x64 = wine_prefix == NULL ? NULL : join_path(wine_prefix, "steamclient64.dll");
    char* steam_manifest64 =
        wine_prefix == NULL ? NULL : join_path(wine_prefix, "package/steam_client_win64.installed");
    char* wine = join_path(metalsharp_home, "runtime/wine/bin/wine");
    char* wine_wrapper = join_path(metalsharp_home, "runtime/wine/bin/metalsharp-wine");
    char* install_lock = join_path(metalsharp_home, ".steam-installing");
    char* install_stage_path = join_path(metalsharp_home, ".steam-install-stage");
    char install_stage[64] = "idle";
    char* mac_app = home == NULL ? NULL : join_path(home, "Applications/Steam.app");
    char* mac_bundle =
        home == NULL ? NULL : join_path(home, "Library/Application Support/Steam/Steam.AppBundle/Steam/Steam.app");
    bool installing = install_lock != NULL && access(install_lock, F_OK) == 0;
    if (install_stage_path != NULL) {
        FILE* stage_file = fopen(install_stage_path, "rb");
        if (stage_file != NULL) {
            if (fgets(install_stage, sizeof(install_stage), stage_file) != NULL) {
                char* newline = strchr(install_stage, '\n');
                if (newline != NULL)
                    *newline = '\0';
            }
            fclose(stage_file);
        }
    }
    bool windows_installed = wine_exe != NULL && steam_x64 != NULL && steam_manifest64 != NULL &&
                             access(wine_exe, F_OK) == 0 && access(steam_x64, F_OK) == 0 &&
                             access(steam_manifest64, F_OK) == 0 && !installing;
    bool mac_installed = access("/Applications/Steam.app", F_OK) == 0 ||
                         (mac_app != NULL && access(mac_app, F_OK) == 0) ||
                         (mac_bundle != NULL && access(mac_bundle, F_OK) == 0);
    bool running = ms_steam_process_running(metalsharp_home);
    bool mac_running = false;
    FILE* process_pipe = popen("/bin/ps axo command=", "r");
    char process_line[2048];
    if (process_pipe != NULL) {
        while (fgets(process_line, sizeof(process_line), process_pipe) != NULL) {
            if (strstr(process_line, "/Steam.app/Contents/MacOS/steam_osx") != NULL ||
                strstr(process_line, "Steam Helper.app/Contents/MacOS") != NULL)
                mac_running = true;
        }
        (void)pclose(process_pipe);
    }
    ms_json_writer writer;
    char* result;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "installed");
    ms_json_writer_bool(&writer, windows_installed);
    ms_json_writer_key(&writer, "path");
    if (windows_installed)
        ms_json_writer_string(&writer, wine_prefix);
    else
        ms_json_writer_null(&writer);
    ms_json_writer_key(&writer, "login_state");
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "state");
    ms_json_writer_string(&writer, "unknown");
    ms_json_writer_key(&writer, "account");
    ms_json_writer_null(&writer);
    ms_json_writer_object_end(&writer);
    ms_json_writer_key(&writer, "mac_installed");
    ms_json_writer_bool(&writer, mac_installed);
    ms_json_writer_key(&writer, "mac_path");
    if (access("/Applications/Steam.app", F_OK) == 0)
        ms_json_writer_string(&writer, "/Applications/Steam.app");
    else if (mac_app && access(mac_app, F_OK) == 0)
        ms_json_writer_string(&writer, mac_app);
    else if (mac_bundle && access(mac_bundle, F_OK) == 0)
        ms_json_writer_string(&writer, mac_bundle);
    else
        ms_json_writer_null(&writer);
    ms_json_writer_key(&writer, "mac_install_url");
    ms_json_writer_string(&writer, "https://store.steampowered.com/about/");
    ms_json_writer_key(&writer, "mac_running");
    ms_json_writer_bool(&writer, mac_running);
    ms_json_writer_key(&writer, "running");
    ms_json_writer_bool(&writer, running);
    ms_json_writer_key(&writer, "metalsharp_wine_available");
    ms_json_writer_bool(&writer, (wine != NULL && access(wine, F_OK) == 0) ||
                                     (wine_wrapper != NULL && access(wine_wrapper, F_OK) == 0));
    ms_json_writer_key(&writer, "installing");
    ms_json_writer_bool(&writer, installing);
    ms_json_writer_key(&writer, "install_stage");
    ms_json_writer_string(&writer, install_stage);
    ms_json_writer_object_end(&writer);
    result = ms_json_writer_take(&writer);
    free(wine_prefix);
    free(wine_exe);
    free(steam_x64);
    free(steam_manifest64);
    free(wine);
    free(wine_wrapper);
    free(install_lock);
    free(install_stage_path);
    free(mac_app);
    free(mac_bundle);
    return result;
}
