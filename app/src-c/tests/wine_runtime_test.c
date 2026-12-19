/* The fex build's runtime/wine facade, written into a scratch home whose
 * runtime/MetalSharp-Wine.app links to a real MetalSharp Wine app (argv[2]); without one, only
 * the pipeline mapping and path checks run. Built with -DMS_BACKEND_VARIANT="fex". */
#include "metalsharp_backend/cache.h"
#include "metalsharp_backend/metalfx.h"
#include "metalsharp_backend/wine_runtime.h"
#include <dirent.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;

#define EXPECT(condition)                                                                                              \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: expected %s\n", __FILE__, __LINE__, #condition);                                   \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void write_text(const char* path, const char* text) {
    FILE* file = fopen(path, "wb");
    if (file) {
        fputs(text, file);
        fclose(file);
    }
}

/* A small signed app named as the x86_64 runtime's, of version, with a DLL sealed in it. */
static void make_wine_app(const char* folder, const char* version, const char* contents) {
    char command[PATH_MAX * 4];
    snprintf(command, sizeof(command),
             "set -e; a='%s/MetalSharp-Wine-x86_64.app'; rm -rf \"$a\"; mkdir -p \"$a/Contents/MacOS\" "
             "\"$a/Contents/share\"; cp /usr/bin/true \"$a/Contents/MacOS/wine\"; printf '%s' > "
             "\"$a/Contents/share/steam_api64.dll\"; printf '<plist version=\"1.0\"><dict><key>CFBundleExecutable</key>"
             "<string>wine</string><key>CFBundleIdentifier</key><string>test.wine</string>"
             "<key>CFBundlePackageType</key><string>APPL</string><key>CFBundleShortVersionString</key>"
             "<string>%s</string></dict></plist>' > \"$a/Contents/Info.plist\"; "
             "/usr/bin/codesign --force --sign - \"$a\" 2>/dev/null",
             folder, contents, version);
    EXPECT(system(command) == 0);
}

static bool wine_app_whole(const char* app) {
    char command[PATH_MAX * 2];
    snprintf(command, sizeof(command), "/usr/bin/codesign --verify --deep --strict '%s' 2>/dev/null", app);
    return system(command) == 0;
}

static unsigned install_progress_calls;

static void count_install_progress(void* context, const char* message) {
    EXPECT(context == &install_progress_calls && message && strstr(message, "downloading"));
    install_progress_calls++;
}

/* Setup installs MetalSharp Wine although the copy MetalSharp.app carries is damaged (#887: "a sealed resource is
 * missing or invalid"): the release's is downloaded in its place, and when it can't be, the error names the file. */
static void test_damaged_app_source(const char* scratch) {
    char home[PATH_MAX], carried[PATH_MAX], release[PATH_MAX], installed[PATH_MAX], path[PATH_MAX], url[PATH_MAX * 2],
        command[PATH_MAX * 4], error[512] = "";
    snprintf(home, sizeof(home), "%s/damaged/home", scratch);
    snprintf(carried, sizeof(carried), "%s/damaged/Resources", scratch);
    snprintf(release, sizeof(release), "%s/damaged/release", scratch);
    snprintf(installed, sizeof(installed), "%s/runtime/MetalSharp-Wine-x86_64.app", home);
    snprintf(command, sizeof(command), "mkdir -p '%s' '%s' '%s'", home, carried, release);
    EXPECT(system(command) == 0);
    make_wine_app(carried, ms_wine_release_version(), "dll");
    make_wine_app(release, ms_wine_release_version(), "dll");
    snprintf(command, sizeof(command),
             "cd '%s' && /usr/bin/ditto -c -k --keepParent MetalSharp-Wine-x86_64.app wine.zip", release);
    EXPECT(system(command) == 0);
    setenv("METALSHARP_HOME", home, 1);
    setenv("METALSHARP_APP_RESOURCES", carried, 1);
    unsetenv("METALSHARP_WINE_X86_64_APP_SOURCE");
    snprintf(url, sizeof(url), "file://%s/no-such.zip", release);
    setenv("METALSHARP_RUNTIME_URL_REGULAR", url, 1);
    ms_wine_set_install_progress(count_install_progress, &install_progress_calls);

    /* A whole one is installed as it is, read-only, with nothing downloaded. */
    EXPECT(ms_wine_x86_64_install_app(home, error, sizeof(error)));
    EXPECT(wine_app_whole(installed) && install_progress_calls == 0);
    snprintf(path, sizeof(path), "%s/Contents/share/steam_api64.dll", installed);
    EXPECT(access(path, R_OK) == 0 && access(path, W_OK) != 0);
    snprintf(command, sizeof(command), "chmod -R u+w '%s' && rm -rf '%s'", installed, installed);
    EXPECT(system(command) == 0);

    /* Its DLL removed, and nothing to download: refused, naming the file, and nothing half installed is left. */
    snprintf(path, sizeof(path), "%s/MetalSharp-Wine-x86_64.app/Contents/share/steam_api64.dll", carried);
    EXPECT(unlink(path) == 0);
    EXPECT(!ms_wine_x86_64_install_app(home, error, sizeof(error)));
    EXPECT(strstr(error, "file missing: Contents/share/steam_api64.dll") && strstr(error, "reinstall MetalSharp"));
    EXPECT(strstr(error, "could not download the Wine runtime"));
    EXPECT(install_progress_calls == 1);
    EXPECT(access(installed, F_OK) != 0);
    snprintf(path, sizeof(path), "%s.new", installed);
    EXPECT(access(path, F_OK) != 0);

    /* The log has the file too. */
    snprintf(command, sizeof(command), "grep -q '^file missing: .*steam_api64.dll' '%s/logs/setup-metalsharp-wine.log'",
             home);
    EXPECT(system(command) == 0);

    /* One the user names is not replaced by a download. */
    snprintf(path, sizeof(path), "%s/MetalSharp-Wine-x86_64.app", carried);
    setenv("METALSHARP_WINE_X86_64_APP_SOURCE", path, 1);
    snprintf(url, sizeof(url), "file://%s/wine.zip", release);
    setenv("METALSHARP_RUNTIME_URL_REGULAR", url, 1);
    EXPECT(!ms_wine_x86_64_install_app(home, error, sizeof(error)));
    EXPECT(strstr(error, "damaged") && strstr(error, "steam_api64.dll") && install_progress_calls == 1);
    unsetenv("METALSHARP_WINE_X86_64_APP_SOURCE");

    /* The release's is downloaded and installed, and the download is not kept. */
    error[0] = '\0';
    EXPECT(ms_wine_x86_64_install_app(home, error, sizeof(error)));
    EXPECT(error[0] == '\0' && install_progress_calls == 2 && wine_app_whole(installed));
    snprintf(path, sizeof(path), "%s/downloads/MetalSharp-Wine-x86_64.app", home);
    EXPECT(access(path, F_OK) != 0);

    /* A damaged one of another build doesn't replace an installed one of this release, nor is it downloaded each time
     * MetalSharp starts. */
    make_wine_app(carried, ms_wine_release_version(), "other");
    snprintf(path, sizeof(path), "%s/MetalSharp-Wine-x86_64.app/Contents/Info.plist", carried);
    snprintf(command, sizeof(command),
             "/usr/bin/plutil -insert Other -string x '%s' && /usr/bin/codesign --force --sign - "
             "'%s/MetalSharp-Wine-x86_64.app' 2>/dev/null",
             path, carried);
    EXPECT(system(command) == 0);
    snprintf(path, sizeof(path), "%s/MetalSharp-Wine-x86_64.app/Contents/share/steam_api64.dll", carried);
    EXPECT(unlink(path) == 0);
    EXPECT(ms_wine_x86_64_install_app(home, error, sizeof(error)));
    EXPECT(install_progress_calls == 2 && wine_app_whole(installed));

    ms_wine_set_install_progress(NULL, NULL);
    snprintf(command, sizeof(command), "chmod -R u+w '%s'", home);
    EXPECT(system(command) == 0);
    unsetenv("METALSHARP_RUNTIME_URL_REGULAR");
    unsetenv("METALSHARP_APP_RESOURCES");
    unsetenv("METALSHARP_HOME");
}

/* The D3DMetal lane is there when the installed MetalSharp Wine carries Apple's arm64 D3DMetal, and then only for games
 * the user puts on it: a default stays on VKD3D-Proton. */
