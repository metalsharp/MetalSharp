/* The Epic Linux engine lane (linux_engine) on a fake MetalSharp home, with scripts standing in for legendary, the
 * engine and the game: when the lane is offered and valid, the bottle it initializes, the legendary command line and
 * environment it launches, the launch's pid / process-group bookkeeping, Stop and Stop All. No Wine is started. The
 * runtime is forced (METALSHARP_ACTIVE_RUNTIME), so both builds' suites run it. */
// clang-format off
#include "../runtime/epic.c"
// clang-format on
#include <assert.h>
#include <stdio.h>

static char home[PATH_MAX];

static char* at(const char* relative) {
    static char paths[16][PATH_MAX];
    static unsigned next;
    char* out = paths[next++ % 16];
    snprintf(out, PATH_MAX, "%s/%s", home, relative);
    return out;
}

static void write_file(const char* relative, const char* text, mode_t mode) {
    char* path = at(relative);
    char parent[PATH_MAX];
    FILE* file;
    snprintf(parent, sizeof(parent), "%s", path);
    *strrchr(parent, '/') = '\0';
    assert(epic_mkdir_p(parent));
    file = fopen(path, "wb");
    assert(file && fputs(text, file) >= 0 && fclose(file) == 0);
    assert(chmod(path, mode) == 0);
}

static bool exists(const char* relative) {
    return access(at(relative), F_OK) == 0;
}

static char* read_file(const char* relative) {
    return epic_read_text(at(relative), 1024 * 1024);
}

static bool wait_for(const char* relative, bool present) {
    for (int step = 0; step < 200; step++) {
        if (exists(relative) == present)
            return true;
        epic_sleep_ms(25);
    }
    return false;
}

static void use_runtime(const char* variant) {
    assert(setenv("METALSHARP_ACTIVE_RUNTIME", variant, 1) == 0);
    ms_wine_reload_active_runtime();
}

static char* call(char* (*handler)(const char*, const unsigned char*, size_t), const char* body) {
    char* response = handler(home, (const unsigned char*)body, strlen(body));
    assert(response);
    return response;
}

static bool status_offers_engine(void) {
    char* status = ms_epic_status_json(home);
    bool offered = status && strstr(status, "\"linuxEngine\":true");
    assert(status && (offered || strstr(status, "\"linuxEngine\":false")));
    free(status);
    return offered;
}

#define ENGINE    "linux-engine/runtime/bin/metalsharp-linux-engine"
#define BOTTLE    "bottles/epic_Sugar"
#define PROCESSES "epic/processes"

/* legendary: records its arguments and the variables the engine reads, then starts its --wine on the game the way
 * legendary does (it does not wait for it) and exits. The engine records its own and stands in for the game. */
static const char fake_legendary[] = "#!/bin/sh\n"
                                     "out=\"$TEST_OUT\"\n"
                                     "printf '%s\\n' \"$@\" > \"$out/legendary-args.tmp\"\n"
                                     "printf 'APP=%s\\nPREFIX=%s\\nLANE=%s\\n' \"$METALSHARP_APP_NAME\" \"$WINEPREFIX\" "
                                     "\"$LINUXHOST_GRAPHICS_BACKEND\" "
                                     "> \"$out/legendary-env\"\n"
                                     "mv \"$out/legendary-args.tmp\" \"$out/legendary-args\"\n"
                                     "while [ $# -gt 0 ]; do [ \"$1\" = --wine ] && wine=$2; shift; done\n"
                                     "echo 'legendary: launching'\n"
                                     "\"$wine\" \"$TEST_OUT/game/Sugar.exe\" -epicovt=/tmp/ovt &\n"
                                     "exit 0\n";
static const char fake_engine[] = "#!/bin/sh\n"
                                  "printf '%s\\n' \"$@\" > \"$TEST_OUT/engine-args\"\n"
                                  "exec sleep 30\n";

static void test_offered_and_valid(void) {
    use_runtime("regular");
    assert(!valid_pipeline("linux_engine"));
    write_file(ENGINE, fake_engine, 0755);
    assert(!status_offers_engine());
    use_runtime("fex");
    assert(valid_pipeline("linux_engine") && valid_pipeline("dxmt") && !valid_pipeline("linux"));
    assert(status_offers_engine());
    assert(chmod(at(ENGINE), 0644) == 0);
    assert(!status_offers_engine());
    /* a saved lane stays valid while the engine is away; initialize and launch say what is missing */
    assert(valid_pipeline("linux_engine"));
    char* response = call(ms_epic_initialize_json, "{\"appName\":\"Sugar\",\"pipeline\":\"linux_engine\","
                                                   "\"mouseMode\":\"no-recenter\"}");
    assert(strstr(response, "\"ok\":false") && strstr(response, "Linux engine is not installed"));
    free(response);
    assert(chmod(at(ENGINE), 0755) == 0);
}

