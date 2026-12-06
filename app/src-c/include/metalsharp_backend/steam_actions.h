#ifndef METALSHARP_BACKEND_STEAM_ACTIONS_H
#define METALSHARP_BACKEND_STEAM_ACTIONS_H
#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
bool ms_steam_process_running(const char*);
pid_t ms_steam_odyssey_activity_pid(const char*);
bool ms_steam_stop_odyssey_processes(const char*);
pid_t ms_steam_eve_process_pid(const char*);
bool ms_steam_stop_eve_processes(const char*);
pid_t ms_steam_marvel_rivals_process_pid(const char*);
bool ms_steam_stop_marvel_rivals_processes(const char*);
pid_t ms_steam_baldurs_gate_3_process_pid(const char*);
bool ms_steam_stop_baldurs_gate_3_processes(const char*);
bool ms_steam_migrate_baldurs_gate_3_route_default(const char*);
void ms_steam_cancel_background_tasks(void);
/* Apply registered graphics and global launch preferences to a child process. */
void ms_steam_apply_graphics_route(const char* home, const char* pipeline);
void ms_steam_apply_launch_preferences(const char* home);
/* True when the user.reg `section` (as written there, e.g. `Software\\Wine\\Mac Driver`)
 * exists in `text` and holds every line of `values`. */
bool ms_steam_user_reg_section_has(const char* text, const char* section, const char* const* values, size_t count);
/* Apply configured controller shims without overwriting unowned game DLLs. */
void ms_steam_deploy_controller_input_shims(const char* home, const char* game_dir);
/* The same with a mode ("off", "x" or "d") in place of the configured one; NULL uses the configured one. */
void ms_steam_deploy_controller_input_shims_as(const char* home, const char* game_dir, const char* mode_override);
/* Return the app-managed Wine shim that opens requested Wine virtual desktops. */
char* ms_steam_wine_launch_wrapper_path(const char* home);
/* Resolve the actual Witcher 3 game executable, not a storefront launcher. */
char* ms_witcher3_game_executable(const char* game_dir);
char* ms_steam_launch_json(const char*, int*);
char* ms_steam_stop_json(const char*, int*);
/* Before a launch in Steam's prefix: stops Wine Steam when it runs with the other Retina than the game's (provider,
 * id), so the launch starts with the game's. An error message instead while another game runs there; else NULL. */
const char* ms_steam_retina_session_for(const char* home, const char* provider, const char* id, bool* wanted);
/* Starts the Wine Steam client unless it is running: NULL once it is up, else an error result (with *status). */
char* ms_steam_ensure_running_json(const char* home, int* status);
/* Migration-time guarantee: verify/restore steamwebhelper wrapper, bridge shim and Goldberg payloads. */
bool ms_steam_wrappers_ensure(const char* home);
bool ms_steam_usability_ensure(const char* home);
char* ms_steam_ensure_launch_ready_json(const char*, int*);
char* ms_steam_mac_launch_json(const char*, int*);
char* ms_steam_mac_install_json(int*);
char* ms_steam_mac_stop_json(int*);
char* ms_steam_install_json(const char*, int*);
char* ms_steam_install_game_json(const char*, const char*, size_t, int*);
char* ms_steam_uninstall_game_json(const char*, const char*, size_t, int*);
char* ms_steam_launch_game_json(const char*, const char*, size_t, int*);
char* ms_steam_save_executable_json(const char*, const char*, size_t, int*);
char* ms_steam_launch_auto_json(const char*, const char*, size_t, int*);
char* ms_steam_launch_external_json(const char*, const char*, size_t, int*);
char* ms_steam_launch_d3dmetal_json(const char*, unsigned, const char*, const char*, int*);
/* App-aware executable selection for D3DMetal bottles (for example Unreal
 * launchers versus their actual Win64 shipping executable). */
char* ms_steam_d3dmetal_game_executable(const char*, unsigned);
char* ms_steam_d3dmetal_game_local_executable(const char*, unsigned);
char* ms_steam_resolve_game_executable(const char*, unsigned, const char*);
char* ms_game_find_executable_in_directory(const char*);
/* Remove only byte-matched MetalSharp route DLLs before staging a new route. */
void ms_steam_cleanup_route_dlls(const char*, const char*, const char*, const char*);
/* Stage the selected route beside an arbitrary installed Windows game's executable. */
bool ms_steam_stage_route_for_executable(const char*, const char*, const char*, const char*);
/* The fex build: writes the game folder's .metalsharp/launch.env (and the executable's folder's) for
 * this route, so the game takes it however it starts (a launcher such as Ubisoft Connect starting it
 * included). True with nothing to do on the regular build. */
bool ms_steam_write_game_launch_env(const char* home, unsigned id, const char* pipeline, const char* game_dir,
                                    const char* executable);
char* ms_steam_prepare_bottle_route_json(const char*, const char*);
void ms_steam_stage_route_on_discovery(const char*, unsigned);
/* For a Rockstar title on D3DMetal or VKD3D found installed: stage its launcher route and RDR2's
 * DX12 settings once, in the background, before its first launch. */
void ms_steam_prepare_rockstar_on_discovery(const char*, unsigned);
/* The environment of a Rockstar Games Launcher MetalSharp starts itself (its standalone library):
 * the route, and on the x86_64 runtime WFDXCompat's launcher companion as for the Steam copies'
 * Launcher.exe (D3DMetal), WineForge's launcher policy on another route, and WFDXCompat's Agility
 * frontend for a client that needs it (GTA5_Enhanced.exe). The launcher hands this environment to
 * the games it starts. On MetalSharp Wine only the route: its launcher policy runs the launcher on
 * Mullion. client_executable may be NULL (the launcher alone). */
void ms_steam_apply_rockstar_launcher_env(const char* home, const char* pipeline, const char* client_executable);
/* Per-title settings a Rockstar client needs on its route (RDR2's system.xml on D3DMetal). */
void ms_steam_prepare_rockstar_client(const char* home, const char* pipeline, const char* client_executable);
bool ms_steam_ensure_game_audio_fix(const char*, unsigned);
/* The CPU topology shim (runtime/shims/libmetalsharp_cpu_topology.dylib, METALSHARP_CPU_COUNT), built from
 * the bundled source when missing; NULL when it cannot be. */
char* ms_steam_cpu_topology_shim(const char* home);
/* Create the default manifest for a Steam app when a route is saved before launch. */
bool ms_steam_ensure_bottle_manifest(const char*, unsigned, const char*);
/* Canonical MTSP recipe/prepare/doctor inspection.  mode: 0 prepare, 1 recipe, 2 doctor. */
char* ms_steam_mtsp_inspect_json(const char*, const unsigned char*, size_t, int*, int);
char* ms_steam_launch_offline_json(const char*, const char*, size_t, int*);
char* ms_steam_mac_launch_game_json(const char*, const char*, size_t, int*);
char* ms_steam_view_game_json(const char*, const char*, size_t, int*);
char* ms_steam_stop_targets_json(const char*, int*);
char* ms_steam_misc_json(const char*, const unsigned char*, size_t, int*);
#endif
