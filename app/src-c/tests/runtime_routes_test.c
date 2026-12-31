/* Exercise routing helpers without launching Wine or touching a real prefix. */
// clang-format off
#include "../runtime/steam_actions.c"
#include "../runtime/ubisoft.c"
#include "metalsharp_backend/metalvr.h"
#include "metalsharp_backend/d3dmetal.h"
#include "metalsharp_backend/metalfx.h"
#include "metalsharp_backend/frame_rate.h"
#include "metalsharp_backend/rosetta.h"
#include "metalsharp_backend/config.h"
#include "metalsharp_backend/setup.h"
#include "metalsharp_backend/sharp.h"
#include "metalsharp_backend/gamejolt.h"
#include "metalsharp_backend/json.h"
#include "metalsharp_backend/ubisoft.h"
#include "metalsharp_backend/bottle_actions.h"
#include "metalsharp_backend/launch_log.h"
#include "metalsharp_backend/logs.h"
// clang-format on
#define main metalsharp_backend_main_for_test
#include "../runtime/main.c"
#undef main
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

static void wait_for_test_child(pid_t child) {
    pid_t result;
    do {
        result = waitpid(child, NULL, 0);
    } while (result < 0 && errno == EINTR);
    assert(result == child || (result < 0 && errno == ECHILD));
}

static void fixture(const char* home, const char* relative, const char* bytes) {
    char* path = join(home, relative);
    char* parent = strdup(path);
    *strrchr(parent, '/') = '\0';
    assert(ensure_directory(parent));
    FILE* f = fopen(path, "wb");
    assert(f);
    assert(fputs(bytes, f) >= 0);
    assert(fclose(f) == 0);
    free(parent);
    free(path);
}

static void fixture_bytes(const char* home, const char* relative, const unsigned char* bytes, size_t length) {
    char* path = join(home, relative);
    char* parent = strdup(path);
    *strrchr(parent, '/') = '\0';
    assert(ensure_directory(parent));
    FILE* file = fopen(path, "wb");
    assert(file);
    assert(fwrite(bytes, 1, length, file) == length);
    assert(fclose(file) == 0);
    free(parent);
    free(path);
}

static void pe_fixture(const char* home, const char* relative, unsigned short machine) {
    unsigned char pe[0x5a] = {0};
    pe[0] = 'M';
    pe[1] = 'Z';
    pe[0x3c] = 0x40;
    pe[0x40] = 'P';
    pe[0x41] = 'E';
    pe[0x44] = (unsigned char)(machine & 0xff);
    pe[0x45] = (unsigned char)(machine >> 8);
    fixture_bytes(home, relative, pe, sizeof(pe));
}

static void executable_fixture(const char* home, const char* relative) {
    char* path;
    fixture(home, relative, "x87sidecar");
    path = join(home, relative);
    assert(chmod(path, 0700) == 0);
    free(path);
}

/* The contents of a file a launched child writes, once it is there (up to 5 s). */
static char* wait_for_file_text(const char* path) {
    struct timespec delay = {.tv_sec = 0, .tv_nsec = 20000000};
    for (int attempt = 0; attempt < 250; attempt++) {
        FILE* file = fopen(path, "rb");
        if (file) {
            char* text = calloc(1, 8192);
            size_t length = text ? fread(text, 1, 8191, file) : 0;
            fclose(file);
            if (text && length > 0 && strstr(text, "END\n"))
                return text;
            free(text);
        }
        (void)nanosleep(&delay, NULL);
    }
    return NULL;
}

static void test_ubisoft_library(const char* home) {
    const char* registry =
        "[Software\\\\Wow6432Node\\\\Ubisoft\\\\Launcher\\\\Installs\\\\12345] 1\n"
        "\"InstallDir\"=\"C:\\\\Program Files (x86)\\\\Ubisoft\\\\Ubisoft Game Launcher\\\\games\\\\TestGame\"\n"
        "[Software\\\\Wow6432Node\\\\Ubisoft\\\\Launcher\\\\Installs\\\\23456] 1\n"
        "\"InstallDir\"=\"C:\\\\Program Files (x86)\\\\Ubisoft\\\\Ubisoft Game Launcher\\\\games\\\\NotInstalled\"\n"
        "[Software\\\\Wow6432Node\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\Uplay Install 12345] 1\n"
        "\"DisplayName\"=\"Test Ubisoft Game\"\n"
        "\"InstallLocation\"=\"C:\\\\Program Files (x86)\\\\Ubisoft\\\\Ubisoft Game Launcher\\\\games\\\\TestGame\"\n";
    const char* game_exe =
        "prefix-ubisoft/drive_c/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/TestGame/TestGame.exe";
    char error[128];
    int status = 0;
    char *external = join(home, "external/AverySSD"), *other_external = join(home, "external/Other"),
         *prefix = join(home, "prefix-ubisoft"), *y_drive = NULL;
    assert(external && other_external && prefix && mkdir_p(external) && mkdir_p(other_external));
    {
        ubisoft_game far_cry = {.id = "5266", .name = "Far Cry 6"};
        const char* artwork = ubisoft_official_artwork_url(&far_cry);
        assert(artwork && strstr(artwork, "staticctf.ubisoft.com") && strstr(artwork, "fc6-page_meta-thumbnail.jpg"));
    }
    assert(ensure_ubisoft_drive_mapping(prefix, external));
    y_drive = join(prefix, "dosdevices/y:");
    assert(y_drive && ensure_ubisoft_drive_mapping(prefix, other_external));
    char resolved[PATH_MAX], expected_volume[PATH_MAX];
    assert(realpath(external, expected_volume));
    assert(realpath(y_drive, resolved) && !strcmp(resolved, expected_volume));
    free(external);
    free(other_external);
    free(prefix);
    free(y_drive);
    fixture(home, "prefix-ubisoft/system.reg", registry);
    fixture(home, game_exe, "local game executable");
    fixture(home, "cache/ubisoft-connect/artwork/777.png", "cached icon");
    char* cached_icon = ms_steam_extract_executable_icon(home, "/missing/game.exe", 777);
    assert(cached_icon && strstr(cached_icon, "777.png"));
    free(cached_icon);
    {
        char *wrestool = join(home, "tools/fake-wrestool"), *icotool = join(home, "tools/fake-icotool");
        char* small_icon = join(home, "cache/ubisoft-connect/artwork/778.png");
        char* old_wrestool = getenv("METALSHARP_WRESTOOL_PATH") ? strdup(getenv("METALSHARP_WRESTOOL_PATH")) : NULL;
        char* old_icotool = getenv("METALSHARP_ICOTOOL_PATH") ? strdup(getenv("METALSHARP_ICOTOOL_PATH")) : NULL;
        FILE* file;
        char contents[32] = {0};
        fixture(home, "tools/fake-wrestool", "#!/bin/sh\nprintf 'resource'\n");
        fixture(home, "tools/fake-icotool",
                "#!/bin/sh\nmkdir -p \"$3\"\nprintf 'small' > \"$3/icon_16x16_8.png\"\nprintf 'large' > "
                "\"$3/icon_256x256_8.png\"\n");
        assert(wrestool && icotool && small_icon);
        assert(chmod(wrestool, 0755) == 0 && chmod(icotool, 0755) == 0);
        assert(setenv("METALSHARP_WRESTOOL_PATH", wrestool, 1) == 0);
        assert(setenv("METALSHARP_ICOTOOL_PATH", icotool, 1) == 0);
        char* extracted = ms_steam_extract_executable_icon(home, "/missing/game.exe", 778);
        assert(extracted && !strcmp(extracted, small_icon));
        file = fopen(extracted, "rb");
        assert(file && fgets(contents, sizeof(contents), file));
        fclose(file);
        assert(!strcmp(contents, "large"));
        free(extracted);
        if (old_wrestool)
            assert(setenv("METALSHARP_WRESTOOL_PATH", old_wrestool, 1) == 0);
        else
            unsetenv("METALSHARP_WRESTOOL_PATH");
        if (old_icotool)
            assert(setenv("METALSHARP_ICOTOOL_PATH", old_icotool, 1) == 0);
        else
            unsetenv("METALSHARP_ICOTOOL_PATH");
        free(old_wrestool);
        free(old_icotool);
        free(wrestool);
        free(icotool);
        free(small_icon);
    }
    {
        /* Ubisoft Connect keeps its CEF launch switches and composites in
         * software, while WebGL runs on ANGLE's D3D11, not SwiftShader (#718). */
        static const char* const required[] = {"-no-cef-sandbox",           "-cef-single-process", "--in-process-gpu",
                                               "--disable-gpu-compositing", "--use-gl=angle",      "--use-angle=d3d11"};
        static const char* const forbidden[] = {"--disable-gpu", "--disable-d3d11", "--enable-unsafe-swiftshader",
                                                "--use-angle=swiftshader-webgl"};
        for (size_t r = 0; r < sizeof(required) / sizeof(required[0]); r++) {
            bool found = false;
            for (size_t i = 0; i < sizeof(UBISOFT_CONNECT_ARGS) / sizeof(UBISOFT_CONNECT_ARGS[0]); i++)
                found = found || !strcmp(UBISOFT_CONNECT_ARGS[i], required[r]);
            assert(found);
        }
        for (size_t f = 0; f < sizeof(forbidden) / sizeof(forbidden[0]); f++)
            for (size_t i = 0; i < sizeof(UBISOFT_CONNECT_ARGS) / sizeof(UBISOFT_CONNECT_ARGS[0]); i++)
                assert(strcmp(UBISOFT_CONNECT_ARGS[i], forbidden[f]));
    }
    {
        /* On Mullion too (#824): MULLION_CONFIG gives each of Connect's executables the
         * same GPU in its own section, so a game Connect starts keeps its adapter. */
        char config[1024];
        assert(connect_mullion_config(config, sizeof(config)));
        for (size_t i = 0; i < sizeof(UBISOFT_CONNECT_EXES) / sizeof(UBISOFT_CONNECT_EXES[0]); i++) {
            char section[256];
            snprintf(section, sizeof(section),
                     "[%s];dxgi.customVendorId=1002;dxgi.customDeviceId=73bf;"
                     "dxgi.customDeviceDesc=\"AMD Radeon RX 6800 XT\"",
                     UBISOFT_CONNECT_EXES[i]);
            assert(strstr(config, section));
        }
        assert(strstr(config, "[UplayWebCore.exe];dxgi.customVendorId=1002;"));
        /* every option is in a section: none applies to an executable the sections don't name */
        assert(config[0] == '[');
        assert(!connect_mullion_config(config, 64));
    }
    {
        /* Connect's executables report an AMD Radeon RX 6800 XT through
         * wined3d's per-app PCI IDs (#718): the .reg file sets them, and the
         * prefix counts as seeded only once user.reg has them for every one. */
        char* prefix = join(home, "ubisoft-gpu-prefix");
        char* drive_c = join(prefix, "drive_c");
        assert(mkdir(prefix, 0755) == 0 && mkdir(drive_c, 0755) == 0);
        assert(!connect_gpu_seeded(prefix));
        assert(write_connect_gpu_reg(prefix));
        char* reg_path = join(drive_c, "metalsharp-ubisoft.reg");
        char* reg = read_text(reg_path, 65536);
        static const char header[] = "Windows Registry Editor Version 5.00\r\n";
        assert(reg && !strncmp(reg, header, sizeof(header) - 1));
        for (size_t i = 0; i < sizeof(UBISOFT_CONNECT_EXES) / sizeof(UBISOFT_CONNECT_EXES[0]); i++) {
            char section[256];
            snprintf(section, sizeof(section),
                     "[HKEY_CURRENT_USER\\Software\\Wine\\AppDefaults\\%s\\Direct3D]\r\n"
                     "\"VideoPciVendorID\"=dword:00001002\r\n\"VideoPciDeviceID\"=dword:000073bf\r\n",
                     UBISOFT_CONNECT_EXES[i]);
            assert(strstr(reg, section));
        }
        /* user.reg as Wine writes it: a timestamp after the section, a #time line, values sorted. */
        char* user_reg = join(prefix, "user.reg");
        FILE* f = fopen(user_reg, "wb");
        assert(f);
        fputs("WINE REGISTRY Version 2\n\n[Software\\\\Wine\\\\AppDefaults\\\\UbisoftConnect.exe\\\\Direct3D] "
              "1791892205\n"
              "#time=1dd5b08fcd13c12\n\"VideoPciDeviceID\"=dword:000073bf\n\"VideoPciVendorID\"=dword:00001002\n\n",
              f);
        fclose(f);
        assert(!connect_gpu_seeded(prefix)); /* upc.exe and Uplay.exe still missing */
        f = fopen(user_reg, "ab");
        assert(f);
        fputs("[Software\\\\Wine\\\\AppDefaults\\\\upc.exe\\\\Direct3D] 1791892205\n"
              "\"VideoPciDeviceID\"=dword:000073bf\n\"VideoPciVendorID\"=dword:00001002\n\n"
              "[Software\\\\Wine\\\\AppDefaults\\\\Uplay.exe\\\\Direct3D] 1791892205\n"
              "\"VideoPciDeviceID\"=dword:000073bf\n\"VideoPciVendorID\"=dword:00001002\n",
              f);
        fclose(f);
        assert(connect_gpu_seeded(prefix));
        free(user_reg);
        free(reg);
        free(reg_path);
        free(drive_c);
        free(prefix);
    }
    char* raw = ms_ubisoft_library_json(home);
    ms_json* root = raw ? ms_json_parse(raw, strlen(raw), error, sizeof(error)) : NULL;
    const ms_json* games = root ? ms_json_object_get(root, "games") : NULL;
    assert(root && games && ms_json_array_length(games) == 1);
    const ms_json* game = ms_json_array_get(games, 0);
    bool icon_pending = false;
    assert(ms_json_as_bool(ms_json_object_get(game, "icon_pending"), &icon_pending) && icon_pending);
    char* source = NULL;
    char* name = NULL;
    assert(ms_json_as_string(ms_json_object_get(game, "source"), &source) && !strcmp(source, "ubisoft"));
    assert(ms_json_as_string(ms_json_object_get(game, "name"), &name) && !strcmp(name, "Test Ubisoft Game"));
    assert(ms_json_array_length(ms_json_object_get(game, "available_pipelines")) == 5);
    assert(!ms_json_object_get(game, "steam_emulator"));
    free(source);
    free(name);
    ms_json_free(root);
    free(raw);

    {
        static const char* const files[] = {"d3d11.dll", "d3d10core.dll", "dxgi.dll", "winemetal.dll"};
        for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
            char relative[PATH_MAX];
            snprintf(relative, sizeof(relative), "runtime/wine/lib/dxmt/i386-windows/%s", files[i]);
            fixture(home, relative, files[i]);
        }
    }
    raw = ms_ubisoft_save_pipeline_json(home, "{\"ubisoft_id\":\"12345\",\"pipeline\":\"dxmt_32\"}",
                                        strlen("{\"ubisoft_id\":\"12345\",\"pipeline\":\"dxmt_32\"}"), &status);
    assert(raw && status == 200 && strstr(raw, "\"ok\":true"));
    {
        char* staged = join(
            home, "prefix-ubisoft/drive_c/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/TestGame/d3d11.dll");
        assert(staged && access(staged, R_OK) == 0);
        free(staged);
    }
    free(raw);
    raw = ms_ubisoft_library_json(home);
    assert(raw && strstr(raw, "\"preferred_pipeline\":\"dxmt_32\""));
    free(raw);
    raw = ms_ubisoft_save_pipeline_json(home, "{\"ubisoft_id\":\"12345\",\"pipeline\":\"fna_arm64\"}",
                                        strlen("{\"ubisoft_id\":\"12345\",\"pipeline\":\"fna_arm64\"}"), &status);
    assert(raw && status == 400);
    free(raw);
    {
        static const char* const files[] = {"d3d10.dll", "d3d11.dll",   "d3d12.dll",
                                            "dxgi.dll",  "nvapi64.dll", "nvngx-on-metalfx.dll"};
        for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
            char relative[PATH_MAX];
            snprintf(relative, sizeof(relative), "runtime/d3dmetal-gptk4-beta2/wine/x86_64-windows/%s", files[i]);
            fixture(home, relative, files[i]);
        }
    }
    raw = ms_ubisoft_save_pipeline_json(home, "{\"ubisoft_id\":\"12345\",\"pipeline\":\"d3dmetal\"}",
                                        strlen("{\"ubisoft_id\":\"12345\",\"pipeline\":\"d3dmetal\"}"), &status);
    assert(raw && status == 200 && strstr(raw, "\"ok\":true"));
    free(raw);
    {
        char* stale_dll = join(
            home,
            "prefix-ubisoft/drive_c/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/TestGame/winemetal.dll");
        char* staged_dll =
            join(home,
                 "prefix-ubisoft/drive_c/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/TestGame/nvapi64.dll");
        assert(stale_dll && access(stale_dll, F_OK) != 0);
        assert(staged_dll && access(staged_dll, R_OK) == 0);
        free(stale_dll);
        free(staged_dll);
    }
    {
        static const char* const route_files[] = {"d3d10.dll", "d3d11.dll",   "d3d12.dll",
                                                  "dxgi.dll",  "nvapi64.dll", "nvngx-on-metalfx.dll"};
        const char* game_root = "external/AverySSD/Game";
        const char* executable = "external/AverySSD/Game/bin/FarCry6.exe";
        char* game_dir = join(home, game_root);
        char* executable_path = join(home, executable);
        char* selected_executable = NULL;
        off_t selected_size = 0;
        assert(game_dir && executable_path);
        pe_fixture(home, executable, 0x8664);
        pe_fixture(home, "external/AverySSD/Game/Support/Software/VCRedist/vc_redist.x64.exe", 0x014c);
        ubisoft_find_game_executable(game_dir, 0, &selected_executable, &selected_size);
        assert(selected_executable && !strcmp(selected_executable, executable_path));
        assert(game_process_command_matches("Y:/Ubisoft/Far Cry 6/bin/FarCry6.exe ", selected_executable));
        assert(!game_process_command_matches("C:/Program Files/Ubisoft/upc.exe", selected_executable));
        assert(!game_process_command_matches("C:/Games/NotFarCry6.exe", selected_executable));
        for (size_t i = 0; i < sizeof(route_files) / sizeof(route_files[0]); i++) {
            char relative[PATH_MAX];
            snprintf(relative, sizeof(relative), "runtime/d3dmetal-gptk4-beta2/wine/x86_64-windows/%s", route_files[i]);
            fixture(home, relative, route_files[i]);
        }
        assert(ms_steam_stage_route_for_executable(home, "d3dmetal", game_dir, selected_executable));
        for (size_t i = 0; i < sizeof(route_files) / sizeof(route_files[0]); i++) {
            char relative[PATH_MAX];
            snprintf(relative, sizeof(relative), "%s/bin/%s", game_root, route_files[i]);
            char* staged = join(home, relative);
            assert(staged && access(staged, R_OK) == 0);
            free(staged);
        }
        free(game_dir);
        free(executable_path);
        free(selected_executable);
    }
    raw = ms_ubisoft_launch_game_json(home, "{\"ubisoft_id\":\"12345\",\"pipeline\":\"d3dmetal\"}",
                                      strlen("{\"ubisoft_id\":\"12345\",\"pipeline\":\"d3dmetal\"}"), &status);
    assert(raw && status == 409 && strstr(raw, "Ubisoft Connect is not installed"));
    free(raw);
}

static void test_ubisoft_idle_prefix_stop(const char* home) {
    char* test_home = join(home, "ubisoft-idle-stop");
    char* server_path;
    char* response;
    int status = 500;
    assert(test_home);
    fixture(test_home, "prefix-ubisoft/marker", "prefix");
    fixture(test_home, "runtime/wine/bin/wineserver",
            "#!/bin/sh\ncase \"$1\" in\n  -k) exit 1 ;;\n  -w) exit 0 ;;\n  *) exit 2 ;;\nesac\n");
    server_path = join(test_home, "runtime/wine/bin/wineserver");
    assert(server_path && chmod(server_path, 0755) == 0);
    response = ms_ubisoft_stop_json(test_home, &status);
    assert(response && status == 200 && strstr(response, "\"running\":false"));
    free(response);
    free(server_path);
    free(test_home);
}

#ifdef __APPLE__
static pid_t spawn_sharp_detached_fixture(const char* game_dir, const char* helper, pid_t* detached_pid) {
    int pid_pipe[2];
    pid_t launcher;
    assert(pipe(pid_pipe) == 0);
    launcher = fork();
    assert(launcher >= 0);
    if (launcher == 0) {
        close(pid_pipe[0]);
        (void)setpgid(0, 0);
        pid_t child = fork();
        if (child == 0) {
            (void)setsid();
            (void)chdir(game_dir);
            char* const args[] = {(char*)helper, "--gamejolt-detached-child", NULL};
            execv(helper, args);
            _exit(127);
        }
        if (child < 0 || write(pid_pipe[1], &child, sizeof(child)) != (ssize_t)sizeof(child))
            _exit(1);
        close(pid_pipe[1]);
        for (;;)
            pause();
    }
    close(pid_pipe[1]);
    assert(setpgid(launcher, launcher) == 0 || errno == EACCES || errno == ESRCH);
    assert(read(pid_pipe[0], detached_pid, sizeof(*detached_pid)) == (ssize_t)sizeof(*detached_pid));
    close(pid_pipe[0]);
    return launcher;
}
#endif

static void write_hook_fixture(const char* home, const char* relative, const char* text) {
    char* path = join(home, relative);
    char* parent = path ? strdup(path) : NULL;
    assert(path && parent);
    *strrchr(parent, '/') = '\0';
    assert(mkdir_p(parent));
    assert(write_file_replacing(path, text, strlen(text)));
    free(parent);
    free(path);
}

static char* read_hook_fixture(const char* home, const char* relative) {
    char* path = join(home, relative);
    char* text = path ? read_text(path, 4096) : NULL;
    free(path);
    return text;
}

/* #834: a game's launch leaves a summary of how it runs in the day's log: route, runtime, command line and the
 * environment that picks its rendering, and no variable named like a credential. */
static void launch_summary_test(const char* root) {
    char* const argv[] = {"metalsharp-wine", "Game.exe", "-dx11", NULL};
    char* path = join(root, "launch-summary.log");
    char* text;
    int fd;
    assert(ms_launch_log_summary_variable("WINEDLLOVERRIDES=d3d11,dxgi=n,b"));
    assert(ms_launch_log_summary_variable("MULLION_LOSSY_TEXTURES=1"));
    assert(ms_launch_log_summary_variable("SteamAppId=730"));
    assert(ms_launch_log_summary_variable("DXVK_HUD=fps"));
    assert(!ms_launch_log_summary_variable("MS_STEAM_API_KEY=abc"));
    assert(!ms_launch_log_summary_variable("METALSHARP_BACKEND_TOKEN=abc"));
    assert(!ms_launch_log_summary_variable("MS_UPLAY_Password=abc"));
    assert(!ms_launch_log_summary_variable("HOME=/Users/someone"));
    assert(!ms_launch_log_summary_variable("WINEPREFIX"));
    /* a value may say TOKEN: only the name is judged */
    assert(ms_launch_log_summary_variable("WINEDEBUG=+token"));
    assert(path);
    assert(setenv("MULLION_SUMMARY_TEST", "1", 1) == 0);
    assert(setenv("MS_SUMMARY_TEST_SECRET", "hidden-value", 1) == 0);
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    assert(fd >= 0);
    ms_launch_log_write_summary(fd, "2026-11-24 06:35:00 MST", "regular", 730, "dxmt", "dxmt", "/games/cs2/Game.exe",
                                "/games/cs2", argv);
    ms_launch_log_write_summary(fd, "2026-11-24 06:36:00 MST", "fex", 271590, "vkd3d", "d3dmetal",
                                "/games/gta/Launcher.exe", NULL, argv);
    close(fd);
    text = read_text(path, 1 << 20);
    assert(text);
    assert(strstr(text, "[2026-11-24 06:35:00 MST] Launch summary: appid=730 route=dxmt runtime=regular MetalSharp "));
    assert(strstr(text, "  executable: /games/cs2/Game.exe\n  folder: /games/cs2\n"));
    assert(strstr(text, "  command: metalsharp-wine Game.exe -dx11\n"));
    assert(strstr(text, "  env: MULLION_SUMMARY_TEST=1\n"));
    assert(strstr(text, "appid=271590 route=vkd3d environment=d3dmetal runtime=fex"));
    assert(!strstr(text, "hidden-value"));
    unsetenv("MULLION_SUMMARY_TEST");
    unsetenv("MS_SUMMARY_TEST_SECRET");
    unlink(path);
    free(text);
    free(path);
}

/* Legacy prefixes keep a system32 hook copy that still connects to the retired
 * NT IPC port; startup swaps it for the bundled IPC-free hook, or deletes it
 * when only a legacy build is bundled. Clean copies are left alone. */
static void legacy_ntdll_hook_refresh_test(const char* root) {
    static const char legacy[] = "MZ [metalsharp_ntdll_hook] IPC connect failed";
    static const char current[] = "MZ [metalsharp_ntdll_hook] MetalFX poller";
    static const char system32[] = "prefix-steam/drive_c/windows/system32/metalsharp_ntdll_hook.dll";
    static const char syswow64[] = "prefix-steam/drive_c/windows/syswow64/metalsharp_ntdll_hook.dll";
    static const char ubisoft[] = "prefix-ubisoft/drive_c/windows/system32/metalsharp_ntdll_hook.dll";
    static const char bundled[] = "runtime/wine/lib/metalsharp/x86_64-windows/metalsharp_ntdll_hook.dll";
    char* home = join(root, "legacy-hook-home");
    char* text;
    assert(home && mkdir_p(home));
    write_hook_fixture(home, system32, legacy);
    write_hook_fixture(home, syswow64, current);
    write_hook_fixture(home, bundled, current);
    ms_setup_refresh_legacy_ntdll_hooks(home);
    assert((text = read_hook_fixture(home, system32)) && !strcmp(text, current));
    free(text);
    assert((text = read_hook_fixture(home, syswow64)) && !strcmp(text, current));
    free(text);

    write_hook_fixture(home, ubisoft, legacy);
    write_hook_fixture(home, bundled, legacy);
    ms_setup_refresh_legacy_ntdll_hooks(home);
    assert(read_hook_fixture(home, ubisoft) == NULL);
    assert((text = read_hook_fixture(home, system32)) && !strcmp(text, current));
    free(text);
    free(home);
}

static void sized_fixture(const char* home, const char* relative, size_t length, unsigned char seed) {
    unsigned char* bytes = malloc(length);
    assert(bytes);
    for (size_t i = 0; i < length; i++)
        bytes[i] = (unsigned char)(seed + i * 31u + (i >> 7));
    fixture_bytes(home, relative, bytes, length);
    free(bytes);
}

static unsigned long long fixture_size(const char* home, const char* relative, uint32_t* crc) {
    char* path = join(home, relative);
    unsigned long long size = 0;
    *crc = steam_crc32_file(path, &size);
    free(path);
    return size;
}

/* A Steam client update installs a new steamwebhelper.exe over the wrapper.
 * Deploying the wrapper again must keep that new webhelper as _real, and a
 * stale _real left by older MetalSharp (which deleted the update) must be
 * restored from Steam's package/bins_webhelpers_*.zip.vz.* to match the
 * client manifest. */
