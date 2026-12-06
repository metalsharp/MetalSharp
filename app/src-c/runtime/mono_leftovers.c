#define _DARWIN_C_SOURCE
#include "metalsharp_backend/mono_leftovers.h"

#include <dirent.h>
#include <errno.h>
#include <ftw.h>
#include <limits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static int remove_entry(const char* path, const struct stat* info, int type, struct FTW* walk) {
    (void)info;
    (void)type;
    (void)walk;
    return remove(path) == 0 || errno == ENOENT ? 0 : -1;
}

/* A directory with all in it, or a link itself. */
static bool remove_tree(const char* path) {
    struct stat info;
    if (lstat(path, &info) != 0)
        return false;
    if (!S_ISDIR(info.st_mode))
        return unlink(path) == 0;
    return nftw(path, remove_entry, 16, FTW_DEPTH | FTW_PHYS) == 0;
}

static bool home_path(char* out, size_t size, const char* home, const char* relative) {
    return home && home[0] == '/' && home[1] && snprintf(out, size, "%s/%s", home, relative) < (int)size;
}

int ms_mono_leftovers_remove_home(const char* home) {
    static const char* const trees[] = {"runtime/mono-x86", "runtime/mono-arm64", "runtime/fnalibs",
                                        "runtime/fna-kickstart", "runtime/steam-bridge"};
    static const char* const files[] = {"configs/celeste-x86-mono.config", "configs/celeste-arm64-mono.config",
                                        "configs/terraria-mono.config",    "configs/stardew-mono.config",
                                        "configs/generic-fna-mono.config", "run/steam-bridge.sock"};
    char path[PATH_MAX];
    int removed = 0;
    for (size_t i = 0; i < sizeof(trees) / sizeof(trees[0]); i++)
        if (home_path(path, sizeof(path), home, trees[i]) && remove_tree(path))
            removed++;
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++)
        if (home_path(path, sizeof(path), home, files[i]) && unlink(path) == 0)
            removed++;
    /* runtime/fna held nothing of the user's; it goes only when empty */
    if (home_path(path, sizeof(path), home, "runtime/fna") && rmdir(path) == 0)
        removed++;
    return removed;
}

static void* remove_home_thread(void* argument) {
    char* home = argument;
    int removed = ms_mono_leftovers_remove_home(home);
    if (removed > 0)
        fprintf(stderr, "removed %d leftovers of the Mono/FNA route\n", removed);
    free(home);
    return NULL;
}

void ms_mono_leftovers_remove_home_async(const char* home) {
    pthread_t thread;
    char* copy = home ? strdup(home) : NULL;
    if (!copy)
        return;
    if (pthread_create(&thread, NULL, remove_home_thread, copy) != 0) {
        free(copy);
        return;
    }
    (void)pthread_detach(thread);
}

/* A Windows game's folder has a program in it and is not a Mac app's. */
static bool windows_game_dir(const char* game_dir) {
    DIR* dir = opendir(game_dir);
    struct dirent* entry;
    bool exe = false, app = false;
    if (!dir)
        return false;
    while ((entry = readdir(dir)) != NULL) {
        size_t length = strlen(entry->d_name);
        if (length > 4 && !strcasecmp(entry->d_name + length - 4, ".exe"))
            exe = true;
        if (length > 4 && !strcasecmp(entry->d_name + length - 4, ".app"))
            app = true;
    }
    closedir(dir);
    return exe && !app;
}

int ms_mono_leftovers_clean_game(const char* game_dir) {
    /* every library the route copied beside a game: runtime/fnalibs, its fmod, runtime/shims, and what it built */
    static const char* const libraries[] = {"libSDL2-2.0.0.dylib",
                                            "libSDL2.dylib",
                                            "libSDL3.0.dylib",
                                            "libSDL3.dylib",
                                            "libFAudio.0.dylib",
                                            "libFAudio.dylib",
                                            "libFNA3D.0.dylib",
                                            "libFNA3D.dylib",
                                            "libtheorafile.dylib",
                                            "libCSteamworks.dylib",
                                            "libgdiplus.dylib",
                                            "libsteam_api.dylib",
                                            "libfmod.dylib",
                                            "libfmodstudio.dylib",
                                            "fmod/libfmod.dylib",
                                            "fmod/libfmodstudio.dylib",
                                            "libmetalsharp_cpu_topology.dylib",
                                            "libmetalsharp_carbon_interpose.dylib"};
    char path[PATH_MAX], original[PATH_MAX];
    struct stat info;
    int changed = 0;
    if (!game_dir || game_dir[0] != '/' || !windows_game_dir(game_dir))
        return 0;
    if (snprintf(path, sizeof(path), "%s/Terraria.exe", game_dir) < (int)sizeof(path) &&
        snprintf(original, sizeof(original), "%s.metalsharp-original", path) < (int)sizeof(original) &&
        lstat(original, &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0 && rename(original, path) == 0)
        changed++;
    for (size_t i = 0; i < sizeof(libraries) / sizeof(libraries[0]); i++) {
        if (snprintf(path, sizeof(path), "%s/%s", game_dir, libraries[i]) >= (int)sizeof(path))
            continue;
        /* a file or a link of ours; never a directory */
        if (lstat(path, &info) == 0 && !S_ISDIR(info.st_mode) && unlink(path) == 0)
            changed++;
    }
    if (snprintf(path, sizeof(path), "%s/fmod", game_dir) < (int)sizeof(path))
        (void)rmdir(path); /* only when the route's two libraries were all it held */
    return changed;
}
