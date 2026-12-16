/* The Rockstar Games Launcher and Battle.net integrations, without Wine, a download or a real
 * prefix: registry parsing, library rules, appid namespaces, path conversion, process matching,
 * per-game routes and executables, and the routes' answers before anything is installed. */
// clang-format off
#include "../runtime/rockstar.c"
#include "../runtime/battlenet.c"
#include "../runtime/epic_launcher.c"
// clang-format on
#include "metalsharp_backend/json.h"
#include <assert.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void fixture(const char* home, const char* relative, const char* bytes) {
    char* path = ms_store_path_join(home, relative);
    char* parent = path ? strdup(path) : NULL;
    FILE* file;
    assert(path && parent && strrchr(parent, '/'));
    *strrchr(parent, '/') = '\0';
    assert(ms_store_mkdir_p(parent));
    file = fopen(path, "wb");
    assert(file);
    assert(fputs(bytes, file) >= 0);
    assert(fclose(file) == 0);
    free(parent);
    free(path);
}

static void sized_fixture(const char* home, const char* relative, size_t size) {
    char* bytes = malloc(size + 1);
    assert(bytes);
    memset(bytes, 'x', size);
    bytes[size] = '\0';
    fixture(home, relative, bytes);
    free(bytes);
}

static bool exists(const char* home, const char* relative) {
    char* path = ms_store_path_join(home, relative);
    bool found = path && access(path, F_OK) == 0;
    free(path);
    return found;
}

static ms_json* parse(const char* raw) {
    ms_json* json = raw ? ms_json_parse(raw, strlen(raw), NULL, 0) : NULL;
    assert(json);
    return json;
}

static const ms_json* game_with(const ms_json* games, const char* key, const char* value) {
    for (size_t i = 0; i < ms_json_array_length(games); i++) {
        const ms_json* game = ms_json_array_get(games, i);
        char* text = NULL;
        bool match = ms_json_as_string(ms_json_object_get(game, key), &text) && !strcmp(text, value);
        free(text);
        if (match)
            return game;
    }
    return NULL;
}

static bool string_is(const ms_json* object, const char* key, const char* expected) {
    char* text = NULL;
    bool match = ms_json_as_string(ms_json_object_get(object, key), &text) && !strcmp(text, expected);
    free(text);
    return match;
}

static bool string_ends_with(const ms_json* object, const char* key, const char* suffix) {
    char* text = NULL;
    bool match = ms_json_as_string(ms_json_object_get(object, key), &text) && strlen(text) >= strlen(suffix) &&
                 !strcmp(text + strlen(text) - strlen(suffix), suffix);
    free(text);
    return match;
}

static unsigned long long number(const ms_json* object, const char* key) {
    long long value = -1;
    assert(ms_json_as_i64(ms_json_object_get(object, key), &value) && value >= 0);
    return (unsigned long long)value;
}

/* The route DLLs save-pipeline stages on the regular build (the fex build stages none). */
static void route_fixtures(const char* home) {
    static const char* const files[] = {
        "vkd3d/vkd3d-proton/x86_64-windows/d3d12.dll",    "vkd3d/vkd3d-proton/x86_64-windows/d3d12core.dll",
        "vkd3d/vkd3d-proton/x86_64-windows/dxgi.dll",     "vkd3d/dxvk/x86_64-windows/d3d11.dll",
        "vkd3d/dxvk/x86_64-windows/d3d10core.dll",        "vkd3d/dxvk/x86_64-windows/d3d9.dll",
        "runtime/wine/lib/dxmt/x86_64-windows/d3d11.dll", "runtime/wine/lib/dxmt/x86_64-windows/d3d10core.dll",
        "runtime/wine/lib/dxmt/x86_64-windows/dxgi.dll",  "runtime/wine/lib/dxmt/x86_64-windows/winemetal.dll"};
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++)
        fixture(home, files[i], "route dll");
}

static void test_appid_namespaces(void) {
    static const char* const ids[] = {"grand-theft-auto-v", "red-dead-redemption-2", "fenris", "wow", "", "x"};
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        unsigned rockstar = rockstar_appid(ids[i]), battlenet = battlenet_appid(ids[i]);
        /* Rockstar: bit 30 without 31. Battle.net: bit 29 without 30 or 31. Ubisoft, GOG, Epic: bit 31.
         * Steam's app ids stay far below bit 29. */
        assert((rockstar & 0xc0000000u) == 0x40000000u);
        assert((battlenet & 0xe0000000u) == 0x20000000u);
        assert(rockstar != battlenet && rockstar >= 0x40000000u && battlenet >= 0x20000000u);
        assert(rockstar_appid(ids[i]) == rockstar);
        /* The Epic Games Launcher: bit 28 alone of the top four. */
        assert((epic_launcher_appid(ids[i]) & 0xf0000000u) == 0x10000000u);
    }
    assert(rockstar_appid("grand-theft-auto-v") != rockstar_appid("red-dead-redemption-2"));
}

/* A Battle.net game MetalSharp starts itself gets its launch options after its own arguments; the client does not. */
static void test_launch_options(const char* home) {
    const char* body = "{\"provider\":\"battlenet\",\"id\":\"osi\",\"launchArgs\":\"-w \\\"two words\\\"\"}";
    char* script = ms_store_path_join(home, "print-args");
    char* log = ms_store_path_join(home, "printed-args");
    char* argv[] = {script, "Game.exe", "-uid", "osi", NULL};
    battlenet_game_env env = {"dxmt", "osi"};
    int status = 0;
    char text[256] = "";
    char* saved = ms_game_tuning_save_json(home, body, strlen(body), &status);
    FILE* file = script ? fopen(script, "w") : NULL;
    assert(saved && status == 200 && file && log);
    free(saved);
    fprintf(file, "#!/bin/sh\nprintf '[%%s]' \"$@\" > '%s'\n", log);
    assert(fclose(file) == 0 && chmod(script, 0700) == 0);
    for (int client = 0; client < 2; client++) {
        assert(ms_store_run_wine(home, home, home, argv, client ? NULL : battlenet_apply_game_env, &env, true, &status,
                                 NULL) &&
               status == 0);
        file = fopen(log, "r");
        assert(file && fgets(text, sizeof(text), file));
        fclose(file);
        assert(!strcmp(text, client ? "[Game.exe][-uid][osi]" : "[Game.exe][-uid][osi][-w][two words]"));
    }
    free(script);
    free(log);
}