static void test_steamwebhelper_update(const char* root) {
    char* home = join(root, "webhelper-update-home");
    char* steam = join(home, "prefix-steam/drive_c/Program Files (x86)/Steam");
    char* wrapper_source = strdup("../bundles/steamwebhelper.exe");
    char* wrapper_cache = join(home, "cache/steam/steamwebhelper.exe");
    char* src = join(root, "webhelper-update-src");
    char command[4096];
    uint32_t crc = 0, fresh_crc = 0;
    unsigned char* data;
    size_t lzma_length, zip_length;
    FILE* file;
    assert(home && steam && wrapper_source && wrapper_cache && src);
    if (access(wrapper_source, R_OK) != 0) {
        free(wrapper_source);
        wrapper_source = strdup("../../app/bundles/steamwebhelper.exe");
    }
    {
        char* cache = join(home, "cache/steam");
        assert(cache && ensure_directory(cache));
        free(cache);
    }
    assert(copy_file_path(wrapper_source, wrapper_cache) && steamwebhelper_wrapper_valid(wrapper_cache));

    /* Steam updated: a new full-size steamwebhelper.exe next to an older _real. */
    sized_fixture(steam, "bin/cef/cef.win64/steamwebhelper.exe", 150000, 'N');
    sized_fixture(steam, "bin/cef/cef.win64/steamwebhelper_real.exe", 140000, 'O');
    uint32_t updated_crc = 0;
    unsigned long long updated_size = fixture_size(steam, "bin/cef/cef.win64/steamwebhelper.exe", &updated_crc);
    deploy_steamwebhelper_wrapper(home, steam, false);
    assert(fixture_size(steam, "bin/cef/cef.win64/steamwebhelper_real.exe", &crc) == updated_size &&
           crc == updated_crc);
    {
        char* deployed = join(steam, "bin/cef/cef.win64/steamwebhelper.exe");
        assert(steamwebhelper_wrapper_valid(deployed));
        free(deployed);
    }

    /* Stale _real (the update was already deleted): restore from the package. */
    sized_fixture(src, "bin/cef/cef.win64/steamwebhelper.exe", 160000, 'F');
    unsigned long long fresh_size = fixture_size(src, "bin/cef/cef.win64/steamwebhelper.exe", &fresh_crc);
    snprintf(command, sizeof(command),
             "/usr/bin/tar -c --format zip -f '%s/wh.zip' -C '%s' bin/cef/cef.win64/steamwebhelper.exe && "
             "/usr/bin/tar -c --format zip --lzma -f '%s/wh.lzma' -C '%s' bin/cef/cef.win64/steamwebhelper.exe",
             root, src, root, src);
    assert(system(command) == 0);
    {
        char* zip_path = join(root, "wh.zip");
        char* lzma_path = join(root, "wh.lzma");
        unsigned long long zip_size = 0;
        uint32_t zip_crc = steam_crc32_file(zip_path, &zip_size);
        unsigned char footer[10];
        file = fopen(lzma_path, "rb");
        assert(file && fseek(file, 0, SEEK_END) == 0);
        lzma_length = (size_t)ftell(file);
        assert(lzma_length > 13 && fseek(file, 0, SEEK_SET) == 0);
        data = malloc(lzma_length);
        assert(data && fread(data, 1, lzma_length, file) == lzma_length);
        fclose(file);
        zip_length = (size_t)zip_size;
        footer[0] = (unsigned char)zip_crc;
        footer[1] = (unsigned char)(zip_crc >> 8);
        footer[2] = (unsigned char)(zip_crc >> 16);
        footer[3] = (unsigned char)(zip_crc >> 24);
        footer[4] = (unsigned char)zip_length;
        footer[5] = (unsigned char)(zip_length >> 8);
        footer[6] = (unsigned char)(zip_length >> 16);
        footer[7] = (unsigned char)(zip_length >> 24);
        footer[8] = 'z';
        footer[9] = 'v';
        char* vz = join(steam, "package/bins_webhelpers_win64.zip.vz.0123abcd_42");
        char* parent = join(steam, "package");
        assert(vz && parent && ensure_directory(parent));
        file = fopen(vz, "wb");
        assert(file);
        assert(fwrite("VZa\0\0\0\0", 1, 7, file) == 7);
        assert(fwrite(data, 1, 5, file) == 5);
        assert(fwrite(data + 13, 1, lzma_length - 13, file) == lzma_length - 13);
        assert(fwrite(footer, 1, sizeof(footer), file) == sizeof(footer));
        assert(fclose(file) == 0);
        free(data);
        free(vz);
        free(parent);
        free(zip_path);
        free(lzma_path);
    }
    snprintf(command, sizeof(command),
             "bin\\cef\\cef.win64\\tier0_s64.dll,887960;1791921020;1\r\n"
             "bin\\cef\\cef.win64\\steamwebhelper.exe,%llu;1791921020;%u\r\n",
             fresh_size, (unsigned)fresh_crc);
    fixture(steam, "package/steam_client_win64.installed", command);
    assert(refresh_stale_steamwebhelpers(home, steam));
    assert(fixture_size(steam, "bin/cef/cef.win64/steamwebhelper_real.exe", &crc) == fresh_size && crc == fresh_crc);
    assert(refresh_stale_steamwebhelpers(home, steam));

    /* No package carries the listed webhelper: report it, leave _real alone. */
    snprintf(command, sizeof(command), "bin\\cef\\cef.win64\\steamwebhelper.exe,%llu;1791921020;%u\r\n", fresh_size,
             (unsigned)(fresh_crc + 1));
    fixture(steam, "package/steam_client_win64.installed", command);
    assert(!refresh_stale_steamwebhelpers(home, steam));
    assert(fixture_size(steam, "bin/cef/cef.win64/steamwebhelper_real.exe", &crc) == fresh_size && crc == fresh_crc);

    free(home);
    free(steam);
    free(wrapper_source);
    free(wrapper_cache);
    free(src);
}

/* MetalSharp-Wine-x86_64.app runs Steam's own webhelper: a deployed wrapper is taken out, and a webhelper a Steam
 * update installed is kept over an older _real. */
static void test_x86_64_app_own_webhelper(const char* root) {
    pid_t child = fork(); /* what it sets stays out of the other tests */
    int status = 0;
    assert(child >= 0);
    if (child > 0) {
        assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
        return;
    }
    char* home = join(root, "own-webhelper-home");
    char* steam = join(home, "prefix-steam/drive_c/Program Files (x86)/Steam");
    char* real = join(steam, "bin/cef/cef.win64/steamwebhelper_real.exe");
    uint32_t crc = 0;
    fixture(home, "runtime/wine/.metalsharp-x86_64-app", "");
    setenv("METALSHARP_HOME", home, 1);
    sized_fixture(steam, "bin/cef/cef.win64/steamwebhelper.exe", 17408, 'W');
    sized_fixture(steam, "bin/cef/cef.win64/steamwebhelper_real.exe", 150000, 'S');
    fixture(steam, "bin/cef/cef.win64/.ms_wrapper_deployed", "deployed");
    sized_fixture(steam, "bin/cef/cef.win7x64/steamwebhelper.exe", 160000, 'N');
    sized_fixture(steam, "bin/cef/cef.win7x64/steamwebhelper_real.exe", 140000, 'O');
    ensure_steam_launch_ready(home, steam);
    assert(steamwebhelper_wrappers_ready(steam));
    assert(fixture_size(steam, "bin/cef/cef.win64/steamwebhelper.exe", &crc) == 150000);
    assert(access(real, F_OK) != 0);
    assert(fixture_size(steam, "bin/cef/cef.win7x64/steamwebhelper.exe", &crc) == 160000);
    _exit(0);
}

typedef struct {
    unsigned char bytes[2048];
    size_t length;
} vdf_buffer;

static void vdf_put(vdf_buffer* vdf, unsigned char type, const char* key) {
    size_t key_length = strlen(key) + 1;
    assert(vdf->length + 1 + key_length < sizeof(vdf->bytes));
    vdf->bytes[vdf->length++] = type;
    memcpy(vdf->bytes + vdf->length, key, key_length);
    vdf->length += key_length;
}

static void vdf_string(vdf_buffer* vdf, const char* key, const char* value) {
    size_t value_length = strlen(value) + 1;
    vdf_put(vdf, 0x01, key);
    assert(vdf->length + value_length < sizeof(vdf->bytes));
    memcpy(vdf->bytes + vdf->length, value, value_length);
    vdf->length += value_length;
}

static void vdf_int(vdf_buffer* vdf, const char* key, unsigned value) {
    vdf_put(vdf, 0x02, key);
    for (int i = 0; i < 4; i++)
        vdf->bytes[vdf->length++] = (unsigned char)(value >> (8 * i));
}

static void vdf_end(vdf_buffer* vdf) {
    vdf->bytes[vdf->length++] = 0x08;
}

/* Non-Steam games come from Wine Steam's binary shortcuts.vdf and start
 * through Steam by their 64-bit game id. */
/* The x86_64 runtime's D3DMetal: the newest GPTK 4.0 the runtime has, and GPTK 3.0's below macOS 27 */
static void test_d3dmetal_runtime_choice(const char* home) {
    char root[PATH_MAX];
    const char* saved = getenv("METALSHARP_HOST_MACOS");
    char* host = saved ? strdup(saved) : NULL;
    snprintf(root, sizeof(root), "%s/gptk-choice", home);
    setenv("METALSHARP_HOST_MACOS", "27", 1);
    assert(!strcmp(ms_d3dmetal_runtime(root), "runtime/d3dmetal-gptk4-beta2"));
    fixture(root, "runtime/d3dmetal-gptk4-beta3/external/D3DMetal.framework/D3DMetal", "beta3");
    assert(!strcmp(ms_d3dmetal_runtime(root), "runtime/d3dmetal-gptk4-beta3"));
    fixture(root, "runtime/d3dmetal-gptk4-beta4/external/D3DMetal.framework/D3DMetal", "beta4");
    fixture(root, "runtime/d3dmetal-gptk3/external/D3DMetal.framework/D3DMetal", "gptk3");
    assert(!strcmp(ms_d3dmetal_runtime(root), "runtime/d3dmetal-gptk4-beta4"));
    setenv("METALSHARP_HOST_MACOS", "26", 1);
    assert(!strcmp(ms_d3dmetal_runtime(root), "runtime/d3dmetal-gptk3"));
    if (host)
        setenv("METALSHARP_HOST_MACOS", host, 1);
    else
        unsetenv("METALSHARP_HOST_MACOS");
    free(host);
}

/* An installed MetalVR older than MetalSharp's release is replaced by it, whole, from an archive whose SHA-256
 * matches; a wrong archive leaves the old one, and a newer one or one marked to keep is not touched. */
static void test_metalvr_update(const char* root) {
    char home[PATH_MAX], command[PATH_MAX * 6], url[PATH_MAX], sha[128] = "", wanted[64];
    const char* release = ms_metalvr_release();
    char* text;
    FILE* pipe;
    snprintf(home, sizeof(home), "%s/metalvr-update", root);
    /* a release archive of the wanted version, and an installed 0.0.1 */
    snprintf(command, sizeof(command),
             "set -e; d='%s'; n=metalvr-%s-macos-arm64; mkdir -p \"$d/src/$n/bin\" \"$d/src/$n/lib/metalvr\" "
             "\"$d/src/$n/share\" \"$d/metalvr-runtime/bin\" \"$d/metalvr-runtime/lib/metalvr\" \"$d/metalvr\"; "
             "for f in metalvrd metalvr; do printf '#!/bin/sh\\n' > \"$d/src/$n/bin/$f\"; "
             "printf '#!/bin/sh\\n' > \"$d/metalvr-runtime/bin/$f\"; done; "
             "chmod +x \"$d/src/$n/bin/\"* \"$d/metalvr-runtime/bin/\"*; "
             "echo 'MetalVR %s (test)' > \"$d/src/$n/lib/metalvr/VERSION\"; echo new > \"$d/src/$n/share/mark\"; "
             "echo 'MetalVR 0.0.1 (old)' > \"$d/metalvr-runtime/lib/metalvr/VERSION\"; "
             "echo old > \"$d/metalvr-runtime/leftover\"; tar -czf \"$d/release.tar.gz\" -C \"$d/src\" \"$n\"",
             home, release, release);
    assert(system(command) == 0);
    snprintf(command, sizeof(command), "shasum -a 256 '%s/release.tar.gz' | cut -d' ' -f1", home);
    assert((pipe = popen(command, "r")) && fgets(sha, sizeof(sha), pipe));
    pclose(pipe);
    sha[strcspn(sha, "\n")] = '\0';
    snprintf(url, sizeof(url), "file://%s/release.tar.gz", home);
    snprintf(wanted, sizeof(wanted), "MetalVR %s (test)\n", release);

    assert(ms_metalvr_outdated(home));
    /* an archive that is not the release's: nothing changes */
    assert(!ms_metalvr_update_from(home, true, url, "0000000000000000000000000000000000000000000000000000000000000000"));
    text = read_hook_fixture(home, "metalvr-runtime/lib/metalvr/VERSION");
    assert(text && !strcmp(text, "MetalVR 0.0.1 (old)\n"));
    free(text);
    /* marked to keep: not outdated */
    fixture(home, "metalvr/keep-installed", "");
    assert(!ms_metalvr_outdated(home));
    snprintf(command, sizeof(command), "%s/metalvr/keep-installed", home);
    assert(unlink(command) == 0 && ms_metalvr_outdated(home));
    /* the update: the new one whole, nothing of the old */
    assert(ms_metalvr_update_from(home, true, url, sha) && !ms_metalvr_outdated(home));
    text = read_hook_fixture(home, "metalvr-runtime/lib/metalvr/VERSION");
    assert(text && !strcmp(text, wanted));
    free(text);
    assert(!read_hook_fixture(home, "metalvr-runtime/leftover"));
    text = read_hook_fixture(home, "metalvr-runtime/share/mark");
    assert(text && !strcmp(text, "new\n"));
    free(text);
    snprintf(command, sizeof(command), "%s/metalvr/update.lock", home);
    assert(access(command, F_OK) != 0);
    /* a newer one than MetalSharp's, as a build of one's own: left alone */
    fixture(home, "metalvr-runtime/lib/metalvr/VERSION", "MetalVR 99.0.0 (own)\n");
    assert(!ms_metalvr_outdated(home));
    fixture(home, "metalvr-runtime/lib/metalvr/VERSION", "something else\n");
    assert(!ms_metalvr_outdated(home));
}

/* #921: a backend whose own environment already has the route's D3DMetal folder (from an earlier launch) still
 * writes it to the game's launch.env: the Steam client that starts the game may have none. */
static void test_launch_env_has_d3dmetal_runtime(const char* root) {
    char home[PATH_MAX], prefix[PATH_MAX], game[PATH_MAX], path[PATH_MAX];
    char* text;
    pid_t child = fork(); /* what it sets stays out of the other tests */
    if (child != 0) {
        int status;
        assert(child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
        return;
    }
    snprintf(home, sizeof(home), "%s/d3dmetal-env", root);
    snprintf(prefix, sizeof(prefix), "%s/prefix-steam", home);
    snprintf(game, sizeof(game), "%s/game", home);
    fixture(home, "game/keep", "");
    set_direct_game_env(home, prefix, 1172710, "d3dmetal", "d3dmetal", NULL, game);
    if (getenv("D3DMETAL_RUNTIME_DIR")) { /* the x86_64 runtime; MetalSharp Wine's loader finds its own */
        assert(ms_steam_write_game_launch_env(home, 1172710, "d3dmetal", game, NULL));
        snprintf(path, sizeof(path), "%s/.metalsharp/launch.env", game);
        text = read_text(path, 65536);
        assert(text && strstr(text, "\nD3DMETAL_RUNTIME_DIR=") && strstr(text, "\nD3DMETAL_FRAMEWORK_PATH="));
        free(text);
    }
    _exit(0);
}

/* Dune: Awakening (#921, #922): the program Steam starts, not BattlEye's service; its own -nobattleye option; and on
 * D3DMetal, Engine.ini turns Nanite and frame generation off, lines that go again on another lane. */
static void test_dune_awakening_rule(const char* root) {
    char home[PATH_MAX], game[PATH_MAX], config[PATH_MAX];
    char *found, *text, *argv[8];
    size_t argc = 0;
    snprintf(home, sizeof(home), "%s/dune", root);
    snprintf(game, sizeof(game), "%s/game", home);
    executable_fixture(home, "game/DuneSandbox/Binaries/Win64/BattlEye/BEService_x64.exe");
    executable_fixture(home, "game/DuneSandbox/Binaries/Win64/DuneSandbox_BE.exe");
    executable_fixture(home, "game/DuneSandbox.exe");
    found = preferred_steam_game_executable(game, 1172710, "d3dmetal");
    assert(found && strlen(found) > 21 && !strcmp(found + strlen(found) - 21, "/game/DuneSandbox.exe"));
    free(found);
    assert(executable_helper_name("BEService_x64.exe") && executable_helper_name("DuneSandbox_BE.exe"));
    assert(!executable_helper_name("DuneSandbox.exe") && !executable_helper_name("Cube.exe"));
    build_launch_args(1172710, "d3dmetal", argv, &argc, sizeof(argv) / sizeof(argv[0]));
    assert(argc == 1 && !strcmp(argv[0], "-nobattleye"));

    /* no Engine.ini yet: the section alone, and it goes with its lines */
    fixture(home, "prefix-steam/drive_c/users/steamuser/AppData/Local/keep", "");
    snprintf(config, sizeof(config), "prefix-steam/drive_c/users/steamuser/%s/Engine.ini", DUNE_AWAKENING_CONFIG_PATH);
    assert(apply_dune_awakening_engine_ini(home, "d3dmetal"));
    text = read_hook_fixture(home, config);
    assert(text && !strcmp(text, "[SystemSettings]\nr.Nanite=0\nr.XeFG.Enabled=0\nr.FidelityFX.FI.Enabled=0\n"
                                 "r.Streamline.DLSSG.Enable=0\n"));
    free(text);
    assert(apply_dune_awakening_engine_ini(home, "dxmt"));
    assert(!read_hook_fixture(home, config));

    /* a file with the player's settings keeps them; a second launch adds nothing */
    fixture(home, config, "[Core.System]\nPaths=x\n\n[SystemSettings]\nr.Nanite=0\nr.Foo=10\n");
    assert(apply_dune_awakening_engine_ini(home, "d3dmetal") && apply_dune_awakening_engine_ini(home, "d3dmetal"));
    text = read_hook_fixture(home, config);
    assert(text && !strcmp(text, "[Core.System]\nPaths=x\n\n[SystemSettings]\nr.Nanite=0\nr.Foo=10\n\n"
                                 "[SystemSettings]\nr.XeFG.Enabled=0\nr.FidelityFX.FI.Enabled=0\n"
                                 "r.Streamline.DLSSG.Enable=0\n"));
    free(text);
    assert(apply_dune_awakening_engine_ini(home, "vkd3d"));
    text = read_hook_fixture(home, config);
    assert(text && !strcmp(text, "[Core.System]\nPaths=x\n\n[SystemSettings]\nr.Foo=10\n\n[SystemSettings]\n"));
    free(text);
}

static void test_steam_shortcuts(void) {
    static const char steamapps[] = "/prefix/drive_c/Program Files (x86)/Steam/steamapps";
    vdf_buffer vdf = {{0}, 0};
    ms_steam_shortcut* shortcuts = NULL;
    size_t count = 0;
    char url[96];
    vdf_put(&vdf, 0x00, "shortcuts");
    vdf_put(&vdf, 0x00, "0");
    vdf_int(&vdf, "appid", 3039101758u);
    vdf_string(&vdf, "AppName", "Soma");
    vdf_string(&vdf, "Exe", "\"Z:\\Volumes\\AverySSD\\SOMA\\Soma.exe\"");
    vdf_string(&vdf, "StartDir", "\"Z:\\Volumes\\AverySSD\\SOMA\\\"");
    vdf_string(&vdf, "LaunchOptions", "");
    vdf_int(&vdf, "IsHidden", 0);
    vdf_put(&vdf, 0x0A, "LastPlayTimeHigh");
    for (int i = 0; i < 8; i++)
        vdf.bytes[vdf.length++] = 0;
    vdf_put(&vdf, 0x00, "tags");
    vdf_string(&vdf, "0", "favorite");
    vdf_end(&vdf);
    vdf_end(&vdf);
    vdf_put(&vdf, 0x00, "1");
    vdf_int(&vdf, "appid", 4200861916u);
    vdf_string(&vdf, "AppName", "Hidden");
    vdf_string(&vdf, "Exe", "\"Z:\\hidden.exe\"");
    vdf_int(&vdf, "IsHidden", 1);
    vdf_end(&vdf);
    vdf_end(&vdf);
    vdf_end(&vdf);

    assert(ms_steam_shortcuts_parse(vdf.bytes, vdf.length, steamapps, &shortcuts, &count) == 1 && count == 1);
    assert(shortcuts[0].appid == 3039101758u && !strcmp(shortcuts[0].name, "Soma"));
    assert(!strcmp(shortcuts[0].executable, "/prefix/dosdevices/z:/Volumes/AverySSD/SOMA/Soma.exe"));
    assert(shortcuts[0].start_dir && !strcmp(shortcuts[0].start_dir, "/prefix/dosdevices/z:/Volumes/AverySSD/SOMA/"));
    ms_steam_shortcuts_free(shortcuts, count);
    free(shortcuts);

    /* Truncated in the middle of an entry: nothing half-parsed comes back. */
    shortcuts = NULL;
    count = 0;
    assert(ms_steam_shortcuts_parse(vdf.bytes, 40, steamapps, &shortcuts, &count) == 0 && count == 0);
    free(shortcuts);
    assert(ms_steam_shortcuts_parse((const unsigned char*)"\0nope\0\b\b", 8, steamapps, &shortcuts, &count) == 0);

    assert(ms_steam_appid_is_shortcut(3039101758u) && !ms_steam_appid_is_shortcut(400));
    assert(format_steam_run_url(url, sizeof(url), 3039101758u, "ignored") &&
           !strcmp(url, "steam://rungameid/13052842659859660800"));
    assert(format_steam_run_url(url, sizeof(url), 400, NULL) && !strcmp(url, "steam://run/400"));
}

static void test_wine_steam_logon_log(const char* root) {
    static const char log[] = "prefix-steam/drive_c/Program Files (x86)/Steam/logs/connection_log.txt";
    static const char earlier_session[] =
        "[2026-10-27 20:16:52] [Logged On, 4, 7] [U:1:1] RecvMsgClientLogOnResponse() : processing complete\n"
        "[2026-10-27 20:21:30] [Logged Off, 4, 0] [U:1:1] Log session ended\n\n\n"
        "[2026-10-27 22:58:34] Client version: 1792618285\n"
        "[2026-10-27 22:58:50] [Logging On, 4, 7] [U:1:1] Using JWT\n";
    char* home = join(root, "steam-logon-home");
    char bytes[sizeof(earlier_session) + 128];
    struct tm started_tm = {
        .tm_year = 2026 - 1900, .tm_mon = 9, .tm_mday = 27, .tm_hour = 22, .tm_min = 58, .tm_sec = 31, .tm_isdst = -1};
    time_t started = mktime(&started_tm);
    assert(!wine_steam_logged_on_since(home, started));
    /* A logon from the previous Steam session does not count. */
    fixture(home, log, earlier_session);
    assert(!wine_steam_logged_on_since(home, started));
    snprintf(bytes, sizeof(bytes), "%s%s", earlier_session,
             "[2026-10-27 22:58:51] [Logged On, 4, 7] [U:1:1] RecvMsgClientLogOnResponse() : processing complete\n");
    fixture(home, log, bytes);
    assert(wine_steam_logged_on_since(home, started));
    free(home);
}

static void test_wine_sdl_link(const char* root) {
    char* home = join(root, "sdl-link-home");
    char* link_path = join(home, "runtime/wine/lib/libSDL2-2.0.0.dylib");
    char target[PATH_MAX];
    ssize_t length;
    struct stat st;

    /* No Wine runtime or no bundled SDL2: nothing to do, and not an error. */
    assert(ms_setup_wine_sdl_ensure(home));
    fixture(home, "runtime/wine/lib/libz.dylib", "z");
    assert(ms_setup_wine_sdl_ensure(home));
    assert(lstat(link_path, &st) != 0);

    fixture(home, "runtime/shims/libSDL2-2.0.0.dylib", "sdl");
    assert(ms_setup_wine_sdl_ensure(home));
    length = readlink(link_path, target, sizeof(target) - 1);
    assert(length > 0);
    target[length] = '\0';
    assert(!strcmp(target, "../../shims/libSDL2-2.0.0.dylib"));
    assert(stat(link_path, &st) == 0 && S_ISREG(st.st_mode));
    assert(ms_setup_wine_sdl_ensure(home));

    /* A dangling link is replaced; a runtime-provided SDL2 is left alone. */
    assert(unlink(link_path) == 0);
    assert(symlink("../../missing/libSDL2-2.0.0.dylib", link_path) == 0);
    assert(ms_setup_wine_sdl_ensure(home));
    length = readlink(link_path, target, sizeof(target) - 1);
    assert(length > 0);
    target[length] = '\0';
    assert(!strcmp(target, "../../shims/libSDL2-2.0.0.dylib"));
    assert(unlink(link_path) == 0);
    fixture(home, "runtime/wine/lib/libSDL2-2.0.0.dylib", "runtime sdl");
    assert(ms_setup_wine_sdl_ensure(home));
    assert(lstat(link_path, &st) == 0 && S_ISREG(st.st_mode));

    free(link_path);
    free(home);
}

static bool dxmt_conf_has(const char* home, const char* line) {
    char path[PATH_MAX];
    char text[4096];
    size_t length;
    FILE* file;
    snprintf(path, sizeof(path), "%s/runtime/wine/etc/mullion.conf", home);
    file = fopen(path, "rb");
    if (!file)
        return false;
    length = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[length] = '\0';
    return strstr(text, line) != NULL;
}

/* MetalFX off reaches WineMetalGL through mullion.conf (dxmt.conf before) (factor 1.00), and the
 * environment the Steam client hands its games carries no factor and no
 * DXMT_METALFX_SPATIAL_SWAPCHAIN=0, so a later toggle still applies. */
/* Upgrading to macOS 27 can leave Rosetta uninstalled: the backend reinstalls it when the macOS
 * major version reaches 27 or changes there, even if Rosetta looks installed. */
static int rosetta_installs(const char* home) {
    char* text = read_hook_fixture(home, "rosetta-installs");
    int count = text ? (int)strlen(text) : 0;
    free(text);
    return count;
}

static void rosetta_case(const char* macos, bool arm64, bool expect_run, const char* expect_recorded) {
    char* recorded;
    assert(setenv("METALSHARP_ROSETTA_HOST_MACOS", macos, 1) == 0);
    assert(setenv("METALSHARP_ROSETTA_HOST_ARM64", arm64 ? "1" : "0", 1) == 0);
    assert(ms_rosetta_after_macos_upgrade(getenv("ROSETTA_TEST_HOME")) == expect_run);
    recorded = read_hook_fixture(getenv("ROSETTA_TEST_HOME"), "config/rosetta-macos");
    assert(expect_recorded ? recorded && atoi(recorded) == atoi(expect_recorded) : recorded == NULL);
    free(recorded);
}

static void test_rosetta_after_macos_upgrade(const char* root) {
    char* home = join(root, "rosetta");
    char* installer = join(home, "softwareupdate");
    char script[PATH_MAX * 2];
    /* Counts its runs; fails while rosetta-offline exists. */
    snprintf(script, sizeof(script),
             "#!/bin/sh\n[ \"$1 $2\" = \"--install-rosetta --agree-to-license\" ] || exit 2\n"
             "printf x >> '%s/rosetta-installs'\n[ ! -e '%s/rosetta-offline' ]\n",
             home, home);
    fixture(root, "rosetta/softwareupdate", script);
    assert(chmod(installer, 0700) == 0);
    assert(setenv("METALSHARP_ROSETTA_INSTALLER", installer, 1) == 0);
    assert(setenv("ROSETTA_TEST_HOME", home, 1) == 0);

    /* Setup not done yet: it installs Rosetta itself, so only the version is remembered. */
    fixture(root, "rosetta/setup.json", "{\"completed\":false}");
    rosetta_case("27.0", true, false, "27");
    assert(rosetta_installs(home) == 0);

    /* A completed install on macOS 26 records it; the upgrade to 27 reinstalls once. */
    fixture(root, "rosetta/setup.json", "{\"completed\":true}");
    fixture(root, "rosetta/config/rosetta-macos", "0\n");
    rosetta_case("26.4", true, false, "26");
    rosetta_case("27.0.1", true, true, "27");
    assert(rosetta_installs(home) == 1);
    rosetta_case("27.2", true, false, "27");
    assert(rosetta_installs(home) == 1);

    /* A failed install (offline) keeps the old version, so the next start tries again. */
    fixture(root, "rosetta/rosetta-offline", "");
    rosetta_case("28.0", true, true, "27");
    assert(rosetta_installs(home) == 2);
    {
        char* offline = join(home, "rosetta-offline");
        assert(unlink(offline) == 0);
        free(offline);
    }
    rosetta_case("28.0", true, true, "28");
    assert(rosetta_installs(home) == 3);

    /* An install from before this check (nothing recorded) that is already on 27 reinstalls once. */
    {
        char* state = join(home, "config/rosetta-macos");
        assert(unlink(state) == 0);
        free(state);
    }
    rosetta_case("27.2", true, true, "27");
    assert(rosetta_installs(home) == 4);

    /* Intel Macs have no Rosetta. */
    rosetta_case("28.0", false, false, "27");
    assert(rosetta_installs(home) == 4);

    unsetenv("METALSHARP_ROSETTA_INSTALLER");
    unsetenv("METALSHARP_ROSETTA_HOST_MACOS");
    unsetenv("METALSHARP_ROSETTA_HOST_ARM64");
    unsetenv("ROSETTA_TEST_HOME");
    free(installer);
    free(home);
}

/* x87 acceleration: the hero card's toggle (x87Acceleration) gives every route, and launches with no
 * route (Sharp Library apps on Wine), ROSETTA_X87_PATH; D3D9 has it either way. */
static void x87_config(const char* home, bool enabled) {
    char body[64];
    int status = 0;
    char* response;
    snprintf(body, sizeof(body), "{\"x87Acceleration\":%s}", enabled ? "true" : "false");
    response = ms_config_set_json(home, (const unsigned char*)body, strlen(body), &status);
    assert(response && status == 200 &&
           strstr(response, enabled ? "\"x87Acceleration\":true" : "\"x87Acceleration\":false"));
    free(response);
    assert(ms_config_x87_enabled(home) == enabled);
}

static void test_x87_route_env(const char* root) {
    static const char* const routes[] = {"dxmt", "vkd3d", "d3dmetal", "wine_bare", "d3d9"};
    char* home = join(root, "x87");
    char* sidecar = join(home, "runtime/wine/bin/x87sidecar");
    char expected[PATH_MAX];
    executable_fixture(root, "x87/runtime/wine/bin/x87sidecar");
    snprintf(expected, sizeof(expected), "%s", sidecar);
    /* Off by default: only D3D9 gets the sidecar. */
    assert(!ms_config_x87_enabled(home));
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        ms_steam_apply_graphics_route(home, routes[i]);
        if (!strcmp(routes[i], "d3d9"))
            assert(getenv("ROSETTA_X87_PATH") && !strcmp(getenv("ROSETTA_X87_PATH"), expected));
        else
            assert(!getenv("ROSETTA_X87_PATH"));
    }
    ms_steam_apply_launch_preferences(home);
    assert(!getenv("ROSETTA_X87_PATH"));
    /* On: every route, and a launch with no route. */
    x87_config(home, true);
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        ms_steam_apply_graphics_route(home, routes[i]);
        assert(getenv("ROSETTA_X87_PATH") && !strcmp(getenv("ROSETTA_X87_PATH"), expected));
    }
    unsetenv("ROSETTA_X87_PATH");
    ms_steam_apply_launch_preferences(home);
    assert(getenv("ROSETTA_X87_PATH") && !strcmp(getenv("ROSETTA_X87_PATH"), expected));
    /* Off again clears it, even after a D3D9 launch set it. */
    x87_config(home, false);
    ms_steam_apply_graphics_route(home, "d3d9");
    ms_steam_apply_graphics_route(home, "dxmt");
    assert(!getenv("ROSETTA_X87_PATH"));
    /* No sidecar in the runtime: nothing to point Rosetta at. */
    x87_config(home, true);
    assert(unlink(sidecar) == 0);
    ms_steam_apply_graphics_route(home, "dxmt");
    assert(!getenv("ROSETTA_X87_PATH"));
    free(sidecar);
    free(home);
}

