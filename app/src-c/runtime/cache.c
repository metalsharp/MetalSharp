#ifdef __APPLE__
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif
#endif
#include "metalsharp_backend/cache.h"

#include "metalsharp_backend/json.h"
#include "metalsharp_backend/json_writer.h"
#include "metalsharp_backend/library_locations.h"
#include "metalsharp_backend/wine_runtime.h"

#include <copyfile.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <libproc.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mount.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

struct cache_stats {
    unsigned long long bytes;
    unsigned long long files;
    unsigned long long directories;
    unsigned long long apps;
    unsigned long long newest;
};

static char* join_path(const char* left, const char* right) {
    size_t a = strlen(left), b = strlen(right);
    bool slash = a > 0 && left[a - 1] != '/';
    char* path = (char*)malloc(a + b + (slash ? 2 : 1));
    if (path != NULL)
        (void)snprintf(path, a + b + (slash ? 2 : 1), "%s%s%s", left, slash ? "/" : "", right);
    return path;
}

static bool numeric_name(const char* name) {
    size_t i;
    if (name == NULL || name[0] == '\0')
        return false;
    for (i = 0; name[i] != '\0'; ++i)
        if (name[i] < '0' || name[i] > '9')
            return false;
    return true;
}

/* What a game's link in MetalSharp's cache folders leads to (ms_cache_game_folder): only a folder of the same app id
 * in a .metalsharp cache folder counts, so nothing else is ever measured or removed through one. */
static bool cache_link_target(const char* path, char out[PATH_MAX]) {
    const char* id = strrchr(path, '/');
    const char* end;
    ssize_t length;
    if (!id || !numeric_name(id + 1) || (length = readlink(path, out, PATH_MAX - 1)) <= 0)
        return false;
    out[length] = '\0';
    end = strrchr(out, '/');
    return out[0] == '/' && !strstr(out, "/../") && end && !strcmp(end, id) &&
           (strstr(out, "/.metalsharp/shader-cache/") || strstr(out, "/.metalsharp/pipeline-cache/"));
}

static void collect_stats(const char* path, unsigned depth, struct cache_stats* stats) {
    char linked[PATH_MAX];
    struct stat st;
    DIR* dir;
    struct dirent* entry;
    if (lstat(path, &st) != 0)
        return;
    if (S_ISLNK(st.st_mode) && cache_link_target(path, linked)) {
        collect_stats(linked, depth, stats);
        return;
    }
    if ((unsigned long long)st.st_mtime > stats->newest && depth > 0)
        stats->newest = (unsigned long long)st.st_mtime;
    if (S_ISREG(st.st_mode)) {
        stats->files++;
        if (st.st_size > 0)
            stats->bytes += (unsigned long long)st.st_size;
        return;
    }
    if (!S_ISDIR(st.st_mode))
        return;
    if (depth > 0) {
        stats->directories++;
        if (depth == 2 && numeric_name(strrchr(path, '/') == NULL ? path : strrchr(path, '/') + 1))
            stats->apps++;
    }
    dir = opendir(path);
    if (dir == NULL)
        return;
    while ((entry = readdir(dir)) != NULL) {
        char* child;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        child = join_path(path, entry->d_name);
        if (child != NULL) {
            collect_stats(child, depth + 1, stats);
            free(child);
        }
    }
    closedir(dir);
}

static bool remove_tree(const char* path) {
    char linked[PATH_MAX];
    struct stat st;
    DIR* dir;
    struct dirent* entry;
    bool ok = true;
    if (lstat(path, &st) != 0)
        return errno == ENOENT;
    if (S_ISLNK(st.st_mode) && cache_link_target(path, linked))
        return access(linked, F_OK) == 0 && remove_tree(linked) && unlink(path) == 0;
    if (!S_ISDIR(st.st_mode))
        return unlink(path) == 0;
    dir = opendir(path);
    if (dir == NULL)
        return false;
    while ((entry = readdir(dir)) != NULL) {
        char* child;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        child = join_path(path, entry->d_name);
        if (child == NULL || !remove_tree(child))
            ok = false;
        free(child);
    }
    closedir(dir);
    if (rmdir(path) != 0)
        ok = false;
    return ok;
}

bool ms_cache_remove_tree(const char* path) {
    return remove_tree(path);
}