static void test_helpers(const char* home) {
    char slug[64], uid[64];
    char* prefix = ms_store_path_join(home, "paths-prefix");
    char* volume = ms_store_path_join(home, "paths-volume");
    char* host;
    char resolved[PATH_MAX];
    assert(prefix && volume && ms_store_mkdir_p(volume) && ms_store_mkdir_p(prefix));
    assert(ms_store_slug("Grand Theft Auto V", slug, sizeof(slug)) && !strcmp(slug, "grand-theft-auto-v"));
    assert(ms_store_slug("  L.A. Noire: The Complete Edition ", slug, sizeof(slug)) &&
           !strcmp(slug, "l-a-noire-the-complete-edition"));
    assert(!ms_store_slug("!!", slug, sizeof(slug)));
    assert(ms_store_valid_id("wow_classic") && ms_store_valid_id("fenris") && !ms_store_valid_id("a b") &&
           !ms_store_valid_id("..") && !ms_store_valid_id(""));

    host = ms_store_wine_path_to_host(prefix, "C:\\Program Files\\Rockstar Games\\Grand Theft Auto V\\");
    assert(host && strstr(host, "/paths-prefix/drive_c/Program Files/Rockstar Games/Grand Theft Auto V") &&
           host[strlen(host) - 1] == 'V');
    free(host);
    assert(!ms_store_wine_path_to_host(prefix, "C:\\Games\\..\\..\\etc"));
    assert(!ms_store_wine_path_to_host(prefix, "\\\\server\\share"));
    assert(!ms_store_wine_path_to_host(prefix, "Games\\Title"));
    assert(!ms_store_wine_path_to_host(prefix, "Y:\\Games")); /* no Y: yet */
    assert(ms_store_ensure_drive_mapping(prefix, volume));
    host = ms_store_wine_path_to_host(prefix, "y:/Games/Title");
    assert(host && realpath(volume, resolved) && !strncmp(host, resolved, strlen(resolved)) &&
           !strcmp(host + strlen(resolved), "/Games/Title"));
    free(host);

    assert(ms_store_path_in_steam_library("C:\\Program Files (x86)\\Steam\\steamapps\\common\\GTA V", NULL));
    assert(ms_store_path_in_steam_library("D:\\SteamLibrary\\SteamApps\\common\\GTA V", NULL));
    assert(ms_store_path_in_steam_library(NULL, "/Volumes/Games/SteamLibrary/steamapps/common/GTA V"));
    assert(!ms_store_path_in_steam_library("C:\\Program Files\\Rockstar Games\\Grand Theft Auto V", "/tmp/x"));

    assert(ms_store_command_runs("C:\\Program Files\\Rockstar Games\\Grand Theft Auto V\\GTA5.exe -fullscreen",
                                 "/host/GTA5.exe"));
    assert(ms_store_command_runs("\"C:/Games/Diablo IV/Diablo IV.exe\"", "Diablo IV.exe"));
    assert(!ms_store_command_runs("C:\\Games\\NotGTA5.exe", "GTA5.exe"));
    assert(!ms_store_command_runs("C:\\Games\\GTA5.exe.bak", "GTA5.exe"));
    assert(ms_store_command_in_windows_dir("C:\\Program Files\\Rockstar Games\\Max Payne 3\\MaxPayne3.exe",
                                           "c:\\program files\\rockstar games\\max payne 3\\"));
    assert(ms_store_command_in_windows_dir("C:/Program Files/Rockstar Games/Max Payne 3/MaxPayne3.exe",
                                           "C:\\Program Files\\Rockstar Games\\Max Payne 3"));
    assert(!ms_store_command_in_windows_dir("C:\\Program Files\\Rockstar Games\\Max Payne 30\\x.exe",
                                            "C:\\Program Files\\Rockstar Games\\Max Payne 3"));

    {
        char* value = ms_store_registry_string("\"\\\"C:\\\\ProgramData\\\\Battle.net\\\\Agent\\\\Blizzard "
                                               "Uninstaller.exe\\\" --uid=fenris\"");
        assert(value &&
               !strcmp(value, "\"C:\\ProgramData\\Battle.net\\Agent\\Blizzard Uninstaller.exe\" --uid=fenris"));
        assert(battlenet_uid_from_uninstall(value, uid, sizeof(uid)) && !strcmp(uid, "fenris"));
        free(value);
        assert(!ms_store_registry_string("dword:00000001"));
        assert(ms_store_registry_value_is("\"InstallFolder\"=\"C:\\\\x\"", "InstallFolder"));
        assert(!ms_store_registry_value_is("\"InstallFolderSteam\"=\"C:\\\\x\"", "InstallFolder"));
    }
    assert(battlenet_uid_from_uninstall("Uninstaller.exe --lang=enUS --uid=wow_enus --displayname=\"World\"", uid,
                                        sizeof(uid)) &&
           !strcmp(uid, "wow_enus"));
    assert(battlenet_uid_from_uninstall("Uninstaller.exe --uid=\"prometheus\"", uid, sizeof(uid)) &&
           !strcmp(uid, "prometheus"));
    assert(!battlenet_uid_from_uninstall("Uninstaller.exe --lang=enUS", uid, sizeof(uid)));
    assert(!battlenet_uid_from_uninstall("Uninstaller.exe --notuid=x", uid, sizeof(uid)));
    free(prefix);
    free(volume);
}

/* A store game's lanes are the runtime's, as a Steam game's are: MetalSharp Wine's on fex, the x86_64 app runtime's
 * (with its marker), else the bundles' x86_64 routes. */
static const char* lane_ids(const char* default_pipeline, char* out, size_t out_size) {
    ms_json_writer w;
    char* text;
    char error[96];
    ms_json* lanes;
    size_t used = 0;
    ms_json_writer_init(&w);
    ms_store_write_pipeline_options(&w, default_pipeline);
    text = ms_json_writer_take(&w);
    lanes = text ? ms_json_parse(text, strlen(text), error, sizeof(error)) : NULL;
    out[0] = 0;
    for (size_t i = 0; lanes && i < ms_json_array_length(lanes); i++) {
        const ms_json* lane = ms_json_array_get(lanes, i);
        char* id = NULL;
        bool recommended = false;
        (void)ms_json_as_string(ms_json_object_get(lane, "id"), &id);
        (void)ms_json_as_bool(ms_json_object_get(lane, "recommended"), &recommended);
        used += (size_t)snprintf(out + used, out_size - used, "%s%s%s", used ? " " : "", id ? id : "?",
                                 recommended ? "*" : "");
        free(id);
    }
    ms_json_free(lanes);
    free(text);
    return out;
}

static void test_store_lanes(const char* home) {
    char ids[256], marker[PATH_MAX];
    if (ms_wine_is_fex()) {
        assert(!strcmp(lane_ids("d3dmetal", ids, sizeof(ids)), "dxmt vkd3d* dxvk wine_bare"));
        assert(!strcmp(lane_ids("dxmt", ids, sizeof(ids)), "dxmt* vkd3d dxvk wine_bare"));
        /* where MetalSharp Wine carries Apple's arm64 D3DMetal, its lane is offered too, as a choice */
        {
            static const char dir[] = "runtime/MetalSharp-Wine.app/Contents/share/metalsharp/runtime/d3dmetal-gptk4-beta4";
            char path[PATH_MAX], dll[PATH_MAX];
            snprintf(path, sizeof(path), "%s/external/D3DMetal.framework/Versions/A/D3DMetal", dir);
            fixture(home, path, "x");
            snprintf(path, sizeof(path), "%s/wine/aarch64-windows/d3d12.dll", dir);
            fixture(home, path, "x");
            setenv("METALSHARP_HOME", home, 1);
            setenv("METALSHARP_HOST_MACOS", "27", 1);
            assert(!strcmp(lane_ids("d3dmetal", ids, sizeof(ids)), "dxmt vkd3d* dxvk wine_bare d3dmetal"));
            /* and what a page saves reaches the game, whichever launcher starts it: every page writes its launch.env
             * with this */
            {
                static const char* const saved[] = {"d3dmetal", "m13", "dxmt"};
                static const char* const lane[] = {"d3dmetal", "d3dmetal", "dxmt"};
                char game[PATH_MAX], exe[PATH_MAX + 16], env[PATH_MAX + 32], text[8192], line[64];
                fixture(home, "games/Lane Test/game.exe", "x");
                snprintf(game, sizeof(game), "%s/games/Lane Test", home);
                snprintf(exe, sizeof(exe), "%s/game.exe", game);
                snprintf(env, sizeof(env), "%s/.metalsharp/launch.env", game);
                for (size_t i = 0; i < sizeof(saved) / sizeof(saved[0]); i++) {
                    assert(ms_steam_write_game_launch_env(home, 0x80001234u, saved[i], game, exe));
                    FILE* file = fopen(env, "r");
                    assert(file);
                    text[fread(text, 1, sizeof(text) - 1, file)] = 0;
                    fclose(file);
                    snprintf(line, sizeof(line), "\nGRAPHICS_BACKEND=%s\n", lane[i]);
                    assert(strstr(text, line));
                }
            }
            unsetenv("METALSHARP_HOST_MACOS");
            unsetenv("METALSHARP_HOME");
            snprintf(dll, sizeof(dll), "%s/%s", home, path);
            unlink(dll);
        }
        return;
    }
    assert(!strcmp(lane_ids("d3dmetal", ids, sizeof(ids)), "d3dmetal* dxmt dxmt_32 vkd3d d3d9"));
    snprintf(marker, sizeof(marker), "%s/runtime/wine/.metalsharp-x86_64-app", home);
    fixture(home, "runtime/wine/.metalsharp-x86_64-app", "");
    setenv("METALSHARP_HOME", home, 1);
    assert(!strcmp(lane_ids("d3dmetal", ids, sizeof(ids)), "d3dmetal* vkd3d dxmt wine_bare"));
    assert(!strcmp(lane_ids("d3d9", ids, sizeof(ids)), "d3dmetal vkd3d* dxmt wine_bare"));
    unsetenv("METALSHARP_HOME");
    unlink(marker);
}