static void test_metalfx_route_env(const char* home) {
    static const char on_175[] = "{\"enabled\":true,\"factor\":1.75}";
    static const char off[] = "{\"enabled\":false}";
    static const char on[] = "{\"enabled\":true}";
    static const char on_2[] = "{\"enabled\":true,\"factor\":2.0}";
    char* response;
    /* Off until it is turned on. */
    ms_steam_apply_graphics_route(home, "dxmt");
    assert(!getenv("DXMT_METALFX_SPATIAL_SWAPCHAIN"));
    assert(dxmt_conf_has(home, "d3d11.metalSpatialUpscaleFactor = 1.00"));
    response = ms_metalfx_set_json(home, (const unsigned char*)on_2, strlen(on_2));
    assert(response && strstr(response, "\"ok\":true"));
    free(response);
    ms_steam_apply_graphics_route(home, "dxmt");
    assert(getenv("DXMT_METALFX_SPATIAL_SWAPCHAIN") && !strcmp(getenv("DXMT_METALFX_SPATIAL_SWAPCHAIN"), "1"));
    assert(!strstr(getenv("DXMT_CONFIG"), "metalSpatialUpscaleFactor"));
    assert(dxmt_conf_has(home, "d3d11.metalSpatialUpscaleFactor = 2.00"));
    response = ms_metalfx_set_json(home, (const unsigned char*)on_175, strlen(on_175));
    assert(response && strstr(response, "\"ok\":true"));
    free(response);
    assert(dxmt_conf_has(home, "d3d11.metalSpatialUpscaleFactor = 1.75"));
    response = ms_metalfx_set_json(home, (const unsigned char*)off, strlen(off));
    assert(response && strstr(response, "\"conf_factor\":1,"));
    free(response);
    assert(dxmt_conf_has(home, "d3d11.metalSpatialUpscaleFactor = 1.00"));
    ms_steam_apply_graphics_route(home, "dxmt");
    assert(!getenv("DXMT_METALFX_SPATIAL_SWAPCHAIN"));
    assert(!strstr(getenv("DXMT_CONFIG"), "metalSpatialUpscaleFactor"));
    response = ms_metalfx_set_json(home, (const unsigned char*)on, strlen(on));
    assert(response && strstr(response, "\"factor\":1.75"));
    free(response);
    assert(dxmt_conf_has(home, "d3d11.metalSpatialUpscaleFactor = 1.75"));
    /* A mullion.conf left at a factor while MetalFX is off (before this fix) is
     * corrected when a route is applied. */
    response = ms_metalfx_set_json(home, (const unsigned char*)off, strlen(off));
    free(response);
    {
        char path[PATH_MAX];
        FILE* file;
        snprintf(path, sizeof(path), "%s/runtime/wine/etc/mullion.conf", home);
        file = fopen(path, "wb");
        assert(file);
        fputs("d3d11.metalSpatialUpscaleFactor = 1.75\nd3d11.preferredMaxFrameRate = 60\n", file);
        fclose(file);
    }
    ms_steam_apply_graphics_route(home, "vkd3d");
    assert(dxmt_conf_has(home, "d3d11.metalSpatialUpscaleFactor = 1.00"));
    /* That mullion.conf's D3D11 limit alone is the default a runtime ships, not the user's: no limit, for D3D11
     * and D3D12 alike. */
    assert(ms_frame_rate_limit(home, "dxmt") == 0);
    assert(dxmt_conf_has(home, "d3d11.preferredMaxFrameRate = 0"));
    assert(dxmt_conf_has(home, "d3d12.preferredMaxFrameRate = 0"));
    response = ms_metalfx_set_json(home, (const unsigned char*)on, strlen(on));
    free(response);
    /* A limit the user sets reaches both, and the next launch writes it into the other runtime's mullion.conf
     * (its own default, here) after a switch. */
    {
        static const char limit30[] = "{\"pipeline\":\"dxmt\",\"fps\":30}";
        static const char off_limit[] = "{\"pipeline\":\"dxmt\",\"fps\":0}";
        char path[PATH_MAX];
        int status = 0;
        FILE* file;
        response = ms_frame_rate_set_json(home, (const unsigned char*)limit30, strlen(limit30), &status);
        assert(status == 200 && response && strstr(response, "\"dxmt\":30"));
        free(response);
        assert(dxmt_conf_has(home, "d3d11.preferredMaxFrameRate = 30"));
        assert(dxmt_conf_has(home, "d3d12.preferredMaxFrameRate = 30"));
        snprintf(path, sizeof(path), "%s/runtime/wine/etc/mullion.conf", home);
        file = fopen(path, "wb");
        assert(file);
        fputs("d3d11.metalSpatialUpscaleFactor = 1.00\nd3d11.preferredMaxFrameRate = 60\n", file);
        fclose(file);
        assert(ms_frame_rate_limit(home, "dxmt") == 30);
        ms_steam_apply_graphics_route(home, "dxmt");
        assert(dxmt_conf_has(home, "d3d11.preferredMaxFrameRate = 30"));
        assert(dxmt_conf_has(home, "d3d12.preferredMaxFrameRate = 30"));
        assert(!dxmt_conf_has(home, "= 60"));
        /* Off is none for both, whatever the runtime shipped. */
        response = ms_frame_rate_set_json(home, (const unsigned char*)off_limit, strlen(off_limit), &status);
        assert(status == 200);
        free(response);
        file = fopen(path, "wb");
        assert(file);
        fputs("d3d11.preferredMaxFrameRate = 60\n", file);
        fclose(file);
        ms_steam_apply_graphics_route(home, "dxmt");
        assert(dxmt_conf_has(home, "d3d11.preferredMaxFrameRate = 0"));
        assert(dxmt_conf_has(home, "d3d12.preferredMaxFrameRate = 0"));
    }
}

/* Counter-Strike 2 on D3DMetal starts without MetalSharp Wine's fullscreen cursor confinement, which leaves it no
 * mouse movement in a match; other lanes and games keep it. */
static void test_cs2_d3dmetal_cursor(const char* home) {
    char prefix[PATH_MAX];
    snprintf(prefix, sizeof(prefix), "%s/prefix-steam", home);
    unsetenv("METALSHARP_CONFINE_CURSOR");
    set_direct_game_env(home, prefix, 730, "d3dmetal", "d3dmetal", NULL, NULL);
    assert(getenv("METALSHARP_CONFINE_CURSOR") && !strcmp(getenv("METALSHARP_CONFINE_CURSOR"), "0"));
    unsetenv("METALSHARP_CONFINE_CURSOR");
    set_direct_game_env(home, prefix, 730, "dxmt", "dxmt", NULL, NULL);
    assert(!getenv("METALSHARP_CONFINE_CURSOR"));
    set_direct_game_env(home, prefix, 570, "d3dmetal", "d3dmetal", NULL, NULL);
    assert(!getenv("METALSHARP_CONFINE_CURSOR"));
}

/* AION 2 and God of War Ragnarök run without Steam's overlay on every MetalSharp Wine lane, their other overrides kept;
 * Steam starts them too, so it is in their launch.env. Other games keep the overlay. */
static void test_steam_overlay_off(const char* root) {
    static const unsigned without[] = {3393110, 2322010};
    static const char* const lanes[] = {"dxmt", "d3dmetal", "vkd3d"};
    char home[PATH_MAX], prefix[PATH_MAX], path[PATH_MAX];
    char* text;
    FILE* file;
    pid_t child = fork(); /* what it sets stays out of the other tests */
    int status = 0;
    assert(child >= 0);
    if (child > 0) {
        assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
        return;
    }
    snprintf(home, sizeof(home), "%s/bottle-steam-overlay", root);
    snprintf(prefix, sizeof(prefix), "%s/prefix-steam", home);
    snprintf(path, sizeof(path), "mkdir -p '%s/runtime/wine' '%s' '%s/game'", home, prefix, home);
    assert(system(path) == 0);
    snprintf(path, sizeof(path), "%s/runtime/wine/.metalsharp-x86_64-app", home);
    assert((file = fopen(path, "w")));
    fclose(file);
    setenv("METALSHARP_HOME", home, 1);
    for (size_t l = 0; l < sizeof(lanes) / sizeof(lanes[0]); l++) {
        const char* overrides;
        for (size_t i = 0; i < sizeof(without) / sizeof(without[0]); i++) {
            set_direct_game_env(home, prefix, without[i], lanes[l], lanes[l], NULL, NULL);
            overrides = getenv("WINEDLLOVERRIDES");
            assert(overrides && strstr(overrides, "msvcp140") &&
                   strstr(overrides, ";gameoverlayrenderer64,gameoverlayrenderer=d"));
        }
        set_direct_game_env(home, prefix, 570, lanes[l], lanes[l], NULL, NULL);
        overrides = getenv("WINEDLLOVERRIDES");
        assert(overrides && !strstr(overrides, "gameoverlayrenderer"));
    }
    /* the Steam Deck path is God of War's alone */
    unsetenv("SteamDeck");
    set_direct_game_env(home, prefix, 3393110, "dxmt", "dxmt", NULL, NULL);
    assert(!getenv("SteamDeck"));
    set_direct_game_env(home, prefix, 570, "dxmt", "dxmt", NULL, NULL);

    snprintf(prefix, sizeof(prefix), "%s/game", home);
    snprintf(path, sizeof(path), "%s/game/AION2.exe", home);
    assert(ms_steam_write_game_launch_env(home, 3393110, "dxmt", prefix, path));
    snprintf(path, sizeof(path), "%s/game/.metalsharp/launch.env", home);
    text = read_bounded_file(path);
    assert(text && strstr(text, ";gameoverlayrenderer64,gameoverlayrenderer=d\n"));
    free(text);
    _exit(0);
}

/* SteamVR's programs are in bin/win64, not beside its starter's folder: its launch.env is in both, with what its
 * compositor needs of Mullion while MetalVR is installed. Another game's bin/win64 gets none. */
static void test_steamvr_launch_env(const char* root) {
    static const unsigned ids[] = {250820, 570};
    char home[PATH_MAX], path[PATH_MAX], command[PATH_MAX * 4];
    pid_t child = fork(); /* what it sets stays out of the other tests */
    if (child != 0) {
        int status;
        assert(child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
        return;
    }
    snprintf(home, sizeof(home), "%s/steamvr", root);
    snprintf(command, sizeof(command),
             "mkdir -p '%s/250820/bin/win64' '%s/570/bin/win64' '%s/metalvr-runtime/bin' && "
             "touch '%s/metalvr-runtime/bin/metalvrd' && chmod +x '%s/metalvr-runtime/bin/metalvrd'",
             home, home, home, home, home);
    assert(system(command) == 0);
    unsetenv("MULLION_METALVR"); /* as a Steam started before MetalVR was installed has it */
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        char game[PATH_MAX];
        char* text;
        snprintf(game, sizeof(game), "%s/%u", home, ids[i]);
        assert(ms_steam_write_game_launch_env(home, ids[i], "dxmt", game, NULL));
        snprintf(path, sizeof(path), "%s/.metalsharp/launch.env", game);
        text = read_bounded_file(path);
        assert(text && strstr(text, "\nMULLION_METALVR=1\n"));
        free(text);
        snprintf(path, sizeof(path), "%s/bin/win64/.metalsharp/launch.env", game);
        assert((access(path, F_OK) == 0) == (ids[i] == 250820));
        if (ids[i] == 250820) {
            text = read_bounded_file(path);
            assert(text && strstr(text, "\nMULLION_METALVR=1\n") && strstr(text, "\nGRAPHICS_BACKEND=dxmt\n"));
            free(text);
        }
    }
    _exit(0);
}

/* A game with RTX Remix in its folder (Portal with RTX keeps it in bin): the program started is the game, not Remix's
 * own; Remix reads the game's dxvk.conf and writes its logs where it does by itself; on the fex build it runs without
 * Steam's overlay. */
static void test_rtx_remix_game(const char* root) {
    static const char* const lanes[] = {"dxmt", "vkd3d"};
    static const char* const files[] = {"bin/NvRemixLauncher32.exe", "bin/.trex/NvRemixBridge.exe",
                                        "bin/.trex_arm64/NvRemixBridge.exe"};
    char home[PATH_MAX], prefix[PATH_MAX], game[PATH_MAX], path[PATH_MAX], command[PATH_MAX * 4];
    char* found;
    char* text;
    FILE* file;
    pid_t child = fork(); /* what it sets stays out of the other tests */
    int status = 0;
    assert(child >= 0);
    if (child > 0) {
        assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
        return;
    }
    snprintf(home, sizeof(home), "%s/bottle-rtx-remix", root);
    snprintf(prefix, sizeof(prefix), "%s/prefix-steam", home);
    snprintf(game, sizeof(game), "%s/game", home);
    snprintf(command, sizeof(command), "mkdir -p '%s/runtime/wine' '%s' '%s/bin/.trex' '%s/bin/.trex_arm64'", home,
             prefix, game, game);
    assert(system(command) == 0);
    snprintf(path, sizeof(path), "%s/runtime/wine/.metalsharp-x86_64-app", home);
    assert((file = fopen(path, "w")));
    fclose(file);
    setenv("METALSHARP_HOME", home, 1);

    /* Remix's programs alone are no game */
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        snprintf(path, sizeof(path), "%s/%s", game, files[i]);
        assert((file = fopen(path, "w")));
        fclose(file);
    }
    assert(!ms_game_find_executable_in_directory(game));
    snprintf(path, sizeof(path), "%s/hl2.exe", game);
    assert((file = fopen(path, "w")));
    fclose(file);
    found = ms_game_find_executable_in_directory(game);
    assert(found && !strcmp(found, path));
    free(found);
    found = preferred_steam_game_executable(game, 2012840, "vkd3d");
    assert(found && !strcmp(found, path));
    free(found);

    for (size_t l = 0; l < sizeof(lanes) / sizeof(lanes[0]); l++) {
        const char* overrides;
        set_direct_game_env(home, prefix, 2012840, lanes[l], lanes[l], NULL, game);
        assert(!getenv("DXVK_CONFIG_FILE") && !getenv("DXVK_LOG_PATH"));
        assert(getenv("METALSHARP_VULKAN_DLSS") && !strcmp(getenv("METALSHARP_VULKAN_DLSS"), "1"));
        assert(getenv("RTX_SPARSE_RENDERING_ENABLE") && !strcmp(getenv("RTX_SPARSE_RENDERING_ENABLE"), "0"));
        overrides = getenv("WINEDLLOVERRIDES");
        assert(ms_wine_is_fex() == (overrides && strstr(overrides, "gameoverlayrenderer64,gameoverlayrenderer=d")));
    }
    /* a game Steam starts does not take them from the Steam client either */
    unsetenv("METALSHARP_VULKAN_DLSS"); /* the file holds what differs from here */
    unsetenv("RTX_SPARSE_RENDERING_ENABLE");
    assert(ms_steam_write_game_launch_env(home, 2012840, "vkd3d", game, path));
    snprintf(path, sizeof(path), "%s/.metalsharp/launch.env", game);
    text = read_bounded_file(path);
    assert(text && strstr(text, "\n-DXVK_CONFIG_FILE\n") && strstr(text, "\n-DXVK_LOG_PATH\n"));
    assert(strstr(text, "\nMETALSHARP_VULKAN_DLSS=1\n") && strstr(text, "\nRTX_SPARSE_RENDERING_ENABLE=0\n"));
    free(text);

    /* without Remix the lane's files stay */
    snprintf(command, sizeof(command), "mkdir -p '%s/other'", home);
    assert(system(command) == 0);
    snprintf(path, sizeof(path), "%s/other", home);
    set_direct_game_env(home, prefix, 570, "vkd3d", "vkd3d", NULL, path);
    assert(getenv("DXVK_CONFIG_FILE") && getenv("DXVK_LOG_PATH"));
    assert(!getenv("METALSHARP_VULKAN_DLSS") && !getenv("RTX_SPARSE_RENDERING_ENABLE"));
    _exit(0);
}

/* Age of Empires II: Definitive Edition runs without WineMetalGL's display mode emulation
 * (WINEMETALGL_EMULATE_MODES=0) on every lane and keeps WineMetalGL's opengl32; other games keep the emulation,
 * and AoE2's setting does not carry into the next game the backend sets up. */
static void test_aoe2_no_mode_emulation(const char* home) {
    char prefix[PATH_MAX];
    snprintf(prefix, sizeof(prefix), "%s/prefix-steam", home);
    unsetenv("WINEMETALGL_EMULATE_MODES");
    unsetenv("OPENGL_BACKEND");
    set_direct_game_env(home, prefix, 813780, "dxmt", "dxmt", NULL, NULL);
    assert(getenv("WINEMETALGL_EMULATE_MODES") && !strcmp(getenv("WINEMETALGL_EMULATE_MODES"), "0"));
    assert(!getenv("OPENGL_BACKEND"));
    set_direct_game_env(home, prefix, 813780, "d3dmetal", "d3dmetal", NULL, NULL);
    assert(getenv("WINEMETALGL_EMULATE_MODES") && !strcmp(getenv("WINEMETALGL_EMULATE_MODES"), "0"));
    set_direct_game_env(home, prefix, 570, "dxmt", "dxmt", NULL, NULL);
    assert(!getenv("WINEMETALGL_EMULATE_MODES"));
}

/* The backend keeps no process-wide SIGCHLD reaper, which would take the children popen waits for. MetalSharp Wine's
 * version is read that way, so with a reaper the switch to FEX found no runtime to install ("this MetalSharp does not
 * carry MetalSharp-Wine.app") though one was downloaded (issue 811). */
static void test_no_sigchld_reaper(const char* root) {
    char home[PATH_MAX], path[PATH_MAX], downloaded[PATH_MAX];
    struct sigaction action;
    char* found;
    FILE* file;
    snprintf(home, sizeof(home), "%s/bottle-child-waits", root);
    snprintf(path, sizeof(path), "mkdir -p '%s/downloads/MetalSharp-Wine.app/Contents' '%s/resources'", home, home);
    assert(system(path) == 0);
    snprintf(downloaded, sizeof(downloaded), "%s/downloads/MetalSharp-Wine.app", home);
    snprintf(path, sizeof(path), "%s/Contents/Info.plist", downloaded);
    assert((file = fopen(path, "w")));
    fprintf(file,
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\"><dict>"
            "<key>CFBundleShortVersionString</key><string>%s</string></dict></plist>\n",
            ms_wine_release_version());
    assert(fclose(file) == 0);

    assert(sigaction(SIGCHLD, NULL, &action) == 0 && action.sa_handler == SIG_DFL);
    assert(setenv("METALSHARP_HOME", home, 1) == 0);
    snprintf(path, sizeof(path), "%s/resources", home);
    assert(setenv("METALSHARP_APP_RESOURCES", path, 1) == 0);
    unsetenv("METALSHARP_WINE_APP_SOURCE");
    found = ms_wine_fex_app_source();
    assert(found && !strcmp(found, downloaded));
    free(found);
    unsetenv("METALSHARP_HOME");
    unsetenv("METALSHARP_APP_RESOURCES");
}

/* The inactive runtime downloaded but never set up (FEX's setup failing, issue 811) is still something on disk to
 * remove: /runtime/state reports it present though not installed, so Settings offers "Uninstall FEX" /
 * "Uninstall x86_64" for it, and uninstalling it removes the download (issue 813). */
static void test_uninstall_downloaded_runtime(const char* root) {
    char home[PATH_MAX], path[PATH_MAX], downloaded[PATH_MAX], error[PATH_MAX + 128] = "";
    const char* inactive = ms_wine_is_fex() ? "regular" : "fex";
    const char* app = ms_wine_is_fex() ? "MetalSharp-Wine-x86_64.app" : "MetalSharp-Wine.app";
    char *state, key[64];
    bool switched = true;
    snprintf(home, sizeof(home), "%s/uninstall-downloaded-runtime", root);
    snprintf(downloaded, sizeof(downloaded), "%s/downloads/%s", home, app);
    snprintf(path, sizeof(path), "mkdir -p '%s/Contents/MacOS' '%s/runtime'", downloaded, home);
    assert(system(path) == 0);

    assert(!ms_wine_runtime_installed(home, inactive));
    assert(ms_wine_runtime_present(home, inactive));
    state = ms_wine_runtimes_json(home);
    snprintf(key, sizeof(key), "\"%s\":{\"installed\":false,\"present\":true", inactive);
    assert(state && strstr(state, key));
    free(state);

    assert(ms_wine_uninstall_runtime(home, inactive, &switched, error, sizeof(error)));
    assert(!switched);
    assert(access(downloaded, F_OK) != 0);
    assert(!ms_wine_runtime_present(home, inactive));
    /* nothing of it at all */
    assert(!ms_wine_runtime_present(home, "bogus") && !ms_wine_runtime_present(NULL, inactive));
}

/* #834: a launch's own log, its header, Wine's repeated lines grouped, and how the launch ended. */
static char* slurp(const char* path) {
    FILE* file = fopen(path, "rb");
    char* data = NULL;
    long length;
    if (!file)
        return NULL;
    if (fseek(file, 0, SEEK_END) == 0 && (length = ftell(file)) >= 0 && fseek(file, 0, SEEK_SET) == 0 &&
        (data = calloc(1, (size_t)length + 1)))
        (void)!fread(data, 1, (size_t)length, file);
    fclose(file);
    return data;
}

static void redacts(const char* in, const char* expected) {
    char out[1024];
    size_t length = ms_launch_log_redact(in, strlen(in), out);
    assert(length <= strlen(in));
    out[length] = '\0';
    if (strcmp(out, expected)) {
        fprintf(stderr, "redact: %s\n   got: %s\n  want: %s\n", in, out, expected);
        assert(0);
    }
}

