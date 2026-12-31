#include "metalsharp_backend/backend.h"
#include "metalsharp_backend/local_socket.h"
#include "metalsharp_backend/logs.h"
#include "metalsharp_backend/mono_leftovers.h"
#include "metalsharp_backend/process.h"
#include "metalsharp_backend/rosetta.h"
#include "metalsharp_backend/setup.h"
#include "metalsharp_backend/steam_actions.h"
#include "metalsharp_backend/steamcmd.h"
#include "metalsharp_backend/wine_runtime.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

extern char** environ;

static volatile sig_atomic_t stop_requested = 0;
static int stop_pipe[2];
static pid_t server_pid;

static bool inherited_runtime_variable(const char* name, size_t name_length) {
    static const char* const prefixes[] = {"WINE",   "PROTON_", "STEAM_COMPAT_", "DXVK_",
                                           "VKD3D_", "DXMT_",   "DYLD_",         "VK_"};
    static const char* const exact_names[] = {
        "STEAM_RUNTIME",    "SteamAppId",          "SteamGameId",         "SteamOverlayGameId", "SteamPath",
        "GRAPHICS_BACKEND", "MS_GRAPHICS_BACKEND", "METALSHARP_PIPELINE", "LD_LIBRARY_PATH",    "LD_PRELOAD"};
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t prefix_length = strlen(prefixes[i]);
        if (name_length >= prefix_length && strncasecmp(name, prefixes[i], prefix_length) == 0)
            return true;
    }
    for (size_t i = 0; i < sizeof(exact_names) / sizeof(exact_names[0]); i++)
        if (strlen(exact_names[i]) == name_length && strncasecmp(name, exact_names[i], name_length) == 0)
            return true;
    return false;
}

static void sanitize_inherited_runtime_environment(void) {
    /* MetalSharp always selects its own Wine, graphics runtime, and prefix.
     * Another Wine/Proton app may leave these variables in launchd or in the
     * environment inherited by Electron; prevent those settings from
     * changing Steam setup and game launches. */
    for (;;) {
        bool removed = false;
        for (char** entry = environ; entry && *entry; entry++) {
            char* separator = strchr(*entry, '=');
            size_t name_length;
            char name[256];
            if (!separator)
                continue;
            name_length = (size_t)(separator - *entry);
            if (name_length >= sizeof(name) || !inherited_runtime_variable(*entry, name_length))
                continue;
            memcpy(name, *entry, name_length);
            name[name_length] = '\0';
            (void)unsetenv(name);
            removed = true;
            break; /* unsetenv may move the environ array */
        }
        if (!removed)
            break;
    }
}

static void request_stop(int signal_number) {
    (void)signal_number;
    int saved_errno = errno;
    stop_requested = 1;
    ms_process_request_background_shutdown();
    /* A worker may get the signal instead of the server thread. Never wake
     * the parent from a forked child that hasn't reached exec yet. */
    if (getpid() == server_pid) {
        while (write(stop_pipe[1], "q", 1) < 0 && errno == EINTR) {
        }
    }
    errno = saved_errno;
}

static void sleep_half_second(void) {
    struct timespec delay = {0, 500000000L};
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR) {
    }
}