static void test_rockstar(const char* home) {
    static const char registry[] =
        "WINE REGISTRY Version 2\n"
        "[Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\Rockstar Games Launcher] 1700000000\n"
        "#time=1d9\n"
        "\"DisplayName\"=\"Rockstar Games Launcher\"\n"
        "\"InstallLocation\"=\"C:\\\\Program Files\\\\Rockstar Games\\\\Launcher\"\n"
        "\"Publisher\"=\"Rockstar Games\"\n"
        "[Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\"
        "{5EFC6C07-6B87-43FC-9524-F9E967241741}] 1\n"
        "\"DisplayName\"=\"Grand Theft Auto V\"\n"
        "\"InstallLocation\"=\"C:\\\\Program Files\\\\Rockstar Games\\\\Grand Theft Auto V\"\n"
        "\"Publisher\"=\"Rockstar Games\"\n"
        "[Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\{MP3}] 1\n"
        "\"DisplayName\"=\"Max Payne 3\"\n"
        "\"InstallLocation\"=\"C:\\\\Games\\\\Max Payne 3\\\\\"\n"
        "\"Publisher\"=\"Rockstar Games\"\n"
        "[Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\Other] 1\n"
        "\"DisplayName\"=\"Other Game\"\n"
        "\"InstallLocation\"=\"C:\\\\Games\\\\Other\"\n"
        "\"Publisher\"=\"Someone Else\"\n"
        "[Software\\\\Wow6432Node\\\\Rockstar Games\\\\Grand Theft Auto V] 1\n"
        "\"InstallFolder\"=\"C:\\\\Program Files\\\\Rockstar Games\\\\Grand Theft Auto V\"\n"
        "[Software\\\\Wow6432Node\\\\Rockstar Games\\\\Grand Theft Auto V\\\\Settings] 1\n"
        "\"InstallFolder\"=\"C:\\\\Program Files\\\\Rockstar Games\\\\Grand Theft Auto V\\\\update\"\n"
        "[Software\\\\Wow6432Node\\\\Rockstar Games\\\\Launcher] 1\n"
        "\"InstallFolder\"=\"C:\\\\Program Files\\\\Rockstar Games\\\\Launcher\"\n"
        "[Software\\\\Wow6432Node\\\\Rockstar Games\\\\Rockstar Games Social Club] 1\n"
        "\"InstallFolder\"=\"C:\\\\Program Files\\\\Rockstar Games\\\\Social Club\"\n"
        "[Software\\\\Wow6432Node\\\\Rockstar Games\\\\Red Dead Redemption 2] 1\n"
        "\"InstallFolder\"=\"C:\\\\Program Files (x86)\\\\Steam\\\\steamapps\\\\common\\\\Red Dead Redemption 2\"\n"
        "[Software\\\\Wow6432Node\\\\Rockstar Games\\\\L.A. Noire] 1\n"
        "\"InstallFolder\"=\"C:\\\\Program Files\\\\Rockstar Games\\\\Missing\"\n";
    const char* gta = "prefix-steam/drive_c/Program Files/Rockstar Games/Grand Theft Auto V";
    char path[PATH_MAX];
    int status = 0;
    char* raw;
    ms_json* root;
    const ms_json* games;
    const ms_json* game;
    unsigned long long appid;

    /* No Steam prefix: no games, nothing installed, and a launch installs (not here: the request needs
     * a launcher to be absent and only reports the 202 path through the worker, so check status only). */
    raw = ms_rockstar_library_json(home);
    root = parse(raw);
    assert(ms_json_array_length(ms_json_object_get(root, "games")) == 0);
    ms_json_free(root);
    free(raw);
    raw = ms_rockstar_status_json(home);
    assert(raw && strstr(raw, "\"installed\":false") && strstr(raw, "\"running\":false") &&
           strstr(raw, "\"installing\":false") && strstr(raw, "\"state\":\"not_installed\""));
    free(raw);

    fixture(home, "prefix-steam/system.reg", registry);
    snprintf(path, sizeof(path), "%s/GTA5.exe", gta);
    sized_fixture(home, path, 4096);
    snprintf(path, sizeof(path), "%s/PlayGTAV.exe", gta);
    sized_fixture(home, path, 512);
    snprintf(path, sizeof(path), "%s/Installers/Setup.exe", gta);
    sized_fixture(home, path, 9000);
    sized_fixture(home, "prefix-steam/drive_c/Games/Max Payne 3/MaxPayne3.exe", 2048);
    sized_fixture(home, "prefix-steam/drive_c/Games/Max Payne 3/uninstall.exe", 9000);
    sized_fixture(home, "prefix-steam/drive_c/Games/Other/Other.exe", 100);
    sized_fixture(home, "prefix-steam/drive_c/Program Files/Rockstar Games/Launcher/Launcher.exe", 100);
    sized_fixture(home, "prefix-steam/drive_c/Program Files/Rockstar Games/Social Club/SocialClubHelper.exe", 100);
    sized_fixture(home,
                  "prefix-steam/drive_c/Program Files (x86)/Steam/steamapps/common/Red Dead Redemption 2/"
                  "RDR2.exe",
                  100);

    assert(
        rockstar_title_key("Software\\Wow6432Node\\Rockstar Games\\Grand Theft Auto V") &&
        !strcmp(rockstar_title_key("Software\\Wow6432Node\\Rockstar Games\\Grand Theft Auto V"), "Grand Theft Auto V"));
    assert(rockstar_title_key("Software\\Rockstar Games\\Bully"));
    assert(!rockstar_title_key("Software\\Wow6432Node\\Rockstar Games\\GTA V\\Settings"));
    assert(!rockstar_title_key("Software\\Wow6432Node\\Rockstar Games\\"));
    assert(!rockstar_title_key("Software\\Wow6432Node\\Ubisoft\\Launcher"));
    assert(rockstar_excluded_folder("C:\\Program Files\\Rockstar Games\\Launcher\\"));
    assert(rockstar_excluded_folder("C:\\Program Files\\Rockstar Games\\Social Club"));
    assert(!rockstar_excluded_folder("C:\\Program Files\\Rockstar Games\\Grand Theft Auto V"));
    assert(rockstar_excluded_name("Rockstar Games Launcher") && rockstar_excluded_name("Rockstar Games Social Club") &&
           !rockstar_excluded_name("Grand Theft Auto V"));

    raw = ms_rockstar_library_json(home);
    root = parse(raw);
    games = ms_json_object_get(root, "games");
    /* GTA V once (its Uninstall entry and title key), Max Payne 3; not the launcher, Social Club, the
     * Steam copy of RDR2, a settings subkey, another publisher or a missing folder. */
    assert(ms_json_array_length(games) == 2);
    game = game_with(games, "rockstar_id", "grand-theft-auto-v");
    assert(game && string_is(game, "name", "Grand Theft Auto V") && string_is(game, "source", "rockstar") &&
           string_is(game, "launch_method", "rockstar") &&
           string_is(game, "preferred_pipeline", ms_wine_default_pipeline("d3dmetal")) &&
           string_ends_with(game, "executable_path", "/Grand Theft Auto V/PlayGTAV.exe") &&
           string_ends_with(game, "game_dir", "/drive_c/Program Files/Rockstar Games/Grand Theft Auto V"));
    appid = number(game, "appid");
    assert(appid == rockstar_appid("grand-theft-auto-v"));
    snprintf(path, sizeof(path), "rockstar_%llu", appid);
    assert(string_is(game, "bottle_id", path));
    {
        const ms_json* pipelines = ms_json_object_get(game, "available_pipelines");
        bool recommended = false;
        /* the runtime's lanes, as a Steam game is offered them; Rockstar's D3DMetal default is VKD3D-Proton on fex */
        if (ms_wine_is_fex()) {
            assert(ms_json_array_length(pipelines) == 4);
            assert(string_is(ms_json_array_get(pipelines, 0), "id", "dxmt"));
            assert(string_is(ms_json_array_get(pipelines, 3), "id", "wine_bare"));
            assert(ms_json_as_bool(ms_json_object_get(ms_json_array_get(pipelines, 1), "recommended"), &recommended) &&
                   recommended);
            assert(ms_json_as_bool(ms_json_object_get(ms_json_array_get(pipelines, 0), "recommended"), &recommended) &&
                   !recommended);
        } else {
            assert(ms_json_array_length(pipelines) == 5);
            assert(string_is(ms_json_array_get(pipelines, 0), "id", "d3dmetal"));
            assert(ms_json_as_bool(ms_json_object_get(ms_json_array_get(pipelines, 0), "recommended"), &recommended) &&
                   recommended);
            assert(ms_json_as_bool(ms_json_object_get(ms_json_array_get(pipelines, 1), "recommended"), &recommended) &&
                   !recommended);
        }
    }
    game = game_with(games, "rockstar_id", "max-payne-3");
    assert(game && string_is(game, "name", "Max Payne 3") &&
           string_ends_with(game, "executable_path", "/Max Payne 3/MaxPayne3.exe"));
    ms_json_free(root);
    free(raw);

    /* The route goes to the client beside Play*.exe. */
    {
        ms_store_game* found = NULL;
        size_t count = rockstar_scan_games(home, &found);
        char* client = NULL;
        assert(count == 2);
        for (size_t i = 0; i < count; i++)
            if (!strcmp(found[i].id, "grand-theft-auto-v"))
                client = rockstar_client_executable(&found[i], "/x/PlayGTAV.exe");
        assert(client && strstr(client, "/Grand Theft Auto V/GTA5.exe"));
        free(client);

        /* Stop's process set: the launcher, its helpers and these games, never Steam or a Steam copy. */
        rockstar_process_set set = {found, count};
        assert(rockstar_match_owned(1, 1, "C:\\Program Files\\Rockstar Games\\Launcher\\Launcher.exe", &set));
        assert(rockstar_match_owned(1, 1,
                                    "C:\\Program Files\\Rockstar Games\\Social Club\\SocialClubHelper.exe "
                                    "--type=renderer",
                                    &set));
        assert(rockstar_match_owned(1, 1, "C:\\windows\\RockstarService.exe", &set));
        assert(rockstar_match_owned(1, 1, "C:\\Program Files\\Rockstar Games\\Grand Theft Auto V\\GTA5.exe", &set));
        assert(rockstar_match_owned(1, 1, "C:\\Games\\Max Payne 3\\MaxPayne3.exe -windowed", &set));
        assert(!rockstar_match_owned(1, 1, "C:\\Program Files (x86)\\Steam\\steam.exe -silent", &set));
        assert(!rockstar_match_owned(1, 1, "C:\\Program Files (x86)\\Steam\\bin\\cef\\steamwebhelper.exe", &set));
        assert(!rockstar_match_owned(
            1, 1, "C:\\Program Files (x86)\\Steam\\steamapps\\common\\Red Dead Redemption 2\\RDR2.exe", &set));
        assert(!rockstar_match_owned(1, 1, "C:\\Program Files (x86)\\Ubisoft\\Ubisoft Game Launcher\\upc.exe", &set));
        assert(rockstar_launcher_command("C:\\Program Files\\Rockstar Games\\Launcher\\Launcher.exe"));
        assert(rockstar_launcher_command("/h/prefix-steam/drive_c/Program Files/Rockstar Games/Launcher/Launcher.exe"));
        assert(!rockstar_launcher_command("C:\\CCP\\EVE\\Launcher\\evelauncher.exe"));
        free(found);
    }
    {
        char lane[64];
        rockstar_lane_key("d3dmetal", "/g/GTA5_Enhanced.exe", lane, sizeof(lane));
        assert(!strcmp(lane, ms_wine_is_fex() ? "mullion" : "d3dmetal+agility"));
        rockstar_lane_key("vkd3d", "/g/GTA5.exe", lane, sizeof(lane));
        assert(!strcmp(lane, ms_wine_is_fex() ? "mullion" : "vkd3d"));
    }

    /* Status: the launcher is there, and nothing of it runs (no Wine in this home). */
    raw = ms_rockstar_status_json(home);
    assert(raw && strstr(raw, "\"installed\":true") && strstr(raw, "\"running\":false") &&
           strstr(raw, "\"state\":\"ready\""));
    free(raw);

    /* Per-game route and executable. */
    raw =
        ms_rockstar_save_pipeline_json(home, "{\"rockstar_id\":\"max-payne-3\",\"pipeline\":\"fna_arm64\"}",
                                       strlen("{\"rockstar_id\":\"max-payne-3\",\"pipeline\":\"fna_arm64\"}"), &status);
    assert(raw && status == 400);
    free(raw);
    raw = ms_rockstar_save_pipeline_json(home, "{\"rockstar_id\":\"nope\",\"pipeline\":\"dxmt\"}",
                                         strlen("{\"rockstar_id\":\"nope\",\"pipeline\":\"dxmt\"}"), &status);
    assert(raw && status == 404);
    free(raw);
    raw = ms_rockstar_save_pipeline_json(home, "{\"rockstar_id\":\"max-payne-3\",\"pipeline\":\"VKD3D\"}",
                                         strlen("{\"rockstar_id\":\"max-payne-3\",\"pipeline\":\"VKD3D\"}"), &status);
    assert(raw && status == 200 && strstr(raw, "\"pipeline\":\"vkd3d\""));
    free(raw);
    snprintf(path, sizeof(path), "bottles/rockstar_%u/bottle.json", rockstar_appid("max-payne-3"));
    assert(exists(home, path));
    raw = ms_rockstar_library_json(home);
    root = parse(raw);
    game = game_with(ms_json_object_get(root, "games"), "rockstar_id", "max-payne-3");
    assert(game && string_is(game, "preferred_pipeline", "vkd3d"));
    ms_json_free(root);
    free(raw);
    {
        char body[PATH_MAX * 2];
        snprintf(body, sizeof(body),
                 "{\"rockstar_id\":\"max-payne-3\",\"executablePath\":\"%s/prefix-steam/drive_c/Games/Max Payne "
                 "3/uninstall.exe\"}",
                 home);
        raw = ms_rockstar_save_executable_json(home, body, strlen(body), &status);
        assert(raw && status == 200);
        free(raw);
        snprintf(body, sizeof(body), "{\"rockstar_id\":\"max-payne-3\",\"executablePath\":\"/etc/hosts\"}");
        raw = ms_rockstar_save_executable_json(home, body, strlen(body), &status);
        assert(raw && status == 400);
        free(raw);
    }
    raw = ms_rockstar_library_json(home);
    root = parse(raw);
    game = game_with(ms_json_object_get(root, "games"), "rockstar_id", "max-payne-3");
    assert(game && string_ends_with(game, "executable_path", "/Max Payne 3/uninstall.exe"));
    ms_json_free(root);
    free(raw);

    /* Launches: an unknown game, and a game while no Wine runtime is in this home. */
    raw =
        ms_rockstar_launch_game_json(home, "{\"rockstar_id\":\"nope\"}", strlen("{\"rockstar_id\":\"nope\"}"), &status);
    assert(raw && status == 404);
    free(raw);
    {
        char body[64];
        snprintf(body, sizeof(body), "{\"appid\":%llu}", (unsigned long long)rockstar_appid("grand-theft-auto-v"));
        ms_store_game* found = NULL;
        size_t count = rockstar_scan_games(home, &found);
        assert(ms_store_request_game(&ROCKSTAR_PROVIDER, found, count, body, strlen(body), NULL));
        free(found);
    }
    /* Stop touches nothing here and reports stopped. */
    raw = ms_rockstar_stop_json(home, &status);
    assert(raw && status == 200 && strstr(raw, "\"running\":false"));
    free(raw);

    /* Without the launcher, a game launch reports it; its games remain listed. */
    snprintf(path, sizeof(path), "%s/prefix-steam/drive_c/Program Files/Rockstar Games/Launcher/Launcher.exe", home);
    assert(unlink(path) == 0);
    raw = ms_rockstar_launch_game_json(home, "{\"rockstar_id\":\"grand-theft-auto-v\",\"pipeline\":null}",
                                       strlen("{\"rockstar_id\":\"grand-theft-auto-v\",\"pipeline\":null}"), &status);
    assert(raw && status == 409 && strstr(raw, "not installed"));
    free(raw);
}