/* launcher secrets never reach a launch log (the Epic Games Launcher prints its session token in a URL) */
static void test_launch_log_redaction(const char* home) {
    char path[PATH_MAX];
    char* text;
    redacts("LogHttp: DELETE https://account-public-service-prod.ol.epicgames.com/account/api/oauth/sessions/kill/"
            "eg1~eyJraWQiOiJ0ZXN0LWtleSIsImFsZyI6IlJTMjU2In0.eyJhcHAiOiJsYXVuY2hlciJ9.c2lnbmF0dXJl done",
            "LogHttp: DELETE https://account-public-service-prod.ol.epicgames.com/account/api/oauth/sessions/kill/"
            "eg1~[redacted] done");
    redacts("Authorization: Bearer 0123456789abcdef0123456789abcdef\n", "Authorization: Bearer [redacted]\n");
    redacts("{\"access_token\": \"0123456789abcdef0123\", \"expires_in\": 7200}",
            "{\"access_token\": \"[redacted]\", \"expires_in\": 7200}");
    redacts("Game.exe -AUTH_LOGIN=unused -AUTH_PASSWORD=0123456789abcdef0123456789abcdef -AUTH_TYPE=exchangecode",
            "Game.exe -AUTH_LOGIN=unused -AUTH_PASSWORD=[redacted] -AUTH_TYPE=exchangecode");
    redacts("https://example.com/cb?code=abcdef0123456789abcd&state=1",
            "https://example.com/cb?code=[redacted]&state=1");
    /* ordinary output is kept */
    redacts("0024:err:seh:NtRaiseException Unhandled exception code c0000005",
            "0024:err:seh:NtRaiseException Unhandled exception code c0000005");
    redacts("exit code=1, OAuth https://account-public-service-prod.ol.epicgames.com/account/api/oauth/token",
            "exit code=1, OAuth https://account-public-service-prod.ol.epicgames.com/account/api/oauth/token");
    redacts("LogEOSOverlay: OverlayPath registry key found in HKLM",
            "LogEOSOverlay: OverlayPath registry key found in HKLM");

    /* end to end: a child's output reaches the log through the filter, redacted */
    snprintf(path, sizeof(path), "%s/logs/redacted.log", home);
    {
        char* argv[] = {"/bin/sh", "-c",
                        "echo kill/eg1~eyJhbGciOiJSUzI1NiJ9.eyJzdWIiOiIxMjM0NTY3ODkwIn0.c2ln; "
                        "echo refresh_token=0123456789abcdef0123 >&2; echo plain line",
                        NULL};
        pid_t pid = fork();
        int status = 0;
        assert(pid >= 0);
        if (pid == 0) {
            ms_launch_log_child_output(path, "2026-12-02 06:00:00 MST", "fex", 9, "dxmt", "sh", "/", argv, false);
            execv(argv[0], argv);
            _exit(127);
        }
        assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    for (int i = 0; i < 200; i++) {
        text = slurp(path);
        bool done = text && strstr(text, "plain line");
        if (done)
            break;
        free(text);
        text = NULL;
        usleep(10000);
    }
    assert(text && strstr(text, "plain line"));
    assert(strstr(text, "kill/eg1~[redacted]") && strstr(text, "refresh_token=[redacted]"));
    assert(!strstr(text, "eyJhbGciOiJSUzI1NiJ9") && !strstr(text, "0123456789abcdef0123\n"));
    free(text);
}

static void test_launch_logs(const char* home) {
    char windows[256], dpi[64], path[PATH_MAX], record[PATH_MAX];
    char* text;
    fixture(home, "prefix-steam/system.reg",
            "WINE REGISTRY Version 2\n\n[Software\\\\Microsoft\\\\Windows NT\\\\CurrentVersion] 1795841041\n"
            "\"CurrentBuild\"=\"19045\"\n\"ProductName\"=\"Windows 10 Pro\"\n");
    fixture(home, "prefix-steam/user.reg",
            "WINE REGISTRY Version 2\n\n[Control Panel\\\\Desktop] 1795841041\n\"LogPixels\"=dword:00000090\n");
    {
        char prefix[PATH_MAX];
        snprintf(prefix, sizeof(prefix), "%s/prefix-steam", home);
        ms_launch_log_prefix_settings(prefix, windows, sizeof(windows), dpi, sizeof(dpi));
    }
    assert(!strcmp(windows, "Windows 10 Pro (build 19045)"));
    assert(!strcmp(dpi, "144 (150 %)"));

    /* the last launch was on another route: the new one says how that ended */
    fixture(home, "logs/launches/last/4115450", "route=vkd3d\nended=exit code 1 after 12s; it looks like a crash\n");
    assert(ms_launch_log_begin_program(home, 4115450, NULL, "dxmt", "fex", NULL, NULL, path, sizeof(path)));
    assert(strstr(path, "/logs/launches/") && strstr(path, "-4115450-dxmt.log"));
    text = slurp(path);
    assert(text && strstr(text, "appid 4115450, route dxmt, fex runtime"));
    assert(strstr(text, "Mac: ") && strstr(text, "macOS ") && strstr(text, "GB memory"));
    assert(strstr(text, "Wine settings: Windows Windows 10 Pro (build 19045), DPI 144 (150 %)"));
    assert(strstr(text, "Route changed from vkd3d to dxmt. The last launch, on vkd3d: exit code 1 after 12s"));
    free(text);

    /* #834: a game's launch log names its executable (no folder or .exe) after the id and route */
    assert(ms_launch_log_begin_named(home, 399988997, "/Games/GameJolt/Frickbear 3/Frickbear3.exe", "wine_bare",
                                     "regular", path, sizeof(path)));
    assert(strstr(path, "-399988997-wine_bare-Frickbear3.log"));
    assert(ms_launch_log_begin_named(home, 7, "C:\\Program Files\\Game\\Game.EXE", "dxmt", "fex", path, sizeof(path)));
    assert(strstr(path, "-7-dxmt-Game.log"));
    assert(ms_launch_log_begin_named(home, 8, NULL, "dxmt", "fex", path, sizeof(path)));
    assert(strstr(path, "-8-dxmt.log"));
    /* a game with a name of its own is named by it (a Steam game's, a Sharp Library program's), which the header
     * gives as it is; a launcher by what it is */
    assert(ms_launch_log_begin_titled(home, 1245620, "ELDEN RING: Shadow / Erdtree\xe2\x84\xa2", NULL, "vkd3d", "fex",
                                      NULL, NULL, path, sizeof(path)));
    assert(strstr(path, "-1245620-vkd3d-ELDEN-RING-Shadow-Erdtree.log"));
    text = slurp(path);
    assert(text && strstr(text, "appid 1245620, route vkd3d") && strstr(text, "\nName: ELDEN RING: Shadow / Erdtree"));
    free(text);
    assert(ms_launch_log_begin_titled(home, 9, "My Tool", "Windows program", "wine_bare", "regular", NULL, NULL, path,
                                      sizeof(path)));
    assert(strstr(path, "-9-wine_bare-My-Tool.log"));
    assert(ms_launch_log_begin_titled(home, 10, "", "Windows program", "wine_bare", "regular", NULL, NULL, path,
                                      sizeof(path)));
    assert(strstr(path, "-10-wine_bare-Windows-program.log"));
    assert(ms_launch_log_begin_program(home, 7, "Steam client", "dxmt", "fex", NULL, NULL, path, sizeof(path)));
    assert(strstr(path, "-7-dxmt-Steam-client.log"));
    {
        char word[64];
        ms_launch_log_title_word("  --  ", word, sizeof(word));
        assert(!word[0]);
        ms_launch_log_title_word("0123456789012345678901234567890123456789012345678901234567890", word, sizeof(word));
        assert(strlen(word) == 48);
    }

    /* Wine's lines: a line repeated across threads is kept once, where it first came, with its count */
    {
        FILE* file = fopen(path, "a");
        assert(file);
        fputs("0124:err:module:import_dll Library X.dll not found\n0130:err:d3d:wined3d_debug_callback 42\n", file);
        for (int i = 0; i < 500; i++)
            fprintf(file, "%04x:err:module:import_dll Library X.dll not found\n", 0x124 + i % 3);
        fputs("0124:err:seh:NtRaiseException Unhandled exception code c0000005\n", file);
        fclose(file);
    }
    ms_launch_log_end(home, path, 4115450, "dxmt", true, 1 << 8, false, 75000);
    /* the launch's record is written last, after its log and the day's: once it is there, all three are */
    snprintf(record, sizeof(record), "%s/logs/launches/last/4115450", home);
    for (int i = 0; i < 1000; i++) {
        text = slurp(record);
        bool done = text && strstr(text, "route=dxmt\nended=");
        free(text);
        if (done)
            break;
        usleep(10000);
    }
    text = slurp(path);
    assert(text && strstr(text, "0124:err:module:import_dll Library X.dll not found  [repeated 501 times]"));
    assert(strstr(text, "0130:err:d3d:wined3d_debug_callback 42\n"));
    assert(strstr(strstr(text, "repeated 501 times"), "wined3d_debug_callback"));
    assert(!strstr(strstr(text, "repeated 501 times"), "import_dll"));
    /* exit code 1, and Wine's unhandled exception: a crash */
    assert(strstr(text, "Launch ended: exit code 1 after 1m 15s; it looks like a crash"));
    free(text);
    text = slurp(record);
    assert(text && !strcmp(text, "route=dxmt\nended=exit code 1 after 1m 15s; it looks like a crash\n"));
    free(text);
    {
        char today[PATH_MAX];
        assert(ms_log_today_path(home, today, sizeof(today)));
        text = slurp(today);
        assert(text && strstr(text, "appid=4115450 Route changed from vkd3d to dxmt"));
        assert(strstr(text, "Launch ended: appid=4115450 route=dxmt, exit code 1 after 1m 15s"));
        free(text);
    }
}

/* A game launched again soon after its last launch ended (its entry still kept): the last launch's log still says how
 * it ended, its exit code, instead of "exit code isn't known" (#834). */
static void test_relaunch_keeps_exit_code(const char* home) {
    char path[PATH_MAX];
    char* text = NULL;
    pid_t first, second;
    assert(ms_launch_log_begin_program(home, 4115451, NULL, "dxmt", "fex", NULL, NULL, path, sizeof(path)));
    first = fork();
    assert(first >= 0);
    if (first == 0)
        _exit(3);
    ms_process_register_pending_game(4115451, first, 30);
    ms_process_set_launch_log(4115451, home, path, "dxmt");
    usleep(200000); /* the first launch ends; its entry stays for the grace period */
    second = fork();
    assert(second >= 0);
    if (second == 0) {
        for (;;)
            pause();
    }
    ms_process_register_game(4115451, second);
    for (int i = 0; i < 200; i++) {
        free(text);
        text = slurp(path);
        if (text && strstr(text, "Launch ended"))
            break;
        usleep(10000);
    }
    assert(text && strstr(text, "Launch ended: exit code 3 after "));
    assert(!strstr(text, "isn't known"));
    free(text);
    (void)kill(second, SIGKILL);
    assert(waitpid(second, NULL, 0) == second);
}

/* A Windows program's launch log (#834): it says what it is and which bottle, its summary and output follow, and the
 * watcher ends it with the program's exit code although another thread reaps the process. */
static void test_program_launch_log(const char* home) {
    char path[PATH_MAX], stamp[64];
    char* text = NULL;
    unsigned id = ms_launch_log_program_id("windows:/Games/Tool/tool.exe");
    char* argv[] = {"wine", "tool.exe", "-x", NULL};
    pid_t child;
    int status;
    assert(id & 0x80000000u);
    assert(id == ms_launch_log_program_id("windows:/Games/Tool/tool.exe"));
    assert(ms_log_stamp(stamp, sizeof(stamp)));
    assert(ms_launch_log_begin_program(home, id, "Windows program", "dxmt", "fex", NULL, "tools", path, sizeof(path)));
    child = fork();
    assert(child >= 0);
    if (child == 0) {
        unsetenv("WINEDEBUG");
        ms_launch_log_child_output(path, stamp, "fex", id, "dxmt", "/Games/Tool/tool.exe", "/Games/Tool", argv, true);
        fputs("program output\n", stderr);
        usleep(100000);
        _exit(5);
    }
    ms_launch_log_watch(home, path, id, "dxmt", child);
    assert(waitpid(child, &status, 0) == child); /* reaped here, as sharp.c's poll may */
    for (int i = 0; i < 300; i++) {
        free(text);
        text = slurp(path);
        if (text && strstr(text, "Launch ended"))
            break;
        usleep(10000);
    }
    assert(text && strstr(text, "(Windows program), route dxmt"));
    assert(strstr(text, "\nBottle: tools, prefix "));
    assert(strstr(text, "\nDisplays: "));
    assert(strstr(text, "  executable: /Games/Tool/tool.exe\n"));
    assert(strstr(text, "  env: WINEDEBUG=fixme-all,warn-all\n"));
    assert(strstr(text, "--- Wine ---\nprogram output\n"));
    assert(strstr(text, "Launch ended: exit code 5 after "));
    free(text);
}

/* A GOG or Epic game's launch log names the store's own log, where the game's output is. */
static void test_store_output_launch_log(const char* home) {
    char path[PATH_MAX];
    char* text;
    char* argv[] = {"gogdl", "launch", NULL};
    unsigned id = ms_launch_log_program_id("gog:1207658924");
    assert(ms_launch_log_begin_program(home, id, NULL, "dxmt", "fex", NULL, NULL, path, sizeof(path)));
    ms_launch_log_child_summary(path, "stamp", "fex", id, "dxmt", "/Games/GOG/Game/game.exe", "/Games/GOG/Game", argv,
                                "/logs/gog/launch-1207658924-1.log");
    text = slurp(path);
    assert(text && strstr(text, "  folder: /Games/GOG/Game\n"));
    assert(strstr(text, "  output: /logs/gog/launch-1207658924-1.log\n"));
    free(text);
}

/* /art/library serves the Steam client's own library art, from either cache layout: flat files (older games) and
 * content-hashed folders (newer ones, which have nothing at the fixed CDN URLs). The newest file of a kind wins. */
static void dated_fixture(const char* home, const char* relative, const char* bytes, time_t when) {
    fixture(home, relative, bytes);
    char* path = join(home, relative);
    struct timeval times[2] = {{when, 0}, {when, 0}};
    assert(utimes(path, times) == 0);
    free(path);
}

static int library_art(const char* home, const char* path, const char** body) {
    ms_backend_context context = {.version = "test", .metalsharp_home = home, .dev_mode = false};
    ms_http_request request = {.method = (char*)"GET", .target = (char*)path, .path = (char*)path};
    static ms_http_response response;
    if (response.owns_body)
        free((void*)response.body);
    memset(&response, 0, sizeof(response));
    assert(ms_backend_handle(&request, &response, &context));
    *body = response.status == 200 ? (const char*)response.body : NULL;
    return response.status;
}

static void test_library_art(const char* home) {
    const char* cache = "prefix-steam/drive_c/Program Files (x86)/Steam/appcache/librarycache";
    char path[PATH_MAX];
    const char* body = NULL;
    snprintf(path, sizeof(path), "%s/111/library_600x900.jpg", cache);
    dated_fixture(home, path, "flat poster", 1000);
    snprintf(path, sizeof(path), "%s/222/library_600x900.jpg", cache);
    dated_fixture(home, path, "old poster", 1000);
    snprintf(path, sizeof(path), "%s/222/0123456789abcdef0123456789abcdef01234567/library_capsule.jpg", cache);
    dated_fixture(home, path, "hashed poster", 2000);
    snprintf(path, sizeof(path), "%s/222/89abcdef0123456789abcdef0123456789abcdef/library_hero.jpg", cache);
    dated_fixture(home, path, "hashed hero", 2000);
    snprintf(path, sizeof(path), "%s/222/89abcdef0123456789abcdef0123456789abcdef/library_hero_blur.jpg", cache);
    dated_fixture(home, path, "blur", 3000);
    snprintf(path, sizeof(path), "%s/222/fedcba9876543210fedcba9876543210fedcba98/library_header.jpg", cache);
    dated_fixture(home, path, "hashed header", 2000);
    assert(library_art(home, "/art/library/111/poster", &body) == 200 && !strcmp(body, "flat poster"));
    assert(library_art(home, "/art/library/222/poster", &body) == 200 && !strcmp(body, "hashed poster"));
    assert(library_art(home, "/art/library/222/hero", &body) == 200 && !strcmp(body, "hashed hero"));
    assert(library_art(home, "/art/library/222/header", &body) == 200 && !strcmp(body, "hashed header"));
    assert(library_art(home, "/art/library/111/hero", &body) == 404);
    assert(library_art(home, "/art/library/222/background", &body) == 404);
    assert(library_art(home, "/art/library/0/poster", &body) == 404);
    assert(library_art(home, "/art/library/333/poster", &body) == 404);
}

/* The wait for SteamSetup: over soon after it is closed with nothing installed, and not before the client is in
 * place once it has put Steam.exe there (Steam downloads the rest itself after SteamSetup is gone). */
static void test_steam_install_wait(const char* root) {
    char* home = join(root, "steam-install-wait");
    char* closed_dir = join(home, "closed");
    char* steam_dir = join(home, "installed");
    time_t start = time(NULL);
    pid_t installer = fork(), client;
    assert(installer >= 0);
    if (!installer)
        _exit(0);
    assert(!wait_steam_install(installer, closed_dir, 60, 1));
    assert(time(NULL) - start < 20);

    fixture(home, "installed/Steam.exe", "steam");
    installer = fork();
    assert(installer >= 0);
    if (!installer)
        _exit(0);
    client = fork();
    assert(client >= 0);
    if (!client) {
        sleep(3);
        fixture(home, "installed/steamclient64.dll", "client");
        fixture(home, "installed/package/steam_client_win64.installed", "manifest");
        _exit(0);
    }
    assert(wait_steam_install(installer, steam_dir, 60, 1));
    wait_for_test_child(client);

    /* still open: nothing installed yet is no reason to stop before the timeout */
    installer = fork();
    assert(installer >= 0);
    if (!installer) {
        sleep(30);
        _exit(0);
    }
    start = time(NULL);
    assert(!wait_steam_install(installer, closed_dir, 4, 1));
    assert(time(NULL) - start >= 3);
    kill(installer, SIGKILL);
    waitpid(installer, NULL, 0);
    free(home);
    free(closed_dir);
    free(steam_dir);
}

int main(int argc, char** argv) {
    if (argc >= 2 && !strcmp(argv[1], "--wine-exe-probe")) {
        for (;;)
            pause();
    }
    if (argc == 2 && !strcmp(argv[1], "--gamejolt-detached-child")) {
        for (;;)
            pause();
    }
    assert(argc == 2);
    const char* home = argv[1];
    assert(setenv("WINEPREFIX", "/tmp/foreign-wine-prefix", 1) == 0);
    assert(setenv("WINEARCH", "win32", 1) == 0);
    assert(setenv("PROTON_LOG", "1", 1) == 0);
    assert(setenv("STEAM_COMPAT_DATA_PATH", "/tmp/foreign-proton-prefix", 1) == 0);
    assert(setenv("DXVK_HUD", "fps", 1) == 0);
    assert(setenv("VK_ICD_FILENAMES", "/tmp/foreign-vulkan/icd.json", 1) == 0);
    assert(setenv("DYLD_FALLBACK_LIBRARY_PATH", "/tmp/foreign-wine/lib", 1) == 0);
    assert(setenv("SteamAppId", "999", 1) == 0);
    assert(setenv("GRAPHICS_BACKEND", "foreign", 1) == 0);
    assert(setenv("METALSHARP_TEST_SENTINEL", "9123", 1) == 0);
    sanitize_inherited_runtime_environment();
    assert(getenv("WINEPREFIX") == NULL && getenv("WINEARCH") == NULL);
    assert(getenv("PROTON_LOG") == NULL && getenv("STEAM_COMPAT_DATA_PATH") == NULL);
    assert(getenv("DXVK_HUD") == NULL && getenv("VK_ICD_FILENAMES") == NULL);
    assert(getenv("DYLD_FALLBACK_LIBRARY_PATH") == NULL && getenv("SteamAppId") == NULL);
    assert(getenv("GRAPHICS_BACKEND") == NULL);
    assert(getenv("METALSHARP_TEST_SENTINEL") && !strcmp(getenv("METALSHARP_TEST_SENTINEL"), "9123"));
    test_launch_logs(home);
    test_launch_log_redaction(home);
    test_relaunch_keeps_exit_code(home);
    test_program_launch_log(home);
    test_store_output_launch_log(home);
    test_library_art(home);
    test_ubisoft_library(home);
    test_ubisoft_idle_prefix_stop(home);
    test_wine_sdl_link(home);
    test_steamwebhelper_update(home);
    test_x86_64_app_own_webhelper(home);
    test_steam_shortcuts();
    test_d3dmetal_runtime_choice(home);
    test_cs2_d3dmetal_cursor(home);
    test_steam_overlay_off(home);
    test_steamvr_launch_env(home);
    test_metalvr_update(home);
    test_launch_env_has_d3dmetal_runtime(home);
    test_dune_awakening_rule(home);
    test_rtx_remix_game(home);
    test_aoe2_no_mode_emulation(home);
    test_wine_steam_logon_log(home);
    ms_steam_apply_graphics_route(home, "d3dmetal");
    assert(strstr(getenv("WINEDLLPATH"), "runtime/d3dmetal-gptk4-beta2/wine/x86_64-windows"));
    assert(getenv("D3DMETAL_FRAMEWORK_PATH"));
    ms_steam_apply_graphics_route(home, "vkd3d");
    assert(getenv("VK_DRIVER_FILES"));
    assert(!getenv("D3DMETAL_FRAMEWORK_PATH"));
    assert(!getenv("D3DMETAL_RUNTIME_DIR"));
    ms_steam_apply_graphics_route(home, "dxmt");
    assert(strstr(getenv("WINEDLLPATH"), "runtime/wine/lib/dxmt/x86_64-windows"));
    assert(strstr(getenv("WINEDLLOVERRIDES"), "winemetal,dxgi,d3d11"));
    assert(!getenv("VK_DRIVER_FILES"));
    test_metalfx_route_env(home);
    test_rosetta_after_macos_upgrade(home);
    test_x87_route_env(home);
    ms_steam_apply_graphics_route(home, "dxmt_32");
    assert(strstr(getenv("WINEDLLPATH"), "runtime/wine/lib/dxmt/i386-windows"));
    ms_steam_apply_graphics_route(home, "d3d9");
    assert(strstr(getenv("WINEDLLOVERRIDES"), "d3d9,dxgi"));
    assert(!getenv("D3DMETAL_FRAMEWORK_PATH"));
    assert(!getenv("VK_DRIVER_FILES"));
    /* Lanes that are gone: a game saved on Mono/FNA runs on Mullion, one saved on the 32-bit Wine fallback on OpenGL */
    {
        static const char* const fna_ids[] = {"fna_arm64", "fna_x86", "fna_mono_xna", "mono_fna_xna"};
        for (size_t i = 0; i < sizeof(fna_ids) / sizeof(fna_ids[0]); i++) {
            ms_steam_apply_graphics_route(home, "wine_bare");
            ms_steam_apply_graphics_route(home, fna_ids[i]);
            assert(!strcmp(getenv("METALSHARP_PIPELINE"), "dxmt"));
            assert(strstr(getenv("WINEDLLPATH"), "runtime/wine/lib/dxmt/x86_64-windows"));
            assert(strstr(getenv("WINEDLLOVERRIDES"), "winemetal,dxgi,d3d11"));
        }
        ms_steam_apply_graphics_route(home, "m32");
        assert(!strcmp(getenv("METALSHARP_PIPELINE"), "wine_bare"));
        assert(!getenv("WINEDLLOVERRIDES"));
    }
    assert(!getenv("DXMT_CONFIG_FILE"));
    {
        /* A Game Jolt game is named by Game Jolt's own title, saved with its art; without it, by its folder, with
         * no dashes or underscores (a download's slug) */
        char* gj_home = join(home, "gamejolt-names");
        char* response;
        fixture(home, "gamejolt-names/GameJolt/the-joy_of-creation/Game.exe", "game");
        response = ms_gamejolt_json(gj_home);
        assert(response && strstr(response, "\"name\":\"The Joy Of Creation\""));
        free(response);
        fixture(home, "gamejolt-names/GameJolt/the-joy_of-creation/.metalsharp/gamejolt.json",
                "{\"gameId\":139218,\"title\":\"The Joy of Creation: Story Mode\"}");
        response = ms_gamejolt_json(gj_home);
        assert(response && strstr(response, "\"name\":\"The Joy of Creation: Story Mode\""));
        free(response);
        free(gj_home);
    }
    {
        /* Game Settings > Runtime > Choose EXE for a Game Jolt game: a program in its folder, kept while it is there */
        char* gj_home = join(home, "gamejolt-exe");
        char *response, *game_id = NULL, *game_dir = NULL, *found = NULL;
        const char* other;
        char parse_error[96], request[PATH_MAX + 128], expected[PATH_MAX + 64], found_text[PATH_MAX + 64];
        ms_json* parsed;
        const ms_json* game;
        fixture(home, "gamejolt-exe/GameJolt/Example/Game.exe", "game");
        fixture(home, "gamejolt-exe/GameJolt/Example/bin/Other.exe", "other");
        fixture(home, "gamejolt-exe/GameJolt/Example/readme.txt", "text");
        fixture(home, "gamejolt-exe/Outside.exe", "outside");
        response = ms_gamejolt_json(gj_home);
        parsed = response ? ms_json_parse(response, strlen(response), parse_error, sizeof(parse_error)) : NULL;
        assert(parsed && ms_json_array_length(ms_json_object_get(parsed, "games")) == 1);
        game = ms_json_array_get(ms_json_object_get(parsed, "games"), 0);
        assert(ms_json_as_string(ms_json_object_get(game, "id"), &game_id));
        assert(ms_json_as_string(ms_json_object_get(game, "install_dir"), &game_dir));
        /* whichever of the folder's two programs the scan found, the other is chosen */
        assert(ms_json_as_string(ms_json_object_get(game, "exe_path"), &found));
        other = strstr(found, "/bin/Other.exe") ? "Game.exe" : "bin/Other.exe";
        snprintf(found_text, sizeof(found_text), "\"exe_path\":\"%s\"", found);
        ms_json_free(parsed);
        free(response);
        snprintf(request, sizeof(request), "{\"id\":\"%s\",\"executablePath\":\"%s/%s\"}", game_id, game_dir, other);
        response = ms_gamejolt_save_executable_json(gj_home, (const unsigned char*)request, strlen(request));
        assert(response && strstr(response, "\"ok\":true") && strstr(response, other));
        free(response);
        response = ms_gamejolt_json(gj_home);
        snprintf(expected, sizeof(expected), "\"exe_path\":\"%s/%s\"", game_dir, other);
        assert(response && strstr(response, expected));
        free(response);
        /* not a program, not in the game's folder, not a game */
        snprintf(request, sizeof(request), "{\"id\":\"%s\",\"executablePath\":\"%s/readme.txt\"}", game_id, game_dir);
        response = ms_gamejolt_save_executable_json(gj_home, (const unsigned char*)request, strlen(request));
        assert(response && strstr(response, "choose a Windows program"));
        free(response);
        snprintf(request, sizeof(request), "{\"id\":\"%s\",\"executablePath\":\"%s/Outside.exe\"}", game_id, gj_home);
        response = ms_gamejolt_save_executable_json(gj_home, (const unsigned char*)request, strlen(request));
        assert(response && strstr(response, "in the game's folder"));
        free(response);
        snprintf(request, sizeof(request), "{\"id\":\"gamejolt_0\",\"executablePath\":\"%s/Game.exe\"}", game_dir);
        response = ms_gamejolt_save_executable_json(gj_home, (const unsigned char*)request, strlen(request));
        assert(response && strstr(response, "GameJolt game not found"));
        free(response);
        /* the chosen program gone: the game starts the one found for it again */
        snprintf(request, sizeof(request), "%s/%s", game_dir, other);
        assert(unlink(request) == 0);
        response = ms_gamejolt_json(gj_home);
        assert(response && strstr(response, found_text));
        free(response);
        free(found);
        free(game_id);
        free(game_dir);
        free(gj_home);
    }
    {
        /* The same for a Windows program: its entry's executable, and its folder when the program is elsewhere */
        char* sharp_home = join(home, "sharp-exe");
        char library[PATH_MAX * 3], request[PATH_MAX + 128], expected[PATH_MAX + 64];
        char *response, *saved;
        fixture(home, "sharp-exe/games/Tool/Tool.exe", "MZ tool");
        fixture(home, "sharp-exe/games/Tool/bin/Real.exe", "MZ real");
        fixture(home, "sharp-exe/games/Elsewhere/Moved.exe", "MZ moved");
        fixture(home, "sharp-exe/games/Tool/notes.txt", "text");
        snprintf(library, sizeof(library),
                 "[{\"id\":\"sharp-exe\",\"name\":\"Tool\",\"exe_path\":\"%s/games/Tool/Tool.exe\","
                 "\"install_dir\":\"%s/games/Tool\",\"engine\":\"auto\",\"bottle_id\":null}]",
                 sharp_home, sharp_home);
        fixture(home, "sharp-exe/sharp-library/library.json", library);
        snprintf(request, sizeof(request), "{\"id\":\"sharp-exe\",\"executablePath\":\"%s/games/Tool/bin/Real.exe\"}",
                 sharp_home);
        response = ms_sharp_action_json(sharp_home, (const unsigned char*)request, strlen(request), "save-executable");
        assert(response && strstr(response, "\"ok\":true") && strstr(response, "/bin/Real.exe\""));
        free(response);
        snprintf(library, sizeof(library), "%s/sharp-library/library.json", sharp_home);
        saved = slurp(library);
        snprintf(expected, sizeof(expected), "\"install_dir\":\"%s/games/Tool\"", sharp_home);
        assert(saved && strstr(saved, "/games/Tool/bin/Real.exe\"") && strstr(saved, expected));
        free(saved);
        snprintf(request, sizeof(request), "{\"id\":\"sharp-exe\",\"executablePath\":\"%s/games/Elsewhere/Moved.exe\"}",
                 sharp_home);
        response = ms_sharp_action_json(sharp_home, (const unsigned char*)request, strlen(request), "save-executable");
        assert(response && strstr(response, "\"ok\":true"));
        free(response);
        snprintf(library, sizeof(library), "%s/sharp-library/library.json", sharp_home);
        saved = slurp(library);
        snprintf(expected, sizeof(expected), "\"install_dir\":\"%s/games/Elsewhere\"", sharp_home);
        assert(saved && strstr(saved, "/games/Elsewhere/Moved.exe\"") && strstr(saved, expected));
        free(saved);
        snprintf(request, sizeof(request), "{\"id\":\"sharp-exe\",\"executablePath\":\"%s/games/Tool/notes.txt\"}",
                 sharp_home);
        response = ms_sharp_action_json(sharp_home, (const unsigned char*)request, strlen(request), "save-executable");
        assert(response && strstr(response, "choose a Windows program"));
        free(response);
        snprintf(request, sizeof(request), "{\"id\":\"nope\",\"executablePath\":\"%s/games/Tool/Tool.exe\"}",
                 sharp_home);
        response = ms_sharp_action_json(sharp_home, (const unsigned char*)request, strlen(request), "save-executable");
        assert(response && strstr(response, "\"ok\":false"));
        free(response);
        free(sharp_home);
    }
    {
        /* The x86_64 runtime's lanes, as Steam games have them (#822): no DXMT(32) or D3D9 of their own any more */
        const char* expected[] = {"d3dmetal", "vkd3d", "dxmt", "wine_bare"};
        const char* expected_names[] = {"D3DMetal", "VKD3D / DXVK", "Mullion (DXMT)", "OpenGL"};
        char* gj_home = join(home, "gamejolt-options");
        char* response;
        char parse_error[96];
        char* game_id = NULL;
        ms_json* parsed;
        fixture(home, "gamejolt-options/GameJolt/Example/Game.exe", "game");
        response = ms_gamejolt_json(gj_home);
        parsed = response ? ms_json_parse(response, strlen(response), parse_error, sizeof(parse_error)) : NULL;
        assert(parsed);
        const ms_json* games = ms_json_object_get(parsed, "games");
        assert(ms_json_array_length(games) == 1);
        const ms_json* game = ms_json_array_get(games, 0);
        const ms_json* pipelines = ms_json_object_get(game, "available_pipelines");
        assert(ms_json_array_length(pipelines) == sizeof(expected) / sizeof(expected[0]));
        for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); i++) {
            char* id = NULL;
            char* name = NULL;
            assert(ms_json_as_string(ms_json_object_get(ms_json_array_get(pipelines, i), "id"), &id));
            assert(!strcmp(id, expected[i]));
            assert(ms_json_as_string(ms_json_object_get(ms_json_array_get(pipelines, i), "name"), &name));
            assert(!strcmp(name, expected_names[i]));
            free(id);
            free(name);
        }
        assert(ms_json_as_string(ms_json_object_get(game, "id"), &game_id));
        ms_json_free(parsed);
        free(response);
        char engines_path[256];
        snprintf(engines_path, sizeof(engines_path), "gamejolt-options/gamejolt/engines.json");
        char legacy_config[256];
        snprintf(legacy_config, sizeof(legacy_config), "{\"%s\":\"m10_32\"}", game_id);
        fixture(home, engines_path, legacy_config);
        response = ms_gamejolt_json(gj_home);
        assert(response && strstr(response, "\"engine\":\"dxmt_32\""));
        free(response);
        char set_engine_body[256];
        snprintf(set_engine_body, sizeof(set_engine_body), "{\"id\":\"%s\",\"engine\":\"dxmt\"}", game_id);
        response = ms_gamejolt_set_engine_json(gj_home, (const unsigned char*)set_engine_body, strlen(set_engine_body));
        assert(response && strstr(response, "\"ok\":true"));
        free(response);
        snprintf(set_engine_body, sizeof(set_engine_body), "{\"id\":\"%s\",\"engine\":\"m11\"}", game_id);
        response = ms_gamejolt_set_engine_json(gj_home, (const unsigned char*)set_engine_body, strlen(set_engine_body));
        assert(response && strstr(response, "invalid GameJolt engine"));
        free(response);
        /* OpenGL is a lane on the x86_64 runtime too, and an older OpenGL or DXVK choice reads as its lane */
        snprintf(set_engine_body, sizeof(set_engine_body), "{\"id\":\"%s\",\"engine\":\"wine_bare\"}", game_id);
        response = ms_gamejolt_set_engine_json(gj_home, (const unsigned char*)set_engine_body, strlen(set_engine_body));
        assert(response && strstr(response, "\"ok\":true"));
        free(response);
        response = ms_gamejolt_json(gj_home);
        assert(response && strstr(response, "\"engine\":\"wine_bare\""));
        free(response);
        snprintf(legacy_config, sizeof(legacy_config), "{\"%s\":\"m32\"}", game_id);
        fixture(home, engines_path, legacy_config);
        response = ms_gamejolt_json(gj_home);
        assert(response && strstr(response, "\"engine\":\"wine_bare\""));
        free(response);
        snprintf(legacy_config, sizeof(legacy_config), "{\"%s\":\"dxvk\"}", game_id);
        fixture(home, engines_path, legacy_config);
        response = ms_gamejolt_json(gj_home);
        assert(response && strstr(response, "\"engine\":\"vkd3d\""));
        free(response);
        {
            pid_t child = fork();
            char status_body[64];
            int process_status = 0;
            assert(child >= 0);
            if (child == 0) {
                (void)setpgid(0, 0);
                for (;;)
                    pause();
            }
            assert(setpgid(child, child) == 0 || errno == EACCES || errno == ESRCH);
            ms_process_register_game(987654321U, child);
            snprintf(status_body, sizeof(status_body), "{\"pid\":%ld}", (long)child);
            response = ms_process_kill_json(home, status_body, strlen(status_body), &process_status);
            assert(response && process_status == 200 && strstr(response, "\"ok\":true"));
            free(response);
            assert(waitpid(child, NULL, 0) == child);
        }
        {
            pid_t child = fork();
            const char* gamejolt_body = "{\"id\":\"gamejolt-smoke\"}";
            int stop_status = 0;
            assert(child >= 0);
            if (child == 0) {
                (void)setpgid(0, 0);
                for (;;)
                    pause();
            }
            assert(setpgid(child, child) == 0 || errno == EACCES || errno == ESRCH);
            ms_gamejolt_register_game_process("/tmp", "gamejolt-smoke", child, "/tmp/game.exe");
            response = ms_gamejolt_running_json();
            assert(response && strstr(response, "gamejolt-smoke"));
            free(response);
            response = ms_gamejolt_stop_json((const unsigned char*)gamejolt_body, strlen(gamejolt_body), &stop_status);
            assert(response && stop_status == 200 && strstr(response, "\"ok\":true"));
            free(response);
            response = ms_gamejolt_running_json();
            assert(response && !strstr(response, "gamejolt-smoke"));
            free(response);
        }
        {
            char source[PATH_MAX];
            char* runtime_dir = join(home, "runtime/wine");
            char* detached_dir = join(home, "gamejolt-detached");
            char* helper = runtime_dir ? join(runtime_dir, "wine-helper") : NULL;
            char* game_exe = detached_dir ? join(detached_dir, "Game.exe") : NULL;
            const char* gamejolt_body = "{\"id\":\"gamejolt-detached\"}";
            int stop_status = 0;
            assert(runtime_dir && detached_dir && helper && game_exe);
            assert(realpath(argv[0], source) != NULL);
            assert(ensure_directory(runtime_dir) && ensure_directory(detached_dir));
            int input = open(source, O_RDONLY);
            int output = open(helper, O_WRONLY | O_CREAT | O_EXCL, 0700);
            assert(input >= 0 && output >= 0);
            char buffer[16384];
            ssize_t bytes;
            while ((bytes = read(input, buffer, sizeof(buffer))) > 0) {
                ssize_t written = 0;
                while (written < bytes) {
                    ssize_t count = write(output, buffer + written, (size_t)(bytes - written));
                    assert(count > 0);
                    written += count;
                }
            }
            assert(bytes == 0 && close(input) == 0 && close(output) == 0);
            pid_t leader = fork();
            assert(leader >= 0);
            if (leader == 0) {
                (void)setpgid(0, 0);
                pid_t detached = fork();
                if (detached == 0) {
                    (void)setpgid(0, 0);
                    (void)chdir(detached_dir);
                    execl(helper, helper, "--gamejolt-detached-child", (char*)NULL);
                    _exit(127);
                }
                _exit(detached < 0 ? 1 : 0);
            }
            /* the leader puts itself in its own group too, and may have exited by now (ESRCH) */
            assert(setpgid(leader, leader) == 0 || errno == EACCES || errno == ESRCH);
            assert(waitpid(leader, NULL, 0) == leader);
            struct timespec detached_startup_delay = {0, 100000000L};
            (void)nanosleep(&detached_startup_delay, NULL);
            ms_gamejolt_register_game_process(home, "gamejolt-detached", leader, game_exe);
            response = ms_gamejolt_running_json();
            assert(response && strstr(response, "gamejolt-detached"));
            free(response);
            response = ms_gamejolt_stop_json((const unsigned char*)gamejolt_body, strlen(gamejolt_body), &stop_status);
            assert(response && stop_status == 200 && strstr(response, "\"ok\":true"));
            free(response);
            free(runtime_dir);
            free(detached_dir);
            free(helper);
            free(game_exe);
        }
        {
            pid_t leader = fork();
            char status_body[64];
            int process_status = 0;
            assert(leader >= 0);
            if (leader == 0) {
                (void)setpgid(0, 0);
                pid_t member = fork();
                if (member == 0) {
                    for (;;)
                        pause();
                }
                _exit(member < 0 ? 1 : 0);
            }
            /* the leader puts itself in its own group too, and may have exited by now (ESRCH) */
            assert(setpgid(leader, leader) == 0 || errno == EACCES || errno == ESRCH);
            ms_process_register_game(987654322U, leader);
            assert(waitpid(leader, NULL, 0) == leader);
            response = ms_process_running_json(home);
            assert(response && strstr(response, "987654322"));
            free(response);
            snprintf(status_body, sizeof(status_body), "{\"pid\":%ld}", (long)leader);
            response = ms_process_kill_json(home, status_body, strlen(status_body), &process_status);
            assert(response && process_status == 200 && strstr(response, "\"ok\":true"));
            free(response);
        }
        {
            char source[PATH_MAX];
            char* wine_helper = join(home, "runtime/wine/probe/metalsharp-probe");
            char* wine_bin = join(home, "runtime/wine/probe");
            pid_t leader, wine_game;
            int status = 0;
            assert(wine_helper && wine_bin && realpath(argv[0], source));
            assert(ensure_directory(wine_bin));
            int input = open(source, O_RDONLY);
            int output = open(wine_helper, O_WRONLY | O_CREAT | O_TRUNC, 0700);
            assert(input >= 0 && output >= 0);
            char buffer[16384];
            ssize_t bytes;
            while ((bytes = read(input, buffer, sizeof(buffer))) > 0) {
                ssize_t written = 0;
                while (written < bytes) {
                    ssize_t amount = write(output, buffer + written, (size_t)(bytes - written));
                    assert(amount > 0);
                    written += amount;
                }
            }
            assert(bytes == 0 && close(input) == 0 && close(output) == 0);
            wine_game = fork();
            assert(wine_game >= 0);
            if (wine_game == 0) {
                (void)setpgid(0, 0);
                execl(wine_helper, wine_helper, "--wine-exe-probe", "Game.exe", (char*)NULL);
                _exit(127);
            }
            assert(setpgid(wine_game, wine_game) == 0 || errno == EACCES || errno == ESRCH);
            leader = fork();
            assert(leader >= 0);
            if (leader == 0)
                _exit(0);
            assert(waitpid(leader, NULL, 0) == leader);
            ms_process_register_game(987654323U, leader);
            response = ms_process_running_json(home);
            assert(response && strstr(response, "987654323") && strstr(response, "\"pid\""));
            free(response);
            const char* fallback_stop_body = "{\"appid\":987654323}";
            response = ms_process_kill_json(home, fallback_stop_body, strlen(fallback_stop_body), &status);
            assert(response && status == 200 && strstr(response, "\"ok\":true"));
            free(response);
            wait_for_test_child(wine_game);
            free(wine_helper);
            free(wine_bin);
        }
        {
            /* A game closed from inside: once its launched process is gone, it
             * runs on only while its own executable does, never while Wine's
             * services (lsass.exe) are up. */
            char* wine_helper = join(home, "runtime/wine/probe/metalsharp-probe");
            pid_t service, game, leader;
            assert(wine_helper);
            service = fork();
            assert(service >= 0);
            if (service == 0) {
                (void)setpgid(0, 0);
                execl(wine_helper, wine_helper, "--wine-exe-probe", "C:\\windows\\system32\\lsass.exe", (char*)NULL);
                _exit(127);
            }
            assert(setpgid(service, service) == 0 || errno == EACCES || errno == ESRCH);
            game = fork();
            assert(game >= 0);
            if (game == 0) {
                (void)setpgid(0, 0);
                execl(wine_helper, wine_helper, "--wine-exe-probe",
                      "E:\\steamapps\\common\\Dead Cells\\deadcells_gl.exe", (char*)NULL);
                _exit(127);
            }
            assert(setpgid(game, game) == 0 || errno == EACCES || errno == ESRCH);
            leader = fork();
            assert(leader >= 0);
            if (leader == 0)
                _exit(0);
            assert(waitpid(leader, NULL, 0) == leader);
            ms_process_register_game_executable(987654325U, leader,
                                                "/Volumes/Library/steamapps/common/Dead Cells/deadcells_gl.exe");
            response = ms_process_running_json(home);
            assert(response && strstr(response, "987654325"));
            free(response);
            assert(kill(game, SIGKILL) == 0);
            wait_for_test_child(game);
            response = ms_process_running_json(home);
            assert(response && !strstr(response, "987654325"));
            free(response);
            /* Without a known executable, Wine's services still do not stand in. */
            leader = fork();
            assert(leader >= 0);
            if (leader == 0)
                _exit(0);
            assert(waitpid(leader, NULL, 0) == leader);
            ms_process_register_game(987654326U, leader);
            response = ms_process_running_json(home);
            assert(response && !strstr(response, "987654326"));
            free(response);
            assert(kill(service, SIGKILL) == 0);
            wait_for_test_child(service);
            free(wine_helper);
        }
        {
            char* wine_helper = join(home, "runtime/wine/probe/metalsharp-probe");
            pid_t wine_game = fork();
            int status = 0;
            assert(wine_helper && wine_game >= 0);
            if (wine_game == 0) {
                (void)setpgid(0, 0);
                execl(wine_helper, wine_helper, "--wine-exe-probe", "UntrackedGame.exe", (char*)NULL);
                _exit(127);
            }
            assert(setpgid(wine_game, wine_game) == 0 || errno == EACCES || errno == ESRCH);
            const char* untracked_stop_body = "{\"appid\":987654324}";
            response = ms_process_kill_json(home, untracked_stop_body, strlen(untracked_stop_body), &status);
            assert(response && status == 200 && strstr(response, "\"ok\":true"));
            free(response);
            wait_for_test_child(wine_game);
            free(wine_helper);
        }
        {
            char* wine_helper = join(home, "runtime/wine/probe/metalsharp-probe");
            pid_t wine_game = fork();
            int status = 0;
            assert(wine_helper && wine_game >= 0);
            if (wine_game == 0) {
                (void)setpgid(0, 0);
                execl(wine_helper, wine_helper, "--wine-exe-probe", "Game.exe", (char*)NULL);
                _exit(127);
            }
            assert(setpgid(wine_game, wine_game) == 0 || errno == EACCES || errno == ESRCH);
            response = ms_process_force_quit_json(home, &status);
            assert(response && status == 200 && strstr(response, "\"pid\"") && strstr(response, "\"appid\":0"));
            free(response);
            wait_for_test_child(wine_game);
            free(wine_helper);
        }
        {
            char* wine_helper = join(home, "runtime/wine/probe/metalsharp-probe");
            pid_t steam = fork();
            int status = 0;
            assert(wine_helper && steam >= 0);
            if (steam == 0) {
                (void)setpgid(0, 0);
                execl(wine_helper, wine_helper, "--wine-exe-probe", "Steam.exe", (char*)NULL);
                _exit(127);
            }
            assert(setpgid(steam, steam) == 0 || errno == EACCES || errno == ESRCH);
            response = ms_process_force_kill_json(home, &status);
            assert(response && status == 200 && strstr(response, "\"terminated_count\":0"));
            free(response);
            assert(kill(steam, 0) == 0);
            assert(kill(steam, SIGKILL) == 0);
            assert(waitpid(steam, NULL, 0) == steam);
            free(wine_helper);
        }
        free(game_id);
        free(gj_home);
    }
    {
        char* sharp_home = join(home, "sharp-running");
        char* wine_path = join(sharp_home, "runtime/wine/bin/metalsharp-wine");
        char* exe_path = join(sharp_home, "games/Example.exe");
        char library[PATH_MAX];
        char launch_body[PATH_MAX];
        const char* stop_body = "{\"id\":\"sharp-smoke\"}";
        char* response;
        int status = 0;
        assert(ms_sharp_is_msi("/Users/a/Downloads/Tool-x64.MSI") && ms_sharp_is_msi("C:\\setup.msi"));
        assert(!ms_sharp_is_msi("/games/Example.exe") && !ms_sharp_is_msi(".msi") && !ms_sharp_is_msi(NULL));
        fixture(home, "sharp-running/runtime/wine/bin/metalsharp-wine", "#!/bin/sh\nexec /bin/sleep 30\n");
        assert(chmod(wine_path, 0700) == 0);
        fixture(home, "sharp-running/games/Example.exe", "game");
        snprintf(library, sizeof(library),
                 "[{\"id\":\"sharp-smoke\",\"name\":\"Smoke App\",\"exe_path\":\"%s\","
                 "\"install_dir\":\"%s\",\"engine\":\"auto\",\"bottle_id\":null}]",
                 exe_path, sharp_home);
        fixture(home, "sharp-running/sharp-library/library.json", library);
        snprintf(launch_body, sizeof(launch_body), "{\"id\":\"sharp-smoke\"}");
        response = ms_sharp_action_json(sharp_home, (const unsigned char*)launch_body, strlen(launch_body), "launch");
        assert(response && strstr(response, "\"ok\":true") && strstr(response, "\"installing_webview2\":false"));
        free(response);
        response = ms_sharp_running_json();
        assert(response && strstr(response, "sharp-smoke") && strstr(response, "\"started\":"));
        free(response);
        sleep(1);
        response = ms_sharp_stop_json((const unsigned char*)stop_body, strlen(stop_body), &status);
        assert(response && status == 200 && strstr(response, "\"ok\":true"));
        free(response);
        /* The running-games poll notices the run ended: its time is the app's play time, and it was just
         * played. */
        ms_sharp_note_exits();
        long long first_playtime = 0;
        {
            char parse_error[96];
            long long last_played = 0;
            char* library_path = join(sharp_home, "sharp-library/library.json");
            char* saved = read_bounded_file(library_path);
            ms_json* parsed = saved ? ms_json_parse(saved, strlen(saved), parse_error, sizeof(parse_error)) : NULL;
            const ms_json* app = parsed ? ms_json_array_get(parsed, 0) : NULL;
            assert(app && ms_json_as_i64(ms_json_object_get(app, "playtime_seconds"), &first_playtime));
            assert(first_playtime >= 1 && first_playtime < 30);
            assert(ms_json_as_i64(ms_json_object_get(app, "last_played_at"), &last_played));
            assert(last_played >= (long long)time(NULL) - 30);
            ms_json_free(parsed);
            free(saved);
            free(library_path);
        }
        response = ms_sharp_running_json();
        assert(response && !strstr(response, "sharp-smoke"));
        free(response);
        response = ms_sharp_action_json(sharp_home, (const unsigned char*)launch_body, strlen(launch_body), "launch");
        assert(response && strstr(response, "\"ok\":true"));
        free(response);
        sleep(1);
        response = ms_sharp_stop_all_json(&status);
        assert(response && status == 200 && strstr(response, "\"stopped\":1"));
        free(response);
        /* Stopping every app adds each one's run as well. */
        {
            char parse_error[96];
            long long playtime = 0;
            response = ms_sharp_library_json(sharp_home);
            ms_json* parsed =
                response ? ms_json_parse(response, strlen(response), parse_error, sizeof(parse_error)) : NULL;
            const ms_json* app = parsed ? ms_json_array_get(ms_json_object_get(parsed, "apps"), 0) : NULL;
            assert(app && ms_json_as_i64(ms_json_object_get(app, "playtime_seconds"), &playtime));
            assert(playtime >= first_playtime + 1);
            ms_json_free(parsed);
            free(response);
        }
        /* A program that uses WebView2 (a .NET single-file one lists WebView2Loader.dll at its end): its first launch
         * in a prefix without the runtime says MetalSharp Wine installs it, a launch once it is there does not. */
        {
            const char* webview_body = "{\"id\":\"sharp-webview2\"}";
            char* webview_exe = join(sharp_home, "games/Launcher.exe");
            char webview_library[PATH_MAX];
            fixture(home, "sharp-running/games/Launcher.exe", "MZ bundle ... WebView2Loader.dll ... manifest");
            snprintf(webview_library, sizeof(webview_library),
                     "[{\"id\":\"sharp-webview2\",\"name\":\"Launcher\",\"exe_path\":\"%s\","
                     "\"install_dir\":\"%s\",\"engine\":\"auto\",\"bottle_id\":null}]",
                     webview_exe, sharp_home);
            fixture(home, "sharp-running/sharp-library/library.json", webview_library);
            response =
                ms_sharp_action_json(sharp_home, (const unsigned char*)webview_body, strlen(webview_body), "launch");
            assert(response && strstr(response, "\"installing_webview2\":true"));
            free(response);
            response = ms_sharp_stop_all_json(&status);
            free(response);
            fixture(home,
                    "sharp-running/prefix-steam/drive_c/Program Files (x86)/Microsoft/EdgeWebView/Application/"
                    "157.0.4341.60/msedgewebview2.exe",
                    "MZ");
            response =
                ms_sharp_action_json(sharp_home, (const unsigned char*)webview_body, strlen(webview_body), "launch");
            assert(response && strstr(response, "\"installing_webview2\":false"));
            free(response);
            response = ms_sharp_stop_all_json(&status);
            free(response);
            free(webview_exe);
        }
        free(sharp_home);
        free(wine_path);
        free(exe_path);
    }
    /* A Windows program launches with its saved launch arguments, after the ones it came with. */
    {
        char* sharp_home = join(home, "sharp-args");
        char* wine_path = join(sharp_home, "runtime/wine/bin/metalsharp-wine");
        char* args_path = join(sharp_home, "launch.txt");
        char* exe_path = join(sharp_home, "games/Example.exe");
        char library[PATH_MAX * 2];
        char script[PATH_MAX * 2];
        const char* body = "{\"id\":\"sharp-args\"}";
        char* response;
        char* launched;
        int status = 0;
        snprintf(script, sizeof(script),
                 "#!/bin/sh\nfor arg in \"$@\"; do printf '[%%s]\\n' \"$arg\"; done > '%s.tmp'\n"
                 "echo END >> '%s.tmp'\nmv '%s.tmp' '%s'\nexec /bin/sleep 30\n",
                 args_path, args_path, args_path, args_path);
        fixture(home, "sharp-args/runtime/wine/bin/metalsharp-wine", script);
        assert(chmod(wine_path, 0700) == 0);
        fixture(home, "sharp-args/games/Example.exe", "MZ game");
        snprintf(library, sizeof(library),
                 "[{\"id\":\"sharp-args\",\"name\":\"Args App\",\"exe_path\":\"%s\","
                 "\"install_dir\":\"%s/games\",\"engine\":\"auto\",\"bottle_id\":null,"
                 "\"launch_args\":[\"-preset\"]}]",
                 exe_path, sharp_home);
        fixture(home, "sharp-args/sharp-library/library.json", library);
        response = ms_sharp_action_json(sharp_home, (const unsigned char*)"{\"id\":\"sharp-args\",\"args\":[1]}",
                                        strlen("{\"id\":\"sharp-args\",\"args\":[1]}"), "set-launch-args");
        assert(response && strstr(response, "\"ok\":false"));
        free(response);
        {
            const char* args_body = "{\"id\":\"sharp-args\",\"args\":[\"-dx11\",\"two words\"]}";
            response =
                ms_sharp_action_json(sharp_home, (const unsigned char*)args_body, strlen(args_body), "set-launch-args");
            assert(response && strstr(response, "\"ok\":true"));
            free(response);
        }
        response = ms_sharp_action_json(sharp_home, (const unsigned char*)body, strlen(body), "launch");
        assert(response && strstr(response, "\"ok\":true"));
        free(response);
        launched = wait_for_file_text(args_path);
        assert(launched);
        {
            char expected[PATH_MAX + 64];
            snprintf(expected, sizeof(expected), "[%s]\n[-preset]\n[-dx11]\n[two words]\nEND\n", exe_path);
            assert(strstr(launched, expected));
        }
        free(launched);
        response = ms_sharp_stop_all_json(&status);
        assert(response && status == 200);
        free(response);
        /* Its own display mode, resolution and controller input apply over the shared ones; a value that isn't
         * one of the choices saves nothing, and null goes back to the shared choice. */
        {
            const char* invalid = "{\"id\":\"sharp-args\",\"windowMode\":\"windowed\",\"gameResolution\":\"9x9\"}";
            const char* own = "{\"id\":\"sharp-args\",\"windowMode\":\"windowed\","
                              "\"gameResolution\":\"1920x1080\",\"controllerInput\":\"x\"}";
            const char* shared = "{\"id\":\"sharp-args\",\"windowMode\":null,\"gameResolution\":null}";
            char expected[PATH_MAX + 128];
            char* shims = join(sharp_home, "games/.metalsharp/input-shims.json");
            char* shim_text;
            response =
                ms_sharp_action_json(sharp_home, (const unsigned char*)invalid, strlen(invalid), "set-preferences");
            assert(response && strstr(response, "\"ok\":false"));
            free(response);
            response = ms_sharp_library_json(sharp_home);
            assert(response && !strstr(response, "window_mode"));
            free(response);
            response = ms_sharp_action_json(sharp_home, (const unsigned char*)own, strlen(own), "set-preferences");
            assert(response && strstr(response, "\"ok\":true"));
            free(response);
            response = ms_sharp_library_json(sharp_home);
            assert(response && strstr(response, "\"window_mode\":\"windowed\"") &&
                   strstr(response, "\"game_resolution\":\"1920x1080\"") &&
                   strstr(response, "\"controller_input\":\"x\""));
            free(response);
            (void)unlink(args_path);
            response = ms_sharp_action_json(sharp_home, (const unsigned char*)body, strlen(body), "launch");
            assert(response && strstr(response, "\"ok\":true"));
            free(response);
            launched = wait_for_file_text(args_path);
            snprintf(expected, sizeof(expected), "[explorer]\n[/desktop=MetalSharp,1920x1080]\n[%s]\n[-preset]\n",
                     exe_path);
            assert(launched && strstr(launched, expected));
            free(launched);
            shim_text = ms_wine_is_fex() ? NULL : read_bounded_file(shims);
            assert(ms_wine_is_fex() || (shim_text && strstr(shim_text, "\"mode\":\"x\"")));
            free(shim_text);
            response = ms_sharp_stop_all_json(&status);
            free(response);
            response =
                ms_sharp_action_json(sharp_home, (const unsigned char*)shared, strlen(shared), "set-preferences");
            assert(response && strstr(response, "\"ok\":true"));
            free(response);
            response = ms_sharp_library_json(sharp_home);
            assert(response && strstr(response, "\"window_mode\":null") &&
                   strstr(response, "\"game_resolution\":null") && strstr(response, "\"controller_input\":\"x\""));
            free(response);
            free(shims);
        }
        free(sharp_home);
        free(wine_path);
        free(args_path);
        free(exe_path);
    }
    /* What a setup installed joins the library, but not Microsoft Edge or its WebView2 Runtime, which MetalSharp Wine
     * installs for a program using WebView2 (NoHesi Launcher). */
    {
        char* sharp_home = join(home, "sharp-adopt");
        char* setup = join(home, "sharp-adopt-downloads/Example-Setup.exe");
        char* drive_c = join(home, "sharp-adopt/prefix-steam/drive_c");
        char* dosdevices = join(home, "sharp-adopt/prefix-steam/dosdevices");
        char *c_drive = dosdevices ? join(dosdevices, "c:") : NULL, *response;
        char library[PATH_MAX], reg[2048];
        long long now = (long long)time(NULL);
        fixture(home, "sharp-adopt-downloads/Example-Setup.exe", "MZ setup");
        fixture(home, "sharp-adopt/prefix-steam/drive_c/Program Files/Example Game/Game.exe", "MZ game");
        fixture(home,
                "sharp-adopt/prefix-steam/drive_c/Program Files (x86)/Microsoft/EdgeWebView/Application/"
                "157.0.4341.60/msedgewebview2.exe",
                "MZ edge");
        assert(drive_c && c_drive && ensure_directory(dosdevices) && symlink(drive_c, c_drive) == 0);
        snprintf(reg, sizeof(reg),
                 "WINE REGISTRY Version 2\n\n"
                 "[Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\Example Game] %lld\n"
                 "\"DisplayName\"=\"Example Game\"\n"
                 "\"DisplayIcon\"=\"C:\\\\Program Files\\\\Example Game\\\\Game.exe\"\n\n"
                 "[Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\Microsoft EdgeWebView] %lld\n"
                 "\"DisplayName\"=\"Microsoft Edge WebView2 Runtime\"\n"
                 "\"DisplayIcon\"=\"C:\\\\Program Files (x86)\\\\Microsoft\\\\EdgeWebView\\\\Application\\\\"
                 "157.0.4341.60\\\\msedgewebview2.exe,0\"\n",
                 now, now);
        fixture(home, "sharp-adopt/prefix-steam/system.reg", reg);
        snprintf(library, sizeof(library),
                 "[{\"id\":\"sharp-adopt-setup\",\"name\":\"Example-Setup\",\"exe_path\":\"%s\","
                 "\"install_dir\":\"%s\",\"engine\":\"auto\",\"bottle_id\":null,\"installed_at\":%lld}]",
                 setup, home, now - 10);
        fixture(home, "sharp-adopt/sharp-library/library.json", library);
        response = ms_sharp_library_json(sharp_home);
        assert(response && strstr(response, "Example Game/Game.exe") && !strstr(response, "msedgewebview2"));
        free(response);
        free(c_drive);
        free(dosdevices);
        free(drive_c);
        free(setup);
        free(sharp_home);
    }
    /* A Moonscraper installed before 0.80 (engine "auto", a prefix without the runtime's fonts) moves
     * to DXMT at launch and gets the fonts its prefix lacks; a font already there is kept. */
    {
        char* sharp_home = join(home, "sharp-moon");
        char* wine_path = join(sharp_home, "runtime/wine/bin/metalsharp-wine");
        char* prefix = join(sharp_home, "bottles/installer_moonscraper/prefix");
        char* exe_path = join(prefix, "drive_c/Program Files/Moonscraper Chart Editor/Moonscraper Chart Editor.exe");
        char library[PATH_MAX * 2], bottle[PATH_MAX];
        const char* launch_body = "{\"id\":\"sharp-moon\"}";
        int status = 0;
        char* response;
        char* text;
        fixture(home, "sharp-moon/runtime/wine/bin/metalsharp-wine", "#!/bin/sh\nexec /bin/sleep 30\n");
        assert(chmod(wine_path, 0700) == 0);
        fixture(home, "sharp-moon/runtime/wine/share/wine/fonts/arial.ttf", "liberation arial");
        fixture(home, "sharp-moon/runtime/wine/share/wine/fonts/times.ttf", "liberation times");
        fixture(home, "sharp-moon/runtime/wine/share/wine/fonts/tahoma.ttf", "wine tahoma");
        fixture(home,
                "sharp-moon/bottles/installer_moonscraper/prefix/drive_c/Program Files/Moonscraper Chart Editor/"
                "Moonscraper Chart Editor.exe",
                "game");
        fixture(home, "sharp-moon/bottles/installer_moonscraper/prefix/drive_c/windows/Fonts/times.ttf",
                "microsoft times");
        snprintf(bottle, sizeof(bottle), "{\"id\":\"installer_moonscraper\",\"prefix_path\":\"%s\"}", prefix);
        fixture(home, "sharp-moon/bottles/installer_moonscraper/bottle.json", bottle);
        snprintf(library, sizeof(library),
                 "[{\"id\":\"sharp-moon\",\"name\":\"Moonscraper Chart Editor\",\"exe_path\":\"%s\","
                 "\"install_dir\":\"%s/drive_c/Program Files/Moonscraper Chart Editor\",\"engine\":\"auto\","
                 "\"bottle_id\":\"installer_moonscraper\"}]",
                 exe_path, prefix);
        fixture(home, "sharp-moon/sharp-library/library.json", library);
        response = ms_sharp_action_json(sharp_home, (const unsigned char*)launch_body, strlen(launch_body), "launch");
        assert(response && strstr(response, "\"ok\":true") && strstr(response, "\"pipeline\":\"dxmt\""));
        free(response);
        text = read_hook_fixture(home, "sharp-moon/sharp-library/library.json");
        assert(text && strstr(text, "\"engine\":\"dxmt\""));
        free(text);
        text =
            read_hook_fixture(home, "sharp-moon/bottles/installer_moonscraper/prefix/drive_c/windows/Fonts/arial.ttf");
        assert(text && !strcmp(text, "liberation arial"));
        free(text);
        text =
            read_hook_fixture(home, "sharp-moon/bottles/installer_moonscraper/prefix/drive_c/windows/Fonts/tahoma.ttf");
        assert(text && !strcmp(text, "wine tahoma"));
        free(text);
        text =
            read_hook_fixture(home, "sharp-moon/bottles/installer_moonscraper/prefix/drive_c/windows/Fonts/times.ttf");
        assert(text && !strcmp(text, "microsoft times"));
        free(text);
        response = ms_sharp_stop_all_json(&status);
        assert(response && status == 200 && strstr(response, "\"stopped\":1"));
        free(response);
        free(sharp_home);
        free(wine_path);
        free(prefix);
        free(exe_path);
    }
    /* A new Moonscraper install extracts with the runtime's innoextract (no Homebrew one) and
     * defaults to DXMT. */
    {
        char* sharp_home = join(home, "sharp-moon-install");
        char* extractor = join(sharp_home, "runtime/wine/bin/innoextract");
        char* installer = join(home, "sharp-moon-downloads/MSCE.1.5.13.Installer.Win64.exe");
        char body[PATH_MAX];
        char* response;
        char* text;
        /* innoextract --extract --silent --output-dir DIR INSTALLER */
        fixture(home, "sharp-moon-install/runtime/wine/bin/innoextract",
                "#!/bin/sh\nmkdir -p \"$4/app\" && echo game > \"$4/app/Moonscraper Chart Editor.exe\"\n");
        assert(chmod(extractor, 0700) == 0);
        fixture(home, "sharp-moon-downloads/MSCE.1.5.13.Installer.Win64.exe", "MZ inno");
        snprintf(body, sizeof(body), "{\"srcPath\":\"%s\"}", installer);
        response = ms_sharp_action_json(sharp_home, (const unsigned char*)body, strlen(body), "install");
        assert(response && strstr(response, "\"ok\":true") && strstr(response, "\"engine\":\"dxmt\""));
        free(response);
        text = read_hook_fixture(home, "sharp-moon-install/bottles/installer_moonscraper/bottle.json");
        assert(text && strstr(text, "\"preferred_pipeline\":\"dxmt\""));
        free(text);
        free(sharp_home);
        free(extractor);
        free(installer);
    }
    /* A setup is named by its file and keeps one entry when it is picked again (the frontend runs it each time). */
    {
        char* sharp_home = join(home, "sharp-setup-again");
        char* installer = join(home, "sharp-setup-downloads/NoHesiLauncher-Setup.exe");
        char body[PATH_MAX];
        char *first, *again, *text;
        fixture(home, "sharp-setup-downloads/NoHesiLauncher-Setup.exe", "MZ inno");
        snprintf(body, sizeof(body), "{\"srcPath\":\"%s\"}", installer);
        first = ms_sharp_action_json(sharp_home, (const unsigned char*)body, strlen(body), "install");
        assert(first && strstr(first, "\"ok\":true") && strstr(first, "\"name\":\"NoHesiLauncher-Setup\""));
        again = ms_sharp_action_json(sharp_home, (const unsigned char*)body, strlen(body), "install");
        assert(again && strstr(again, "\"ok\":true"));
        {
            /* the same "id":"sharp_..." in both answers */
            const char* a = strstr(first, "\"id\":\"");
            const char* b = strstr(again, "\"id\":\"");
            size_t length = a ? strcspn(a + 6, "\"") + 6 : 0;
            assert(a && b && length > 6 && !strncmp(a, b, length + 1));
        }
        text = read_hook_fixture(home, "sharp-setup-again/sharp-library/library.json");
        assert(text);
        {
            int entries = 0;
            for (const char* p = text; (p = strstr(p, "\"exe_path\"")); p++)
                entries++;
            assert(entries == 1);
        }
        free(text);
        free(first);
        free(again);
        free(installer);
        free(sharp_home);
    }