static bool make_directories(const char* path) {
    char part[PATH_MAX];
    struct stat st;
    if (snprintf(part, sizeof(part), "%s", path) >= (int)sizeof(part))
        return false;
    for (char* slash = strchr(part + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = '\0';
        if (mkdir(part, 0755) != 0 && errno != EEXIST)
            return false;
        *slash = '/';
    }
    return (mkdir(part, 0755) == 0 || errno == EEXIST) && stat(part, &st) == 0 && S_ISDIR(st.st_mode);
}

/* Whether a program has one of a folder's databases open (Mullion's shader store, VKD3D-Proton's and DXVK's caches). */
static bool caches_in_use(const char* path) {
    DIR* dir = opendir(path);
    struct dirent* entry;
    bool used = false;
    while (dir && !used && (entry = readdir(dir)) != NULL) {
        char* file;
        pid_t pids[8];
        if (!strstr(entry->d_name, ".db") && !strstr(entry->d_name, "cache"))
            continue;
        if ((file = join_path(path, entry->d_name)) != NULL)
            used = proc_listpidspath(PROC_ALL_PIDS, 0, file, 0, pids, sizeof(pids)) > 0;
        free(file);
    }
    if (dir)
        closedir(dir);
    return used;
}

/* Moves a folder of caches to `to`, on whichever drive, and leaves it where it is when that fails. Where both have
 * caches the larger are kept. */
static bool move_caches(const char* from, const char* to) {
    struct cache_stats source = {0}, held = {0};
    struct statfs volume;
    char parent[PATH_MAX], partial[PATH_MAX];
    char* slash;
    collect_stats(from, 1, &source);
    collect_stats(to, 1, &held);
    if (source.files == 0 || (held.files != 0 && held.bytes >= source.bytes))
        return (caches_in_use(from) ? false : remove_tree(from)) && make_directories(to);
    if (caches_in_use(from) || caches_in_use(to) || snprintf(parent, sizeof(parent), "%s", to) >= (int)sizeof(parent) ||
        snprintf(partial, sizeof(partial), "%s.moving", to) >= (int)sizeof(partial) || !(slash = strrchr(parent, '/')))
        return false;
    *slash = '\0';
    if (!make_directories(parent) || !remove_tree(partial))
        return false;
    if (rename(from, partial) != 0) {
        /* another drive: copied with a tenth of their size to spare, and gone from here once they are there whole */
        if (errno != EXDEV || statfs(parent, &volume) != 0 ||
            (unsigned long long)volume.f_bavail * volume.f_bsize < source.bytes + source.bytes / 10)
            return false;
        fprintf(stderr, "metalsharp: moving %llu MB of a game's shader caches from %s to %s\n", source.bytes >> 20, from,
                to);
        if (copyfile(from, partial, NULL, COPYFILE_DATA | COPYFILE_RECURSIVE) != 0) {
            (void)remove_tree(partial);
            return false;
        }
        (void)remove_tree(from);
    }
    return remove_tree(to) && rename(partial, to) == 0;
}

/* The tests' stand-in for /Volumes (library_locations.h) holds folders that count as drives: the length of the one a
 * path is in, 0 for none. */
static size_t test_drive(const char* path) {
    const char* root = ms_library_volumes_root();
    size_t length = strlen(root);
    const char* end;
    if (!strcmp(root, "/Volumes") || strncmp(path, root, length) || path[length] != '/')
        return 0;
    end = strchr(path + length + 1, '/');
    return end ? (size_t)(end - path) : strlen(path);
}

/* Whether two folders are on one drive; false when either is not there. */
static bool same_drive(const char* left, const char* right) {
    size_t drive = test_drive(left);
    struct stat a, b;
    return stat(left, &a) == 0 && stat(right, &b) == 0 && a.st_dev == b.st_dev && drive == test_drive(right) &&
           !strncmp(left, right, drive);
}

/* Whether a game's folder is on another drive than MetalSharp's home, one that can hold its caches: a local, writable
 * volume. */
static bool on_another_drive(const char* home, const char* game_dir) {
    struct statfs volume;
    if (game_dir[0] != '/' || access(game_dir, W_OK | X_OK) != 0 || same_drive(home, game_dir))
        return false;
    /* FAT holds no file past 4 GB, which a game's shader database can pass */
    return statfs(game_dir, &volume) == 0 && (volume.f_flags & MNT_LOCAL) && !(volume.f_flags & MNT_RDONLY) &&
           strcmp(volume.f_fstypename, "msdos");
}

static char* cache_path(const char* home, const char* type) {
    return join_path(home, strcmp(type, "pipeline") == 0 ? "pipeline-cache" : "shader-cache");
}

static void write_time_or_null(ms_json_writer* writer, unsigned long long timestamp) {
    char date[64];
    time_t raw = (time_t)timestamp;
    struct tm local;
    ms_json_writer_key(writer, "last_modified");
    if (timestamp == 0 || localtime_r(&raw, &local) == NULL ||
        strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S %Z", &local) == 0) {
        ms_json_writer_null(writer);
    } else {
        ms_json_writer_string(writer, date);
    }
}

static void write_summary(ms_json_writer* writer, const char* path) {
    struct stat st;
    struct cache_stats stats = {0};
    bool exists = stat(path, &st) == 0;
    const char* status;
    if (exists)
        collect_stats(path, 0, &stats);
    status = !exists ? "missing" : stats.files == 0 ? "empty" : "active";
    ms_json_writer_object_begin(writer);
    ms_json_writer_key(writer, "bytes");
    ms_json_writer_u64(writer, stats.bytes);
    ms_json_writer_key(writer, "files");
    ms_json_writer_u64(writer, stats.files);
    ms_json_writer_key(writer, "directories");
    ms_json_writer_u64(writer, stats.directories);
    ms_json_writer_key(writer, "apps");
    ms_json_writer_u64(writer, stats.apps);
    ms_json_writer_key(writer, "path");
    ms_json_writer_string(writer, path);
    ms_json_writer_key(writer, "status");
    ms_json_writer_string(writer, status);
    write_time_or_null(writer, stats.newest);
    ms_json_writer_object_end(writer);
}

/* The caches per graphics lane, on both runtimes. Each game's go in shader-cache/<lane>/<appid> and
 * pipeline-cache/<lane>/<appid> (steam_actions.c set_launch_cache_env), links to the game's own drive where that is
 * another one (ms_cache_game_folder), where the FEX runtime's lanes are
 * fex-<lane>. Mullion is "dxmt" (and "dxmt_32"); Metal's own pipeline cache for its games is in the user's
 * cache folder, mullion/<exe>/com.apple.metal, beside Mullion's shader databases for games started without
 * MetalSharp's environment. D3DMetal's lane keeps Metal's shader cache, which the launch
 * points at its folder (MTL_SHADER_CACHE_DIR). */
static const char* const fex_cache_lanes[] = {"dxmt", "vkd3d", "dxvk", "d3dmetal"};
static const char* const x86_64_cache_lanes[] = {"dxmt", "vkd3d", "dxvk", "d3dmetal"};

static const char* const* cache_lanes(size_t* count) {
    if (ms_wine_is_fex()) {
        *count = sizeof(fex_cache_lanes) / sizeof(fex_cache_lanes[0]);
        return fex_cache_lanes;
    }
    *count = sizeof(x86_64_cache_lanes) / sizeof(x86_64_cache_lanes[0]);
    return x86_64_cache_lanes;
}

static bool fex_cache_lane(const char* lane) {
    size_t count;
    const char* const* lanes = cache_lanes(&count);
    for (size_t i = 0; lane && i < count; i++)
        if (!strcmp(lane, lanes[i]))
            return true;
    return false;
}

/* Mullion is the runtime's DXMT lane on the FEX runtime and on MetalSharp Wine x86_64 (which routes the vkd3d lane);
 * the x86_64 regular runtime's is DXMT itself, whose caches are not Mullion's. */
static bool runtime_runs_mullion(void) {
    return ms_wine_is_fex() || ms_wine_routes_lane("vkd3d");
}

const char* ms_cache_lane_folder(const char* lane, char* out, size_t out_size) {
    if (runtime_runs_mullion() && !strcmp(lane, "dxmt"))
        snprintf(out, out_size, "mullion");
    else if (runtime_runs_mullion() && !strcmp(lane, "dxmt_32"))
        snprintf(out, out_size, "mullion_32");
    else
        snprintf(out, out_size, "%s%s", ms_wine_is_fex() ? "fex-" : "", lane);
    return out;
}

/* The folders MetalSharp owns for a lane, per game: up to four, written to roots[]; returns how many. */
static size_t fex_lane_roots(const char* home, const char* lane, char roots[6][PATH_MAX]) {
    static const char* const kinds[] = {"shader-cache", "pipeline-cache"};
    char folder[64];
    size_t count = 0;
    for (size_t k = 0; k < 2; k++) {
        snprintf(roots[count++], PATH_MAX, "%s/%s/%s", home, kinds[k], ms_cache_lane_folder(lane, folder, sizeof(folder)));
        if (!strcmp(lane, "dxmt"))
            snprintf(roots[count++], PATH_MAX, "%s/%s/%s", home, kinds[k],
                     ms_cache_lane_folder("dxmt_32", folder, sizeof(folder)));
    }
    return count;
}

/* Whether a folder holds Mullion's caches: its shader database (shaders_<metal>.v<version>.db) or pipeline archive
 * shards (pipelines_<metal>_v<version>_<n>.metallib), and their bytes. DXMT's own caches are named otherwise. */
static bool mullion_cache_folder(const char* path, unsigned long long* bytes) {
    DIR* dir = opendir(path);
    struct dirent* entry;
    bool found = false;
    struct cache_stats stats = {0};
    if (!dir)
        return false;
    while (!found && (entry = readdir(dir)) != NULL) {
        const char* rest = NULL;
        if (!strncmp(entry->d_name, "shaders_", 8))
            rest = entry->d_name + 8;
        else if (!strncmp(entry->d_name, "pipelines_", 10))
            rest = entry->d_name + 10;
        if (!rest || !isdigit((unsigned char)*rest))
            continue;
        while (isdigit((unsigned char)*rest))
            rest++;
        found = (rest[0] == '.' || rest[0] == '_') && rest[1] == 'v';
    }
    closedir(dir);
    if (found)
        collect_stats(path, 1, &stats);
    *bytes = stats.bytes;
    return found;
}

void ms_cache_adopt_mullion_cache(const char* home, const char* lane, unsigned appid) {
    static const char* const kinds[] = {"shader-cache", "pipeline-cache"};
    char folder[64];
    if (!home || !lane || !runtime_runs_mullion() || (strcmp(lane, "dxmt") && strcmp(lane, "dxmt_32")))
        return;
    ms_cache_lane_folder(lane, folder, sizeof(folder));
    for (size_t k = 0; k < 2; k++) {
        char shared[PATH_MAX], parent[PATH_MAX], own[2][PATH_MAX];
        unsigned long long bytes[2] = {0, 0}, shared_bytes = 0;
        bool held[2];
        int keep;
        snprintf(shared, sizeof(shared), "%s/%s/%s/%u", home, kinds[k], folder, appid);
        /* a shared folder with Mullion's caches is the game's already */
        if (mullion_cache_folder(shared, &shared_bytes))
            continue;
        snprintf(own[0], sizeof(own[0]), "%s/%s/fex-%s/%u", home, kinds[k], lane, appid);
        snprintf(own[1], sizeof(own[1]), "%s/%s/%s/%u", home, kinds[k], lane, appid);
        held[0] = mullion_cache_folder(own[0], &bytes[0]);
        held[1] = mullion_cache_folder(own[1], &bytes[1]);
        if (!held[0] && !held[1])
            continue;
        keep = held[0] && (!held[1] || bytes[0] >= bytes[1]) ? 0 : 1;
        snprintf(parent, sizeof(parent), "%s/%s/%s", home, kinds[k], folder);
        (void)mkdir(parent, 0755);
        /* an empty shared folder made at an earlier launch gives way, or the link to one on the game's drive */
        if (rmdir(shared) != 0 && errno == ENOTDIR)
            (void)unlink(shared);
        if (rename(own[keep], shared) != 0)
            continue;
        if (held[1 - keep])
            (void)remove_tree(own[1 - keep]);
    }
}

bool ms_cache_game_folder(const char* home, const char* kind, const char* lane, unsigned appid, const char* game_dir,
                          char* out, size_t out_size) {
    char folder[64], own[PATH_MAX], wanted[PATH_MAX], linked[PATH_MAX];
    struct stat st;
    bool is_link;
    ms_cache_lane_folder(lane, folder, sizeof(folder));
    if (snprintf(own, sizeof(own), "%s/%s/%s/%u", home, kind, folder, appid) >= (int)sizeof(own) ||
        snprintf(out, out_size, "%s", own) >= (int)out_size)
        return false;
    is_link = lstat(own, &st) == 0 && S_ISLNK(st.st_mode);
    if (is_link && !cache_link_target(own, linked))
        return true; /* a link someone else made: theirs */
    /* on the game's drive already: a launch may name the game's folder or its program's, and both are right */
    if (is_link && access(linked, W_OK | X_OK) == 0 && (!game_dir || same_drive(linked, game_dir)))
        return snprintf(out, out_size, "%s", linked) < (int)out_size;
    if (!game_dir || !strcmp(lane, "d3dmetal") || !on_another_drive(home, game_dir) ||
        snprintf(wanted, sizeof(wanted), "%s/.metalsharp/%s/%s/%u", game_dir, kind, folder, appid) >=
            (int)sizeof(wanted)) {
        /* the game is on MetalSharp's drive now: so are its caches */
        if (is_link && unlink(own) == 0 && access(linked, F_OK) == 0 && !move_caches(linked, own) &&
            symlink(linked, own) == 0)
            return snprintf(out, out_size, "%s", linked) < (int)out_size;
        (void)make_directories(own);
        return true;
    }
    if (is_link) {
        /* the game was moved to another drive, or its folder was removed and it is installed again */
        if (access(linked, F_OK) == 0 ? !move_caches(linked, wanted) : !make_directories(wanted))
            return snprintf(out, out_size, "%s", linked) < (int)out_size;
        (void)unlink(own);
    } else if (lstat(own, &st) == 0 ? !move_caches(own, wanted) : !make_directories(wanted)) {
        (void)make_directories(own);
        return true;
    }
    *strrchr(own, '/') = '\0';
    (void)make_directories(own);
    own[strlen(own)] = '/';
    (void)symlink(wanted, own);
    return snprintf(out, out_size, "%s", wanted) < (int)out_size;
}

/* Mullion's folder in the user's cache folder: Metal's pipeline cache for every Mullion game (one
 * folder per executable, whoever started it), which MetalSharp does not own. */
static bool mullion_shared_cache(char* out, size_t out_size) {
    char user_cache[PATH_MAX];
    size_t length = confstr(_CS_DARWIN_USER_CACHE_DIR, user_cache, sizeof(user_cache));
    if (length == 0 || length > sizeof(user_cache) || !user_cache[0])
        return false;
    return snprintf(out, out_size, "%s%smullion", user_cache, user_cache[strlen(user_cache) - 1] == '/' ? "" : "/") <
           (int)out_size;
}

/* Games with a cache in a lane's shader or pipeline folders (numeric app ids, each counted once). */
static unsigned long long fex_lane_apps(const char* home, const char* lane) {
    char roots[6][PATH_MAX];
    size_t count = fex_lane_roots(home, lane, roots);
    char seen[256][24];
    size_t seen_count = 0;
    for (size_t r = 0; r < count; r++) {
        DIR* dir;
        struct dirent* entry;
        if ((dir = opendir(roots[r])) == NULL)
            continue;
        while ((entry = readdir(dir)) != NULL) {
            bool known = false;
            if (!numeric_name(entry->d_name) || strlen(entry->d_name) >= sizeof(seen[0]))
                continue;
            for (size_t i = 0; i < seen_count && !known; i++)
                known = !strcmp(seen[i], entry->d_name);
            if (!known && seen_count < sizeof(seen) / sizeof(seen[0]))
                snprintf(seen[seen_count++], sizeof(seen[0]), "%s", entry->d_name);
        }
        closedir(dir);
    }
    return seen_count;
}

static void write_fex_lane_summary(ms_json_writer* writer, const char* home, const char* lane) {
    char roots[6][PATH_MAX], shared[PATH_MAX];
    size_t count = fex_lane_roots(home, lane, roots);
    struct cache_stats stats = {0}, shared_stats = {0};
    bool has_shared = !strcmp(lane, "dxmt") && mullion_shared_cache(shared, sizeof(shared));
    for (size_t r = 0; r < count; r++)
        collect_stats(roots[r], 1, &stats);
    if (has_shared) {
        collect_stats(shared, 1, &shared_stats);
        stats.bytes += shared_stats.bytes;
        stats.files += shared_stats.files;
        if (shared_stats.newest > stats.newest)
            stats.newest = shared_stats.newest;
    }
    ms_json_writer_object_begin(writer);
    ms_json_writer_key(writer, "bytes");
    ms_json_writer_u64(writer, stats.bytes);
    ms_json_writer_key(writer, "files");
    ms_json_writer_u64(writer, stats.files);
    ms_json_writer_key(writer, "apps");
    ms_json_writer_u64(writer, fex_lane_apps(home, lane));
    ms_json_writer_key(writer, "path");
    ms_json_writer_string(writer, roots[0]);
    ms_json_writer_key(writer, "paths");
    ms_json_writer_array_begin(writer);
    for (size_t r = 0; r < count; r++)
        ms_json_writer_string(writer, roots[r]);
    ms_json_writer_array_end(writer);
    /* Of the total, Metal's cache that every Mullion game shares (cleared only when asked for). */
    if (has_shared) {
        ms_json_writer_key(writer, "shared_bytes");
        ms_json_writer_u64(writer, shared_stats.bytes);
        ms_json_writer_key(writer, "shared_path");
        ms_json_writer_string(writer, shared);
    }
    ms_json_writer_key(writer, "status");
    ms_json_writer_string(writer, stats.files == 0 ? "empty" : "active");
    write_time_or_null(writer, stats.newest);
    ms_json_writer_object_end(writer);
}

/* Clears MetalSharp's own folders of a lane; with `shared`, also Mullion's folder in the user's
 * cache, which every Mullion game uses (the app asks first). */
static char* fex_lane_clear_json(const char* home, const char* lane, bool shared) {
    char roots[6][PATH_MAX], shared_path[PATH_MAX];
    size_t count = fex_lane_roots(home, lane, roots);
    struct cache_stats stats = {0};
    ms_json_writer writer;
    for (size_t r = 0; r < count; r++) {
        collect_stats(roots[r], 1, &stats);
        (void)remove_tree(roots[r]);
        (void)mkdir(roots[r], 0755);
    }
    /* Mullion makes its user-cache folder itself. */
    if (shared && !strcmp(lane, "dxmt") && mullion_shared_cache(shared_path, sizeof(shared_path))) {
        collect_stats(shared_path, 1, &stats);
        (void)remove_tree(shared_path);
    }
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "cache_type");
    ms_json_writer_string(&writer, "lane");
    ms_json_writer_key(&writer, "lane");
    ms_json_writer_string(&writer, lane);
    ms_json_writer_key(&writer, "files_removed");
    ms_json_writer_u64(&writer, stats.files);
    ms_json_writer_key(&writer, "bytes_freed");
    ms_json_writer_u64(&writer, stats.bytes);
    ms_json_writer_object_end(&writer);
    return ms_json_writer_take(&writer);
}