static void test_battlenet(const char* home) {
    static const char registry[] =
        "WINE REGISTRY Version 2\n"
        "[Software\\\\Wow6432Node\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\Battle.net] 1\n"
        "\"DisplayName\"=\"Battle.net\"\n"
        "\"InstallLocation\"=\"C:\\\\Program Files (x86)\\\\Battle.net\"\n"
        "\"Publisher\"=\"Blizzard Entertainment\"\n"
        "\"UninstallString\"=\"\\\"C:\\\\Program Files (x86)\\\\Battle.net\\\\Battle.net.exe\\\" --uninstall\"\n"
        "[Software\\\\Wow6432Node\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\Call of Duty] 1\n"
        "\"DisplayName\"=\"Call of Duty\"\n"
        "\"InstallLocation\"=\"Y:\\\\Games\\\\Call of Duty\"\n"
        "\"Publisher\"=\"Activision\"\n"
        "[Software\\\\Wow6432Node\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\Diablo IV] 1\n"
        "\"DisplayName\"=\"Diablo IV\"\n"
        "\"InstallLocation\"=\"C:\\\\Program Files (x86)\\\\Diablo IV\"\n"
        "\"Publisher\"=\"Blizzard Entertainment\"\n"
        "\"UninstallString\"=\"\\\"C:\\\\ProgramData\\\\Battle.net\\\\Agent\\\\Blizzard Uninstaller.exe\\\" "
        "--lang=enUS --uid=fenris --displayname=\\\"Diablo IV\\\"\"\n"
        "[Software\\\\Wow6432Node\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\Not Blizzard] 1\n"
        "\"DisplayName\"=\"Not Blizzard\"\n"
        "\"InstallLocation\"=\"C:\\\\Games\\\\Other\"\n"
        "\"Publisher\"=\"Someone Else\"\n";
    char* volume = ms_store_path_join(home, "battlenet-volume");
    char* link = ms_store_path_join(home, "prefix-battlenet/dosdevices/y:");
    char* server;
    char* raw;
    ms_json* root;
    const ms_json* games;
    const ms_json* game;
    int status = 0;

    /* No prefix: nothing installed, nothing listed, and Stop has nothing to stop. */
    raw = ms_battlenet_status_json(home);
    assert(raw && strstr(raw, "\"installed\":false") && strstr(raw, "\"running\":false"));
    free(raw);
    raw = ms_battlenet_stop_json(home, &status);
    assert(raw && status == 200 && strstr(raw, "\"running\":false"));
    free(raw);

    fixture(home, "prefix-battlenet/system.reg", registry);
    sized_fixture(home, "prefix-battlenet/drive_c/Program Files (x86)/Battle.net/Battle.net.exe", 100);
    sized_fixture(home, "prefix-battlenet/drive_c/Program Files (x86)/Battle.net/Battle.net Launcher.exe", 100);
    sized_fixture(home, "prefix-battlenet/drive_c/Program Files (x86)/Diablo IV/Diablo IV.exe", 4000);
    sized_fixture(home, "prefix-battlenet/drive_c/Program Files (x86)/Diablo IV/Diablo IV Launcher.exe", 9000);
    sized_fixture(home, "prefix-battlenet/drive_c/Program Files (x86)/Diablo IV/BlizzardError.exe", 9000);
    sized_fixture(home, "prefix-battlenet/drive_c/Games/Other/Other.exe", 100);
    sized_fixture(home, "battlenet-volume/Games/Call of Duty/_retail_/cod.exe", 3000);
    assert(volume && link && ms_store_mkdir_p(volume));
    {
        char* prefix = ms_store_path_join(home, "prefix-battlenet");
        assert(prefix && ms_store_ensure_drive_mapping(prefix, volume));
        free(prefix);
    }

    /* Battle.net's catalog cache: a fragment for fenris naming its key art by hash, and the art. */
    fixture(home,
            "prefix-battlenet/drive_c/users/me/AppData/Local/Battle.net/Cache/10/90/"
            "1090fdcb0000000000000000000000aa",
            "{\"installs\":{\"fenris\":{},\"fenris_beta\":{}},\"products\":[{\"base\":"
            "{\"key_art\":\"fenris#FENRIS_KEY_ART\"}}],\"files\":{\"default\":{\"fenris#FENRIS_KEY_ART\":"
            "{\"hash\":\"f00dfeed0000000000000000000000bb\",\"name\":\"resources/fenris/key_art.png\"}}}}");
    fixture(home,
            "prefix-battlenet/drive_c/users/me/AppData/Local/Battle.net/Cache/f0/0d/"
            "f00dfeed0000000000000000000000bb",
            "\x89PNG");
    raw = ms_battlenet_library_json(home);
    root = parse(raw);
    games = ms_json_object_get(root, "games");
    /* Diablo IV (by its uid) and Call of Duty on Y: (by its folder); not Battle.net itself or
     * another publisher's game. */
    assert(ms_json_array_length(games) == 2);
    game = game_with(games, "battlenet_id", "fenris");
    assert(game && string_is(game, "name", "Diablo IV") && string_is(game, "source", "battlenet") &&
           string_is(game, "launch_method", "battlenet") &&
           string_ends_with(game, "executable_path", "/Diablo IV/Diablo IV.exe"));
    assert(number(game, "appid") == battlenet_appid("fenris"));
    assert(string_ends_with(game, "card_art_path", "/Battle.net/Cache/f0/0d/f00dfeed0000000000000000000000bb"));
    {
        char bottle[64];
        snprintf(bottle, sizeof(bottle), "battlenet_%u", battlenet_appid("fenris"));
        assert(string_is(game, "bottle_id", bottle));
    }
    game = game_with(games, "battlenet_id", "call-of-duty");
    assert(game && string_ends_with(game, "executable_path", "/Games/Call of Duty/_retail_/cod.exe"));
    /* No uid, so no catalog art. */
    assert(ms_json_type_of(ms_json_object_get(game, "card_art_path")) == MS_JSON_NULL);
    ms_json_free(root);
    free(raw);
    {
        ms_store_game* found = NULL;
        size_t count = battlenet_scan_games(home, &found);
        assert(count == 2);
        for (size_t i = 0; i < count; i++)
            assert(!strcmp(found[i].id, "fenris") ? !strcmp(found[i].uid, "fenris") : !found[i].uid[0]);
        free(found);
    }

    raw = ms_battlenet_status_json(home);
    assert(raw && strstr(raw, "\"installed\":true") && strstr(raw, "\"running\":false"));
    free(raw);
    raw = ms_battlenet_save_pipeline_json(home, "{\"battlenet_id\":\"fenris\",\"pipeline\":\"dxmt\"}",
                                          strlen("{\"battlenet_id\":\"fenris\",\"pipeline\":\"dxmt\"}"), &status);
    assert(raw && status == 200);
    free(raw);
    {
        char path[128];
        snprintf(path, sizeof(path), "bottles/battlenet_%u/bottle.json", battlenet_appid("fenris"));
        assert(exists(home, path));
    }
    raw = ms_battlenet_launch_game_json(home, "{\"battlenet_id\":\"nope\"}", strlen("{\"battlenet_id\":\"nope\"}"),
                                        &status);
    assert(raw && status == 404);
    free(raw);

    /* Stop is wineserver -k on Battle.net's own prefix; with no server running it counts as stopped. */
    fixture(home, "runtime/wine/bin/wineserver",
            "#!/bin/sh\n[ -n \"$WINEPREFIX\" ] || exit 3\ncase \"$WINEPREFIX\" in */prefix-battlenet) ;; *) exit 4 ;; "
            "esac\ncase \"$1\" in\n  -k) exit 1 ;;\n  -w) exit 0 ;;\n  *) exit 2 ;;\nesac\n");
    server = ms_store_path_join(home, "runtime/wine/bin/wineserver");
    assert(server && chmod(server, 0755) == 0);
    raw = ms_battlenet_stop_json(home, &status);
    assert(raw && status == 200 && strstr(raw, "\"running\":false"));
    free(raw);
    assert(unlink(server) == 0);

    /* Without the client, a game launch reports it. */
    {
        char* client =
            ms_store_path_join(home, "prefix-battlenet/drive_c/Program Files (x86)/Battle.net/Battle.net.exe");
        char* launcher =
            ms_store_path_join(home, "prefix-battlenet/drive_c/Program Files (x86)/Battle.net/Battle.net Launcher.exe");
        assert(unlink(client) == 0 && unlink(launcher) == 0);
        free(client);
        free(launcher);
    }
    raw = ms_battlenet_launch_game_json(home, "{\"battlenet_id\":\"fenris\"}", strlen("{\"battlenet_id\":\"fenris\"}"),
                                        &status);
    assert(raw && status == 409 && strstr(raw, "not installed"));
    free(raw);
    free(server);
    free(volume);
    free(link);
}