static void test_d3dmetal_lane(const char* scratch) {
    static const char dir[] = "runtime/MetalSharp-Wine.app/Contents/share/metalsharp/runtime/d3dmetal-gptk4-beta4";
    char home[PATH_MAX], command[PATH_MAX * 4];
    snprintf(home, sizeof(home), "%s/d3dmetal-home", scratch);
    setenv("METALSHARP_HOME", home, 1);
    setenv("METALSHARP_HOST_MACOS", "27", 1);
    EXPECT(!ms_wine_fex_d3dmetal_available(home) && !strcmp(ms_wine_route_pipeline("d3dmetal"), "vkd3d"));
    snprintf(command, sizeof(command),
             "mkdir -p '%s/%s/external/D3DMetal.framework/Versions/A' '%s/%s/wine/aarch64-windows' && "
             "echo x > '%s/%s/external/D3DMetal.framework/Versions/A/D3DMetal'",
             home, dir, home, dir, home, dir);
    EXPECT(system(command) == 0);
    /* an x86_64 one (no aarch64-windows DLLs) is not one it can run */
    EXPECT(!ms_wine_fex_d3dmetal_available(home) && !strcmp(ms_wine_route_pipeline("m13"), "vkd3d"));
    snprintf(command, sizeof(command), "echo x > '%s/%s/wine/aarch64-windows/d3d12.dll'", home, dir);
    EXPECT(system(command) == 0);
    EXPECT(ms_wine_fex_d3dmetal_available(home));
    EXPECT(!strcmp(ms_wine_route_pipeline("d3dmetal"), "d3dmetal") &&
           !strcmp(ms_wine_route_pipeline("m13"), "d3dmetal"));
    EXPECT(!strcmp(ms_wine_fex_graphics_backend("d3dmetal"), "d3dmetal"));
    EXPECT(!strcmp(ms_wine_default_pipeline("d3dmetal"), "vkd3d") && !strcmp(ms_wine_default_pipeline("dxmt"), "dxmt"));
    EXPECT(!strcmp(ms_wine_route_pipeline("dxvk"), "vkd3d"));
    /* on LinuxHost, once the engine has what draws on D3DMetal */
    snprintf(command, sizeof(command),
             "app='%s/runtime/MetalSharp-Wine.app/Contents' && mkdir -p \"$app/MacOS\" \"$app/lib/linuxhost/bin\" "
             "\"$app/lib/linuxhost/graphics/lib\" '%s/config' && echo x > \"$app/MacOS/wine-linuxhost\" && "
             "echo x > \"$app/lib/linuxhost/bin/linuxhost\" && chmod +x \"$app/MacOS/wine-linuxhost\" "
             "\"$app/lib/linuxhost/bin/linuxhost\" && echo x > '%s/config/linuxhost'",
             home, home, home);
    EXPECT(system(command) == 0);
    EXPECT(ms_wine_linuxhost_on(home) && !ms_wine_fex_d3dmetal_available(home) &&
           !strcmp(ms_wine_route_pipeline("d3dmetal"), "vkd3d"));
    snprintf(command, sizeof(command),
             "echo x > '%s/runtime/MetalSharp-Wine.app/Contents/lib/linuxhost/graphics/lib/libd3dmetal-native.dylib'",
             home);
    EXPECT(system(command) == 0);
    EXPECT(ms_wine_fex_d3dmetal_available(home) && !strcmp(ms_wine_route_pipeline("d3dmetal"), "d3dmetal"));
    /* macOS 27's, as on the x86_64 runtime */
    setenv("METALSHARP_HOST_MACOS", "26", 1);
    EXPECT(!ms_wine_fex_d3dmetal_available(home) && !strcmp(ms_wine_route_pipeline("d3dmetal"), "vkd3d"));
    unsetenv("METALSHARP_HOST_MACOS");
    unsetenv("METALSHARP_HOME");
}

/* Game Settings offers Metal Reflex where the active runtime's MetalVulkan reads its variable. */
static void test_metal_reflex(const char* scratch) {
    const char* library = ms_wine_is_fex() ? "runtime/MetalSharp-Wine.app/Contents/lib" : "runtime/wine/lib/moltenvk-vkmt";
    char home[PATH_MAX], command[PATH_MAX * 4];
    snprintf(home, sizeof(home), "%s/metal-reflex-home", scratch);
    setenv("METALSHARP_HOME", home, 1);
    EXPECT(!ms_wine_metal_reflex_available(home));
    snprintf(command, sizeof(command), "mkdir -p '%s/%s' && echo MVK_CONFIG > '%s/%s/libMoltenVK.dylib'", home, library,
             home, library);
    EXPECT(system(command) == 0);
    EXPECT(!ms_wine_metal_reflex_available(home));
    snprintf(command, sizeof(command), "echo METALSHARP_REFLEX >> '%s/%s/libMoltenVK.dylib'", home, library);
    EXPECT(system(command) == 0);
    EXPECT(ms_wine_metal_reflex_available(home));
    /* or where its Mullion does */
    snprintf(home, sizeof(home), "%s/metal-reflex-mullion-home", scratch);
    setenv("METALSHARP_HOME", home, 1);
    snprintf(command, sizeof(command),
             "mkdir -p '%s/runtime/wine/lib/mullion/aarch64-windows' && echo WMTLatency > "
             "'%s/runtime/wine/lib/mullion/aarch64-windows/winemetal.dll'",
             home, home);
    EXPECT(system(command) == 0);
    EXPECT(!ms_wine_metal_reflex_available(home));
    snprintf(command, sizeof(command),
             "echo METALSHARP_REFLEX >> '%s/runtime/wine/lib/mullion/aarch64-windows/winemetal.dll'", home);
    EXPECT(system(command) == 0);
    EXPECT(ms_wine_metal_reflex_available(home));
    unsetenv("METALSHARP_HOME");
}

/* What Game Settings offers for a D3DMetal game's cache follows the cache library the active runtime's Wine carries, and
 * macOS. */
static void test_d3dmetal_cache(const char* scratch) {
    static const char dir[] = "runtime/MetalSharp-Wine.app/Contents/share/metalsharp/runtime/d3dmetal-gptk4-beta4";
    const char* library = ms_wine_is_fex() ? "runtime/MetalSharp-Wine.app/Contents/lib"
                                           : "runtime/wine/lib/wine/x86_64-unix";
    char home[PATH_MAX], command[PATH_MAX * 4];
    snprintf(home, sizeof(home), "%s/d3dmetal-cache-home", scratch);
    setenv("METALSHARP_HOME", home, 1);
    setenv("METALSHARP_HOST_MACOS", "27.2", 1);
    snprintf(command, sizeof(command),
             "d='%s/%s' && mkdir -p \"$d/external/D3DMetal.framework/Versions/A\" \"$d/wine/aarch64-windows\" '%s/%s' && "
             "echo x > \"$d/external/D3DMetal.framework/Versions/A/D3DMetal\" && "
             "echo x > \"$d/wine/aarch64-windows/d3d12.dll\"",
             home, dir, home, library);
    EXPECT(system(command) == 0);
    EXPECT(!ms_wine_d3dmetal_cache_available(home) && !ms_wine_d3dmetal_cache_native_available(home));
    /* 16.0's has the pipeline archives only */
    snprintf(command, sizeof(command), "echo METALSHARP_PIPELINE_CACHE > '%s/%s/libmetalsharp-cache.dylib'", home,
             library);
    EXPECT(system(command) == 0);
    EXPECT(ms_wine_d3dmetal_cache_available(home) && !ms_wine_d3dmetal_cache_native_available(home));
    snprintf(command, sizeof(command), "echo 'metalsharp: shader cache: ' >> '%s/%s/libmetalsharp-cache.dylib'", home,
             library);
    EXPECT(system(command) == 0);
    EXPECT(ms_wine_d3dmetal_cache_available(home) && ms_wine_d3dmetal_cache_native_available(home));
    setenv("METALSHARP_HOST_MACOS", "27.1", 1);
    EXPECT(ms_wine_d3dmetal_cache_available(home) && !ms_wine_d3dmetal_cache_native_available(home));
    setenv("METALSHARP_HOST_MACOS", "28.0", 1);
    EXPECT(ms_wine_d3dmetal_cache_available(home) && !ms_wine_d3dmetal_cache_native_available(home));
    setenv("METALSHARP_HOST_MACOS", "15.7", 1);
    EXPECT(!ms_wine_d3dmetal_cache_available(home) && !ms_wine_d3dmetal_cache_native_available(home));
    unsetenv("METALSHARP_HOST_MACOS");
    unsetenv("METALSHARP_HOME");
}

/* A game can run in Apple's CrossArchitecture when the installed MetalSharp Wine carries it and loads it: macOS 27's
 * FEX runtime, not LinuxHost. */
static void test_crossarchitecture(const char* scratch) {
    static const char dir[] = "runtime/MetalSharp-Wine.app/Contents/share/metalsharp/runtime/d3dmetal-gptk4-beta4";
    char home[PATH_MAX], command[PATH_MAX * 4];
    snprintf(home, sizeof(home), "%s/crossarchitecture-home", scratch);
    setenv("METALSHARP_HOME", home, 1);
    setenv("METALSHARP_HOST_MACOS", "27", 1);
    EXPECT(!ms_wine_crossarchitecture_available(home));
    snprintf(command, sizeof(command),
             "d='%s/%s' && mkdir -p \"$d/external/CrossArchitecture.framework/Versions/A\" \"$d/wine/aarch64-windows\" "
             "\"$d/wine/aarch64-unix\" && echo x > \"$d/external/CrossArchitecture.framework/Versions/A/CrossArchitecture\" "
             "&& echo x > \"$d/wine/aarch64-windows/libcrossarchitecture.dll\" && echo x > "
             "\"$d/wine/aarch64-unix/libcrossarchitecture.so\"",
             home, dir);
    EXPECT(system(command) == 0);
    /* 15.0 carries it and has an ntdll that never loads it */
    snprintf(command, sizeof(command),
             "d='%s/runtime/MetalSharp-Wine.app/Contents/lib/wine/aarch64-unix' && mkdir -p \"$d\" && "
             "echo METALSHARP_LINUXHOST_HANDOFF > \"$d/ntdll.so\"",
             home);
    EXPECT(system(command) == 0);
    EXPECT(!ms_wine_crossarchitecture_available(home));
    snprintf(command, sizeof(command),
             "echo libcrossarchitecture.dll >> '%s/runtime/MetalSharp-Wine.app/Contents/lib/wine/aarch64-unix/ntdll.so'",
             home);
    EXPECT(system(command) == 0);
    EXPECT(ms_wine_crossarchitecture_available(home));
    setenv("METALSHARP_HOST_MACOS", "26", 1);
    EXPECT(!ms_wine_crossarchitecture_available(home));
    setenv("METALSHARP_HOST_MACOS", "27", 1);
    snprintf(command, sizeof(command),
             "app='%s/runtime/MetalSharp-Wine.app/Contents' && mkdir -p \"$app/MacOS\" \"$app/lib/linuxhost/bin\" "
             "'%s/config' && echo x > \"$app/MacOS/wine-linuxhost\" && echo x > \"$app/lib/linuxhost/bin/linuxhost\" && "
             "chmod +x \"$app/MacOS/wine-linuxhost\" \"$app/lib/linuxhost/bin/linuxhost\" && echo x > '%s/config/linuxhost'",
             home, home, home);
    EXPECT(system(command) == 0);
    EXPECT(ms_wine_linuxhost_on(home) && !ms_wine_crossarchitecture_available(home));
    EXPECT(!ms_wine_d3dmetal_cache_available(home));
    unsetenv("METALSHARP_HOST_MACOS");
    unsetenv("METALSHARP_HOME");
}

