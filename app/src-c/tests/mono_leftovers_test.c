#define _DARWIN_C_SOURCE
#include "metalsharp_backend/mono_leftovers.h"

#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char root[PATH_MAX];

static const char* at(const char* relative) {
    static char paths[8][PATH_MAX];
    static int next;
    char* path = paths[next++ % 8];
    snprintf(path, PATH_MAX, "%s/%s", root, relative);
    return path;
}

static void make_dir(const char* relative) {
    char command[PATH_MAX + 32];
    snprintf(command, sizeof(command), "mkdir -p '%s'", at(relative));
    assert(system(command) == 0);
}

static void write_file(const char* relative, const char* text) {
    FILE* file = fopen(at(relative), "w");
    assert(file);
    fputs(text, file);
    fclose(file);
}

static bool exists(const char* relative) {
    struct stat info;
    return lstat(at(relative), &info) == 0;
}

static void read_file(const char* relative, char* out, size_t size) {
    FILE* file = fopen(at(relative), "r");
    assert(file);
    size_t length = fread(out, 1, size - 1, file);
    out[length] = '\0';
    fclose(file);
}

static void test_home(void) {
    char home[PATH_MAX];
    snprintf(home, sizeof(home), "%s/home", root);
    make_dir("home/runtime/mono-x86/lib/mono/4.5");
    write_file("home/runtime/mono-x86/lib/mono/4.5/mscorlib.dll", "x");
    make_dir("home/runtime/mono-arm64/bin");
    make_dir("home/runtime/fnalibs/fmod");
    write_file("home/runtime/fnalibs/fmod/libfmod.dylib", "x");
    make_dir("home/runtime/fna");
    make_dir("home/runtime/shims");
    write_file("home/runtime/shims/libSDL2-2.0.0.dylib", "kept");
    make_dir("home/runtime/wine");
    make_dir("home/configs");
    write_file("home/configs/terraria-mono.config", "x");
    write_file("home/configs/config.json", "{}");
    write_file("home/configs/mtsp-rules.toml", "");
    /* a link goes, what it points at stays */
    make_dir("outside/kickstart");
    write_file("outside/kickstart/keep", "x");
    assert(symlink(at("outside/kickstart"), at("home/runtime/fna-kickstart")) == 0);

    assert(ms_mono_leftovers_remove_home(home) == 6);
    assert(!exists("home/runtime/mono-x86"));
    assert(!exists("home/runtime/mono-arm64"));
    assert(!exists("home/runtime/fnalibs"));
    assert(!exists("home/runtime/fna"));
    assert(!exists("home/runtime/fna-kickstart"));
    assert(exists("outside/kickstart/keep"));
    assert(!exists("home/configs/terraria-mono.config"));
    /* the rest of the home is as it was */
    assert(exists("home/runtime/shims/libSDL2-2.0.0.dylib"));
    assert(exists("home/runtime/wine"));
    assert(exists("home/configs/config.json"));
    assert(exists("home/configs/mtsp-rules.toml"));
    /* nothing left to do, and nothing to do without a home */
    assert(ms_mono_leftovers_remove_home(home) == 0);
    assert(ms_mono_leftovers_remove_home(NULL) == 0);
    assert(ms_mono_leftovers_remove_home("") == 0);
    assert(ms_mono_leftovers_remove_home("relative") == 0);

    /* a runtime/fna with something in it stays */
    make_dir("home/runtime/fna");
    write_file("home/runtime/fna/mine", "x");
    assert(ms_mono_leftovers_remove_home(home) == 0);
    assert(exists("home/runtime/fna/mine"));
}

static void test_game(void) {
    char text[32];
    make_dir("terraria/fmod");
    make_dir("terraria/Content");
    write_file("terraria/Terraria.exe", "patched");
    write_file("terraria/Terraria.exe.metalsharp-original", "original");
    write_file("terraria/libFNA3D.0.dylib", "x");
    assert(symlink("libFNA3D.0.dylib", at("terraria/libFNA3D.dylib")) == 0);
    write_file("terraria/libmetalsharp_carbon_interpose.dylib", "x");
    write_file("terraria/fmod/libfmod.dylib", "x");
    write_file("terraria/fmod/libfmodstudio.dylib", "x");
    write_file("terraria/FNA.dll", "the game's");
    write_file("terraria/Content/libSDL2.dylib", "not where the route put it");

    assert(ms_mono_leftovers_clean_game(at("terraria")) == 6);
    read_file("terraria/Terraria.exe", text, sizeof(text));
    assert(!strcmp(text, "original"));
    assert(!exists("terraria/Terraria.exe.metalsharp-original"));
    assert(!exists("terraria/libFNA3D.0.dylib"));
    assert(!exists("terraria/libFNA3D.dylib"));
    assert(!exists("terraria/libmetalsharp_carbon_interpose.dylib"));
    assert(!exists("terraria/fmod"));
    assert(exists("terraria/FNA.dll"));
    assert(exists("terraria/Content/libSDL2.dylib"));
    assert(ms_mono_leftovers_clean_game(at("terraria")) == 0);

    /* a game's own fmod folder keeps what else is in it */
    make_dir("celeste/fmod");
    write_file("celeste/Celeste.exe", "x");
    write_file("celeste/fmod/libfmod.dylib", "x");
    write_file("celeste/fmod/fmod.dll", "the game's");
    assert(ms_mono_leftovers_clean_game(at("celeste")) == 1);
    assert(exists("celeste/fmod/fmod.dll"));

    /* a Mac game's libraries are its own */
    make_dir("mac/Celeste.app");
    write_file("mac/libfmod.dylib", "the game's");
    write_file("mac/helper.exe", "x");
    assert(ms_mono_leftovers_clean_game(at("mac")) == 0);
    assert(exists("mac/libfmod.dylib"));
    make_dir("native");
    write_file("native/libSDL2.dylib", "the game's");
    assert(ms_mono_leftovers_clean_game(at("native")) == 0);
    assert(exists("native/libSDL2.dylib"));

    assert(ms_mono_leftovers_clean_game(NULL) == 0);
    assert(ms_mono_leftovers_clean_game(at("missing")) == 0);
}

int main(void) {
    char command[PATH_MAX + 16];
    snprintf(root, sizeof(root), "%s/ms-mono-leftovers.XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    assert(mkdtemp(root));
    test_home();
    test_game();
    snprintf(command, sizeof(command), "rm -rf '%s'", root);
    (void)system(command);
    puts("mono leftovers test passed");
    return 0;
}