static char* battlenet_product(const char* json, const char* uid) {
    ms_json* fragment = parse(json);
    char* product = battlenet_fragment_product(fragment, uid, NULL);
    ms_json_free(fragment);
    return product;
}

static void product_is(const char* json, const char* uid, const char* expected) {
    char* product = battlenet_product(json, uid);
    assert(expected ? product && !strcmp(product, expected) : !product);
    free(product);
}

/* The code the client's "launch" takes, for the released install only: it would start that one for a beta too. */
static void test_battlenet_products(void) {
    static const char osi[] =
        "{\"installs\":{\"osi\":{},\"osi_beta\":{},\"osi_test\":{}},\"products\":[{\"id\":\"OSI\","
        "\"base\":{\"default_product_type\":\"retail\"}}]}";
    static const char wow[] =
        "{\"installs\":{\"wow\":{\"locale_specific_uid\":true},\"wow_classic\":{},\"wow_classic_era\":{},\"wowf\":{}},\"products\":["
        "{\"id\":\"WoWC\",\"base\":{\"default_product_type\":\"wow_classic\"}},"
        "{\"id\":\"WoWF\",\"base\":{\"default_product_type\":\"wowf\"}},"
        "{\"id\":\"WoW\",\"base\":{\"default_product_type\":\"retail\",\"uid\":\"wow\"}}]}";
    static const char hearthstone[] = "{\"installs\":{\"hs_beta\":{},\"hs_event\":{},\"hs_event_1\":{}},\"products\":["
                                      "{\"id\":\"WTCG\",\"base\":{\"default_product_type\":\"retail\"}}]}";
    static const char override[] = "{\"installs\":{\"prometheus\":{}},\"products\":[{\"id\":\"Pro\",\"base\":{}}]}";
    static const char unsafe[] = "{\"installs\":{\"osi\":{}},\"products\":[{\"id\":\"OSI --x\","
                                 "\"base\":{\"default_product_type\":\"retail\"}}]}";
    product_is(osi, "osi", "OSI");
    product_is(osi, "osi_beta", NULL);
    product_is(osi, "fenris", NULL);
    product_is(wow, "wow", "WoW");
    product_is(wow, "wow_enus", "WoW");
    product_is(wow, "wow_classic_enus", NULL);
    product_is(osi, "osi_enus", NULL);
    product_is(wow, "wow_classic", "WoWC");
    product_is(wow, "wow_classic_era", NULL);
    product_is(wow, "wowf", "WoWF");
    product_is(hearthstone, "hs_beta", "WTCG");
    product_is(override, "prometheus", NULL);
    product_is(unsafe, "osi", NULL);
    product_is("{\"installs\":{\"osi\":{}}}", "osi", NULL);
}