char* ms_cache_size_json(const char* metalsharp_home) {
    char* shader = cache_path(metalsharp_home, "shader");
    char* pipeline = cache_path(metalsharp_home, "pipeline");
    ms_json_writer writer;
    char* result;
    if (shader == NULL || pipeline == NULL) {
        free(shader);
        free(pipeline);
        return NULL;
    }
    (void)mkdir(shader, 0755);
    (void)mkdir(pipeline, 0755);
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "shader_cache");
    write_summary(&writer, shader);
    ms_json_writer_key(&writer, "pipeline_cache");
    write_summary(&writer, pipeline);
    /* Each lane's caches, for the active runtime's lanes. */
    {
        size_t count;
        const char* const* lanes = cache_lanes(&count);
        ms_json_writer_key(&writer, "lanes");
        ms_json_writer_object_begin(&writer);
        for (size_t i = 0; i < count; i++) {
            ms_json_writer_key(&writer, lanes[i]);
            write_fex_lane_summary(&writer, metalsharp_home, lanes[i]);
        }
        ms_json_writer_object_end(&writer);
    }
    ms_json_writer_object_end(&writer);
    result = ms_json_writer_take(&writer);
    free(shader);
    free(pipeline);
    return result;
}

char* ms_cache_clear_json(const char* metalsharp_home, const unsigned char* body, size_t body_length) {
    char* type = strdup("shader");
    char* path;
    ms_json* request = NULL;
    char error[128];
    struct cache_stats stats = {0};
    ms_json_writer writer;
    char* result;
    if (body != NULL && body_length > 0)
        request = ms_json_parse((const char*)body, body_length, error, sizeof(error));
    if (request != NULL) {
        char* requested = NULL;
        if (ms_json_as_string(ms_json_object_get(request, "type"), &requested)) {
            free(type);
            type = requested;
        }
    }
    /* One lane's caches: {"type":"lane","lane":"dxmt"|"vkd3d"|"dxvk"|"d3dmetal"}, and
     * with "shared":true Mullion's shared Metal cache too. */
    if (type && !strcmp(type, "lane")) {
        char* lane = NULL;
        char* lane_result;
        bool shared = false;
        (void)ms_json_as_string(ms_json_object_get(request, "lane"), &lane);
        (void)ms_json_as_bool(ms_json_object_get(request, "shared"), &shared);
        lane_result = fex_cache_lane(lane) ? fex_lane_clear_json(metalsharp_home, lane, shared)
                                           : strdup("{\"ok\":false,\"error\":\"unknown cache lane\"}");
        free(lane);
        ms_json_free(request);
        free(type);
        return lane_result;
    }
    if (strcmp(type, "pipeline") != 0) {
        free(type);
        type = strdup("shader");
    }
    path = cache_path(metalsharp_home, type);
    if (path == NULL) {
        ms_json_free(request);
        free(type);
        return NULL;
    }
    collect_stats(path, 0, &stats);
    (void)remove_tree(path);
    (void)mkdir(path, 0755);
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "cache_type");
    ms_json_writer_string(&writer, type);
    ms_json_writer_key(&writer, "files_removed");
    ms_json_writer_u64(&writer, stats.files);
    ms_json_writer_key(&writer, "bytes_freed");
    ms_json_writer_u64(&writer, stats.bytes);
    ms_json_writer_object_end(&writer);
    result = ms_json_writer_take(&writer);
    ms_json_free(request);
    free(type);
    free(path);
    return result;
}