static void test_initialize(void) {
    char* response = call(ms_epic_initialize_json, "{\"appName\":\"Sugar\",\"pipeline\":\"linux_engine\","
                                                   "\"mouseMode\":\"no-recenter\"}");
    struct stat metadata;
    assert(strstr(response, "\"ok\":true") && strstr(response, "\"pipeline\":\"linux_engine\""));
    assert(strstr(response, "/" BOTTLE "/linux-engine/prefix\""));
    free(response);
    assert(stat(at(BOTTLE "/linux-engine/prefix"), &metadata) == 0 && S_ISDIR(metadata.st_mode));
    assert((metadata.st_mode & 0777) == 0700);
    /* MetalSharp Wine's prefix is not made, and the bottle counts as initialized without it */
    assert(!exists(BOTTLE "/prefix/system.reg"));
    assert(epic_bottle_initialized(home, "Sugar"));
    char* lane = epic_bottle_field(home, "Sugar", "preferred_pipeline");
    assert(lane && !strcmp(lane, "linux_engine"));
    free(lane);
    /* Play: the engine must be there, then legendary (whose hash the stand-in fails), before anything starts */
    assert(chmod(at(ENGINE), 0644) == 0);
    response = call(ms_epic_launch_json, "{\"appName\":\"Sugar\"}");
    assert(strstr(response, "Linux engine is not installed"));
    free(response);
    assert(chmod(at(ENGINE), 0755) == 0);
    response = call(ms_epic_launch_json, "{\"appName\":\"Sugar\"}");
    assert(strstr(response, "could not initialize the isolated Epic game bottle"));
    free(response);
    assert(!exists("out/legendary-args") && !exists(PROCESSES "/Sugar.launch.pid"));
}

static void assert_launch_command(const char* expected_lane) {
    char* args = read_file("out/legendary-args");
    char* env = read_file("out/legendary-env");
    char expected[PATH_MAX * 3];
    snprintf(expected, sizeof(expected), "launch\nSugar\n--skip-version-check\n--wine\n%s\n--wine-prefix\n%s\n",
             at(ENGINE), at(BOTTLE "/linux-engine/prefix"));
    assert(args && !strcmp(args, expected));
    snprintf(expected, sizeof(expected), "APP=Sugar Rush Deluxe\nPREFIX=%s\nLANE=%s\n", at(BOTTLE "/linux-engine/prefix"),
             expected_lane);
    assert(env && !strcmp(env, expected));
    free(args);
    free(env);
    assert(wait_for("out/engine-args", true));
    args = read_file("out/engine-args");
    snprintf(expected, sizeof(expected), "%s\n-epicovt=/tmp/ovt\n", at("out/game/Sugar.exe"));
    assert(args && !strcmp(args, expected));
    free(args);
    /* none of MetalSharp Wine's launch steps ran */
    assert(!exists("cache/metalsharp-epic-game-launcher"));
    assert(!exists(BOTTLE "/prefix"));
    assert(!exists("epic/logs/legendary-launch.log"));
}

static bool running_lists_sugar(void) {
    char* running = ms_epic_running_json(home);
    bool listed = running && strstr(running, "\"Sugar\"");
    free(running);
    return listed;
}

static pid_t launched_group(void) {
    pid_t group = read_process_pid_suffix(home, "Sugar", "launch.pgid");
    assert(group > 1);
    return group;
}

static void launch(const char* lane) {
    unlink(at("out/legendary-args"));
    unlink(at("out/engine-args"));
    char* response = epic_launch_linux_engine(home, "Sugar", at("out/legendary"), lane);
    assert(response && strstr(response, "\"ok\":true"));
    assert(strstr(response, "/" BOTTLE "/linux-engine/prefix\""));
    assert(strstr(response, "/" PROCESSES "/Sugar.launch.log\""));
    free(response);
    assert(wait_for("out/legendary-args", true));
    assert(exists(PROCESSES "/Sugar.launch.pgid") && exists(PROCESSES "/Sugar." EPIC_LINUX_ENGINE_MARKER));
}

static void test_launch_and_stop(void) {
    char* response;
    char* log;
    pid_t group;
    write_file("out/game/Sugar.exe", "MZ", 0644);
    write_file("epic/legendary/installed.json",
               "{\"Sugar\":{\"app_name\":\"Sugar\",\"title\":\"Sugar Rush Deluxe\",\"install_path\":\"/nonexistent\","
               "\"executable\":\"Sugar.exe\"}}",
               0600);
    launch(NULL);
    assert_launch_command("");
    group = launched_group();
    assert(epic_game_running(home, "Sugar") && running_lists_sugar());
    log = read_file(PROCESSES "/Sugar.launch.log");
    assert(log && strstr(log, "legendary: launching"));
    free(log);
    response = epic_launch_linux_engine(home, "Sugar", at("out/legendary"), "vkd3d");
    assert(response && strstr(response, "already running"));
    free(response);
    /* legendary has gone; the game runs on in the launch's process group */
    assert(wait_for(PROCESSES "/Sugar.launch.pid", false));
    assert(epic_game_running(home, "Sugar"));
    response = call(ms_epic_stop_json, "{\"appName\":\"Sugar\"}");
    assert(!strcmp(response, "{\"ok\":true}"));
    free(response);
    assert(kill(-group, 0) != 0 && errno == ESRCH);
    assert(!epic_game_running(home, "Sugar") && !running_lists_sugar());
    assert(!exists(PROCESSES "/Sugar.launch.pgid") && !exists(PROCESSES "/Sugar." EPIC_LINUX_ENGINE_MARKER));
}