#define BATTLENET_TEST_LOGS "prefix-battlenet/drive_c/users/me/AppData/Local/Battle.net/Logs/"
#define CLIENT_STARTED      "I [Main] {Main} Command line arguments: {[0]=--from-launcher}\n"
#define CLIENT_LOADED       "I [GameController] {Main} GameController initialization complete\n"
#define CLIENT_SIGNED_IN    "I [BNLogin] {Main} Logged into Battle.net successfully. |x\n"

/* Wine for test_battlenet_play: this program again, under Wine's name. It writes down what it was asked to run, and
 * is the client (which signs in unless told not to) when that is Battle.net's launcher. */
static int stand_in_wine(int argc, char** argv) {
    const char* prefix = getenv("WINEPREFIX");
    char path[PATH_MAX];
    FILE* file;
    bool client = false;
    if (!prefix)
        return 3;
    snprintf(path, sizeof(path), "%s/commands", prefix);
    file = fopen(path, "a");
    if (!file)
        return 4;
    for (int i = 1; i < argc; i++) {
        const char* name = strrchr(argv[i], '/');
        fprintf(file, "%s|", name ? name + 1 : argv[i]);
        client = client || ms_store_command_runs(argv[i], "Battle.net Launcher.exe");
    }
    fputc('\n', file);
    fclose(file);
    if (!client)
        return 0;
    snprintf(path, sizeof(path), "%s/signed-out", prefix);
    bool signed_out = access(path, F_OK) == 0;
    snprintf(path, sizeof(path), "%s/drive_c/users/me/AppData/Local/Battle.net/Logs/battle.net-20261216T000200.1.log",
             prefix);
    file = fopen(path, "w");
    if (file) {
        fprintf(file, "%s%s%s", CLIENT_STARTED, CLIENT_LOADED, signed_out ? "" : CLIENT_SIGNED_IN);
        fclose(file);
    }
    sleep(20);
    return 0;
}

static bool battlenet_commands_have(const char* home, const char* text) {
    char* path = ms_store_path_join(home, "prefix-battlenet/commands");
    bool found = false;
    for (int i = 0; path && !found && i < 40; i++) {
        char* commands = ms_store_read_text(path, 65536);
        found = commands && strstr(commands, text);
        free(commands);
        if (!found)
            usleep(50000);
    }
    free(path);
    return found;
}

static void stop_stand_in_client(const char* home) {
    char* prefix = battlenet_prefix(home);
    battlenet_client_match target = {prefix, battlenet_read_pid_file(home)};
    (void)ms_store_wine_processes(home, battlenet_match_client, &target, SIGKILL, NULL, NULL);
    for (int i = 0; battlenet_client_pid(home) > 0 && i < 100; i++)
        usleep(20000);
    battlenet_clear_cache(home);
    free(prefix);
}

/* Play on a Battle.net game goes through the signed-in client, which leaves the game its sign-in: started directly,
 * Diablo II: Resurrected could not log in. */
static void test_battlenet_play(const char* root, const char* program) {
    static const char registry[] =
        "WINE REGISTRY Version 2\n\n#arch=win64\n\n"
        "[Software\\\\Wow6432Node\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\D2R] 1\n"
        "\"DisplayName\"=\"Diablo II Resurrected\"\n"
        "\"InstallLocation\"=\"C:\\\\D2R\"\n"
        "\"Publisher\"=\"Blizzard Entertainment\"\n"
        "\"UninstallString\"=\"Uninstaller.exe --lang=enUS --uid=osi\"\n"
        "[Software\\\\Wow6432Node\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\D2RB] 1\n"
        "\"DisplayName\"=\"Diablo II Resurrected Beta\"\n"
        "\"InstallLocation\"=\"C:\\\\D2RB\"\n"
        "\"Publisher\"=\"Blizzard Entertainment\"\n"
        "\"UninstallString\"=\"Uninstaller.exe --lang=enUS --uid=osi_beta\"\n"
        "[Software\\\\Microsoft\\\\VisualStudio\\\\14.0\\\\VC\\\\Runtimes\\\\arm64] 1\n";
    static const char play[] = "{\"battlenet_id\":\"osi\",\"pipeline\":\"wine_bare\"}";
    static const char play_beta[] = "{\"battlenet_id\":\"osi_beta\",\"pipeline\":\"wine_bare\"}";
    char* home = ms_store_path_join(root, "battlenet-play");
    char* wine = home ? ms_store_path_join(home, "runtime/wine/bin/metalsharp-wine") : NULL;
    char* dosdevices = home ? ms_store_path_join(home, "prefix-battlenet/dosdevices") : NULL;
    char* drive = dosdevices ? ms_store_path_join(dosdevices, "c:") : NULL;
    char* log;
    char* raw;
    int status = 0;
    pid_t copy;
    unsigned waited = battlenet_sign_in_seconds;
    assert(wine && drive && ms_store_mkdir_p(dosdevices));
    fixture(home, "runtime/wine/bin/wineserver", "#!/bin/sh\nexit 0\n");
    {
        char* server = ms_store_path_join(home, "runtime/wine/bin/wineserver");
        assert(server && chmod(server, 0755) == 0);
        free(server);
    }
    /* Wine runs from MetalSharp-Wine.app on MetalSharp Wine, and its processes are told by where they run from. */
    {
        char root_dir[PATH_MAX], binary[PATH_MAX];
        assert(ms_wine_process_root(home, root_dir, sizeof(root_dir)) && ms_store_mkdir_p(root_dir));
        snprintf(binary, sizeof(binary), "%s/stand-in", root_dir);
        copy = fork();
        assert(copy >= 0);
        if (!copy) {
            execl("/bin/cp", "cp", program, binary, (char*)NULL);
            _exit(127);
        }
        assert(waitpid(copy, &status, 0) == copy && WIFEXITED(status) && WEXITSTATUS(status) == 0);
        assert(symlink(binary, wine) == 0);
    }
    /* A prefix MetalSharp Wine has already set up. */
    fixture(home, "prefix-battlenet/.metalsharp-prefix-ready", "");
    if (ms_wine_is_fex())
        fixture(home, "prefix-battlenet/.metalsharp-wine-arch", "arm64\n");
    {
        char dll[129];
        memset(dll, 'x', sizeof(dll) - 1);
        dll[sizeof(dll) - 1] = '\0';
        memcpy(dll, "MZ", 2);
        fixture(home, "prefix-battlenet/drive_c/windows/system32/msvcp140.dll", dll);
    }
    fixture(home, "prefix-battlenet/system.reg", registry);
    sized_fixture(home, "prefix-battlenet/drive_c/Program Files (x86)/Battle.net/Battle.net.exe", 100);
    sized_fixture(home, "prefix-battlenet/drive_c/Program Files (x86)/Battle.net/Battle.net Launcher.exe", 100);
    sized_fixture(home, "prefix-battlenet/drive_c/D2R/D2R.exe", 4000);
    sized_fixture(home, "prefix-battlenet/drive_c/D2RB/D2RB.exe", 4000);
    assert(symlink("../drive_c", drive) == 0);
    fixture(home,
            "prefix-battlenet/drive_c/users/me/AppData/Local/Battle.net/Cache/f3/e5/"
            "f3e500000000000000000000000000aa",
            "{\"installs\":{\"osi\":{},\"osi_beta\":{}},\"products\":[{\"id\":\"OSI\",\"base\":"
            "{\"default_product_type\":\"retail\"}}]}");

    /* The client's own log, not that of a Battle.net.exe which only handed it a command. */
    assert(!battlenet_session_log(home, NULL));
    assert(battlenet_read_client_state(home, NULL) == BATTLENET_NO_LOG);
    fixture(home, BATTLENET_TEST_LOGS "battle.net-20261216T000100.1.log",
            CLIENT_STARTED CLIENT_SIGNED_IN CLIENT_LOADED);
    fixture(home, BATTLENET_TEST_LOGS "battle.net-20261216T000130.1.log",
            "I [Main] {Main} Command line arguments: {[0]=--exec=launch OSI}\n");
    fixture(home, BATTLENET_TEST_LOGS "libcef-20261216T000140.1.log", "x\n");
    log = battlenet_session_log(home, NULL);
    assert(log && strstr(log, "/battle.net-20261216T000100.1.log"));
    free(log);
    assert(battlenet_read_client_state(home, NULL) == BATTLENET_READY);
    assert(battlenet_read_client_state(home, "battle.net-20261216T000100.1.log") == BATTLENET_NO_LOG);

    /* The client is closed, its last session was signed in, and this one is not: no game is started. */
    battlenet_sign_in_seconds = 2;
    fixture(home, "prefix-battlenet/signed-out", "");
    raw = ms_battlenet_launch_game_json(home, play, strlen(play), &status);
    assert(raw && status == 409 && strstr(raw, "Sign in to Battle.net"));
    free(raw);
    assert(battlenet_commands_have(home, "Battle.net Launcher.exe|"));
    assert(!battlenet_commands_have(home, "--exec") && !battlenet_commands_have(home, "D2R.exe"));
    stop_stand_in_client(home);

    /* Signed in: the client gets the product code, and the game's executable is never run directly. */
    {
        char* signed_out = ms_store_path_join(home, "prefix-battlenet/signed-out");
        char* last = ms_store_path_join(home, BATTLENET_TEST_LOGS "battle.net-20261216T000200.1.log");
        assert(signed_out && last && unlink(signed_out) == 0 && unlink(last) == 0);
        free(signed_out);
        free(last);
    }
    raw = ms_battlenet_launch_game_json(home, play, strlen(play), &status);
    assert(raw && status == 200);
    free(raw);
    assert(battlenet_commands_have(home, "\nBattle.net.exe|--exec=launch OSI|\n"));
    assert(!battlenet_commands_have(home, "D2R.exe"));

    /* A beta has no product code: it still starts as it did. */
    raw = ms_battlenet_launch_game_json(home, play_beta, strlen(play_beta), &status);
    assert(raw && status == 200);
    free(raw);
    assert(battlenet_commands_have(home, "\nD2RB.exe|-uid|osi_beta|\n"));
    stop_stand_in_client(home);
    battlenet_sign_in_seconds = waited;
    free(home);
    free(wine);
    free(dosdevices);
    free(drive);
}