int main(void) {
    char socket_path[128];
    ms_backend_context context;
    unsigned attempt;
    char client_token[65];
    int token_mode = ms_http_take_client_token(client_token);
    if (token_mode < 0) {
        fprintf(stderr, "invalid backend client authentication configuration\n");
        return EXIT_FAILURE;
    }

    sanitize_inherited_runtime_environment();
    /* the Wine runtime the user chose (FEX | x86_64), else the build's own */
    ms_wine_use_active_runtime_setting();
    /* A launcher spawning from a worker thread (GCD, GPUI) can hand us a
     * blocked signal mask; SIGTERM must reach request_stop, and children
     * (Wine, Steam) must not inherit blocked signals either. */
    {
        sigset_t unblocked;
        sigemptyset(&unblocked);
        (void)sigprocmask(SIG_SETMASK, &unblocked, NULL);
    }
    server_pid = getpid();
    if (pipe(stop_pipe) < 0 || fcntl(stop_pipe[0], F_SETFD, FD_CLOEXEC) < 0 ||
        fcntl(stop_pipe[1], F_SETFD, FD_CLOEXEC) < 0 || fcntl(stop_pipe[1], F_SETFL, O_NONBLOCK) < 0) {
        perror("backend shutdown pipe");
        return EXIT_FAILURE;
    }
    (void)signal(SIGINT, request_stop);
    (void)signal(SIGTERM, request_stop);
    (void)signal(SIGPIPE, SIG_IGN);
    ms_backend_context_init(&context, MS_BACKEND_VERSION);
    if (context.metalsharp_home == NULL) {
        fprintf(stderr, "failed to resolve MetalSharp home\n");
        return EXIT_FAILURE;
    }
    /* The API is served only on <METALSHARP_HOME>/run/backend.sock: an
     * owner-only Unix socket, never a TCP port. */
    if (!ms_local_socket_prepare_dir(context.metalsharp_home) ||
        !ms_local_socket_path(context.metalsharp_home, MS_LOCAL_SOCKET_BACKEND, socket_path, sizeof(socket_path))) {
        fprintf(stderr, "cannot prepare backend socket under %s/%s: %s\n", context.metalsharp_home, MS_LOCAL_SOCKET_DIR,
                strerror(errno));
        free((void*)context.metalsharp_home);
        return EXIT_FAILURE;
    }
    if (ms_wine_is_fex()) {
        /* MetalSharp Wine's app is never patched; a MetalSharp update brings a newer one. */
        ms_wine_fex_refresh_async(context.metalsharp_home);
    } else {
        if (!ms_setup_wine_wrapper_ensure(context.metalsharp_home))
            fprintf(stderr, "warning: could not update MetalSharp Wine wrapper for graphics routes\n");
        ms_setup_refresh_legacy_ntdll_hooks(context.metalsharp_home);
        ms_setup_x86_64_refresh_async(context.metalsharp_home);
        if (!ms_setup_wine_sdl_ensure(context.metalsharp_home))
            fprintf(stderr, "warning: could not link SDL2 into the MetalSharp Wine runtime for controllers\n");
    }
    ms_setup_remove_console_emulators_async(context.metalsharp_home);
    /* what the Mono/FNA route of earlier versions left in the home */
    ms_mono_leftovers_remove_home_async(context.metalsharp_home);
    fprintf(stderr, "metalsharp-backend listening on %s\n", socket_path);
    fprintf(stderr, "MetalSharp v%s backend started on %s\n", context.version, socket_path);
    {
        char message[256];
        snprintf(message, sizeof(message), "MetalSharp v%s backend started on %s", context.version, socket_path);
        ms_log_event(context.metalsharp_home, message);
    }
    /* the x86_64 runtime runs under Rosetta, whether it is the active one or set aside on the FEX build */
    if (!ms_wine_is_fex() || ms_wine_runtime_installed(context.metalsharp_home, "regular"))
        ms_rosetta_after_macos_upgrade_async(context.metalsharp_home);

    for (attempt = 1; attempt <= 30 && !stop_requested; ++attempt) {
        if (ms_http_serve_unix(socket_path, stop_pipe[0], ms_backend_handle, &context,
                               token_mode == 1 ? client_token : NULL) == 0)
            break;
        if (attempt == 30) {
            fprintf(stderr, "failed to bind %s after 30 attempts: %s\n", socket_path, strerror(errno));
            free((void*)context.metalsharp_home);
            return EXIT_FAILURE;
        }
        fprintf(stderr, "bind %s attempt %u/30 failed: %s — retrying in 500ms\n", socket_path, attempt,
                strerror(errno));
        sleep_half_second();
    }
    /* steamcmd runs in its own process group; don't leave downloads orphaned. */
    free(ms_steamcmd_stop_all_json());
    ms_steam_cancel_background_tasks();
    free((void*)context.metalsharp_home);
    return EXIT_SUCCESS;
}