static void test_stop_all(void) {
    char* response;
    pid_t group;
    /* a lane reaches the engine (LinuxHost: the game's lane, which the engine takes as its own) */
    launch("vkd3d");
    assert_launch_command("vkd3d");
    group = launched_group();
    assert(wait_for(PROCESSES "/Sugar.launch.pid", false));
    response = ms_epic_stop_all_json(home);
    assert(response && strstr(response, "\"stopped\":1"));
    free(response);
    assert(kill(-group, 0) != 0 && errno == ESRCH);
    assert(!epic_game_running(home, "Sugar"));
}

static void test_other_lanes_unchanged(void) {
    /* An MetalSharp Wine lane still needs that runtime (absent here) and never takes the engine. */
    char* response = call(ms_epic_initialize_json, "{\"appName\":\"Plain\",\"pipeline\":\"dxmt\","
                                                   "\"mouseMode\":\"no-recenter\"}");
    assert(strstr(response, "\"ok\":false"));
    free(response);
    assert(!exists("bottles/epic_Plain/linux-engine"));
    write_file("bottles/epic_Plain/bottle.json", "{\"preferred_pipeline\":\"dxmt\",\"mouse_mode\":\"no-recenter\"}",
               0600);
    assert(!epic_bottle_initialized(home, "Plain"));
    response = call(ms_epic_launch_json, "{\"appName\":\"Plain\"}");
    assert(strstr(response, "could not initialize the isolated Epic game bottle"));
    free(response);
    assert(!exists("out/legendary-args"));
}

/* MetalSharp Wine's own engine (lib/linuxhost) wins over the runtime installed on its own, once both of its parts are
 * there: the front end and the wine-linuxhost launcher */
#define HYBRID_FRONT "runtime/MetalSharp-Wine.app/Contents/lib/linuxhost/bin/linuxhost"
#define HYBRID_WINE  "runtime/MetalSharp-Wine.app/Contents/MacOS/wine-linuxhost"
static void test_hybrid_engine(void) {
    char path[PATH_MAX];
    assert(ms_linux_engine_path(home, path, sizeof(path)) && !strcmp(path, at(ENGINE)));
    write_file(HYBRID_FRONT, fake_engine, 0755);
    assert(ms_linux_engine_path(home, path, sizeof(path)) && !strcmp(path, at(ENGINE)));
    char error[256] = "";
    use_runtime("fex");
    /* LinuxHost needs the engine in MetalSharp Wine */
    assert(!ms_wine_linuxhost_available(home) && !ms_wine_set_linuxhost(home, true, error, sizeof(error)));
    assert(strstr(error, "no Linux engine") && !ms_wine_linuxhost_on(home));
    write_file(HYBRID_WINE, fake_engine, 0755);
    assert(ms_linux_engine_path(home, path, sizeof(path)) && !strcmp(path, at(HYBRID_WINE)));
    assert(status_offers_engine());
    assert(ms_wine_linuxhost_available(home) && ms_wine_set_linuxhost(home, true, error, sizeof(error)));
    assert(ms_wine_linuxhost_on(home) && exists("config/linuxhost"));
    char* reply = ms_wine_linuxhost_json(home, "{\"on\":false}", strlen("{\"on\":false}"));
    assert(reply && strstr(reply, "\"ok\":true") && strstr(reply, "\"linuxhost\":false"));
    free(reply);
    assert(!ms_wine_linuxhost_on(home) && !exists("config/linuxhost"));
    /* x86_64 has no LinuxHost */
    use_runtime("regular");
    assert(!ms_wine_set_linuxhost(home, true, error, sizeof(error)) && strstr(error, "switch to FEX"));
    use_runtime("fex");
    assert(unlink(at(HYBRID_WINE)) == 0 && unlink(at(HYBRID_FRONT)) == 0);
    assert(ms_linux_engine_path(home, path, sizeof(path)) && !strcmp(path, at(ENGINE)));
}

int main(int argc, char** argv) {
    char out[PATH_MAX + 8];
    assert(argc == 2 && realpath(argv[1], home));
    assert(setenv("METALSHARP_HOME", home, 1) == 0);
    snprintf(out, sizeof(out), "%s/out", home);
    assert(epic_mkdir_p(out));
    assert(setenv("TEST_OUT", out, 1) == 0);
    write_file("out/legendary", fake_legendary, 0755);
    assert(setenv("METALSHARP_EPIC_LEGENDARY_BIN", at("out/legendary"), 1) == 0);
    test_offered_and_valid();
    test_initialize();
    /* legendary_available() checks the real legendary's hash: the launches below give epic_launch_linux_engine the
     * stand-in, as ms_epic_launch_json gives it legendary once that check passes. */
    test_launch_and_stop();
    test_stop_all();
    unlink(at("out/legendary-args"));
    test_other_lanes_unchanged();
    test_hybrid_engine();
    printf("epic linux engine test passed (%s build)\n", MS_BACKEND_VARIANT);
    return 0;
}