/* The setup lets the user install Battle.net anywhere: MetalSharp finds it from its Uninstall entry
 * instead of reporting it missing, and does not list it as a game. */
static void test_battlenet_elsewhere(const char* root) {
    static const char registry[] =
        "WINE REGISTRY Version 2\n"
        "[Software\\\\Wow6432Node\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\Battle.net] 1\n"
        "\"DisplayName\"=\"Battle.net\"\n"
        "\"InstallLocation\"=\"C:\\\\Moved\\\\Battle.net\"\n"
        "\"Publisher\"=\"Blizzard Entertainment\"\n";
    char* home = ms_store_path_join(root, "battlenet-elsewhere");
    char* link = home ? ms_store_path_join(home, "prefix-battlenet/dosdevices/c:") : NULL;
    char* dosdevices = home ? ms_store_path_join(home, "prefix-battlenet/dosdevices") : NULL;
    assert(home && link && dosdevices && ms_store_mkdir_p(dosdevices));
    (void)unlink(link);
    assert(symlink("../drive_c", link) == 0);
    fixture(home, "prefix-battlenet/system.reg", registry);
    sized_fixture(home, "prefix-battlenet/drive_c/Moved/Battle.net/Battle.net.exe", 100);
    sized_fixture(home, "prefix-battlenet/drive_c/Moved/Battle.net/Battle.net Launcher.exe", 100);
    char* launcher = battlenet_launcher(home);
    assert(launcher && strstr(launcher, "/drive_c/Moved/Battle.net/Battle.net Launcher.exe"));
    free(launcher);
    char* raw = ms_battlenet_status_json(home);
    assert(raw && strstr(raw, "\"installed\":true"));
    free(raw);
    raw = ms_battlenet_library_json(home);
    assert(raw && !strstr(raw, "\"name\":\"Battle.net\""));
    free(raw);
    free(dosdevices);
    free(link);
    free(home);
}

static void test_epic_launcher(const char* home) {
    static const char fortnite[] =
        "{\"FormatVersion\":0,\"bIsIncompleteInstall\":false,\"LaunchExecutable\":"
        "\"FortniteGame\\\\Binaries\\\\Win64\\\\FortniteLauncher.exe\",\"DisplayName\":\"Fortnite\","
        "\"InstallLocation\":\"C:\\\\Program Files\\\\Epic Games\\\\Fortnite\",\"CatalogNamespace\":\"fn\","
        "\"CatalogItemId\":\"4fe75bbc5a674f4f9b356b5c90567da5\",\"AppName\":\"Fortnite\","
        "\"MainGameAppName\":\"Fortnite\"}";
    static const char partial[] = "{\"bIsIncompleteInstall\":true,\"DisplayName\":\"Half Done\",\"InstallLocation\":"
                                  "\"C:\\\\Program Files\\\\Epic Games\\\\HalfDone\",\"AppName\":\"HalfDone\"}";
    static const char addon[] =
        "{\"bIsIncompleteInstall\":false,\"DisplayName\":\"Fortnite Add-on\",\"InstallLocation\":"
        "\"C:\\\\Program Files\\\\Epic Games\\\\Fortnite\",\"AppName\":\"FortniteAddon\","
        "\"MainGameAppName\":\"Fortnite\"}";
    char uri[512];
    char* raw;
    ms_json* root;
    const ms_json* games;
    const ms_json* game;
    int status = 0;

    /* No prefix: nothing installed, nothing listed, and Stop has nothing to stop. */
    raw = ms_epic_launcher_status_json(home);
    assert(raw && strstr(raw, "\"installed\":false") && strstr(raw, "\"running\":false"));
    free(raw);
    raw = ms_epic_launcher_stop_json(home, &status);
    assert(raw && status == 200 && strstr(raw, "\"running\":false"));
    free(raw);
    raw = ms_epic_launcher_library_json(home);
    root = parse(raw);
    assert(ms_json_array_length(ms_json_object_get(root, "games")) == 0);
    ms_json_free(root);
    free(raw);

    sized_fixture(home,
                  "prefix-epiclauncher/drive_c/Program Files/Epic Games/Launcher/Portal/Binaries/Win64/"
                  "EpicGamesLauncher.exe",
                  100);
    fixture(home, "prefix-epiclauncher/drive_c/ProgramData/Epic/EpicGamesLauncher/Data/Manifests/A1.item", fortnite);
    fixture(home, "prefix-epiclauncher/drive_c/ProgramData/Epic/EpicGamesLauncher/Data/Manifests/B2.item", partial);
    fixture(home, "prefix-epiclauncher/drive_c/ProgramData/Epic/EpicGamesLauncher/Data/Manifests/C3.item", addon);
    fixture(home, "prefix-epiclauncher/drive_c/ProgramData/Epic/EpicGamesLauncher/Data/Manifests/notes.txt", "x");
    sized_fixture(home,
                  "prefix-epiclauncher/drive_c/Program Files/Epic Games/Fortnite/FortniteGame/Binaries/Win64/"
                  "FortniteLauncher.exe",
                  100);
    sized_fixture(home,
                  "prefix-epiclauncher/drive_c/Program Files/Epic Games/Fortnite/FortniteGame/Binaries/Win64/"
                  "FortniteClient-Win64-Shipping.exe",
                  9000);
    sized_fixture(home, "prefix-epiclauncher/drive_c/Program Files/Epic Games/HalfDone/Half.exe", 100);

    raw = ms_epic_launcher_status_json(home);
    assert(raw && strstr(raw, "\"installed\":true"));
    free(raw);
    raw = ms_epic_launcher_library_json(home);
    root = parse(raw);
    games = ms_json_object_get(root, "games");
    /* Fortnite: not the incomplete install, nor the add-on of the same folder. Its executable is the manifest's
     * LaunchExecutable, though another is larger. */
    assert(ms_json_array_length(games) == 1);
    game = game_with(games, "epiclauncher_id", "Fortnite");
    assert(game && string_is(game, "name", "Fortnite") && string_is(game, "source", "epiclauncher") &&
           string_ends_with(game, "executable_path", "/FortniteGame/Binaries/Win64/FortniteLauncher.exe"));
    assert(number(game, "appid") == epic_launcher_appid("Fortnite"));
    ms_json_free(root);
    free(raw);

    /* The launch link: the catalog's namespace and item, then the app, ':' as %3A. */
    assert(ms_epic_launcher_launch_uri("fn:4fe75bbc5a674f4f9b356b5c90567da5", "Fortnite", uri, sizeof(uri)));
    assert(!strcmp(uri, "com.epicgames.launcher://apps/fn%3A4fe75bbc5a674f4f9b356b5c90567da5%3AFortnite"
                        "?action=launch&silent=true"));
    assert(ms_epic_launcher_launch_uri("", "Fortnite", uri, sizeof(uri)));
    assert(!strcmp(uri, "com.epicgames.launcher://apps/Fortnite?action=launch&silent=true"));
    assert(!ms_epic_launcher_launch_uri("fn", "Fortnite", uri, sizeof(uri)));
    assert(!ms_epic_launcher_launch_uri("fn:a:b", "Fortnite", uri, sizeof(uri)));
    assert(!ms_epic_launcher_launch_uri("fn:x", "bad id", uri, sizeof(uri)));

    /* An unknown game is a 404, before anything starts. */
    raw = ms_epic_launcher_launch_game_json(home, "{\"epiclauncher_id\":\"Nope\"}", 26, &status);
    assert(raw && status == 404);
    free(raw);
}

