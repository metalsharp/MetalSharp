#ifndef METALSHARP_BACKEND_CONFIG_H
#define METALSHARP_BACKEND_CONFIG_H

#include <stdbool.h>
#include <stddef.h>

char* ms_config_get_json(const char* metalsharp_home);
char* ms_config_set_json(const char* metalsharp_home, const unsigned char* body, size_t body_length, int* status);
/* A game's virtual desktop: "default", or a size of the user's own as <width>x<height>. */
#define MS_RESOLUTION_MIN_WIDTH  320
#define MS_RESOLUTION_MIN_HEIGHT 200
#define MS_RESOLUTION_MAX        16384
bool ms_config_valid_resolution(const char* value);
bool ms_config_msync_enabled(const char* metalsharp_home);
bool ms_config_retina_enabled(const char* metalsharp_home);
/* x87 acceleration (the Rosetta x87 sidecar) for every launch, whatever its graphics pipeline. */
bool ms_config_x87_enabled(const char* metalsharp_home);
/* Sets MTL_HUD_ENABLED and MTL_HUD_ELEMENTS from the Metal HUD switch and its metrics. */
void ms_config_apply_metal_hud_env(const char* metalsharp_home);
bool ms_config_ray_tracing_enabled(const char* metalsharp_home);
bool ms_config_graphics_runtime_logs_enabled(const char* metalsharp_home);
bool ms_config_exclude_native_mac_steam_games(const char* metalsharp_home);

#endif