/* --- One game's caches ------------------------------------------------------------------------------------------
 * Game Settings > Storage: what a game's shaders take on each graphics route, and their removal. A route's caches of
 * a game are in two kinds of place:
 * - the folders of its app id, <kind>/<lane folder>/<appid>, both runtimes' (a Steam or Game Jolt game's);
 * - where the graphics libraries keep them by the program's name, whichever launcher started it: Mullion's and
 *   D3DMetal's folders in the user's cache folder, MoltenVK's and WineMetalGL's files in ~/Library/Caches, and
 *   VKD3D-Proton's and DXVK's files beside the program.
 * The programs are the .exe files in the game's folder. Only those known names are ever measured or removed, and
 * nothing else in the game's folder. Caches that all games share (WineMetalGL's translated shaders, Zink's and
 * KosmicKrisp's) stay. */

#define GAME_SCAN_DEPTH   10
#define GAME_SCAN_ENTRIES 60000
#define GAME_IN_USE_FILES 64

typedef struct {
    char** items;
    size_t count;
} text_list;

typedef struct {
    unsigned ids[2];    /* app ids its folders are named by, 0 for none */
    text_list programs; /* names of its .exe files */
    text_list folders;  /* the folders they are in */
} cached_game;

typedef struct {
    const char* lane;
    const char* folders[12];
} game_lane;