static char* read_fixture(const char* home, const char* relative) {
    char* path = ms_store_path_join(home, relative);
    char* text = path ? ms_store_read_text(path, 1 << 20) : NULL;
    free(path);
    return text;
}

/* The handoff is the installed runtime's when its ntdll knows METALSHARP_LINUXHOST_HANDOFF, wherever the word falls in
 * the file (across two of the pieces it is read in, too), and only with the Linux engine there. */
static void test_epic_launcher_handoff_available(const char* home) {
    static const char app[] = "handoff-home/runtime/MetalSharp-Wine.app/Contents";
    char runtime_home[PATH_MAX], path[PATH_MAX];
    char* bytes = malloc(70000);
    FILE* file;
    assert(bytes);
    snprintf(runtime_home, sizeof(runtime_home), "%s/handoff-home", home);
    snprintf(path, sizeof(path), "%s/lib/wine/aarch64-unix/ntdll.so", app);
    fixture(home, path, "an older ntdll");
    assert(!ms_wine_linuxhost_handoff_available(runtime_home)); /* no engine yet */
    snprintf(path, sizeof(path), "%s/lib/linuxhost/bin/linuxhost", app);
    fixture(home, path, "#!/bin/sh\n");
    snprintf(path, sizeof(path), "%s/%s/lib/linuxhost/bin/linuxhost", home, app);
    assert(chmod(path, 0755) == 0);
    snprintf(path, sizeof(path), "%s/MacOS/wine-linuxhost", app);
    fixture(home, path, "#!/bin/sh\n");
    snprintf(path, sizeof(path), "%s/%s/MacOS/wine-linuxhost", home, app);
    assert(chmod(path, 0755) == 0);
    assert(!ms_wine_linuxhost_handoff_available(runtime_home)); /* an ntdll without it */
    memset(bytes, 'x', 70000);
    memcpy(bytes + 65536 + 28 - 10, "METALSHARP_LINUXHOST_HANDOFF", 28); /* across the first read */
    snprintf(path, sizeof(path), "%s/%s/lib/wine/aarch64-unix/ntdll.so", home, app);
    assert((file = fopen(path, "wb")) && fwrite(bytes, 1, 70000, file) == 70000 && fclose(file) == 0);
    assert(ms_wine_linuxhost_handoff_available(runtime_home));
    free(bytes);
}

/* An EAC game's launch.env, beside the program the launcher starts, asks MetalSharp Wine to hand it to the Linux
 * engine, with its install folder; what MetalSharp wrote there stays. */
static void test_epic_launcher_handoff(const char* home) {
    char executable[PATH_MAX], install[PATH_MAX];
    char* text;
    fixture(home, "handoff/Game/Binaries/Win64/.metalsharp/launch.env", "GRAPHICS_BACKEND=dxmt\n");
    snprintf(executable, sizeof(executable), "%s/handoff/Game/Binaries/Win64/Launcher.exe", home);
    snprintf(install, sizeof(install), "%s/handoff/Game", home);
    assert(epic_launcher_write_handoff(executable, install));
    text = read_fixture(home, "handoff/Game/Binaries/Win64/.metalsharp/launch.env");
    assert(text && !strncmp(text, "GRAPHICS_BACKEND=dxmt\n", 22) &&
           strstr(text, "\nMETALSHARP_LINUXHOST_HANDOFF=1\n") && strstr(text, "\nLINUXHOST_EAC=1\n") &&
           strstr(text, "\nLINUXHOST_TWIN_PREFIX=1\n"));
    {
        const char* dir = strstr(text, "\nMETALSHARP_INSTALL_DIR=");
        assert(dir && !strncmp(dir + 24, install, strlen(install)) && dir[24 + strlen(install)] == '\n');
    }
    free(text);
    /* No folder to name, or one that would break the file: nothing is written. */
    assert(!epic_launcher_write_handoff(executable, NULL));
    assert(!epic_launcher_write_handoff(executable, "/Volumes/a\nLD_PRELOAD=x"));
    assert(!epic_launcher_write_handoff("Launcher.exe", install));
}

/* With an Epic games folder saved, the launcher's settings get Y:\ as its default install folder, right after
 * [Launcher], the rest kept and the file owner-only; one it has already is left alone. */
static void test_epic_launcher_install_folder(const char* home) {
    struct passwd* user = getpwuid(getuid());
    char settings[PATH_MAX], user_home[PATH_MAX];
    char* text;
    char* path;
    int status = 0;
    struct stat info;
    assert(user && user->pw_name);
    snprintf(settings, sizeof(settings),
             "prefix-epiclauncher/drive_c/users/%s/AppData/Local/EpicGamesLauncher/Saved/Config/WindowsEditor/"
             "GameUserSettings.ini",
             user->pw_name);
    fixture(home, settings, ";METADATA=(Diff=true)\r\n[Launcher]\r\nKeep=1\r\n[RememberMe]\r\nEnable=True\r\n");
    /* No folder saved: nothing changes. */
    epic_launcher_default_install_folder(home);
    text = read_fixture(home, settings);
    assert(text && !strstr(text, "DefaultAppInstallLocation"));
    free(text);
    snprintf(user_home, sizeof(user_home), "%s/user-home", home);
    assert(ms_store_mkdir_p(user_home) && setenv("HOME", user_home, 1) == 0);
    {
        static const char body[] = "{\"launcher\":\"epic\",\"volume\":\"internal\"}";
        text = ms_library_locations_set_json(home, body, sizeof(body) - 1, &status);
    }
    assert(text && status == 200);
    free(text);
    epic_launcher_default_install_folder(home);
    text = read_fixture(home, settings);
    assert(text && !strcmp(text, ";METADATA=(Diff=true)\r\n[Launcher]\r\nDefaultAppInstallLocation=Y:\\\r\nKeep=1\r\n"
                                 "[RememberMe]\r\nEnable=True\r\n"));
    free(text);
    path = ms_store_path_join(home, settings);
    assert(path && stat(path, &info) == 0 && (info.st_mode & 077) == 0);
    free(path);
    epic_launcher_default_install_folder(home);
    text = read_fixture(home, settings);
    {
        const char* first = text ? strstr(text, "DefaultAppInstallLocation") : NULL;
        assert(first && !strstr(first + 1, "DefaultAppInstallLocation"));
    }
    free(text);
}

int main(int argc, char** argv) {
    char home[PATH_MAX];
    const char* name = strrchr(argv[0], '/');
    if (!strcmp(name ? name + 1 : argv[0], "metalsharp-wine"))
        return stand_in_wine(argc, argv);
    assert(argc == 2);
    assert(realpath(argv[1], home));
    test_appid_namespaces();
    test_helpers(home);
    test_launch_options(home);
    route_fixtures(home);
    test_store_lanes(home);
    test_rockstar(home);
    test_battlenet(home);
    test_battlenet_elsewhere(home);
    test_battlenet_products();
    test_battlenet_play(home, argv[0]);
    test_epic_launcher(home);
    test_epic_launcher_install_folder(home);
    test_epic_launcher_handoff(home);
    test_epic_launcher_handoff_available(home);
    printf("store launchers test passed (%s)\n", ms_wine_variant());
    return 0;
}