int main(int argc, char** argv) {
    char path[PATH_MAX], other[PATH_MAX], command[PATH_MAX * 3], output[256] = "";
    const char* home = argc > 1 ? argv[1] : NULL;
    const char* app = argc > 2 ? argv[2] : NULL;
    FILE* pipe;

    EXPECT(ms_wine_is_fex() && !strcmp(ms_wine_variant(), "fex"));
    EXPECT(!strcmp(ms_wine_route_pipeline("d3dmetal"), "vkd3d"));
    EXPECT(!strcmp(ms_wine_route_pipeline("vkd3d"), "vkd3d"));
    EXPECT(!strcmp(ms_wine_fex_graphics_backend("vkd3d"), "vkd3d"));
    EXPECT(!strcmp(ms_wine_route_pipeline("m13"), "vkd3d"));
    /* one VKD3D / DXVK lane: DXVK and the D3D9 route run on it, 32-bit programs too (D3D7 to D3D9, d7vk's ddraw.dll) */
    EXPECT(!strcmp(ms_wine_route_pipeline("d3d9"), "vkd3d"));
    EXPECT(!strcmp(ms_wine_route_pipeline("m9"), "vkd3d"));
    EXPECT(!strcmp(ms_wine_route_pipeline("dxvk"), "vkd3d"));
    EXPECT(!strcmp(ms_wine_route_pipeline("dxvk_32"), "vkd3d"));
    EXPECT(!strcmp(ms_wine_fex_graphics_backend(ms_wine_route_pipeline("dxvk_32")), "vkd3d"));
    EXPECT(!strcmp(ms_wine_route_pipeline("fna_arm64"), "dxmt"));
    EXPECT(!strcmp(ms_wine_route_pipeline("fna_x86"), "dxmt"));
    EXPECT(!strcmp(ms_wine_route_pipeline("m32"), "wine_bare"));
    EXPECT(!strcmp(ms_wine_fex_graphics_backend("wine_bare"), "wine"));
    EXPECT(!strcmp(ms_wine_fex_graphics_backend("dxvk"), "dxvk"));
    EXPECT(!strcmp(ms_wine_fex_graphics_backend("dxmt_32"), "dxmt"));
    EXPECT(ms_wine_server_path("/h", path, sizeof(path)) &&
           !strcmp(path, "/h/runtime/MetalSharp-Wine.app/Contents/MacOS/wineserver"));
    if (!home) {
        fprintf(stderr, "usage: %s <scratch home> [MetalSharp-Wine.app]\n", argv[0]);
        return 2;
    }
    test_d3dmetal_lane(home);
    test_crossarchitecture(home);
    test_d3dmetal_cache(home);
    test_metal_reflex(home);

    /* A data folder on another drive: ~/.metalsharp is a link to the folder, and the kernel reports its processes'
     * paths through the folder itself. Here <scratch>/drive/MetalSharp is the folder and <scratch>/data the link. */
    {
        char drive[PATH_MAX], link[PATH_MAX], resolved[PATH_MAX], inside[PATH_MAX], kept[PATH_MAX];
        char* path_kept;
        snprintf(drive, sizeof(drive), "%s/drive", home);
        mkdir(drive, 0755);
        snprintf(drive, sizeof(drive), "%s/drive/MetalSharp", home);
        mkdir(drive, 0755);
        snprintf(inside, sizeof(inside), "%s/runtime", drive);
        mkdir(inside, 0755);
        snprintf(link, sizeof(link), "%s/data", home);
        EXPECT(symlink(drive, link) == 0);
        EXPECT(realpath(drive, resolved) != NULL);
        snprintf(inside, sizeof(inside), "%s/runtime/wine/bin/wine", resolved);
        snprintf(kept, sizeof(kept), "%s/runtime", link);
        /* a resolved executable is within the root through the link, the link's own text, and the folder */
        EXPECT(ms_resolved_path_within(inside, kept));
        EXPECT(ms_resolved_path_within(inside, link));
        EXPECT(ms_resolved_path_within(resolved, link));
        EXPECT(ms_resolved_path_within(inside, drive));
        /* not a sibling sharing its name's start, nor a path elsewhere */
        snprintf(path, sizeof(path), "%s-other/runtime/wine/bin/wine", resolved);
        EXPECT(!ms_resolved_path_within(path, link));
        EXPECT(!ms_resolved_path_within("/usr/bin/true", link));
        /* a root that does not exist compares as written */
        EXPECT(ms_resolved_path_within("/no/such/root/bin", "/no/such/root"));
        EXPECT(ms_resolved_path_within("/no/such/root/bin", "/no/such/root/"));
        EXPECT(!ms_resolved_path_within("/no/such/rootless", "/no/such/root"));
        /* kept paths go through the link; others stay as they are */
        path_kept = ms_data_path_for_keeping(link, inside);
        snprintf(path, sizeof(path), "%s/runtime/wine/bin/wine", link);
        EXPECT(path_kept && !strcmp(path_kept, path));
        free(path_kept);
        path_kept = ms_data_path_for_keeping(link, resolved);
        EXPECT(path_kept && !strcmp(path_kept, link));
        free(path_kept);
        path_kept = ms_data_path_for_keeping(link, "/Volumes/Games/Library/game.exe");
        EXPECT(path_kept && !strcmp(path_kept, "/Volumes/Games/Library/game.exe"));
        free(path_kept);
        snprintf(path, sizeof(path), "%s-other/game.exe", resolved);
        path_kept = ms_data_path_for_keeping(link, path);
        EXPECT(path_kept && !strcmp(path_kept, path));
        free(path_kept);
        /* a data folder given through another link (the scratch folder's /var for /private/var) keeps paths as
         * written; one given resolved keeps them as they are */
        path_kept = ms_data_path_for_keeping(drive, inside);
        snprintf(path, sizeof(path), "%s/runtime/wine/bin/wine", drive);
        EXPECT(path_kept && !strcmp(path_kept, path));
        free(path_kept);
        path_kept = ms_data_path_for_keeping(resolved, inside);
        EXPECT(path_kept && !strcmp(path_kept, inside));
        free(path_kept);
    }

    /* MetalFX on the fex build: the same lines in mullion.conf and in VKD3D-Proton's lane's vkd3d.conf and
     * dxvk.conf, which its games are pointed at */
    {
        static const char on[] = "{\"enabled\":true,\"factor\":1.75}";
        static const char* const names[] = {"mullion.conf", "vkd3d.conf", "dxvk.conf"};
        char text[512];
        char* json = ms_metalfx_set_json(home, (const unsigned char*)on, strlen(on));
        EXPECT(json && strstr(json, "\"ok\":true"));
        free(json);
        EXPECT(ms_wine_vkd3d_lane_conf_path(home, 0, path, sizeof(path)) && strstr(path, "/runtime/wine/etc/vkd3d.conf"));
        EXPECT(ms_wine_vkd3d_lane_conf_path(home, 1, path, sizeof(path)) && strstr(path, "/runtime/wine/etc/dxvk.conf"));
        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
            FILE* file;
            size_t length = 0;
            snprintf(path, sizeof(path), "%s/runtime/wine/etc/%s", home, names[i]);
            if ((file = fopen(path, "rb"))) {
                length = fread(text, 1, sizeof(text) - 1, file);
                fclose(file);
            }
            text[length] = 0;
            EXPECT(strstr(text, "d3d11.metalSpatialUpscaleFactor = 1.75\nd3d11.metalSpatialUpscale = True\n"));
        }
        /* a lane file that lost its lines gets them back */
        snprintf(path, sizeof(path), "%s/runtime/wine/etc/dxvk.conf", home);
        write_text(path, "[game.exe]\ndxgi.maxFrameRate = 60\n");
        EXPECT(ms_metalfx_sync_conf(home));
        {
            FILE* file = fopen(path, "rb");
            size_t length = file ? fread(text, 1, sizeof(text) - 1, file) : 0;
            if (file)
                fclose(file);
            text[length] = 0;
            EXPECT(!strncmp(text, "d3d11.metalSpatialUpscaleFactor = 1.75\nd3d11.metalSpatialUpscale = True\n[game.exe]\n",
                            strlen("d3d11.metalSpatialUpscaleFactor = 1.75\nd3d11.metalSpatialUpscale = True\n[game.exe]\n")));
            EXPECT(strstr(text, "dxgi.maxFrameRate = 60"));
        }
    }

    /* Settings' cache rows on the fex build: each lane's size from its fex-<lane> folders, and a
     * lane's Clear empties only that lane. (Mullion's lane also measures the user's cache folder, so
     * it is not cleared here.) */
    {
        static const char clear_vkd3d[] = "{\"type\":\"lane\",\"lane\":\"vkd3d\"}";
        static const char clear_unknown[] = "{\"type\":\"lane\",\"lane\":\"x\"}";
        static const char clear_dxmt[] = "{\"type\":\"lane\",\"lane\":\"dxmt\"}";
        char* json;
        snprintf(command, sizeof(command), "mkdir -p '%s/shader-cache/fex-dxvk/77' '%s/pipeline-cache/fex-vkd3d/123'",
                 home, home);
        EXPECT(system(command) == 0);
        snprintf(path, sizeof(path), "%s/pipeline-cache/fex-vkd3d/123/vkd3d-proton.cache", home);
        write_text(path, "vkd3d pipelines\n");
        snprintf(path, sizeof(path), "%s/shader-cache/fex-dxvk/77/game.dxvk-cache", home);
        write_text(path, "dxvk state\n");
        json = ms_cache_size_json(home);
        EXPECT(json && strstr(json, "\"lanes\":{\"dxmt\":") && strstr(json, "\"vkd3d\":{\"bytes\":16,"));
        EXPECT(json && strstr(json, "\"dxvk\":{\"bytes\":11,\"files\":1,\"apps\":1,"));
        free(json);
        json = ms_cache_clear_json(home, (const unsigned char*)clear_vkd3d, strlen(clear_vkd3d));
        EXPECT(json && strstr(json, "\"bytes_freed\":16"));
        free(json);
        snprintf(path, sizeof(path), "%s/pipeline-cache/fex-vkd3d/123", home);
        EXPECT(access(path, F_OK) != 0);
        snprintf(path, sizeof(path), "%s/shader-cache/fex-dxvk/77/game.dxvk-cache", home);
        EXPECT(access(path, F_OK) == 0);
        json = ms_cache_clear_json(home, (const unsigned char*)clear_unknown, strlen(clear_unknown));
        EXPECT(json && strstr(json, "\"ok\":false"));
        free(json);
        /* Mullion's lanes are one folder for both runtimes (mullion, mullion_32), the other lanes the fex build's own.
         * Mullion's Clear empties those per-game folders and, without "shared", leaves Metal's cache that every
         * Mullion game shares (reported apart) alone. */
        {
            char folder[64];
            EXPECT(!strcmp(ms_cache_lane_folder("dxmt", folder, sizeof(folder)), "mullion"));
            EXPECT(!strcmp(ms_cache_lane_folder("dxmt_32", folder, sizeof(folder)), "mullion_32"));
            EXPECT(!strcmp(ms_cache_lane_folder("vkd3d", folder, sizeof(folder)), "fex-vkd3d"));
        }
        snprintf(command, sizeof(command), "mkdir -p '%s/shader-cache/mullion/9' '%s/shader-cache/mullion_32/8'", home,
                 home);
        EXPECT(system(command) == 0);
        snprintf(path, sizeof(path), "%s/shader-cache/mullion/9/shaders_320.db", home);
        write_text(path, "mullion shaders\n");
        json = ms_cache_size_json(home);
        EXPECT(json && strstr(json, "\"shared_bytes\":") && strstr(json, "\"apps\":2,"));
        free(json);
        json = ms_cache_clear_json(home, (const unsigned char*)clear_dxmt, strlen(clear_dxmt));
        EXPECT(json && strstr(json, "\"bytes_freed\":16"));
        free(json);
        EXPECT(access(path, F_OK) != 0);
        snprintf(path, sizeof(path), "%s/shader-cache/mullion", home);
        EXPECT(access(path, F_OK) == 0);
        /* a game's Mullion caches either runtime made in its own folder become the shared ones: the larger, and the
         * other runtime's copy goes; a shared folder with caches is kept, and a folder of DXMT's own caches is not
         * Mullion's */
        snprintf(command, sizeof(command), "mkdir -p '%s/shader-cache/fex-dxmt/5' '%s/shader-cache/dxmt/5' '%s/shader-cache/dxmt/6'",
                 home, home, home);
        EXPECT(system(command) == 0);
        snprintf(path, sizeof(path), "%s/shader-cache/fex-dxmt/5/pipelines_400_v130_0.metallib", home);
        write_text(path, "the fex build's archive, the larger\n");
        snprintf(path, sizeof(path), "%s/shader-cache/dxmt/5/shaders_400.v130.db", home);
        write_text(path, "x86_64\n");
        snprintf(path, sizeof(path), "%s/shader-cache/dxmt/6/dxmt-shaders.cache", home);
        write_text(path, "DXMT's own\n");
        ms_cache_adopt_mullion_cache(home, "dxmt", 5);
        snprintf(path, sizeof(path), "%s/shader-cache/mullion/5/pipelines_400_v130_0.metallib", home);
        EXPECT(access(path, F_OK) == 0);
        snprintf(path, sizeof(path), "%s/shader-cache/fex-dxmt/5", home);
        EXPECT(access(path, F_OK) != 0);
        snprintf(path, sizeof(path), "%s/shader-cache/dxmt/5", home);
        EXPECT(access(path, F_OK) != 0);
        snprintf(command, sizeof(command), "mkdir -p '%s/shader-cache/fex-dxmt/5'", home);
        EXPECT(system(command) == 0);
        snprintf(path, sizeof(path), "%s/shader-cache/fex-dxmt/5/shaders_400.v130.db", home);
        write_text(path, "made again by an older backend\n");
        ms_cache_adopt_mullion_cache(home, "dxmt", 5);
        EXPECT(access(path, F_OK) == 0);
        ms_cache_adopt_mullion_cache(home, "dxmt", 6);
        snprintf(path, sizeof(path), "%s/shader-cache/dxmt/6/dxmt-shaders.cache", home);
        EXPECT(access(path, F_OK) == 0);
        snprintf(path, sizeof(path), "%s/shader-cache/mullion/6", home);
        EXPECT(access(path, F_OK) != 0);
    }

    /* a game on another drive keeps its caches there, in its own folder, and MetalSharp's folder links to them: what
     * it made here before moves, Settings measures and clears them through the link, a launch that names the program's
     * folder changes nothing, and they follow the game to another drive and back */
    {
        static const char clear_dxmt[] = "{\"type\":\"lane\",\"lane\":\"dxmt\"}";
        char drives[PATH_MAX], game[PATH_MAX], program[PATH_MAX], other[PATH_MAX], local[PATH_MAX], own[PATH_MAX];
        char got[PATH_MAX], file[PATH_MAX];
        struct stat info;
        char* json;
        snprintf(drives, sizeof(drives), "%s/drives", home);
        snprintf(game, sizeof(game), "%s/One/Game", drives);
        snprintf(program, sizeof(program), "%s/bin", game);
        snprintf(other, sizeof(other), "%s/Two/Game", drives);
        snprintf(local, sizeof(local), "%s/Game", home);
        snprintf(own, sizeof(own), "%s/shader-cache/mullion/42", home);
        snprintf(command, sizeof(command), "mkdir -p '%s' '%s' '%s' '%s'", program, other, local, own);
        EXPECT(system(command) == 0);
        setenv("METALSHARP_VOLUMES_ROOT", drives, 1);
        snprintf(file, sizeof(file), "%s/shaders_400.v157.db", own);
        write_text(file, "twenty bytes of it.\n");
        /* on MetalSharp's drive they stay */
        EXPECT(ms_cache_game_folder(home, "shader-cache", "dxmt", 42, local, got, sizeof(got)) && !strcmp(got, own));
        EXPECT(lstat(own, &info) == 0 && S_ISDIR(info.st_mode) && access(file, F_OK) == 0);
        /* while a program has them open they stay too */
        {
            FILE* open_file = fopen(file, "rb");
            EXPECT(open_file != NULL);
            EXPECT(ms_cache_game_folder(home, "shader-cache", "dxmt", 42, game, got, sizeof(got)) && !strcmp(got, own));
            EXPECT(access(file, F_OK) == 0);
            if (open_file)
                fclose(open_file);
        }
        EXPECT(ms_cache_game_folder(home, "shader-cache", "dxmt", 42, game, got, sizeof(got)));
        snprintf(path, sizeof(path), "%s/.metalsharp/shader-cache/mullion/42", game);
        EXPECT(!strcmp(got, path));
        EXPECT(lstat(own, &info) == 0 && S_ISLNK(info.st_mode));
        snprintf(path, sizeof(path), "%s/.metalsharp/shader-cache/mullion/42/shaders_400.v157.db", game);
        EXPECT(access(path, F_OK) == 0 && access(file, F_OK) == 0);
        json = ms_cache_size_json(home);
        EXPECT(json && strstr(json, "\"lanes\":{\"dxmt\":") && strstr(json, "\"shader_cache\":{\"bytes\":"));
        free(json);
        snprintf(path, sizeof(path), "%s/.metalsharp/shader-cache/mullion/42", game);
        EXPECT(ms_cache_game_folder(home, "shader-cache", "dxmt", 42, program, got, sizeof(got)) && !strcmp(got, path));
        EXPECT(ms_cache_game_folder(home, "shader-cache", "dxmt", 42, NULL, got, sizeof(got)) && !strcmp(got, path));
        /* to another drive, and back to MetalSharp's */
        EXPECT(ms_cache_game_folder(home, "shader-cache", "dxmt", 42, other, got, sizeof(got)));
        EXPECT(access(path, F_OK) != 0 && access(file, F_OK) == 0 && strstr(got, "/Two/Game/"));
        EXPECT(ms_cache_game_folder(home, "shader-cache", "dxmt", 42, local, got, sizeof(got)) && !strcmp(got, own));
        EXPECT(lstat(own, &info) == 0 && S_ISDIR(info.st_mode) && access(file, F_OK) == 0);
        /* D3DMetal's stay on MetalSharp's drive */
        EXPECT(ms_cache_game_folder(home, "shader-cache", "d3dmetal", 42, game, got, sizeof(got)) &&
               !strncmp(got, home, strlen(home)) && !strstr(got, "/One/"));
        /* Clear empties the drive's folder, and leaves a link to a drive that is away */
        EXPECT(ms_cache_game_folder(home, "shader-cache", "dxmt", 42, game, got, sizeof(got)));
        snprintf(file, sizeof(file), "%s/shaders_400.v157.db", got);
        EXPECT(access(file, F_OK) == 0);
        json = ms_cache_clear_json(home, (const unsigned char*)clear_dxmt, strlen(clear_dxmt));
        EXPECT(json && strstr(json, "\"bytes_freed\":"));
        free(json);
        EXPECT(access(file, F_OK) != 0 && lstat(own, &info) != 0 && access(program, F_OK) == 0);
        EXPECT(ms_cache_game_folder(home, "shader-cache", "dxmt", 42, game, got, sizeof(got)));
        snprintf(command, sizeof(command), "mv '%s/One' '%s/Away'", drives, drives);
        EXPECT(system(command) == 0);
        free(ms_cache_clear_json(home, (const unsigned char*)clear_dxmt, strlen(clear_dxmt)));
        EXPECT(lstat(own, &info) == 0 && S_ISLNK(info.st_mode));
        /* a link that is not MetalSharp's is never followed to remove anything */
        snprintf(path, sizeof(path), "%s/kept/43", home);
        snprintf(command, sizeof(command), "mkdir -p '%s' && touch '%s/file' && ln -s '%s' '%s/shader-cache/mullion/43'", path,
                 path, path, home);
        EXPECT(system(command) == 0);
        free(ms_cache_clear_json(home, (const unsigned char*)clear_dxmt, strlen(clear_dxmt)));
        snprintf(path, sizeof(path), "%s/kept/43/file", home);
        EXPECT(access(path, F_OK) == 0);
        unsetenv("METALSHARP_VOLUMES_ROOT");
    }

    /* Game Settings > Storage: one game's caches on each route, of both runtimes and by its programs' names, and their
     * removal, which leaves every other game's and every other file of its own. */
    {
        char caches[PATH_MAX], game[PATH_MAX], body[PATH_MAX * 3], big[PATH_MAX * 8];
        char* json;
        struct stat info;
        snprintf(caches, sizeof(caches), "%s/user-caches", home);
        snprintf(game, sizeof(game), "%s/games/Some Game", home);
        setenv("METALSHARP_USER_CACHES_ROOT", caches, 1);
        snprintf(
            big, sizeof(big),
            "set -e; h='%s'; c='%s'; g='%s'; "
            "mkdir -p \"$h/shader-cache/fex-d3dmetal/501\" \"$h/shader-cache/d3dmetal/501\" "
            "\"$h/shader-cache/mullion/501\" \"$h/pipeline-cache/mullion_32/501\" \"$h/shader-cache/mullion/502\" "
            "\"$h/pipeline-cache/fex-vkd3d/501\" \"$h/shader-cache/fex-wine_bare/501\" "
            "\"$c/darwin/metalsharp-wine/pipelines/Some_Game_Win64_exe/k/classic\" "
            "\"$c/darwin/metalsharp-wine/pipelines/Other_exe\" "
            "\"$c/darwin/d3dm/some game-win64.exe\" \"$c/darwin/d3dm/Other.exe\" \"$c/darwin/d3dm/steam.exe\" "
            "\"$c/darwin/mullion/Some Game-Win64.exe/com.apple.metal\" \"$c/darwin/mullion/Other.exe\" "
            "\"$c/library/MoltenVK/Some_Game-Win64.exe.msc\" \"$c/library/WineMetalGL/pipelines\" "
            "\"$g/Binaries/Win64\"; "
            "printf 1 > \"$h/shader-cache/fex-d3dmetal/501/a\"; printf 22 > \"$h/shader-cache/d3dmetal/501/a\"; "
            "printf 333 > \"$c/darwin/d3dm/some game-win64.exe/shaders.cache\"; "
            "printf 55555 > \"$c/darwin/metalsharp-wine/pipelines/Some_Game_Win64_exe/k/classic/a.bin\"; "
            "printf 4 > \"$c/darwin/metalsharp-wine/pipelines/Other_exe/a.bin\"; "
            "printf 4 > \"$c/darwin/d3dm/Other.exe/shaders.cache\"; printf 4 > "
            "\"$c/darwin/d3dm/steam.exe/shaders.cache\"; "
            "printf 1 > \"$h/shader-cache/mullion/501/shaders_400.v157.db\"; printf 1 > "
            "\"$h/pipeline-cache/mullion_32/501/b\"; "
            "printf 5 > \"$h/shader-cache/mullion/502/shaders_400.v157.db\"; "
            "printf 22 > \"$c/darwin/mullion/Some Game-Win64.exe/com.apple.metal/x\"; "
            "printf 4 > \"$c/darwin/mullion/Other.exe/x\"; "
            "printf 1 > \"$h/pipeline-cache/fex-vkd3d/501/vkd3d-proton.cache\"; "
            "printf 1 > \"$c/library/MoltenVK/Some_Game-Win64.exe.msc/s\"; "
            "printf 1 > \"$c/library/MoltenVK/Some_Game-Win64.exe-ab12.mvkpc\"; "
            "printf 4 > \"$c/library/MoltenVK/Other.exe-ab12.mvkpc\"; "
            "printf 1 > \"$h/shader-cache/fex-wine_bare/501/a\"; "
            "printf 1 > \"$c/library/WineMetalGL/pipelines/Some_Game-Win64.exe-9-M6.metallib\"; "
            "printf 4 > \"$c/library/WineMetalGL/pipelines/Some_Game-Win64.exe2-9-M6.metallib\"; "
            "printf x > \"$g/Launcher.exe\"; printf x > \"$g/steam.exe\"; "
            "printf x > \"$g/Binaries/Win64/Some Game-Win64.exe\"; printf x > \"$g/Binaries/Win64/save.dat\"; "
            "printf 1 > \"$g/Binaries/Win64/Some Game-Win64.dxvk-cache\"; "
            "printf 1 > \"$g/Binaries/Win64/vkd3d-proton.cache\"; printf 4 > \"$g/Binaries/Win64/Kept.dxvk-cache\"",
            home, caches, game);
        EXPECT(system(big) == 0);
#define GAME_BODY(extra)    (snprintf(body, sizeof(body), "{\"appid\":501,\"gameDir\":\"%s\"" extra "}", game), body)
#define GAME_CALL(function) function(home, (const unsigned char*)body, strlen(body))
        GAME_BODY("");
        json = GAME_CALL(ms_cache_game_size_json);
        EXPECT(json && strstr(json, "\"d3dmetal\":{\"bytes\":11,\"files\":4}"));
        EXPECT(json && strstr(json, "\"dxmt\":{\"bytes\":4,\"files\":3}"));
        EXPECT(json && strstr(json, "\"vkd3d\":{\"bytes\":5,\"files\":5}"));
        EXPECT(json && strstr(json, "\"wine_bare\":{\"bytes\":2,\"files\":2}"));
        free(json);
        /* a file the game has open: nothing goes */
        snprintf(path, sizeof(path), "%s/shader-cache/mullion/501/shaders_400.v157.db", home);
        {
            FILE* open_file = fopen(path, "rb");
            EXPECT(open_file != NULL);
            GAME_BODY(",\"lane\":\"dxmt\"");
            json = GAME_CALL(ms_cache_game_clear_json);
            EXPECT(json && strstr(json, "\"ok\":false") && strstr(json, "\"in_use\":true"));
            free(json);
            EXPECT(access(path, F_OK) == 0);
            if (open_file)
                fclose(open_file);
        }
        json = GAME_CALL(ms_cache_game_clear_json);
        EXPECT(json && strstr(json, "\"ok\":true") && strstr(json, "\"bytes_freed\":4"));
        free(json);
        EXPECT(access(path, F_OK) != 0);
        snprintf(path, sizeof(path), "%s/shader-cache/mullion/502/shaders_400.v157.db", home);
        EXPECT(access(path, F_OK) == 0);
        snprintf(path, sizeof(path), "%s/darwin/mullion/Other.exe/x", caches);
        EXPECT(access(path, F_OK) == 0);
        /* the other routes' are still there, then go one by one */
        json = GAME_CALL(ms_cache_game_size_json);
        EXPECT(json && strstr(json, "\"d3dmetal\":{\"bytes\":11,") && strstr(json, "\"dxmt\":{\"bytes\":0,"));
        free(json);
        GAME_BODY(",\"lane\":\"vkd3d\"");
        json = GAME_CALL(ms_cache_game_clear_json);
        EXPECT(json && strstr(json, "\"bytes_freed\":5"));
        free(json);
        GAME_BODY(",\"lane\":\"d3dmetal\"");
        json = GAME_CALL(ms_cache_game_clear_json);
        EXPECT(json && strstr(json, "\"bytes_freed\":11"));
        free(json);
        GAME_BODY(",\"lane\":\"wine_bare\"");
        json = GAME_CALL(ms_cache_game_clear_json);
        EXPECT(json && strstr(json, "\"bytes_freed\":2"));
        free(json);
        {
            static const char* const kept[] = {
                "user-caches/darwin/d3dm/Other.exe/shaders.cache",
                "user-caches/darwin/d3dm/steam.exe/shaders.cache",
                "user-caches/darwin/metalsharp-wine/pipelines/Other_exe/a.bin",
                "user-caches/library/MoltenVK/Other.exe-ab12.mvkpc",
                "user-caches/library/WineMetalGL/pipelines/Some_Game-Win64.exe2-9-M6.metallib",
                "games/Some Game/Binaries/Win64/Some Game-Win64.exe",
                "games/Some Game/Binaries/Win64/save.dat",
                "games/Some Game/Binaries/Win64/Kept.dxvk-cache",
            };
            for (size_t i = 0; i < sizeof(kept) / sizeof(kept[0]); i++) {
                snprintf(path, sizeof(path), "%s/%s", home, kept[i]);
                EXPECT(access(path, F_OK) == 0);
            }
        }
        /* a link in the game's place that is not MetalSharp's is left alone, with what it leads to */
        snprintf(command, sizeof(command),
                 "mkdir -p '%s/elsewhere/501' && touch '%s/elsewhere/501/f' && ln -s '%s/elsewhere/501' "
                 "'%s/shader-cache/mullion/501'",
                 home, home, home, home);
        EXPECT(system(command) == 0);
        GAME_BODY(",\"lane\":\"dxmt\"");
        free(GAME_CALL(ms_cache_game_clear_json));
        snprintf(path, sizeof(path), "%s/shader-cache/mullion/501", home);
        EXPECT(lstat(path, &info) == 0 && S_ISLNK(info.st_mode));
        snprintf(path, sizeof(path), "%s/elsewhere/501/f", home);
        EXPECT(access(path, F_OK) == 0);
        /* MetalSharp's own home is no game's folder: only the program named counts */
        snprintf(body, sizeof(body), "{\"gameDir\":\"%s\",\"executable\":\"%s/Other.exe\"}", home, home);
        json = GAME_CALL(ms_cache_game_size_json);
        EXPECT(json && strstr(json, "\"d3dmetal\":{\"bytes\":2,") && strstr(json, "\"dxmt\":{\"bytes\":1,"));
        free(json);
        /* a Game Jolt game's caches are under the id its executable's path gives */
        EXPECT(ms_cache_gamejolt_id("/Games/a.exe", true) ==
               (ms_cache_gamejolt_id("/Games/a.exe", false) | 0x80000000u));
        snprintf(command, sizeof(command),
                 "mkdir -p '%s/shader-cache/mullion/%u' && printf 123 > '%s/shader-cache/mullion/%u/a'", home,
                 ms_cache_gamejolt_id("/Games/a.exe", true), home, ms_cache_gamejolt_id("/Games/a.exe", true));
        EXPECT(system(command) == 0);
        snprintf(body, sizeof(body), "{\"gamejolt\":true,\"executable\":\"/Games/a.exe\"}");
        json = GAME_CALL(ms_cache_game_size_json);
        EXPECT(json && strstr(json, "\"dxmt\":{\"bytes\":3,"));
        free(json);
        snprintf(body, sizeof(body), "{\"appid\":501,\"lane\":\"x\"}");
        json = GAME_CALL(ms_cache_game_clear_json);
        EXPECT(json && strstr(json, "\"ok\":false"));
        free(json);
        snprintf(body, sizeof(body), "{\"lane\":\"dxmt\"}");
        json = GAME_CALL(ms_cache_game_clear_json);
        EXPECT(json && strstr(json, "unknown game"));
        free(json);
#undef GAME_BODY
#undef GAME_CALL
        unsetenv("METALSHARP_USER_CACHES_ROOT");
    }

    /* The startup refresh and a migration's install never replace MetalSharp Wine at once: the
     * install lock is exclusive, and a pending or running migration keeps the refresh away. */
    {
        int held = ms_wine_fex_lock(home, false);
        EXPECT(held >= 0);
        EXPECT(ms_wine_fex_lock(home, false) == -1);
        ms_wine_fex_unlock(held);
        held = ms_wine_fex_lock(home, false);
        EXPECT(held >= 0);
        ms_wine_fex_unlock(held);
        EXPECT(!ms_wine_fex_refresh_blocked(home));
        snprintf(path, sizeof(path), "%s/.post-update-migration", home);
        write_text(path, "{\"needed\":true}\n");
        EXPECT(ms_wine_fex_refresh_blocked(home));
        unlink(path);
        snprintf(path, sizeof(path), "%s/migration.lock", home);
        snprintf(other, sizeof(other), "%ld\n", (long)getpid());
        write_text(path, other);
        EXPECT(ms_wine_fex_refresh_blocked(home));
        write_text(path, "999999\n");
        EXPECT(!ms_wine_fex_refresh_blocked(home));
        unlink(path);
    }

    /* Caches earlier FEX builds left next to a game go, once: exactly vkd3d-proton.cache(.write)
     * and <exe>.dxvk-cache; everything else in the folder stays. */
    {
        static const char* const removed[] = {"vkd3d-proton.cache", "vkd3d-proton.cache.write",
                                              "Game.dxvk-cache"};
        static const char* const kept[] = {"Other.dxvk-cache", "vkd3d-proton.cache.bak", "save.dat",
                                           "Game.exe"};
        snprintf(command, sizeof(command), "mkdir -p '%s/old-caches/sub/vkd3d-proton.cache'", home);
        EXPECT(system(command) == 0);
        for (size_t i = 0; i < sizeof(removed) / sizeof(removed[0]); i++) {
            snprintf(path, sizeof(path), "%s/old-caches/%s", home, removed[i]);
            write_text(path, "cache\n");
        }
        for (size_t i = 0; i < sizeof(kept) / sizeof(kept[0]); i++) {
            snprintf(path, sizeof(path), "%s/old-caches/%s", home, kept[i]);
            write_text(path, "keep\n");
        }
        snprintf(path, sizeof(path), "%s/old-caches", home);
        snprintf(other, sizeof(other), "%s/old-caches/Game.exe", home);
        EXPECT(ms_wine_fex_remove_old_game_caches(path, other) == 3);
        for (size_t i = 0; i < sizeof(removed) / sizeof(removed[0]); i++) {
            snprintf(other, sizeof(other), "%s/old-caches/%s", home, removed[i]);
            EXPECT(access(other, F_OK) != 0);
        }
        for (size_t i = 0; i < sizeof(kept) / sizeof(kept[0]); i++) {
            snprintf(other, sizeof(other), "%s/old-caches/%s", home, kept[i]);
            EXPECT(access(other, F_OK) == 0);
        }
        snprintf(other, sizeof(other), "%s/old-caches/sub/vkd3d-proton.cache", home);
        EXPECT(access(other, F_OK) == 0);
        /* Once: a cache written after the cleanup is the game's own. */
        snprintf(other, sizeof(other), "%s/old-caches/vkd3d-proton.cache", home);
        write_text(other, "new cache\n");
        EXPECT(ms_wine_fex_remove_old_game_caches(path, "Game.exe") == 0);
        EXPECT(access(other, F_OK) == 0);
    }

    /* A prefix the fex build converted gets its x86_64 backup back; one without a backup is
     * counted apart (not a failure to retry) and left alone; an x86_64 prefix is not touched. */
    {
        static const char* const dirs[] = {"prefix-steam/drive_c/windows",
                                           "prefix-steam/.metalsharp-x86_64-backup/drive_c/windows",
                                           "prefix-ubisoft/drive_c/windows", "sharp-prefix/drive_c/windows"};
        char command[PATH_MAX * 2];
        for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
            snprintf(command, sizeof(command), "mkdir -p '%s/%s'", home, dirs[i]);
            EXPECT(system(command) == 0);
        }
        snprintf(path, sizeof(path), "%s/prefix-steam/system.reg", home);
        write_text(path, "arm64 registry\n");
        snprintf(path, sizeof(path), "%s/prefix-steam/drive_c/windows/arm64.txt", home);
        write_text(path, "arm64\n");
        snprintf(path, sizeof(path), "%s/prefix-steam/.metalsharp-wine-arch", home);
        write_text(path, "arm64\n");
        snprintf(path, sizeof(path), "%s/prefix-steam/.metalsharp-x86_64-backup/system.reg", home);
        write_text(path, "x86_64 registry\n");
        snprintf(path, sizeof(path), "%s/prefix-steam/.metalsharp-x86_64-backup/drive_c/windows/x86_64.txt", home);
        write_text(path, "x86_64\n");
        snprintf(path, sizeof(path), "%s/prefix-steam/.metalsharp-x86_64-backup/.complete", home);
        write_text(path, "x86_64\n");
        snprintf(path, sizeof(path), "%s/prefix-ubisoft/system.reg", home);
        write_text(path, "arm64 registry\n");
        snprintf(path, sizeof(path), "%s/prefix-ubisoft/.metalsharp-wine-arch", home);
        write_text(path, "arm64\n");
        snprintf(path, sizeof(path), "%s/sharp-prefix/system.reg", home);
        write_text(path, "x86_64 registry\n");
        unsigned without_backup = 0;
        EXPECT(ms_wine_restore_x86_64_prefixes(home, &without_backup) == 0);
        EXPECT(without_backup == 1);
        snprintf(path, sizeof(path), "%s/prefix-steam/drive_c/windows/x86_64.txt", home);
        EXPECT(access(path, R_OK) == 0);
        snprintf(path, sizeof(path), "%s/prefix-steam/drive_c/windows/arm64.txt", home);
        EXPECT(access(path, F_OK) != 0);
        snprintf(path, sizeof(path), "%s/prefix-steam", home);
        EXPECT(!ms_wine_prefix_is_arm64(path));
        snprintf(path, sizeof(path), "%s/prefix-steam/.metalsharp-x86_64-backup", home);
        EXPECT(access(path, F_OK) != 0);
        snprintf(path, sizeof(path), "%s/prefix-ubisoft", home);
        EXPECT(ms_wine_prefix_is_arm64(path));
        snprintf(command, sizeof(command), "rm -rf '%s/prefix-steam' '%s/prefix-ubisoft' '%s/sharp-prefix'", home, home,
                 home);
        EXPECT(system(command) == 0);
    }

    /* A conversion whose prepare fails after its backup completed (here: no MetalSharp Wine app) leaves no
     * arch marker, though MetalSharp Wine's wineboot may have changed the prefix. Going back to the regular
     * build restores it anyway and consumes the backup, so a later move backs the prefix up afresh; a
     * restore that fails (an unreadable backup, like a full disk) leaves the prefix whole and the backup
     * for the next try. */
    {
        char prefix[PATH_MAX], command[PATH_MAX * 2], error[256] = "";
        unsigned without_backup = 0;
        FILE* file;
        char text[64];
        snprintf(prefix, sizeof(prefix), "%s/bottles/cycle/prefix", home);
        snprintf(command, sizeof(command), "mkdir -p '%s/drive_c/windows'", prefix);
        EXPECT(system(command) == 0);
        snprintf(path, sizeof(path), "%s/system.reg", prefix);
        write_text(path, "x86_64 v1\n");
        snprintf(path, sizeof(path), "%s/drive_c/windows/x86_64.txt", prefix);
        write_text(path, "x86_64\n");
        EXPECT(!ms_wine_fex_convert_prefix(home, prefix, error, sizeof(error)));
        snprintf(path, sizeof(path), "%s/.metalsharp-x86_64-backup/.complete", prefix);
        EXPECT(access(path, F_OK) == 0);
        EXPECT(!ms_wine_prefix_is_arm64(prefix));
        /* What MetalSharp Wine's wineboot did before the prepare failed. */
        snprintf(path, sizeof(path), "%s/system.reg", prefix);
        write_text(path, "arm64 wineboot\n");
        snprintf(path, sizeof(path), "%s/drive_c/windows/arm64.txt", prefix);
        write_text(path, "arm64\n");
        EXPECT(ms_wine_restore_x86_64_prefixes(home, &without_backup) == 0);
        snprintf(path, sizeof(path), "%s/system.reg", prefix);
        file = fopen(path, "r");
        EXPECT(file && fgets(text, sizeof(text), file) && !strcmp(text, "x86_64 v1\n"));
        if (file)
            fclose(file);
        snprintf(path, sizeof(path), "%s/drive_c/windows/arm64.txt", prefix);
        EXPECT(access(path, F_OK) != 0);
        snprintf(path, sizeof(path), "%s/.metalsharp-x86_64-backup", prefix);
        EXPECT(access(path, F_OK) != 0);

        /* Games installed on the regular build since: the next move backs this state up, not the old one. */
        snprintf(path, sizeof(path), "%s/system.reg", prefix);
        write_text(path, "x86_64 v2\n");
        EXPECT(!ms_wine_fex_convert_prefix(home, prefix, error, sizeof(error)));
        snprintf(path, sizeof(path), "%s/.metalsharp-x86_64-backup/system.reg", prefix);
        file = fopen(path, "r");
        EXPECT(file && fgets(text, sizeof(text), file) && !strcmp(text, "x86_64 v2\n"));
        if (file)
            fclose(file);

        /* A restore that can't copy the backup leaves the prefix's own drive_c/windows and the backup. */
        snprintf(command, sizeof(command), "chmod 000 '%s/.metalsharp-x86_64-backup/drive_c/windows'", prefix);
        EXPECT(system(command) == 0);
        EXPECT(ms_wine_restore_x86_64_prefixes(home, &without_backup) == 1);
        snprintf(path, sizeof(path), "%s/drive_c/windows/x86_64.txt", prefix);
        EXPECT(access(path, R_OK) == 0);
        snprintf(path, sizeof(path), "%s/.metalsharp-x86_64-backup/.complete", prefix);
        EXPECT(access(path, F_OK) == 0);
        snprintf(command, sizeof(command), "chmod 755 '%s/.metalsharp-x86_64-backup/drive_c/windows'", prefix);
        EXPECT(system(command) == 0);
        EXPECT(ms_wine_restore_x86_64_prefixes(home, &without_backup) == 0);
        snprintf(command, sizeof(command), "rm -rf '%s/bottles'", home);
        EXPECT(system(command) == 0);
    }

    /* No app: refused, and nothing is created. */
    snprintf(path, sizeof(path), "%s/runtime", home);
    mkdir(path, 0755);
    EXPECT(!ms_wine_fex_write_facade(home, other, sizeof(other)));
    EXPECT(!ms_wine_fex_facade_ready(home));

    /* MetalSharp Wine downloaded by a regular MetalSharp.app, which does not carry it: the app source is the
     * download, while configs and scripts/tools still come from MetalSharp.app's Resources. */
    {
        char resources[PATH_MAX], downloaded[PATH_MAX], expected[PATH_MAX];
        char* found;
        snprintf(resources, sizeof(resources), "%s/Resources", home);
        mkdir(resources, 0755);
        snprintf(path, sizeof(path), "%s/configs", resources);
        mkdir(path, 0755);
        snprintf(downloaded, sizeof(downloaded), "%s/downloads", home);
        mkdir(downloaded, 0755);
        snprintf(downloaded, sizeof(downloaded), "%s/downloads/MetalSharp-Wine.app", home);
        mkdir(downloaded, 0755);
        setenv("METALSHARP_HOME", home, 1);
        setenv("METALSHARP_APP_RESOURCES", resources, 1);
        unsetenv("METALSHARP_WINE_APP_SOURCE");
        /* A download from another MetalSharp Wine release (an earlier MetalSharp's) is not a source: it is
         * downloaded again. One without a version is not either. */
        found = ms_wine_fex_app_source();
        EXPECT(found == NULL);
        snprintf(path, sizeof(path), "%s/Contents", downloaded);
        mkdir(path, 0755);
        snprintf(path, sizeof(path), "%s/Contents/Info.plist", downloaded);
        {
            FILE* plist = fopen(path, "w");
            EXPECT(plist != NULL);
            fprintf(plist, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\"><dict>"
                           "<key>CFBundleShortVersionString</key><string>6.5</string></dict></plist>\n");
            fclose(plist);
        }
        found = ms_wine_fex_app_source();
        EXPECT(found == NULL);
        {
            FILE* plist = fopen(path, "w");
            EXPECT(plist != NULL);
            fprintf(plist,
                    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\"><dict>"
                    "<key>CFBundleShortVersionString</key><string>%s</string></dict></plist>\n",
                    ms_wine_release_version());
            fclose(plist);
        }
        found = ms_wine_fex_app_source();
        EXPECT(found && !strcmp(found, downloaded));
        free(found);

        /* An installed MetalSharp Wine from an earlier release is outdated only while there's nothing of this
         * release to install from: a switch to it, and the startup refresh, download this release first. */
        {
            char installed[PATH_MAX], installed_plist[PATH_MAX], downloaded_plist[PATH_MAX];
            FILE* plist;
            snprintf(installed, sizeof(installed), "%s/runtime", home);
            mkdir(installed, 0755);
            snprintf(installed, sizeof(installed), "%s/runtime/MetalSharp-Wine.app", home);
            mkdir(installed, 0755);
            snprintf(installed_plist, sizeof(installed_plist), "%s/Contents", installed);
            mkdir(installed_plist, 0755);
            snprintf(installed_plist, sizeof(installed_plist), "%s/Contents/Info.plist", installed);
            snprintf(downloaded_plist, sizeof(downloaded_plist), "%s/Contents/Info.plist", downloaded);
            /* no version: a local build, never outdated */
            EXPECT(!ms_wine_runtime_outdated(home, "fex"));
            plist = fopen(installed_plist, "w");
            EXPECT(plist != NULL);
            fprintf(plist, "<plist version=\"1.0\"><dict><key>CFBundleShortVersionString</key><string>6.5</string>"
                           "</dict></plist>\n");
            fclose(plist);
            /* this release's download is there: the refresh installs it, nothing to fetch */
            EXPECT(!ms_wine_runtime_outdated(home, "fex"));
            EXPECT(ms_wine_fetch_outdated_runtime(home, "fex", NULL, 0));
            /* only an earlier release's download: outdated */
            plist = fopen(downloaded_plist, "w");
            EXPECT(plist != NULL);
            fprintf(plist, "<plist version=\"1.0\"><dict><key>CFBundleShortVersionString</key><string>6.5</string>"
                           "</dict></plist>\n");
            fclose(plist);
            EXPECT(ms_wine_runtime_outdated(home, "fex"));
            EXPECT(!ms_wine_runtime_outdated(home, "regular"));
            /* installed at this release: current */
            plist = fopen(installed_plist, "w");
            EXPECT(plist != NULL);
            fprintf(plist,
                    "<plist version=\"1.0\"><dict><key>CFBundleShortVersionString</key><string>%s</string>"
                    "</dict></plist>\n",
                    ms_wine_release_version());
            fclose(plist);
            EXPECT(!ms_wine_runtime_outdated(home, "fex"));
            /* with only an earlier release's download, the installed app of this release is its own source */
            found = ms_wine_fex_app_source();
            EXPECT(found && !strcmp(found, installed));
            free(found);
            /* what an update leaves behind goes: the earlier release's download and an app a swap set aside;
             * the installed app stays */
            {
                char old_app[PATH_MAX], contents[PATH_MAX];
                snprintf(old_app, sizeof(old_app), "%s.old", installed);
                mkdir(old_app, 0755);
                ms_wine_remove_superseded(home);
                EXPECT(access(old_app, F_OK) != 0);
                EXPECT(access(downloaded, F_OK) != 0);
                EXPECT(access(installed_plist, F_OK) == 0);
                /* a download of this release is kept until it is installed */
                mkdir(downloaded, 0755);
                snprintf(contents, sizeof(contents), "%s/Contents", downloaded);
                mkdir(contents, 0755);
                plist = fopen(downloaded_plist, "w");
                EXPECT(plist != NULL);
                fprintf(plist,
                        "<plist version=\"1.0\"><dict><key>CFBundleShortVersionString</key><string>%s</string>"
                        "</dict></plist>\n",
                        ms_wine_release_version());
                fclose(plist);
                ms_wine_remove_superseded(home);
                EXPECT(access(downloaded_plist, F_OK) == 0);
            }
            unlink(installed_plist);
            snprintf(installed_plist, sizeof(installed_plist), "%s/Contents", installed);
            rmdir(installed_plist);
            rmdir(installed);
            /* the download at this release again, for what follows */
            plist = fopen(downloaded_plist, "w");
            EXPECT(plist != NULL);
            fprintf(plist,
                    "<plist version=\"1.0\"><dict><key>CFBundleShortVersionString</key><string>%s</string>"
                    "</dict></plist>\n",
                    ms_wine_release_version());
            fclose(plist);
        }
        found = ms_app_resources_path("configs");
        snprintf(expected, sizeof(expected), "%s/configs", resources);
        EXPECT(found && !strcmp(found, expected));
        free(found);
        EXPECT(ms_app_resources_path("scripts/tools") == NULL);

        /* An override left naming a path that is gone (launchctl setenv from a test) is ignored and logged: the
         * runtime still comes from where MetalSharp keeps it, as if the override were unset. */
        {
            char stale[PATH_MAX], log_dir[PATH_MAX], line[1024];
            DIR* logs;
            struct dirent* entry;
            bool logged = false;
            snprintf(stale, sizeof(stale), "%s/runtime-source/MetalSharp-Wine.app", home);
            setenv("METALSHARP_WINE_APP_SOURCE", stale, 1);
            found = ms_wine_fex_app_source();
            EXPECT(found && !strcmp(found, downloaded));
            free(found);
            /* asked again, it is still ignored (and logged only the first time) */
            found = ms_wine_fex_app_source();
            EXPECT(found && !strcmp(found, downloaded));
            free(found);
            snprintf(log_dir, sizeof(log_dir), "%s/logs", home);
            if ((logs = opendir(log_dir))) {
                while ((entry = readdir(logs)) && !logged) {
                    FILE* file;
                    if (entry->d_name[0] == '.')
                        continue;
                    snprintf(path, sizeof(path), "%s/%s", log_dir, entry->d_name);
                    if (!(file = fopen(path, "r")))
                        continue;
                    while (fgets(line, sizeof(line), file))
                        if (strstr(line, "METALSHARP_WINE_APP_SOURCE") && strstr(line, "does not exist"))
                            logged = true;
                    fclose(file);
                }
                closedir(logs);
            }
            EXPECT(logged);

            /* An override that exists still wins. */
            setenv("METALSHARP_WINE_APP_SOURCE", downloaded, 1);
            found = ms_wine_fex_app_source();
            EXPECT(found && !strcmp(found, downloaded));
            free(found);
            unsetenv("METALSHARP_WINE_APP_SOURCE");

            /* A Resources override whose folder is gone falls back too, instead of finding nothing. */
            snprintf(path, sizeof(path), "%s/no-such-resources", home);
            setenv("METALSHARP_APP_RESOURCES", path, 1);
            found = ms_app_resources_path("configs");
            EXPECT(!found || strstr(found, "no-such-resources") == NULL);
            free(found);
        }
        unsetenv("METALSHARP_APP_RESOURCES");

        /* A developer's own build stays while MetalSharp carries the app it stands in for (runtime/.keep-<name>),
         * and goes when it carries another. */
        {
            static const char* const build = "rm -rf '%s/%s'; mkdir -p '%s/%s/Contents/MacOS' && cp /usr/bin/true "
                                             "'%s/%s/Contents/MacOS/wine' && printf '<?xml version=\"1.0\"?><plist "
                                             "version=\"1.0\"><dict><key>CFBundleExecutable</key><string>wine</string>"
                                             "<key>CFBundleIdentifier</key><string>test.%s</string></dict></plist>' > "
                                             "'%s/%s/Contents/Info.plist' && codesign -f -s - '%s/%s' 2>/dev/null";
            static const char* const apps[] = {"keep/carried.app", "keep/newer.app", "runtime/MetalSharp-Wine.app"};
            static const char* const names[] = {"carried", "newer", "own"};
            char carried[PATH_MAX], newer[PATH_MAX], keep[PATH_MAX], installed[PATH_MAX], script[8192];
            for (size_t i = 0; i < 3; i++) {
                snprintf(script, sizeof(script), build, home, apps[i], home, apps[i], home, apps[i], names[i], home,
                         apps[i], home, apps[i]);
                EXPECT(system(script) == 0);
            }
            snprintf(carried, sizeof(carried), "%s/keep/carried.app", home);
            snprintf(newer, sizeof(newer), "%s/keep/newer.app", home);
            snprintf(keep, sizeof(keep), "%s/runtime/.keep-MetalSharp-Wine.app", home);
            snprintf(installed, sizeof(installed), "grep -q test.own '%s/runtime/MetalSharp-Wine.app/Contents/Info.plist'",
                     home);
            snprintf(script, sizeof(script), "codesign -dvvv '%s' 2>&1 | grep '^CDHash=' > '%s'", carried, keep);
            EXPECT(system(script) == 0);
            setenv("METALSHARP_WINE_APP_SOURCE", carried, 1);
            (void)ms_wine_fex_refresh_app(home, NULL, 0);
            EXPECT(system(installed) == 0);
            setenv("METALSHARP_WINE_APP_SOURCE", newer, 1);
            (void)ms_wine_fex_refresh_app(home, NULL, 0);
            EXPECT(system(installed) != 0);
            unsetenv("METALSHARP_WINE_APP_SOURCE");
            unlink(keep);
            snprintf(script, sizeof(script), "chmod -R u+w '%s/runtime/MetalSharp-Wine.app'; rm -rf "
                                             "'%s/runtime/MetalSharp-Wine.app' '%s/keep'", home, home, home);
            EXPECT(system(script) == 0);
        }

        /* An installed app that is its own source (nothing of this release to install from) is left as it is: it
         * is never copied onto itself, which held every launch on a damaged one. */
        {
            char installed[PATH_MAX], staging[PATH_MAX], error[256] = "";
            snprintf(path, sizeof(path), "%s/runtime", home);
            (void)mkdir(path, 0755);
            snprintf(installed, sizeof(installed), "%s/runtime/MetalSharp-Wine-x86_64.app", home);
            (void)mkdir(installed, 0755);
            snprintf(path, sizeof(path), "%s/Contents", installed);
            (void)mkdir(path, 0755);
            snprintf(staging, sizeof(staging), "%s.new", installed);
            setenv("METALSHARP_WINE_X86_64_APP_SOURCE", installed, 1);
            EXPECT(ms_wine_x86_64_install_app(home, error, sizeof(error)));
            EXPECT(access(staging, F_OK) != 0);
            EXPECT(access(path, F_OK) == 0);
            unsetenv("METALSHARP_WINE_X86_64_APP_SOURCE");
        }
        unsetenv("METALSHARP_HOME");
    }

    test_damaged_app_source(home);

    if (!app) {
        printf("wine runtime tests passed (no MetalSharp Wine app; facade not run)\n");
        return failures ? 1 : 0;
    }
    snprintf(path, sizeof(path), "%s/runtime/MetalSharp-Wine.app", home);
    EXPECT(symlink(app, path) == 0);

    /* A 0.80.0 x86_64 runtime is kept aside as runtime/wine-x86_64. */
    snprintf(path, sizeof(path), "%s/runtime/wine", home);
    mkdir(path, 0755);
    snprintf(path, sizeof(path), "%s/runtime/wine/x86_64-runtime", home);
    write_text(path, "x86_64\n");
    EXPECT(ms_wine_fex_write_facade(home, other, sizeof(other)));
    snprintf(path, sizeof(path), "%s/runtime/wine-x86_64/x86_64-runtime", home);
    EXPECT(access(path, R_OK) == 0);
    EXPECT(ms_wine_fex_facade_ready(home));
    /* Writing it again (an update) keeps the runtime that was set aside. */
    EXPECT(ms_wine_fex_write_facade(home, other, sizeof(other)));
    EXPECT(access(path, R_OK) == 0);

    /* The x86_64 runtime's paths do not reach MetalSharp Wine. */
    snprintf(command, sizeof(command),
             "DYLD_FALLBACK_LIBRARY_PATH=/nonexistent WINEDLLPATH=/nonexistent VK_ICD_FILENAMES=/nonexistent "
             "'%s/runtime/wine/bin/wine' --version 2>&1",
             home);
    pipe = popen(command, "r");
    if (pipe) {
        if (!fgets(output, sizeof(output), pipe))
            output[0] = '\0';
        pclose(pipe);
    }
    EXPECT(strstr(output, "MetalSharp Wine") != NULL);
    snprintf(path, sizeof(path), "%s/runtime/wine/bin/wineserver", home);
    EXPECT(access(path, X_OK) == 0);
    snprintf(path, sizeof(path), "%s/runtime/wine/lib/wine/aarch64-unix/wine", home);
    EXPECT(access(path, X_OK) == 0);
    if (failures)
        fprintf(stderr, "wine --version said: %s\n", output);
    else
        printf("wine runtime tests passed (%s)", output);
    return failures ? 1 : 0;
}