/* Every folder a lane has had on either runtime. */
static const game_lane game_lanes[] = {
    {"d3dmetal", {"d3dmetal", "fex-d3dmetal"}},
    {"dxmt", {"mullion", "mullion_32", "dxmt", "dxmt_32", "fex-dxmt", "fex-dxmt_32"}},
    {"vkd3d", {"vkd3d", "dxvk", "dxvk_32", "d3d9", "fex-vkd3d", "fex-dxvk", "fex-dxvk_32", "fex-d3d9"}},
    {"wine_bare", {"wine_bare", "fex-wine_bare"}},
};
#define GAME_LANE_COUNT (sizeof(game_lanes) / sizeof(game_lanes[0]))

static bool list_add(text_list* list, const char* text, bool ignore_case) {
    char** items;
    for (size_t i = 0; i < list->count; i++)
        if (!(ignore_case ? strcasecmp(list->items[i], text) : strcmp(list->items[i], text)))
            return true;
    if (!(items = realloc(list->items, (list->count + 1) * sizeof(*items))))
        return false;
    list->items = items;
    if (!(items[list->count] = strdup(text)))
        return false;
    list->count++;
    return true;
}

static void list_free(text_list* list) {
    for (size_t i = 0; i < list->count; i++)
        free(list->items[i]);
    free(list->items);
    list->items = NULL;
    list->count = 0;
}