#ifdef __APPLE__
    {
        char *sharp_home = join(home, "sharp-detached"), *game_dir = join(home, "sharp-detached-game"),
             *runtime_bin = join(home, "sharp-detached/runtime/wine/bin"),
             *helper = join(home, "sharp-detached/runtime/wine/bin/sharp-child");
        char source[PATH_MAX], library[PATH_MAX], body[256];
        const char* stop_body = "{\"id\":\"sharp-detached-test\"}";
        int status = 0;
        char* response;
        assert(sharp_home && game_dir && runtime_bin && helper);
        assert(realpath(argv[0], source) && ensure_directory(game_dir) && ensure_directory(runtime_bin));
        assert(copy_file_path(source, helper) && chmod(helper, 0700) == 0);
        snprintf(library, sizeof(library), "[{\"id\":\"sharp-detached-test\",\"install_dir\":\"%s\"}]", game_dir);
        fixture(home, "sharp-detached/sharp-library/library.json", library);
        for (int iteration = 0; iteration < 2; ++iteration) {
            pid_t detached_pid = 0;
            pid_t launcher = spawn_sharp_detached_fixture(game_dir, helper, &detached_pid);
            snprintf(body, sizeof(body), "{\"id\":\"sharp-detached-test\",\"pid\":%ld}", (long)launcher);
            response = ms_sharp_track_running_json(sharp_home, (const unsigned char*)body, strlen(body));
            assert(response && strstr(response, "\"ok\":true"));
            free(response);
            struct timespec startup_delay = {0, 100000000L};
            (void)nanosleep(&startup_delay, NULL);
            response = ms_sharp_running_json();
            assert(response && strstr(response, "sharp-detached-test"));
            free(response);
            if (iteration == 0) {
                response = ms_sharp_stop_json((const unsigned char*)stop_body, strlen(stop_body), &status);
                assert(response && status == 200 && strstr(response, "\"ok\":true"));
                free(response);
            } else {
                response = ms_sharp_stop_all_json(&status);
                assert(response && status == 200 && strstr(response, "\"stopped\":1"));
                free(response);
            }
            for (int retry = 0; retry < 20 && (kill(detached_pid, 0) == 0 || errno == EPERM); ++retry)
                (void)nanosleep(&startup_delay, NULL);
            assert(kill(detached_pid, 0) != 0 && errno == ESRCH);
            response = ms_sharp_running_json();
            assert(response && !strstr(response, "sharp-detached-test"));
            free(response);
        }
        free(sharp_home);
        free(game_dir);
        free(runtime_bin);
        free(helper);
    }
