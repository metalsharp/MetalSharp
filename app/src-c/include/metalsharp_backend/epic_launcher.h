#ifndef METALSHARP_BACKEND_EPIC_LAUNCHER_H
#define METALSHARP_BACKEND_EPIC_LAUNCHER_H

/* The Epic Games Launcher (the Windows app) in prefix-epiclauncher, and the games it installs (epic_launcher.c).
 * Routes: GET /epiclauncher/status, GET /epiclauncher/library, POST /epiclauncher/launch, /epiclauncher/stop,
 * /epiclauncher/launch-game {"epiclauncher_id"}, /epiclauncher/save-pipeline, /epiclauncher/save-executable. */

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

char* ms_epic_launcher_status_json(const char* home);
char* ms_epic_launcher_library_json(const char* home);
char* ms_epic_launcher_launch_json(const char* home, int* status);
char* ms_epic_launcher_stop_json(const char* home, int* status);
char* ms_epic_launcher_launch_game_json(const char* home, const char* body, size_t body_length, int* status);
char* ms_epic_launcher_save_pipeline_json(const char* home, const char* body, size_t body_length, int* status);
char* ms_epic_launcher_save_executable_json(const char* home, const char* body, size_t body_length, int* status);
void ms_epic_launcher_register_running_games(const char* home);
/* The library's appid of a launcher game's AppName (bottles/epiclauncher_<appid>, GET /game/running). */
unsigned ms_epic_launcher_appid(const char* id);
/* The launcher's link that starts app: catalog is "<namespace>:<item>" (its manifest's), or empty. */
bool ms_epic_launcher_launch_uri(const char* catalog, const char* app, char* out, size_t out_size);

#endif