unsigned ms_cache_gamejolt_id(const char* executable, bool fex) {
    unsigned long long hash = 1469598103934665603ULL;
    unsigned id;
    for (const unsigned char* p = (const unsigned char*)executable; *p; ++p) {
        hash ^= *p;
        hash *= 1099511628211ULL;
    }
    id = (unsigned)hash | (fex ? 0x80000000u : 0);
    return id ? id : 1;
}

static bool exe_name(const char* name) {
    size_t length = strlen(name);
    return length > 4 && length <= NAME_MAX && !strcasecmp(name + length - 4, ".exe");
}

/* The Steam client's own programs, which a game's folder may hold a copy of, are not the game's. */
static void add_program(cached_game* game, const char* name) {
    static const char* const steam[] = {"steam.exe", "steamwebhelper.exe", "steamservice.exe"};
    for (size_t i = 0; i < sizeof(steam) / sizeof(steam[0]); i++)
        if (!strcasecmp(name, steam[i]))
            return;
    if (exe_name(name))
        (void)list_add(&game->programs, name, true);
}

static void scan_game_folder(cached_game* game, const char* path, unsigned depth, size_t* budget) {
    DIR* dir = opendir(path);
    struct dirent* entry;
    bool has_program = false;
    if (!dir)
        return;
    while (*budget > 0 && (entry = readdir(dir)) != NULL) {
        (*budget)--;
        if (entry->d_name[0] == '.')
            continue;
        if (entry->d_type == DT_DIR && depth < GAME_SCAN_DEPTH) {
            char* child = join_path(path, entry->d_name);
            if (child)
                scan_game_folder(game, child, depth + 1, budget);
            free(child);
        } else if (entry->d_type == DT_REG && exe_name(entry->d_name)) {
            add_program(game, entry->d_name);
            has_program = true;
        }
    }
    closedir(dir);
    if (has_program)
        (void)list_add(&game->folders, path, false);
}

/* Whether a folder is one game's: not a place that holds other programs too (a drive, the home folder, Downloads),
 * where a program of the user's may lie by itself, nor one MetalSharp's home is in. */
static bool one_games_folder(const char* home, const char* dir) {
    static const char* const shared[] = {"",       "/Desktop", "/Documents",    "/Downloads",
                                         "/Games", "/Library", "/Applications", "/Public"};
    const char* user = getenv("HOME");
    char path[PATH_MAX], other[PATH_MAX];
    size_t length, parts = 0;
    if (!dir || dir[0] != '/' || !realpath(dir, path))
        return false;
    length = strlen(path);
    for (const char* p = path; *p; p++)
        parts += *p == '/' && p[1] && p[1] != '/';
    if (parts < 2 || (parts == 2 && (!strncmp(path, "/Volumes/", 9) || !strncmp(path, "/Users/", 7))))
        return false;
    if (realpath(home, other) && !strncmp(other, path, length) && (other[length] == '/' || !other[length]))
        return false;
    for (size_t i = 0; user && user[0] && i < sizeof(shared) / sizeof(shared[0]); i++) {
        char folder[PATH_MAX];
        if (snprintf(folder, sizeof(folder), "%s%s", user, shared[i]) < (int)sizeof(folder) &&
            realpath(folder, other) && !strcmp(other, path))
            return false;
    }
    return true;
}

/* The game a request names: {"appid": a Steam game's, "gamejolt": true for a Game Jolt game (its app ids come from its
 * executable's path), "gameDir": its folder, "executable": the program it starts}. */
static bool read_game(const char* home, const ms_json* request, cached_game* game) {
    long long appid = 0;
    bool gamejolt = false;
    char *dir = NULL, *executable = NULL, *parent = NULL, *slash;
    size_t budget = GAME_SCAN_ENTRIES;
    memset(game, 0, sizeof(*game));
    (void)ms_json_as_i64(ms_json_object_get(request, "appid"), &appid);
    (void)ms_json_as_bool(ms_json_object_get(request, "gamejolt"), &gamejolt);
    (void)ms_json_as_string(ms_json_object_get(request, "gameDir"), &dir);
    (void)ms_json_as_string(ms_json_object_get(request, "executable"), &executable);
    if (appid > 0 && appid <= UINT_MAX)
        game->ids[0] = (unsigned)appid;
    if (executable && executable[0] == '/') {
        if (gamejolt) {
            game->ids[0] = ms_cache_gamejolt_id(executable, false);
            game->ids[1] = ms_cache_gamejolt_id(executable, true);
        }
        parent = strdup(executable);
        if (parent && (slash = strrchr(parent, '/')) && slash != parent) {
            add_program(game, slash + 1);
            *slash = '\0';
            if (game->programs.count)
                (void)list_add(&game->folders, parent, false);
        }
    }
    if (one_games_folder(home, dir))
        scan_game_folder(game, dir, 0, &budget);
    else if (!(dir && dir[0]) && one_games_folder(home, parent))
        scan_game_folder(game, parent, 0, &budget);
    free(dir);
    free(executable);
    free(parent);
    return game->ids[0] || game->programs.count;
}