#endif
    {
        const char* sharp_manifest = "[{\"id\":\"sharp_test\",\"name\":\"Original Name\",\"exe_path\":\"/tmp/app.exe\","
                                     "\"install_dir\":\"/tmp\",\"engine\":\"auto\",\"cover_position_x\":50,"
                                     "\"cover_position_y\":50}]";
        const char* rename_body = "{\"id\":\"sharp_test\",\"name\":\"  Renamed App  \"}";
        const char* empty_name_body = "{\"id\":\"sharp_test\",\"name\":\"   \"}";
        const char* set_position_body = "{\"id\":\"sharp_test\",\"x\":17,\"y\":83}";
        char* sharp_home = join(home, "sharp-test");
        char* response;
        fixture(home, "sharp-test/sharp-library/library.json", sharp_manifest);
        response = ms_sharp_action_json(sharp_home, (const unsigned char*)rename_body, strlen(rename_body), "rename");
        assert(response && strstr(response, "\"ok\":true"));
        free(response);
        response = ms_sharp_library_json(sharp_home);
        assert(response && strstr(response, "\"name\":\"Renamed App\""));
        assert(strstr(response, "\"exe_path\":\"/tmp/app.exe\""));
        free(response);
        response =
            ms_sharp_action_json(sharp_home, (const unsigned char*)empty_name_body, strlen(empty_name_body), "rename");
        assert(response && strstr(response, "name is required"));
        free(response);
        response = ms_sharp_library_json(sharp_home);
        assert(response && strstr(response, "\"name\":\"Renamed App\""));
        free(response);
        response = ms_sharp_action_json(sharp_home, (const unsigned char*)set_position_body, strlen(set_position_body),
                                        "set-cover-position");
        assert(response && strstr(response, "\"ok\":true"));
        free(response);
        response = ms_sharp_library_json(sharp_home);
        assert(response && strstr(response, "\"cover_position_x\":17"));
        assert(strstr(response, "\"cover_position_y\":83"));
        free(response);
        free(sharp_home);
    }
    unsetenv("METALSHARP_TEST_SENTINEL");
#ifdef __APPLE__
    unsetenv("ROSETTA_ADVERTISE_AVX");
    set_rosetta_avx_env();
    assert(getenv("ROSETTA_ADVERTISE_AVX") && !strcmp(getenv("ROSETTA_ADVERTISE_AVX"), "1"));
    unsetenv("ROSETTA_ADVERTISE_AVX");