static void free_game(cached_game* game) {
    list_free(&game->programs);
    list_free(&game->folders);
}

/* The user's own cache folders, where the graphics libraries keep theirs: the per-user folder of Darwin's, and
 * ~/Library/Caches. $METALSHARP_USER_CACHES_ROOT stands in for both in the tests. */
static bool user_cache_path(bool darwin, const char* name, char out[PATH_MAX]) {
    const char* test_root = getenv("METALSHARP_USER_CACHES_ROOT");
    const char* user = getenv("HOME");
    char root[PATH_MAX];
    size_t length;
    if (test_root && test_root[0])
        return snprintf(out, PATH_MAX, "%s/%s/%s", test_root, darwin ? "darwin" : "library", name) < PATH_MAX;
    if (!darwin)
        return user && user[0] == '/' && snprintf(out, PATH_MAX, "%s/Library/Caches/%s", user, name) < PATH_MAX;
    length = confstr(_CS_DARWIN_USER_CACHE_DIR, root, sizeof(root));
    return length > 1 && length <= sizeof(root) &&
           snprintf(out, PATH_MAX, "%s%s%s", root, root[strlen(root) - 1] == '/' ? "" : "/", name) < PATH_MAX;
}

/* Whether a cache's name is a program's: the name itself, or (prefix) the name and then '-' or '.' and more, as
 * MoltenVK and WineMetalGL add a build. They write '_' for characters a file name is better without. */
static bool named_for_program(const char* entry, const char* program, bool prefix) {
    for (; *program; entry++, program++) {
        unsigned char have = (unsigned char)*entry, want = (unsigned char)*program;
        if (tolower(have) != tolower(want) && !(have == '_' && !isalnum(want) && want != '-' && want != '.'))
            return false;
    }
    return prefix ? *entry == '-' || *entry == '.' : !*entry;
}

static void add_program_caches(const cached_game* game, bool darwin, const char* name, bool prefix, text_list* paths) {
    char root[PATH_MAX];
    DIR* dir;
    struct dirent* entry;
    if (!user_cache_path(darwin, name, root) || !(dir = opendir(root)))
        return;
    while ((entry = readdir(dir)) != NULL)
        for (size_t i = 0; entry->d_name[0] != '.' && i < game->programs.count; i++)
            if (named_for_program(entry->d_name, game->programs.items[i], prefix)) {
                char* path = join_path(root, entry->d_name);
                if (path)
                    (void)list_add(paths, path, false);
                free(path);
                break;
            }
    closedir(dir);
}

/* MetalSharp Wine's D3DMetal pipeline cache (METALSHARP_PIPELINE_CACHE) names a program's folder after it, with '_' for
 * everything that is not a letter or a digit, the dot before exe too. */
static void add_d3dmetal_pipelines(const cached_game* game, text_list* paths) {
    char root[PATH_MAX];
    struct stat st;
    if (!user_cache_path(true, "metalsharp-wine/pipelines", root))
        return;
    for (size_t i = 0; i < game->programs.count; i++) {
        char name[NAME_MAX + 1];
        char* path;
        snprintf(name, sizeof(name), "%s", game->programs.items[i]);
        for (unsigned char* p = (unsigned char*)name; *p; p++)
            if (*p < 0x80 && !isalnum(*p))
                *p = '_';
        path = join_path(root, name);
        if (path && lstat(path, &st) == 0 && S_ISDIR(st.st_mode))
            (void)list_add(paths, path, false);
        free(path);
    }
}

static void add_file(const char* dir, const char* name, text_list* paths) {
    struct stat st;
    char* path = join_path(dir, name);
    if (path && lstat(path, &st) == 0 && S_ISREG(st.st_mode))
        (void)list_add(paths, path, false);
    free(path);
}

/* Everything a game keeps on a lane. */
static void game_lane_caches(const char* home, const cached_game* game, const game_lane* lane, text_list* paths) {
    static const char* const kinds[] = {"shader-cache", "pipeline-cache"};
    char path[PATH_MAX], linked[PATH_MAX];
    struct stat st;
    for (size_t k = 0; k < 2; k++)
        for (size_t f = 0; f < sizeof(lane->folders) / sizeof(lane->folders[0]) && lane->folders[f]; f++)
            for (size_t i = 0; i < 2; i++)
                /* a link someone else made is theirs */
                if (game->ids[i] &&
                    snprintf(path, sizeof(path), "%s/%s/%s/%u", home, kinds[k], lane->folders[f], game->ids[i]) <
                        (int)sizeof(path) &&
                    lstat(path, &st) == 0 &&
                    (S_ISDIR(st.st_mode) || (S_ISLNK(st.st_mode) && cache_link_target(path, linked))))
                    (void)list_add(paths, path, false);
    if (!strcmp(lane->lane, "d3dmetal")) {
        add_program_caches(game, true, "d3dm", false, paths);
        add_d3dmetal_pipelines(game, paths);
    } else if (!strcmp(lane->lane, "dxmt")) {
        add_program_caches(game, true, "mullion", false, paths);
    } else if (!strcmp(lane->lane, "wine_bare")) {
        add_program_caches(game, false, "WineMetalGL/pipelines", true, paths);
    } else {
        char* fallback = join_path(home, "dxvk-cache");
        add_program_caches(game, false, "MoltenVK", true, paths);
        for (size_t d = 0; d < game->folders.count; d++) {
            add_file(game->folders.items[d], "vkd3d-proton.cache", paths);
            add_file(game->folders.items[d], "vkd3d-proton.cache.write", paths);
        }
        /* DXVK names its state cache after the program, without .exe */
        for (size_t i = 0; i < game->programs.count; i++) {
            char name[NAME_MAX + 16];
            snprintf(name, sizeof(name), "%.*s.dxvk-cache", (int)strlen(game->programs.items[i]) - 4,
                     game->programs.items[i]);
            for (size_t d = 0; d < game->folders.count; d++)
                add_file(game->folders.items[d], name, paths);
            if (fallback)
                add_file(fallback, name, paths);
        }
        free(fallback);
    }
}

/* Whether a program has one of a cache's files open; the first of them, as a game opens them all at its start. */
static bool cache_open(const char* path, unsigned* budget) {
    char linked[PATH_MAX];
    struct stat st;
    DIR* dir;
    struct dirent* entry;
    pid_t pids[8];
    bool used = false;
    if (!*budget || lstat(path, &st) != 0)
        return false;
    if (S_ISLNK(st.st_mode))
        return cache_link_target(path, linked) && cache_open(linked, budget);
    if (S_ISREG(st.st_mode)) {
        (*budget)--;
        return proc_listpidspath(PROC_ALL_PIDS, 0, path, 0, pids, sizeof(pids)) > 0;
    }
    if (!S_ISDIR(st.st_mode) || !(dir = opendir(path)))
        return false;
    while (!used && *budget && (entry = readdir(dir)) != NULL) {
        char* child;
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
        child = join_path(path, entry->d_name);
        used = child && cache_open(child, budget);
        free(child);
    }
    closedir(dir);
    return used;
}

static void measure(const text_list* paths, struct cache_stats* stats) {
    for (size_t i = 0; i < paths->count; i++)
        collect_stats(paths->items[i], 1, stats);
}

static char* game_cache_error(const char* message, bool in_use) {
    ms_json_writer writer;
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, false);
    ms_json_writer_key(&writer, "in_use");
    ms_json_writer_bool(&writer, in_use);
    ms_json_writer_key(&writer, "error");
    ms_json_writer_string(&writer, message);
    ms_json_writer_object_end(&writer);
    return ms_json_writer_take(&writer);
}

char* ms_cache_game_size_json(const char* home, const unsigned char* body, size_t body_length) {
    char error[128];
    ms_json* request = body && body_length ? ms_json_parse((const char*)body, body_length, error, sizeof(error)) : NULL;
    cached_game game;
    ms_json_writer writer;
    if (!request || !read_game(home, request, &game)) {
        ms_json_free(request);
        return game_cache_error("unknown game", false);
    }
    ms_json_free(request);
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "lanes");
    ms_json_writer_object_begin(&writer);
    for (size_t l = 0; l < GAME_LANE_COUNT; l++) {
        text_list paths = {0};
        struct cache_stats stats = {0};
        game_lane_caches(home, &game, &game_lanes[l], &paths);
        measure(&paths, &stats);
        ms_json_writer_key(&writer, game_lanes[l].lane);
        ms_json_writer_object_begin(&writer);
        ms_json_writer_key(&writer, "bytes");
        ms_json_writer_u64(&writer, stats.bytes);
        ms_json_writer_key(&writer, "files");
        ms_json_writer_u64(&writer, stats.files);
        ms_json_writer_object_end(&writer);
        list_free(&paths);
    }
    ms_json_writer_object_end(&writer);
    ms_json_writer_object_end(&writer);
    free_game(&game);
    return ms_json_writer_take(&writer);
}

char* ms_cache_game_clear_json(const char* home, const unsigned char* body, size_t body_length) {
    char error[128];
    ms_json* request = body && body_length ? ms_json_parse((const char*)body, body_length, error, sizeof(error)) : NULL;
    const game_lane* lane = NULL;
    cached_game game;
    text_list paths = {0};
    struct cache_stats before = {0}, after = {0};
    unsigned budget = GAME_IN_USE_FILES;
    char* name = NULL;
    bool used = false, removed = true;
    ms_json_writer writer;
    (void)ms_json_as_string(ms_json_object_get(request, "lane"), &name);
    for (size_t l = 0; name && l < GAME_LANE_COUNT; l++)
        if (!strcmp(name, game_lanes[l].lane))
            lane = &game_lanes[l];
    free(name);
    if (!lane || !read_game(home, request, &game)) {
        ms_json_free(request);
        return game_cache_error(lane ? "unknown game" : "unknown cache lane", false);
    }
    ms_json_free(request);
    game_lane_caches(home, &game, lane, &paths);
    free_game(&game);
    for (size_t i = 0; i < paths.count && !used; i++)
        used = cache_open(paths.items[i], &budget);
    if (used) {
        list_free(&paths);
        return game_cache_error("the game is using its shader cache", true);
    }
    measure(&paths, &before);
    for (size_t i = 0; i < paths.count; i++)
        removed = remove_tree(paths.items[i]) && removed;
    if (!removed)
        measure(&paths, &after);
    list_free(&paths);
    if (after.files)
        return game_cache_error("some of its files could not be removed", false);
    ms_json_writer_init(&writer);
    ms_json_writer_object_begin(&writer);
    ms_json_writer_key(&writer, "ok");
    ms_json_writer_bool(&writer, true);
    ms_json_writer_key(&writer, "lane");
    ms_json_writer_string(&writer, lane->lane);
    ms_json_writer_key(&writer, "files_removed");
    ms_json_writer_u64(&writer, before.files);
    ms_json_writer_key(&writer, "bytes_freed");
    ms_json_writer_u64(&writer, before.bytes);
    ms_json_writer_object_end(&writer);
    return ms_json_writer_take(&writer);
}