#endif
    fixture(home, "graphics-scan/d3d12/Binaries/Win64/D3D12Core.DLL", "d3d12");
    fixture(home, "graphics-scan/dxmt/d3d11.dll", "d3d11");
    fixture(home, "graphics-scan/dxmt10/d3d10core.dll", "d3d10");
    fixture(home, "graphics-scan/dxmt32/i386-windows/D3D10.DLL", "i386 d3d10");
    fixture(home, "graphics-scan/dxmt32_11/i386-windows/D3D11.DLL", "i386 d3d11");
    fixture(home, "graphics-scan/d3d9/D3D9.DLL", "d3d9");
    fixture(home, "graphics-scan/priority/i386/d3d11.dll", "i386 d3d11");
    fixture(home, "graphics-scan/priority/d3d12.dll", "d3d12");
    char* graphics_path = join(home, "graphics-scan/d3d12");
    assert(!strcmp(ms_steam_detect_graphics_pipeline(graphics_path), "d3dmetal"));
    free(graphics_path);
    graphics_path = join(home, "graphics-scan/dxmt");
    assert(!strcmp(ms_steam_detect_graphics_pipeline(graphics_path), "dxmt"));
    free(graphics_path);
    graphics_path = join(home, "graphics-scan/dxmt10");
    assert(!strcmp(ms_steam_detect_graphics_pipeline(graphics_path), "dxmt"));
    free(graphics_path);
    graphics_path = join(home, "graphics-scan/dxmt32");
    assert(!strcmp(ms_steam_detect_graphics_pipeline(graphics_path), "dxmt_32"));
    free(graphics_path);
    graphics_path = join(home, "graphics-scan/dxmt32_11");
    assert(!strcmp(ms_steam_detect_graphics_pipeline(graphics_path), "dxmt_32"));
    free(graphics_path);
    graphics_path = join(home, "graphics-scan/d3d9");
    assert(!strcmp(ms_steam_detect_graphics_pipeline(graphics_path), "d3d9"));
    free(graphics_path);
    graphics_path = join(home, "graphics-scan/priority");
    assert(!strcmp(ms_steam_detect_graphics_pipeline(graphics_path), "d3dmetal"));
    free(graphics_path);
    graphics_path = join(home, "graphics-scan/none");
    assert(ms_steam_detect_graphics_pipeline(graphics_path) == NULL);
    free(graphics_path);

    fixture(home, "cyberpunk/REDprelauncher.exe", "launcher executable");
    fixture(home, "cyberpunk/bin/x64/Cyberpunk2077.exe", "game executable");
    char* cyberpunk_dir = join(home, "cyberpunk");
    char* cyberpunk_exe = preferred_steam_game_executable(cyberpunk_dir, 1091500, "d3dmetal");
    assert(cyberpunk_exe && strstr(cyberpunk_exe, "/cyberpunk/bin/x64/Cyberpunk2077.exe"));
    free(cyberpunk_exe);
    free(cyberpunk_dir);

    fixture(home, "cs2/game/bin/win64/vconsole2.exe", "console helper");
    fixture(home, "cs2/game/bin/win64/cs2.exe", "game executable");
    char* cs2_dir = join(home, "cs2");
    char* cs2_exe = preferred_steam_game_executable(cs2_dir, 730, "dxmt");
    assert(cs2_exe && strstr(cs2_exe, "/game/bin/win64/cs2.exe"));
    assert(executable_helper_name("vconsole2.exe"));
    free(cs2_exe);
    free(cs2_dir);

    fixture(home, "aniimo/repair.exe", "repair helper");
    fixture(home, "aniimo/KernelDumpAnalyzer.exe", "dump helper");
    fixture(home, "aniimo/Aniimo.exe", "game executable");
    char* aniimo_dir = join(home, "aniimo");
    char* aniimo_exe = preferred_steam_game_executable(aniimo_dir, 4126040, "d3dmetal");
    assert(aniimo_exe && strstr(aniimo_exe, "/aniimo/Aniimo.exe"));
    free(aniimo_exe);
    free(aniimo_dir);

    // DOOM (2016) runs its OpenGL renderer on WineMetalGL, not -vulkan (MoltenVK
    // cannot create its Vulkan device).
    fixture(home, "doom/DOOMx64vk.exe", "Vulkan executable");
    fixture(home, "doom/DOOMx64.exe", "OpenGL executable");
    char* doom_dir = join(home, "doom");
    char* doom_exe = preferred_steam_game_executable(doom_dir, 379720, "wine_bare");
    assert(doom_exe && strstr(doom_exe, "/doom/DOOMx64.exe"));
    free(doom_exe);
    free(doom_dir);
    {
        char* args[8] = {0};
        size_t count = 0;
        build_launch_args(379720, "wine_bare", args, &count, sizeof(args) / sizeof(args[0]));
        assert(count == 0);
    }

    fixture(home, "helldivers/tools/gguninst.exe", "GameGuard uninstaller");
    fixture(home, "helldivers/bin/helldivers2.exe", "game executable");
    char* helldivers_dir = join(home, "helldivers");
    char* helldivers_exe = preferred_steam_game_executable(helldivers_dir, 553850, "dxmt");
    assert(helldivers_exe && strstr(helldivers_exe, "/helldivers/bin/helldivers2.exe"));
    {
        char launch_cwd[PATH_MAX];
        char launch_program[PATH_MAX];
        assert(direct_game_launch_paths(helldivers_exe, 553850, launch_cwd, sizeof(launch_cwd), launch_program,
                                        sizeof(launch_program)));
        assert(!strcmp(launch_cwd, helldivers_dir));
        assert(!strcmp(launch_program, "bin/helldivers2.exe"));
    }
    free(helldivers_exe);
    free(helldivers_dir);

    fixture(home, "eve/Launcher/evelauncher.exe", "EVE Steam launcher");
    char* eve_dir = join(home, "eve");
    char* eve_dosdevices = join(home, "prefix-steam/dosdevices");
    char* e_drive = join(eve_dosdevices, "e:");
    char* c_drive = join(eve_dosdevices, "c:");
    char* local_eve_dir = join(home, "prefix-steam/drive_c/Program Files (x86)/Steam/steamapps/common/Eve Online");
    assert(ensure_directory(eve_dosdevices));
    assert(symlink(home, e_drive) == 0);
    assert(symlink("../drive_c", c_drive) == 0);
    assert(ensure_directory(local_eve_dir));
    pe_fixture(home, "eve/app-1.9.9/eve-online.exe", 0x8664);
    pe_fixture(home, "eve/app-1.16.1/eve-online.exe", 0x8664);
    pe_fixture(home, "eve/app-2.0.0/eve-online.exe", 0x014c);
    char* eve_exe = preferred_steam_game_executable(eve_dir, 8500, "dxmt_32");
    assert(eve_exe && strstr(eve_exe, "/eve/Launcher/evelauncher.exe"));
    {
        char launch_cwd[PATH_MAX];
        char launch_program[PATH_MAX];
        assert(direct_game_launch_paths(eve_exe, 8500, launch_cwd, sizeof(launch_cwd), launch_program,
                                        sizeof(launch_program)));
        assert(!strcmp(launch_cwd, eve_dir));
        assert(!strcmp(launch_program, "Launcher/evelauncher.exe"));
    }
    char* eve_client = latest_eve_online_client_executable(eve_dir);
    assert(eve_client && strstr(eve_client, "/eve/app-1.16.1/eve-online.exe"));
    {
        char (*paths)[PATH_MAX] = calloc(26, sizeof(*paths));
        size_t count = eve_install_dir_wine_paths(home, eve_dir, paths, 26);
        assert(count >= 2);
        assert(eve_wine_process_command("wine E:\\eve\\Launcher\\evelauncher.exe", (const char (*)[PATH_MAX])paths,
                                        count));
        assert(!eve_wine_process_command("wine E:\\other\\eve-online.exe", (const char (*)[PATH_MAX])paths, count));
        free(paths);
        paths = calloc(26, sizeof(*paths));
        count = eve_install_dir_wine_paths(home, local_eve_dir, paths, 26);
        assert(count >= 1);
        assert(eve_wine_process_command(
            "wine C:\\Program Files (x86)\\Steam\\steamapps\\common\\Eve Online\\Launcher\\evelauncher.exe",
            (const char (*)[PATH_MAX])paths, count));
        assert(
            eve_wine_process_command("wine C:\\CCP\\EVE\\tq\\bin64\\exefile.exe", (const char (*)[PATH_MAX])NULL, 0));
        free(paths);
        assert(unlink(c_drive) == 0);
        assert(unlink(e_drive) == 0);
    }
    char eve_steam_url[512];
    assert(format_steam_run_url(eve_steam_url, sizeof(eve_steam_url), 8500, D3DMETAL_LAUNCHER_STEAM_ARGS));
    assert(!strcmp(eve_steam_url,
                   "steam://run/8500//--no-sandbox%20--in-process-gpu%20--disable-gpu%20--disable-d3d11%20"
                   "--enable-unsafe-swiftshader%20--use-gl=angle%20--use-angle=swiftshader-webgl"));
    char marvel_steam_url[128];
    assert(format_steam_run_url(marvel_steam_url, sizeof(marvel_steam_url), 2767030, MARVEL_RIVALS_STEAM_ARGS));
    assert(!strcmp(marvel_steam_url, "steam://run/2767030//-windowed"));
    assert(marvel_rivals_uses_steam_bootstrap(2767030, "d3dmetal"));
    assert(!marvel_rivals_uses_steam_bootstrap(2767030, "vkd3d"));
    assert(!marvel_rivals_uses_steam_bootstrap(8500, "d3dmetal"));
    char baldurs_gate_3_steam_url[64];
    assert(format_steam_run_url(baldurs_gate_3_steam_url, sizeof(baldurs_gate_3_steam_url), 1086940, NULL));
    assert(!strcmp(baldurs_gate_3_steam_url, "steam://run/1086940"));
    assert(baldurs_gate_3_uses_steam_bootstrap(1086940, "d3dmetal"));
    assert(!baldurs_gate_3_uses_steam_bootstrap(1086940, "vkd3d"));
    assert(!baldurs_gate_3_uses_steam_bootstrap(2767030, "d3dmetal"));
    assert(baldurs_gate_3_process_rank("Z:\\SteamLibrary\\steamapps\\common\\Baldurs Gate 3\\bin\\bg3_dx11.exe") == 3);
    assert(baldurs_gate_3_process_rank("..\\bin\\bg3_dx11.exe -externalcrashhandler") == 3);
    assert(baldurs_gate_3_process_rank("Z:\\SteamLibrary\\steamapps\\common\\Baldurs Gate 3\\bin\\bg3.exe") == 2);
    assert(baldurs_gate_3_process_rank("Z:\\Other\\bg3.exe") == 2);
    assert(baldurs_gate_3_process_matches(3, false, true));
    assert(!baldurs_gate_3_process_matches(3, false, false));
    assert(baldurs_gate_3_process_matches(1, true, false));
    assert(!baldurs_gate_3_process_matches(0, true, true));
    assert(baldurs_gate_3_process_rank("Z:\\SteamLibrary\\steamapps\\common\\Baldurs Gate 3\\LariLauncher.exe") == 1);
    assert(baldurs_gate_3_process_rank("Z:\\SteamLibrary\\steamapps\\common\\Baldurs Gate "
                                       "3\\Launcher\\runtimes\\CefSharp.BrowserSubprocess.exe") == 0);
    const char* marvel_command =
        "Z:\\Volumes\\AverySSD\\SteamLibrary\\steamapps\\common\\MarvelRivals\\MarvelGame\\Marvel\\"
        "Binaries\\Win64\\Marvel-Win64-Shipping.exe";
    assert(marvel_rivals_process_rank(marvel_command) == 4);
    assert(command_contains_wine_path(marvel_command,
                                      "Z:\\Volumes\\AverySSD\\SteamLibrary\\steamapps\\common\\MarvelRivals"));
    assert(!command_contains_wine_path(marvel_command, "Z:\\Volumes\\OtherDrive\\MarvelRivals"));
    const char* baldurs_gate_3_command =
        "Z:\\Volumes\\AverySSD\\SteamLibrary\\steamapps\\common\\Baldurs Gate 3\\bin\\bg3_dx11.exe";
    assert(command_contains_wine_path(baldurs_gate_3_command,
                                      "Z:\\Volumes\\AverySSD\\SteamLibrary\\steamapps\\common\\Baldurs Gate 3"));
    assert(!command_contains_wine_path(baldurs_gate_3_command,
                                       "Z:\\Volumes\\OtherDrive\\SteamLibrary\\steamapps\\common\\Baldurs Gate 3"));
    {
        char overrides[1024];
        assert(format_steam_pipeline_overrides(overrides, sizeof(overrides), "d3dmetal"));
        assert(strstr(overrides, "d3d10core=n,b"));
        assert(strstr(overrides, "bcrypt=b"));
        assert(strstr(overrides, "ncrypt=b"));
        /* The Steam overlay loads in games Steam launches: no route disables
         * GameOverlayRenderer. */
        const char* pipelines[] = {"vkd3d", "d3d9", "dxmt", "dxmt_32", "d3dmetal", "wine_bare"};
        for (size_t i = 0; i < sizeof(pipelines) / sizeof(pipelines[0]); i++) {
            assert(format_steam_pipeline_overrides(overrides, sizeof(overrides), pipelines[i]));
            assert(!strstr(overrides, "gameoverlayrenderer"));
        }
    }
    {
        char* args[16];
        size_t arg_count = 0;
        build_launch_args(8500, "dxmt", args, &arg_count, sizeof(args) / sizeof(args[0]));
        assert(arg_count == 7);
        assert(!strcmp(args[0], "--no-sandbox"));
        assert(!strcmp(args[6], "--use-angle=swiftshader-webgl"));
    }
    {
        int handoff_pipe[2];
        pid_t handoff_child;
        int child_status;
        assert(pipe(handoff_pipe) == 0);
        handoff_child = fork();
        assert(handoff_child >= 0);
        if (handoff_child == 0) {
            char byte;
            close(handoff_pipe[1]);
            (void)read(handoff_pipe[0], &byte, 1);
            _exit(0);
        }
        close(handoff_pipe[0]);
        ms_process_register_pending_game(8499, handoff_child, 15);
        ms_process_register_game(8499, getpid());
        close(handoff_pipe[1]);
        usleep(20000);
        char* reap_probe = ms_process_running_json(home);
        assert(reap_probe && strstr(reap_probe, "\"appid\":8499"));
        free(reap_probe);
        errno = 0;
        assert(waitpid(handoff_child, &child_status, WNOHANG) == -1 && errno == ECHILD);
        ms_process_register_pending_game(8499, handoff_child, 0);
        reap_probe = ms_process_running_json(home);
        assert(reap_probe && !strstr(reap_probe, "\"appid\":8499"));
        free(reap_probe);
    }
    {
        pid_t grace_child = fork();
        assert(grace_child >= 0);
        if (grace_child == 0)
            _exit(0);
        ms_process_register_pending_game(8498, grace_child, 1);
        char* grace_probe = ms_process_running_json(home);
        assert(grace_probe && strstr(grace_probe, "\"appid\":8498"));
        free(grace_probe);
        usleep(1100000);
        grace_probe = ms_process_running_json(home);
        assert(grace_probe && !strstr(grace_probe, "\"appid\":8498"));
        free(grace_probe);
    }
    ms_process_register_pending_game(8500, getpid(), 15);
    char* running_during_eve_handoff = ms_process_running_json(home);
    assert(running_during_eve_handoff && strstr(running_during_eve_handoff, "\"appid\":8500"));
    free(running_during_eve_handoff);
    {
        int kill_status = 0;
        const char* eve_stop_body = "{\"appid\":8500}";
        char* stopped = ms_process_kill_json(home, eve_stop_body, strlen(eve_stop_body), &kill_status);
        assert(stopped && kill_status == 200 && strstr(stopped, "\"ok\":true"));
        free(stopped);
    }
    free(eve_client);
    free(eve_exe);
    free(eve_dir);
    free(eve_dosdevices);
    free(e_drive);
    free(c_drive);
    free(local_eve_dir);
    {
        char* runtime_dir = join(home, "runtime");
        assert(ensure_directory(runtime_dir));
        free(runtime_dir);
        assert(write_wine_steam_route_pending(home, "d3dmetal"));
        assert(wine_steam_route_marker_is_pending(home, "d3dmetal"));
        assert(!wine_steam_route_marker_is_pending(home, "dxmt"));
        clear_wine_steam_route_marker(home);
    }

    fixture(home, "aoe4/EssenceEditor.exe", "editor executable that must not launch");
    fixture(home, "aoe4/RelicCardinal.exe", "Age of Empires IV game executable");
    char* aoe4_dir = join(home, "aoe4");
    char* aoe4_exe = preferred_steam_game_executable(aoe4_dir, 1466860, "d3dmetal");
    assert(aoe4_exe && strstr(aoe4_exe, "/aoe4/RelicCardinal.exe"));
    free(aoe4_exe);
    free(aoe4_dir);
    {
        const char* game_root = "beamng";
        static const char* const route_files[] = {"d3d10.dll", "d3d11.dll", "d3d12.dll", "dxgi.dll"};
        char* game_dir = join(home, game_root);
        char* executable;
        assert(game_dir);
        pe_fixture(home, "beamng/BeamNG.drive.exe", 0x014c);
        pe_fixture(home, "beamng/Bin64/BeamNG.drive.x64.exe", 0x8664);
        executable = preferred_steam_game_executable(game_dir, 284160, "d3dmetal");
        assert(executable && strstr(executable, "/beamng/Bin64/BeamNG.drive.x64.exe"));
        for (size_t i = 0; i < sizeof(route_files) / sizeof(route_files[0]); i++) {
            char relative[PATH_MAX];
            snprintf(relative, sizeof(relative), "runtime/d3dmetal-gptk4-beta2/wine/x86_64-windows/%s", route_files[i]);
            fixture(home, relative, route_files[i]);
        }
        assert(ms_steam_stage_route_for_executable(home, "d3dmetal", game_dir, executable));
        for (size_t i = 0; i < sizeof(route_files) / sizeof(route_files[0]); i++) {
            char relative[PATH_MAX];
            snprintf(relative, sizeof(relative), "beamng/Bin64/%s", route_files[i]);
            char* staged = join(home, relative);
            assert(staged && access(staged, R_OK) == 0);
            free(staged);
        }
        free(executable);
        free(game_dir);
    }
    {
        char* game_dir = join(home, "witcher3");
        char* resolved;
        char* steam_selected;
        assert(game_dir);
        fixture(home, "witcher3/REDlauncher.exe", "storefront launcher");
        fixture(home, "witcher3/bin/x64/witcher3.exe", "actual game executable");
        resolved = ms_witcher3_game_executable(game_dir);
        assert(resolved && strstr(resolved, "/witcher3/bin/x64/witcher3.exe"));
        steam_selected = preferred_steam_game_executable(game_dir, 292030, "d3dmetal");
        assert(steam_selected && strstr(steam_selected, "/witcher3/bin/x64/witcher3.exe"));
        free(resolved);
        free(steam_selected);
        free(game_dir);
    }
    {
        char parse_error[128];
        char* defaults_json = ms_mtsp_default_rules_json();
        ms_json* defaults = defaults_json
                                ? ms_json_parse(defaults_json, strlen(defaults_json), parse_error, sizeof(parse_error))
                                : NULL;
        const ms_json* rules = defaults ? ms_json_object_get(defaults, "rules") : NULL;
        bool found = false;
        assert(defaults && rules);
        for (size_t i = 0; i < ms_json_array_length(rules); i++) {
            const ms_json* rule = ms_json_array_get(rules, i);
            long long appid = 0;
            char* pipeline = NULL;
            char* executable = NULL;
            if (!ms_json_as_i64(ms_json_object_get(rule, "appid"), &appid) || appid != 2767030)
                continue;
            assert(ms_json_as_string(ms_json_object_get(rule, "default_pipeline"), &pipeline));
            assert(!strcmp(pipeline, "d3dmetal"));
            const ms_json* exe_names = ms_json_object_get(rule, "exe_names");
            assert(exe_names && ms_json_array_length(exe_names) == 1);
            assert(ms_json_as_string(ms_json_array_get(exe_names, 0), &executable));
            assert(!strcmp(executable, "MarvelGame/Marvel/Binaries/Win64/Marvel-Win64-Shipping.exe"));
            free(pipeline);
            free(executable);
            found = true;
            break;
        }
        assert(found);
        ms_json_free(defaults);
        free(defaults_json);
    }
    {
        char parse_error[128];
        char* defaults_json = ms_mtsp_default_rules_json();
        ms_json* defaults = defaults_json
                                ? ms_json_parse(defaults_json, strlen(defaults_json), parse_error, sizeof(parse_error))
                                : NULL;
        const ms_json* rules = defaults ? ms_json_object_get(defaults, "rules") : NULL;
        bool found = false;
        assert(defaults && rules);
        for (size_t i = 0; i < ms_json_array_length(rules); i++) {
            const ms_json* rule = ms_json_array_get(rules, i);
            long long appid = 0;
            char* pipeline = NULL;
            if (!ms_json_as_i64(ms_json_object_get(rule, "appid"), &appid) || appid != 1086940)
                continue;
            assert(ms_json_as_string(ms_json_object_get(rule, "default_pipeline"), &pipeline));
            assert(!strcmp(pipeline, "d3dmetal"));
            free(pipeline);
            found = true;
            break;
        }
        assert(found);
        ms_json_free(defaults);
        free(defaults_json);
    }
    fixture(home, "bg3-game/bin/bg3_dx11.exe", "game executable");
    fixture(home, "bg3-game/Launcher/runtimes/win-x86/native/CefSharp.BrowserSubprocess.exe", "helper executable");
    char* bg3_game_dir = join(home, "bg3-game");
    char* bg3_executable = preferred_steam_game_executable(bg3_game_dir, 1086940, "d3dmetal");
    assert(bg3_executable && strstr(bg3_executable, "/bg3-game/bin/bg3_dx11.exe"));
    free(bg3_executable);
    free(bg3_game_dir);
    fixture(home, "bottles/steam_1086940/bottle.json",
            "{\"steam_app_id\":1086940,\"preferred_pipeline\":\"dxmt\",\"runtime_profile\":\"dxmt\","
            "\"custom_name\":\"My BG3\",\"updated_at\":\"old\"}");
    assert(ms_steam_migrate_baldurs_gate_3_route_default(home));
    char* bg3_manifest_path = join(home, "bottles/steam_1086940/bottle.json");
    char* migrated_bg3 = read_bounded_file(bg3_manifest_path);
    assert(migrated_bg3 && strstr(migrated_bg3, "\"preferred_pipeline\":\"d3dmetal\""));
    assert(migrated_bg3 && strstr(migrated_bg3, "\"runtime_profile\":\"d3dmetal\""));
    assert(migrated_bg3 && strstr(migrated_bg3, "\"custom_name\":\"My BG3\""));
    free(migrated_bg3);
    free(bg3_manifest_path);
    fixture(home, "bottles/steam_1086940/bottle.json",
            "{\"steam_app_id\":1086940,\"preferred_pipeline\":\"dxmt\",\"runtime_profile\":\"dxmt\"}");
    assert(ms_steam_migrate_baldurs_gate_3_route_default(home));
    bg3_manifest_path = join(home, "bottles/steam_1086940/bottle.json");
    migrated_bg3 = read_bounded_file(bg3_manifest_path);
    assert(migrated_bg3 && strstr(migrated_bg3, "\"preferred_pipeline\":\"dxmt\""));
    free(migrated_bg3);
    free(bg3_manifest_path);
    {
        char* args[8] = {0};
        size_t count = 0;
        build_launch_args(2767030, "d3dmetal", args, &count, sizeof(args) / sizeof(args[0]));
        assert(count == 1 && !strcmp(args[0], "-windowed"));
    }
    {
        char* args[8] = {0};
        size_t count = 0;
        build_launch_args(553850, "d3dmetal", args, &count, sizeof(args) / sizeof(args[0]));
        assert(count == 3);
        assert(!strcmp(args[0], "--bundle-dir"));
        assert(!strcmp(args[1], "data"));
        assert(!strcmp(args[2], "--release"));
    }
    {
        char* args[8] = {0};
        size_t count = 0;
        build_launch_args(1174180, "d3dmetal", args, &count, sizeof(args) / sizeof(args[0]));
        assert(count == 0);
        build_launch_args(1174180, "vkd3d", args, &count, sizeof(args) / sizeof(args[0]));
        assert(count == 2 && !strcmp(args[0], "-api") && !strcmp(args[1], "Vulkan"));
    }
    {
        /* Quake II RTX: dynamic resolution on the MetalVulkan lanes only */
        static const char* const lanes[] = {"vkd3d", "dxvk"};
        for (size_t l = 0; l < 2; l++) {
            char* args[16] = {0};
            size_t count = 0;
            build_launch_args(1089130, lanes[l], args, &count, sizeof(args) / sizeof(args[0]));
            assert(count == 9 && !strcmp(args[0], "+set") && !strcmp(args[1], "drs_enable") && !strcmp(args[2], "1"));
            assert(!strcmp(args[4], "drs_target") && !strcmp(args[5], "60"));
            assert(!strcmp(args[7], "drs_minscale") && !strcmp(args[8], "33"));
        }
        char* args[16] = {0};
        size_t count = 0;
        build_launch_args(1089130, "d3dmetal", args, &count, sizeof(args) / sizeof(args[0]));
        assert(count == 0);
    }
    {
        char* launcher = join(home, "prefix-steam/drive_c/Program Files/Rockstar Games/Launcher/Launcher.exe");
        char wine_path[PATH_MAX + 3];
        char resolved[PATH_MAX];
        assert(!rockstar_launcher_executable(home, 1174180, "d3dmetal"));
        fixture(home, "prefix-steam/drive_c/Program Files/Rockstar Games/Launcher/Launcher.exe", "launcher");
        char* found = rockstar_launcher_executable(home, 1174180, "d3dmetal");
        assert(found && !strcmp(found, launcher));
        free(found);
        found = rockstar_launcher_executable(home, 1174180, "vkd3d");
        assert(found && !strcmp(found, launcher));
        free(found);
        assert(!rockstar_launcher_executable(home, 1174180, "dxmt"));
        assert(!rockstar_launcher_executable(home, 271590, "d3dmetal"));
        found = rockstar_launcher_executable(home, 3240220, "vkd3d");
        assert(found && !strcmp(found, launcher));
        free(found);
        assert(rockstar_launcher_game_for(1174180, "vkd3d")->launcher_on_d3dmetal);
        assert(rockstar_launcher_game_for(1174180, "d3dmetal")->dx12_settings);
        assert(!rockstar_launcher_game_for(3240220, "vkd3d")->launcher_on_d3dmetal);
        assert(!strcmp(rockstar_launcher_game_for(3240220, "d3dmetal")->client, "GTA5_Enhanced.exe"));
        assert(rockstar_launcher_game_for(3240220, "d3dmetal")->agility_frontend);
        assert(!strcmp(default_pipeline_for_appid(home, 1174180), "d3dmetal"));
        assert(!strcmp(default_pipeline_for_appid(home, 3240220), "d3dmetal"));
        assert(wants_performance_cores_only(1245620) && !wants_performance_cores_only(526870));
        assert(!rockstar_launcher_game_for(1174180, "d3dmetal")->agility_frontend);
        assert(is_rockstar_launcher_executable(launcher));
        assert(!is_rockstar_launcher_executable("/games/Red Dead Redemption 2/RDR2.exe"));
        assert(format_wine_host_path(wine_path, sizeof(wine_path), home));
        assert(realpath(home, resolved));
        assert(!strncmp(wine_path, "Z:\\", 3) && strlen(wine_path) == strlen(resolved) + 2 && !strchr(wine_path, '/'));
        assert(!format_wine_host_path(wine_path, sizeof(wine_path), "/nonexistent/metalsharp/path"));
        assert(unlink(launcher) == 0);
        free(launcher);
    }
    {
        /* Anti-cheat stub swap: back up the stub once, copy the real exe over
         * it, and refresh the copy after a game update or a restored stub. */
        const protected_exe_swap* gta = NULL;
        char* dir = join(home, "swap-test");
        char *real = join(dir, "GTA5_Enhanced.exe"), *stub = join(dir, "GTA5_Enhanced_BE.exe"),
             *backup = join(dir, "GTA5_Enhanced_BE.old");
        char* text;
        for (size_t i = 0; i < sizeof(PROTECTED_EXE_SWAPS) / sizeof(PROTECTED_EXE_SWAPS[0]); i++)
            if (PROTECTED_EXE_SWAPS[i].appid == 3240220)
                gta = &PROTECTED_EXE_SWAPS[i];
        assert(gta && gta->vkd3d && !strcmp(gta->stub, "GTA5_Enhanced_BE.exe"));
        fixture(home, "swap-test/GTA5_Enhanced.exe", "game v1");
        fixture(home, "swap-test/GTA5_Enhanced_BE.exe", "battleye");
        assert(apply_protected_exe_swap_in(dir, gta));
        text = read_bounded_file(backup);
        assert(text && !strcmp(text, "battleye"));
        free(text);
        assert(files_match(stub, real));
        assert(apply_protected_exe_swap_in(dir, gta));
        fixture(home, "swap-test/GTA5_Enhanced.exe", "game v2");
        assert(apply_protected_exe_swap_in(dir, gta) && files_match(stub, real));
        fixture(home, "swap-test/GTA5_Enhanced_BE.exe", "battleye restored by verify");
        assert(apply_protected_exe_swap_in(dir, gta) && files_match(stub, real));
        text = read_bounded_file(backup);
        assert(text && !strcmp(text, "battleye"));
        free(text);
        assert(unlink(real) == 0);
        assert(!apply_protected_exe_swap_in(dir, gta));
        assert(apply_protected_exe_swap(home, 1245620, "vkd3d"));
        assert(remove_tree(dir));
        free(dir);
        free(real);
        free(stub);
        free(backup);
    }
    {
        const char* vulkan_xml = "<x>\n  <advancedGraphics>\n    <API>kSettingAPI_Vulkan</API>\n    <locked "
                                 "value=\"true\" />\n  </advancedGraphics>\n</x>\n";
        char* settings = join(home, "prefix-steam/drive_c/users/alice/Documents/Rockstar Games/Red Dead Redemption "
                                    "2/Settings/system.xml");
        char* fresh_dir = join(home, "prefix-steam/drive_c/users/bob/Documents");
        char* fresh = join(home, "prefix-steam/drive_c/users/bob/Documents/Rockstar Games/Red Dead Redemption "
                                 "2/Settings/system.xml");
        char* public_settings = join(home, "prefix-steam/drive_c/users/Public/Documents/Rockstar Games");
        char* text;
        fixture(home,
                "prefix-steam/drive_c/users/alice/Documents/Rockstar Games/Red Dead Redemption 2/Settings/system.xml",
                vulkan_xml);
        fixture(home, "prefix-steam/drive_c/users/Public/Documents/.keep", "");
        assert(ensure_directory(fresh_dir));
        assert(ensure_rdr2_dx12_settings(home));
        text = read_bounded_file(settings);
        assert(text && strstr(text, "<API>kSettingAPI_DX12</API>") && !strstr(text, "kSettingAPI_Vulkan") &&
               strstr(text, "<locked value=\"true\" />"));
        free(text);
        assert(ensure_rdr2_dx12_settings(home));
        text = read_bounded_file(fresh);
        assert(text && strstr(text, "<API>kSettingAPI_DX12</API>") && strstr(text, "<version value=\"37\" />"));
        free(text);
        assert(access(public_settings, F_OK) != 0);
        {
            /* A NUL in videoCardDescription must survive the API swap. */
            static const char binary_xml[] = "<API>kSettingAPI_Vulkan</API>\n<v>\xc0\x00\x10</v>\n";
            static const char binary_expected[] = "<API>kSettingAPI_DX12</API>\n<v>\xc0\x00\x10</v>\n";
            unsigned char buffer[128];
            size_t got;
            FILE* file = fopen(settings, "wb");
            assert(file && fwrite(binary_xml, 1, sizeof(binary_xml) - 1, file) == sizeof(binary_xml) - 1);
            fclose(file);
            assert(ensure_rdr2_dx12_settings(home));
            file = fopen(settings, "rb");
            assert(file);
            got = fread(buffer, 1, sizeof(buffer), file);
            fclose(file);
            assert(got == sizeof(binary_expected) - 1 && !memcmp(buffer, binary_expected, got));
        }
        free(settings);
        free(fresh_dir);
        free(fresh);
        free(public_settings);
    }
    {
        char* runtime = join(home, "runtime/wfdxcompat");
        set_wfdxcompat_runtime_env(home, "d3dmetal");
        assert(!getenv("WFDXCOMPAT_RUNTIME_DIR"));
        fixture(home, "runtime/wfdxcompat/x86_64-windows/wfdx-launchers-v1.dll", "launcher companion");
        set_wfdxcompat_runtime_env(home, "d3dmetal");
        assert(getenv("WFDXCOMPAT_RUNTIME_DIR") && !strcmp(getenv("WFDXCOMPAT_RUNTIME_DIR"), runtime));
        set_wfdxcompat_runtime_env(home, "dxmt");
        assert(!getenv("WFDXCOMPAT_RUNTIME_DIR"));
        /* The Agility lane is opt-in per game and only when its frontend is staged. */
        set_wfdxcompat_agility_env(home);
        assert(!getenv("WFDXCOMPAT_RUNTIME_DIR"));
        fixture(home, "runtime/wfdxcompat-agility/x86_64-windows/d3d12.dll", "agility frontend");
        set_wfdxcompat_agility_env(home);
        {
            char* agility = join(home, "runtime/wfdxcompat-agility");
            assert(getenv("WFDXCOMPAT_RUNTIME_DIR") && !strcmp(getenv("WFDXCOMPAT_RUNTIME_DIR"), agility));
            assert(remove_tree(agility));
            free(agility);
        }
        unsetenv("WFDXCOMPAT_RUNTIME_DIR");
        assert(remove_tree(runtime));
        free(runtime);
    }

    fixture(home, "ubisoft/odyssey/uplay_r1_loader64.dll", "Ubisoft Connect marker");
    char* ubisoft_game_dir = join(home, "ubisoft/odyssey");
    assert(steam_game_uses_ubisoft_connect(812140, NULL));
    assert(steam_game_uses_ubisoft_connect(999999, ubisoft_game_dir));
    assert(!steam_game_uses_ubisoft_connect(999999, home));
    {
        const d3dmetal_steam_launcher_game* eve = d3dmetal_steam_launcher_game_for(8500, "d3dmetal");
        const d3dmetal_steam_launcher_game* odyssey = d3dmetal_steam_launcher_game_for(812140, "d3dmetal");
        char odyssey_steam_url[512];
        assert(eve && !strcmp(eve->launcher, "Launcher/evelauncher.exe") && !eve->client);
        assert(odyssey && !strcmp(odyssey->launcher, "ACOdyssey.exe") && !strcmp(odyssey->client, "ACOdyssey.exe"));
        assert(!d3dmetal_steam_launcher_game_for(1174180, "d3dmetal"));
        assert(!d3dmetal_steam_launcher_game_for(812140, "dxmt"));
        assert(!d3dmetal_steam_launcher_game_for(999999, "d3dmetal"));
        assert(!d3dmetal_steam_launcher_game_for(8500, NULL));
        assert(
            format_steam_run_url(odyssey_steam_url, sizeof(odyssey_steam_url), 812140, D3DMETAL_LAUNCHER_STEAM_ARGS));
        assert(!strncmp(odyssey_steam_url, "steam://run/812140//--no-sandbox%20", 35));
        {
            int status = 0;
            char* missing = launch_d3dmetal_launcher_via_steam_json(home, odyssey, &status);
            assert(missing && status == 404 &&
                   strstr(missing, "Assassin's Creed Odyssey Steam launcher was not found"));
            free(missing);
        }
    }
    assert(ubisoft_connect_command("C:\\Program Files (x86)\\Ubisoft\\Ubisoft Game Launcher\\upc.exe"));
    assert(!odyssey_process_command("C:\\Program Files (x86)\\Ubisoft\\Ubisoft Game Launcher\\upc.exe",
                                    "C:\\Games\\ACOdyssey.exe"));
    assert(odyssey_process_command("C:\\Games\\ACOdyssey.exe", "C:\\Games\\ACOdyssey.exe"));
    assert(!odyssey_process_command("C:\\Games\\UplayCrashReporter.exe", "C:\\Games\\ACOdyssey.exe"));
    {
        const char* stop_body = "{\"appid\":812140}";
        int status = 500;
        char* stopped = ms_process_kill_json(home, stop_body, strlen(stop_body), &status);
        char parse_error[96];
        bool ok = false;
        assert(stopped);
        ms_json* parsed = ms_json_parse(stopped, strlen(stopped), parse_error, sizeof(parse_error));
        assert(status == 200 && parsed && ms_json_as_bool(ms_json_object_get(parsed, "ok"), &ok) && ok);
        ms_json_free(parsed);
        free(stopped);
    }
    {
        /* AMID EVIL and Portal start through the Steam client; other games run directly. */
        assert(launches_through_steam_client(673130) && launches_through_steam_client(400));
        assert(!launches_through_steam_client(220) && !launches_through_steam_client(620));
        assert(fex_direct_launch_without_steam(333640) && !launches_through_steam_client(333640));
        assert(!fex_direct_launch_without_steam(1245620) && !fex_direct_launch_without_steam(673130));
        /* Hogwarts Legacy starts directly on every lane; Witcher 3 and Elden Ring only on VKD3D-Proton's. */
        assert(fex_direct_launch_game(990080, "dxmt") && fex_direct_launch_game(990080, "vkd3d"));
        assert(fex_direct_launch_game(292030, "vkd3d") && !fex_direct_launch_game(292030, "dxmt"));
        assert(!fex_direct_launch_game(2322010, "dxmt") && !fex_direct_launch_game(1245620, NULL));
        /* BeamNG.drive starts its ARM64 build directly on every lane. */
        assert(fex_direct_launch_game(284160, "dxmt") && fex_direct_launch_game(284160, "vkd3d"));
        char* json = launch_mode_pid_result(42, 673130, "steam_handoff");
        char* launch_mode = NULL;
        long long number = 0;
        bool ok = false;
        char parse_error[96];
        ms_json* parsed = ms_json_parse(json, strlen(json), parse_error, sizeof(parse_error));
        assert(parsed && ms_json_as_bool(ms_json_object_get(parsed, "ok"), &ok) && ok);
        assert(ms_json_as_i64(ms_json_object_get(parsed, "pid"), &number) && number == 42);
        assert(ms_json_as_i64(ms_json_object_get(parsed, "appid"), &number) && number == 673130);
        assert(ms_json_as_string(ms_json_object_get(parsed, "launch_mode"), &launch_mode));
        assert(!strcmp(launch_mode, "steam_handoff"));
        free(launch_mode);
        ms_json_free(parsed);
        free(json);
    }
    free(ubisoft_game_dir);

    fixture(home, "configs/config.json", "{\"msync\":false}");
    set_wine_msync(home);
    assert(!strcmp(getenv("WINEMSYNC"), "0"));
    fixture(home, "configs/config.json", "{\"msync\":true}");
    set_wine_msync(home);
    assert(!strcmp(getenv("WINEMSYNC"), "1"));
    fixture(home, "configs/config.json",
            "{\"msync\":false,\"windowMode\":\"fullscreen\",\"gameResolution\":\"3840x2160\"}");
    ms_steam_apply_launch_preferences(home);
    assert(!strcmp(getenv("WINEMSYNC"), "0"));
    assert(!strcmp(getenv("METALSHARP_GAME_WINDOW_MODE"), "fullscreen"));
    assert(!strcmp(getenv("METALSHARP_GAME_RESOLUTION"), "3840x2160"));
    fixture(home, "configs/config.json", "{\"gameResolution\":\"1600x1000\"}");
    ms_steam_apply_launch_preferences(home);
    assert(!strcmp(getenv("METALSHARP_GAME_RESOLUTION"), "1600x1000"));
    {
        static const char* const sizes[] = {"default", "320x200", "1600x1000", "3440x1440", "16384x16384"};
        static const char* const refused[] = {"",          "9x9",       "1600",           "1600x",       "x900",
                                              "1600x900x", "1600X900",  " 1600x900",      "1600x900\n",  "01600x900",
                                              "319x200",   "16385x900", "1600x-900",      "1600x900;id", "$(id)x900",
                                              "320x199",   "1600x0900", "99999999999x900"};
        for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
            assert(ms_config_valid_resolution(sizes[i]));
        for (size_t i = 0; i < sizeof(refused) / sizeof(refused[0]); i++)
            assert(!ms_config_valid_resolution(refused[i]));
        assert(!ms_config_valid_resolution(NULL));
    }
    fixture(home, "configs/config.json", "{\"gameResolution\":\"9x9\"}");
    ms_steam_apply_launch_preferences(home);
    assert(!getenv("METALSHARP_GAME_RESOLUTION"));
    fixture(home, "configs/config.json", "{}");
    ms_steam_apply_launch_preferences(home);
    assert(!getenv("METALSHARP_GAME_WINDOW_MODE"));
    assert(!getenv("METALSHARP_GAME_RESOLUTION"));
    {
        char* wrapper = ms_steam_wine_launch_wrapper_path(home);
        char* fake_wine = join(home, "fake-wine");
        char* wine_log = join(home, "fake-wine-args.log");
        char* game_exe = join(home, "Windowed Game.exe");
        fixture(home, "fake-wine", "#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$METALSHARP_TEST_WINE_LOG\"\n");
        assert(chmod(fake_wine, 0700) == 0 && wrapper && access(wrapper, X_OK) == 0);
        assert(setenv("METALSHARP_WINE_BINARY", fake_wine, 1) == 0);
        assert(setenv("METALSHARP_TEST_WINE_LOG", wine_log, 1) == 0);
        assert(setenv("METALSHARP_GAME_WINDOW_MODE", "windowed", 1) == 0);
        assert(setenv("METALSHARP_GAME_RESOLUTION", "1920x1080", 1) == 0);
        pid_t wrapper_child = fork();
        assert(wrapper_child >= 0);
        if (wrapper_child == 0) {
            execl(wrapper, wrapper, game_exe, (char*)NULL);
            _exit(127);
        }
        int wrapper_status = 0;
        assert(waitpid(wrapper_child, &wrapper_status, 0) == wrapper_child);
        assert(WIFEXITED(wrapper_status) && WEXITSTATUS(wrapper_status) == 0);
        char* args = read_bounded_file(wine_log);
        assert(args && strstr(args, "explorer\n") && strstr(args, "/desktop=MetalSharp,1920x1080\n") &&
               strstr(args, "Windowed Game.exe\n"));
        free(args);
        assert(setenv("METALSHARP_GAME_WINDOW_MODE", "fullscreen", 1) == 0);
        wrapper_child = fork();
        assert(wrapper_child >= 0);
        if (wrapper_child == 0) {
            execl(wrapper, wrapper, game_exe, (char*)NULL);
            _exit(127);
        }
        assert(waitpid(wrapper_child, &wrapper_status, 0) == wrapper_child);
        assert(WIFEXITED(wrapper_status) && WEXITSTATUS(wrapper_status) == 0);
        args = read_bounded_file(wine_log);
        assert(args && !strstr(args, "explorer\n") && strstr(args, "Windowed Game.exe\n"));
        free(args);
        /* A game held to an aspect ratio (issue 820) starts in a desktop of that size that covers the screen,
         * unless it is windowed or has a resolution of its own. */
        assert(setenv("METALSHARP_GAME_ASPECT_DESKTOP", "1728x972", 1) == 0);
        for (int pass = 0; pass < 3; pass++) {
            if (pass == 0)
                unsetenv("METALSHARP_GAME_RESOLUTION");
            else if (pass == 1)
                assert(setenv("METALSHARP_GAME_WINDOW_MODE", "windowed", 1) == 0);
            else
                assert(setenv("METALSHARP_GAME_WINDOW_MODE", "default", 1) == 0 &&
                       setenv("METALSHARP_GAME_RESOLUTION", "1920x1080", 1) == 0);
            fixture(home, "fake-wine",
                    "#!/bin/sh\nprintf '%s\\n' \"$@\" \"frame=${WINEMAC_DESKTOP_FRAME-}\" "
                    "\"size=${WINE_DESKTOP_SIZE-}\" > \"$METALSHARP_TEST_WINE_LOG\"\n");
            assert(chmod(fake_wine, 0700) == 0);
            wrapper_child = fork();
            assert(wrapper_child >= 0);
            if (wrapper_child == 0) {
                execl(wrapper, wrapper, game_exe, (char*)NULL);
                _exit(127);
            }
            assert(waitpid(wrapper_child, &wrapper_status, 0) == wrapper_child);
            assert(WIFEXITED(wrapper_status) && WEXITSTATUS(wrapper_status) == 0);
            args = read_bounded_file(wine_log);
            assert(args && strstr(args, "Windowed Game.exe\n"));
            if (pass == 0)
                assert(strstr(args, "explorer\n/desktop=MetalSharpAspect,1728x972\n") &&
                       strstr(args, "frame=fullscreen\n") && strstr(args, "size=1728x972\n"));
            else
                assert(!strstr(args, "MetalSharpAspect") && strstr(args, "frame=\n") && strstr(args, "size=\n") &&
                       strstr(args, pass == 1 ? "/desktop=MetalSharp\n" : "/desktop=MetalSharp,1920x1080\n"));
            free(args);
        }
        unsetenv("METALSHARP_GAME_ASPECT_DESKTOP");
        /* A size of the user's own is told to Wine's virtual desktop, which offers its standard sizes otherwise; and
         * a game's launch options (GOG's, which gogdl would read) reach it as they were typed. */
        assert(setenv("METALSHARP_GAME_RESOLUTION", "1600x1000", 1) == 0 &&
               setenv("METALSHARP_GAME_ARGUMENTS", "'-dx11' 'it'\\''s two' '$HOME' '`id`' '\"'", 1) == 0);
        wrapper_child = fork();
        assert(wrapper_child >= 0);
        if (wrapper_child == 0) {
            execl(wrapper, wrapper, game_exe, "-first one", (char*)NULL);
            _exit(127);
        }
        assert(waitpid(wrapper_child, &wrapper_status, 0) == wrapper_child);
        assert(WIFEXITED(wrapper_status) && WEXITSTATUS(wrapper_status) == 0);
        args = read_bounded_file(wine_log);
        assert(args && strstr(args, "explorer\n/desktop=MetalSharp,1600x1000\n") &&
               strstr(args, "Windowed Game.exe\n-first one\n-dx11\nit's two\n$HOME\n`id`\n\"\nframe=\n") &&
               strstr(args, "size=1600x1000\n"));
        free(args);
        unsetenv("METALSHARP_GAME_ARGUMENTS");
        assert(setenv("METALSHARP_GAME_RESOLUTION", "1920x1080", 1) == 0);
        assert(setenv("METALSHARP_GAME_WINDOW_MODE", "fullscreen", 1) == 0);
        /* A wrapper an earlier MetalSharp wrote is replaced with this one's, so a game's window mode and
         * resolution still reach it (issue 811); before, it was refused and they were dropped until a reinstall. */
        fixture(home, "cache/metalsharp-wine-game-launcher", "#!/bin/sh\nexec \"$METALSHARP_WINE_BINARY\" \"$@\"\n");
        assert(chmod(wrapper, 0700) == 0);
        {
            char* refreshed = ms_steam_wine_launch_wrapper_path(home);
            char* text = refreshed ? read_bounded_file(refreshed) : NULL;
            assert(refreshed && !strcmp(refreshed, wrapper) && access(refreshed, X_OK) == 0);
            assert(text && strstr(text, "/desktop=$desktop"));
            free(text);
            free(refreshed);
        }
        unsetenv("METALSHARP_GAME_WINDOW_MODE");
        unsetenv("METALSHARP_GAME_RESOLUTION");
        unsetenv("METALSHARP_WINE_BINARY");
        unsetenv("METALSHARP_TEST_WINE_LOG");
        free(wrapper);
        free(fake_wine);
        free(wine_log);
        free(game_exe);
    }
    {
        char *vendor_dll, *managed_xinput, *managed_dinput, *shim_manifest, *game_dir;
        fixture(home, "runtime/wine/lib/metalsharp/x86_64-windows/xinput1_1.dll", "managed-xinput");
        fixture(home, "runtime/wine/lib/metalsharp/x86_64-windows/dinput8.dll", "managed-dinput");
        fixture(home, "controller-game/xinput1_3.dll", "game-owned-xinput");
        vendor_dll = join(home, "controller-game/xinput1_3.dll");
        managed_xinput = join(home, "controller-game/xinput1_1.dll");
        managed_dinput = join(home, "controller-game/dinput8.dll");
        shim_manifest = join(home, "controller-game/.metalsharp/input-shims.json");
        game_dir = join(home, "controller-game");
        fixture(home, "configs/config.json", "{\"controllerInput\":\"x\"}");
        ms_steam_deploy_controller_input_shims(home, game_dir);
        char* contents = read_bounded_file(managed_xinput);
        assert(contents && !strcmp(contents, "managed-xinput"));
        free(contents);
        contents = read_bounded_file(vendor_dll);
        assert(contents && !strcmp(contents, "game-owned-xinput"));
        free(contents);
        assert(access(shim_manifest, F_OK) == 0 && access(managed_dinput, F_OK) != 0);
        fixture(home, "configs/config.json", "{\"controllerInput\":\"d\"}");
        ms_steam_deploy_controller_input_shims(home, game_dir);
        assert(access(managed_xinput, F_OK) != 0 && access(managed_dinput, F_OK) == 0);
        fixture(home, "configs/config.json", "{\"controllerInput\":\"off\"}");
        ms_steam_deploy_controller_input_shims(home, game_dir);
        assert(access(managed_dinput, F_OK) != 0 && access(vendor_dll, F_OK) == 0);
        free(vendor_dll);
        free(managed_xinput);
        free(managed_dinput);
        free(shim_manifest);
        free(game_dir);
    }
    /* Retina now defaults to DISABLED when the key is absent. */
    seed_steam_registry(home);
    char* steam_reg_path = join(home, "prefix-steam/drive_c/metalsharp-steam.reg");
    char* steam_reg = read_bounded_file(steam_reg_path);
    assert(steam_reg && strstr(steam_reg, "\"RetinaMode\"=\"N\"") && strstr(steam_reg, "\"LogPixels\"=dword:00000060"));
    free(steam_reg);
    fixture(home, "configs/config.json", "{\"retinaMode\":true}");
    seed_steam_registry(home);
    steam_reg = read_bounded_file(steam_reg_path);
    assert(steam_reg && strstr(steam_reg, "\"RetinaMode\"=\"Y\"") && strstr(steam_reg, "\"LogPixels\"=dword:000000c0"));
    free(steam_reg);
    fixture(home, "configs/config.json", "{\"retinaMode\":false}");
    seed_steam_registry(home);
    steam_reg = read_bounded_file(steam_reg_path);
    assert(steam_reg && strstr(steam_reg, "\"RetinaMode\"=\"N\"") && strstr(steam_reg, "\"LogPixels\"=dword:00000060"));
    free(steam_reg);
    free(steam_reg_path);
    unsetenv("ROSETTA_X87_PATH");
    set_route_paths(home, "vkd3d");
    assert(!getenv("ROSETTA_X87_PATH"));
    {
        char* sidecar;
        executable_fixture(home, "runtime/wine/bin/x87sidecar");
        sidecar = join(home, "runtime/wine/bin/x87sidecar");
        assert(unlink(sidecar) == 0);
        assert(symlink("/bin/sh", sidecar) == 0);
        set_route_paths(home, "d3d9");
        assert(!getenv("ROSETTA_X87_PATH"));
        assert(unlink(sidecar) == 0);
        free(sidecar);
    }
    executable_fixture(home, "runtime/wine/bin/x87sidecar");
    executable_fixture(home, "runtime/wine/lib/wine/x86_64-unix/wine");
    set_route_paths(home, "d3d9");
    assert(!getenv("VK_DRIVER_FILES"));
    assert(getenv("ROSETTA_X87_PATH") && strstr(getenv("ROSETTA_X87_PATH"), "/runtime/wine/bin/x87sidecar"));
    {
        char* wow64_loader = join(home, "runtime/wine/lib/wine/i386-unix/wine");
        assert(wow64_loader && access(wow64_loader, X_OK) == 0);
        free(wow64_loader);
    }
    assert(!strcmp(pipeline_backend("vkd3d"), "vulkan"));
    assert(!strcmp(pipeline_backend("d3d9"), "dxmt"));
    assert(!strcmp(canonical_pipeline("dxmt"), "dxmt"));
    assert(!strcmp(canonical_pipeline("dxvk"), "d3d9"));
    assert(!strcmp(canonical_pipeline("dxmt_32"), "dxmt_32"));
    assert(!strcmp(canonical_pipeline("dxvk_32"), "d3d9"));
    assert(!strcmp(pipeline_backend("vkd3d"), "vulkan"));
    assert(strstr(pipeline_overrides("dxmt"), "d3d10core"));
    assert(strstr(pipeline_overrides("vkd3d"), "d3d9"));
    assert(strstr(pipeline_overrides("d3d9"), "d3d9,dxgi=n,b"));
    /* WineMetalGL is the OpenGL of every launch: WINEMETALGL is never forced to 0. */
    setenv("WINEMETALGL", "0", 1);
    set_game_opengl_env(250900, "dxmt_32");
    assert(!getenv("WINEMETALGL"));
    setenv("WINEMETALGL", "0", 1);
    set_game_opengl_env(588650, "wine_bare");
    assert(!getenv("WINEMETALGL"));
    setenv("WINEMETALGL", "0", 1);
    set_game_opengl_env(0, "dxmt");
    assert(!getenv("WINEMETALGL"));
    set_route_paths(home, "d3dmetal");
    assert(getenv("D3DMETAL_RUNTIME_DIR"));
    assert(strstr(getenv("D3DMETAL_FRAMEWORK_PATH"), "D3DMetal.framework/D3DMetal"));
    assert(!getenv("VK_DRIVER_FILES"));
    assert(!getenv("ROSETTA_X87_PATH"));
    fixture(home, "runtime/d3dmetal-gptk4-beta2/wine/x86_64-windows/nvngx-on-metalfx.dll", "known");
    fixture(home, "game/nvngx-on-metalfx.dll", "known");
    fixture(home, "game/d3d11.dll", "user DLL");
    char* game = join(home, "game");
    char* exe = join(game, "game.exe");
    char* stale = join(game, "nvngx-on-metalfx.dll");
    char* custom = join(game, "d3d11.dll");
    remove_stale_route_dlls(home, "vkd3d", game, exe);
    assert(access(stale, F_OK) != 0);
    assert(access(custom, F_OK) == 0);
    fixture(home, "game/nvngx-on-metalfx.dll", "user modification");
    remove_stale_route_dlls(home, "vkd3d", game, exe);
    assert(access(stale, F_OK) == 0);
    free(game);
    free(exe);
    free(stale);
    free(custom);

    /* Steam libraries on external drives are stored as Wine drive paths in libraryfolders.vdf. */
    char* host_path = ms_steam_library_host_path(NULL, "Z:\\\\Volumes\\\\SSD\\\\SteamLibrary", 30);
    assert(host_path && !strcmp(host_path, "/Volumes/SSD/SteamLibrary"));
    free(host_path);
    host_path = ms_steam_library_host_path(NULL, "/Volumes/SSD/SteamLibrary", 25);
    assert(host_path && !strcmp(host_path, "/Volumes/SSD/SteamLibrary"));
    free(host_path);
    setenv("HOME", home, 1);
    fixture(home, "external/SteamLibrary/steamapps/appmanifest_812140.acf",
            "\"AppState\"\n{\n\t\"appid\"\t\t\"812140\"\n\t\"name\"\t\t\"External Game\"\n"
            "\t\"installdir\"\t\t\"External Game\"\n}\n");
    fixture(home, "external/SteamLibrary/steamapps/common/External Game/game.exe", "game executable");
    fixture(home, "prefix-steam/drive_c/Program Files (x86)/Steam/steamapps/libraryfolders.vdf",
            "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"C:\\\\Program Files (x86)\\\\Steam\"\n\t}\n"
            "\t\"1\"\n\t{\n\t\t\"path\"\t\t\"E:\\\\SteamLibrary\"\n\t}\n}\n");
    char* dosdevices = join(home, "prefix-steam/dosdevices");
    char* drive_c_link = join(dosdevices, "c:");
    char* drive_e_link = join(dosdevices, "e:");
    char* external = join(home, "external");
    assert(ensure_directory(dosdevices));
    assert(symlink("../drive_c", drive_c_link) == 0);
    assert(symlink(external, drive_e_link) == 0);
    char* external_dir = ms_steam_game_dir(home, 812140);
    assert(external_dir && strstr(external_dir, "/dosdevices/e:/SteamLibrary/steamapps/common/External Game"));
    char* external_exe = find_steam_game_executable(home, 812140, "dxmt");
    assert(external_exe && strstr(external_exe, "/External Game/game.exe"));
    free(external_exe);
    free(external_dir);
    free(external);
    fixture(home, "Library/Application Support/Steam/steamapps/appmanifest_3900000001.acf",
            "\"AppState\"\n{\n\t\"appid\"\t\"3900000001\"\n\t\"name\"\t\"Detected D3D12 Game\"\n"
            "\t\"installdir\"\t\"Detected D3D12 Game\"\n}\n");
    fixture(home, "Library/Application Support/Steam/steamapps/common/Detected D3D12 Game/d3d12.dll", "d3d12");
    {
        char* library_json = ms_steam_library_json(home);
        char error[96];
        ms_json* library =
            library_json ? ms_json_parse(library_json, strlen(library_json), error, sizeof(error)) : NULL;
        const ms_json* roots = library ? ms_json_object_get(library, "watch_roots") : NULL;
        bool watching_external = false;
        for (size_t i = 0; roots && i < ms_json_array_length(roots); i++) {
            char* root = NULL;
            if (ms_json_as_string(ms_json_array_get(roots, i), &root)) {
                char* manifest = join(root, "appmanifest_812140.acf");
                watching_external |= manifest && access(manifest, F_OK) == 0;
                free(manifest);
                free(root);
            }
        }
        assert(watching_external);
        const ms_json* games = library ? ms_json_object_get(library, "games") : NULL;
        bool detected_route = false;
        for (size_t i = 0; games && i < ms_json_array_length(games); i++) {
            const ms_json* game = ms_json_array_get(games, i);
            long long appid;
            char* pipeline = NULL;
            if (!ms_json_as_i64(ms_json_object_get(game, "appid"), &appid) || appid != 3900000001LL)
                continue;
            if (ms_json_as_string(ms_json_object_get(game, "launch_method"), &pipeline) && pipeline &&
                !strcmp(pipeline, "d3dmetal"))
                detected_route = true;
            free(pipeline);
        }
        assert(detected_route);
        ms_json_free(library);
        free(library_json);
    }
    /* RDR2 found installed: its launcher route (D3DMetal DLLs for RDR2.exe) is staged once in the
     * background, before the first launch. That launch, with no Rockstar Games Launcher installed
     * yet, goes through Wine Steam on D3DMetal; here no Steam is installed, so it stops there. */
    fixture(home, "Library/Application Support/Steam/steamapps/appmanifest_1174180.acf",
            "\"AppState\"\n{\n\t\"appid\"\t\"1174180\"\n\t\"name\"\t\"Red Dead Redemption 2\"\n"
            "\t\"installdir\"\t\"Red Dead Redemption 2\"\n}\n");
    pe_fixture(home, "Library/Application Support/Steam/steamapps/common/Red Dead Redemption 2/RDR2.exe", 0x8664);
    {
        char* marker = join(home, "bottles/steam_1174180/.rockstar-prepared");
        char* staged = join(home, "Library/Application Support/Steam/steamapps/common/Red Dead Redemption 2/d3d12.dll");
        char* library_json = ms_steam_library_json(home);
        char* response;
        int status = 0;
        assert(library_json);
        free(library_json);
        for (int i = 0; i < 100 && access(marker, F_OK) != 0; i++)
            usleep(50000);
        assert(access(marker, F_OK) == 0);
        assert(access(staged, R_OK) == 0);
        assert(unlink(staged) == 0);
        /* Once prepared, rediscovery leaves it alone. */
        library_json = ms_steam_library_json(home);
        free(library_json);
        usleep(200000);
        assert(access(staged, F_OK) != 0);
        response = launch_rockstar_first_run_via_steam_json(home, rockstar_launcher_game_for(1174180, "d3dmetal"),
                                                            "d3dmetal", &status);
        assert(response && strstr(response, "Steam is not installed"));
        assert(access(staged, R_OK) == 0);
        free(response);
        free(staged);
        free(marker);
    }
    fixture(home, "Library/Application Support/Steam/steamapps/appmanifest_3900000002.acf",
            "\"AppState\"\n{\n\t\"appid\"\t\"3900000002\"\n\t\"name\"\t\"Native Test Game\"\n"
            "\t\"installdir\"\t\"Native Test Game\"\n}\n");
    fixture(
        home,
        "Library/Application Support/Steam/steamapps/common/Native Test Game/Native Test Game.app/Contents/Info.plist",
        "native app bundle");
    {
        char* resolved_native_app = ms_steam_native_app_path(home, 3900000002U);
        assert(resolved_native_app && strstr(resolved_native_app, "Native Test Game.app"));
        free(resolved_native_app);
        char* library_json = ms_steam_library_json(home);
        char error[96];
        ms_json* library =
            library_json ? ms_json_parse(library_json, strlen(library_json), error, sizeof(error)) : NULL;
        const ms_json* games = library ? ms_json_object_get(library, "games") : NULL;
        bool found_native = false;
        for (size_t i = 0; games && i < ms_json_array_length(games); i++) {
            const ms_json* game = ms_json_array_get(games, i);
            long long appid;
            bool native_build = false;
            char *launch_method = NULL, *native_app_path = NULL;
            if (!ms_json_as_i64(ms_json_object_get(game, "appid"), &appid) || appid != 3900000002LL)
                continue;
            native_build = ms_json_as_bool(ms_json_object_get(game, "has_native_build"), &native_build) && native_build;
            assert(native_build);
            assert(ms_json_as_string(ms_json_object_get(game, "launch_method"), &launch_method));
            assert(!strcmp(launch_method, "mac_steam"));
            assert(ms_json_as_string(ms_json_object_get(game, "native_app_path"), &native_app_path));
            assert(strstr(native_app_path, "Native Test Game.app"));
            assert(ms_json_array_length(ms_json_object_get(game, "available_pipelines")) == 0);
            found_native = true;
            free(launch_method);
            free(native_app_path);
        }
        assert(found_native);
        ms_json_free(library);
        free(library_json);
    }
    /* The same game installed natively and in Wine keeps the native entry by default. */
    {
        const char* request = "{\"excludeNativeMacSteamGames\":false}";
        int status = 0;
        char* config_json = ms_config_set_json(home, (const unsigned char*)request, strlen(request), &status);
        assert(status == 200 && config_json);
        free(config_json);
    }
    fixture(home, "Library/Application Support/Steam/steamapps/appmanifest_3900000003.acf",
            "\"AppState\"\n{\n\t\"appid\"\t\"3900000003\"\n\t\"name\"\t\"Dual Install Game\"\n"
            "\t\"installdir\"\t\"Dual Install Game\"\n\t\"StateFlags\"\t\"4\"\n}\n");
    fixture(home,
            "Library/Application Support/Steam/steamapps/common/Dual Install Game/Dual Install "
            "Game.app/Contents/Info.plist",
            "native app bundle");
    fixture(home, "prefix-steam/drive_c/Program Files (x86)/Steam/steamapps/appmanifest_3900000003.acf",
            "\"AppState\"\n{\n\t\"appid\"\t\"3900000003\"\n\t\"name\"\t\"Dual Install Game\"\n"
            "\t\"installdir\"\t\"Dual Install Game\"\n\t\"StateFlags\"\t\"4\"\n}\n");
    pe_fixture(home,
               "prefix-steam/drive_c/Program Files (x86)/Steam/steamapps/common/Dual Install Game/DualInstallGame.exe",
               0x8664);
    {
        char* library_json = ms_steam_library_json(home);
        char error[96];
        ms_json* library =
            library_json ? ms_json_parse(library_json, strlen(library_json), error, sizeof(error)) : NULL;
        const ms_json* games = library ? ms_json_object_get(library, "games") : NULL;
        bool found_dual = false;
        for (size_t i = 0; games && i < ms_json_array_length(games); i++) {
            const ms_json* game = ms_json_array_get(games, i);
            long long appid;
            bool native_build = false;
            char *launch_method = NULL, *native_app_path = NULL, *wine_game_path = NULL;
            if (!ms_json_as_i64(ms_json_object_get(game, "appid"), &appid) || appid != 3900000003LL)
                continue;
            assert(ms_json_as_bool(ms_json_object_get(game, "has_native_build"), &native_build) && native_build);
            assert(ms_json_as_string(ms_json_object_get(game, "launch_method"), &launch_method));
            assert(!strcmp(launch_method, "mac_steam"));
            assert(ms_json_as_string(ms_json_object_get(game, "native_app_path"), &native_app_path));
            assert(strstr(native_app_path, "Dual Install Game.app"));
            assert(!ms_json_as_string(ms_json_object_get(game, "wine_game_path"), &wine_game_path));
            assert(wine_game_path == NULL);
            found_dual = true;
            free(launch_method);
            free(native_app_path);
            free(wine_game_path);
        }
        assert(found_dual);
        ms_json_free(library);
        free(library_json);
    }
    /* Excluding native hides native-only games, but switches dual installs to their Wine entry. */
    {
        const char* request = "{\"excludeNativeMacSteamGames\":true}";
        int status = 0;
        char* config_json = ms_config_set_json(home, (const unsigned char*)request, strlen(request), &status);
        assert(status == 200 && config_json);
        free(config_json);
        char* library_json = ms_steam_library_json(home);
        char error[96];
        ms_json* library =
            library_json ? ms_json_parse(library_json, strlen(library_json), error, sizeof(error)) : NULL;
        const ms_json* games = library ? ms_json_object_get(library, "games") : NULL;
        bool found_dual = false;
        for (size_t i = 0; games && i < ms_json_array_length(games); i++) {
            const ms_json* game = ms_json_array_get(games, i);
            long long appid;
            bool native_build = true;
            char *launch_method = NULL, *native_app_path = NULL, *wine_game_path = NULL, *executable_path = NULL;
            if (!ms_json_as_i64(ms_json_object_get(game, "appid"), &appid))
                continue;
            assert(appid != 3900000002LL);
            if (appid != 3900000003LL)
                continue;
            assert(ms_json_as_bool(ms_json_object_get(game, "has_native_build"), &native_build) && !native_build);
            assert(ms_json_as_string(ms_json_object_get(game, "launch_method"), &launch_method));
            assert(strcmp(launch_method, "mac_steam") != 0);
            assert(ms_json_as_string(ms_json_object_get(game, "native_app_path"), &native_app_path));
            assert(strstr(native_app_path, "Dual Install Game.app"));
            assert(ms_json_as_string(ms_json_object_get(game, "wine_game_path"), &wine_game_path));
            assert(strstr(wine_game_path,
                          "prefix-steam/drive_c/Program Files (x86)/Steam/steamapps/common/Dual Install Game"));
            assert(ms_json_as_string(ms_json_object_get(game, "executable_path"), &executable_path));
            assert(strstr(executable_path, "DualInstallGame.exe"));
            found_dual = true;
            free(launch_method);
            free(native_app_path);
            free(wine_game_path);
            free(executable_path);
        }
        assert(found_dual);
        ms_json_free(library);
        free(library_json);
        char* game_dir = ms_steam_game_dir(home, 3900000003U);
        assert(game_dir &&
               strstr(game_dir, "prefix-steam/drive_c/Program Files (x86)/Steam/steamapps/common/Dual Install Game"));
        free(game_dir);
    }
    {
        const char* request = "{\"excludeNativeMacSteamGames\":false}";
        int status = 0;
        char* config_json = ms_config_set_json(home, (const unsigned char*)request, strlen(request), &status);
        assert(status == 200 && config_json);
        free(config_json);
    }
    {
        /* a size of the user's own is kept; one that is no size changes nothing */
        static const char* const requests[] = {"{\"gameResolution\":\"1600x1000\"}", "{\"gameResolution\":\"9x9\"}"};
        for (size_t i = 0; i < 2; i++) {
            int status = 0;
            char* saved = ms_config_set_json(home, (const unsigned char*)requests[i], strlen(requests[i]), &status);
            assert(status == 200 && saved && strstr(saved, "\"gameResolution\":\"1600x1000\""));
            free(saved);
        }
    }
    {
        const char* request = "{\"windowMode\":\"windowed\",\"gameResolution\":\"2560x1440\",\"msync\":false}";
        int status = 0;
        char error[96];
        char* config_json = ms_config_set_json(home, (const unsigned char*)request, strlen(request), &status);
        ms_json* config = config_json ? ms_json_parse(config_json, strlen(config_json), error, sizeof(error)) : NULL;
        char *mode = NULL, *resolution = NULL;
        assert(status == 200 && config_json && config);
        assert(ms_json_as_string(ms_json_object_get(config, "windowMode"), &mode) && !strcmp(mode, "windowed"));
        assert(ms_json_as_string(ms_json_object_get(config, "gameResolution"), &resolution) &&
               !strcmp(resolution, "2560x1440"));
        free(mode);
        free(resolution);
        ms_json_free(config);
        free(config_json);
    }
    free(drive_e_link);
    free(drive_c_link);
    free(dosdevices);
    legacy_ntdll_hook_refresh_test(home);
    launch_summary_test(home);
    test_no_sigchld_reaper(home);
    test_steam_install_wait(home);
    test_uninstall_downloaded_runtime(home);
    puts("runtime routing regressions passed");
    return 0;
}
