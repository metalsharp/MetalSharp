#ifndef METALSHARP_BACKEND_METALVR_H
#define METALSHARP_BACKEND_METALVR_H

/* The MetalVR route's preparation before a game starts (metalvr.c): the VR server must be running; asks for Screen
 * Recording once and points the Steam prefix's OpenXR runtime and SteamVR at MetalVR. NULL when the game may start;
 * otherwise a message for the user, to be freed. */
char* ms_metalvr_prepare(const char* metalsharp_home);

/* GET /metalvr/status, POST /metalvr/start, POST /metalvr/stop: {"ok", "running", "error"?} */
#include <stdbool.h>
/* The MetalVR release this MetalSharp installs, as "0.4.0" */
const char* ms_metalvr_release(void);
/* Whether the installed MetalVR is older than the release this MetalSharp installs. Such a one is updated by itself:
 * in the background once after MetalSharp starts (at the first GET /metalvr/status), and before POST /metalvr/start
 * starts the server. ~/.metalsharp/metalvr/keep-installed keeps an installed one as it is. */
bool ms_metalvr_outdated(const char* metalsharp_home);
/* The update itself, from the archive at url with that SHA-256 (the release's; a test's own). wait: until it ends,
 * true when MetalVR is then current; otherwise it runs detached and this returns at once. */
bool ms_metalvr_update_from(const char* metalsharp_home, bool wait, const char* url, const char* sha256);
char* ms_metalvr_status_json(const char* metalsharp_home);
char* ms_metalvr_start_json(const char* metalsharp_home, int* status);
char* ms_metalvr_stop_json(const char* metalsharp_home, int* status);

/* GET /metalvr/headset: the chosen headset, the trusted ALVR client, whether MetalVR is installed and running, and the
 * headsets it supports. POST /metalvr/headset saves the choice; POST /metalvr/setup runs a setup step. */
#include <stddef.h>
char* ms_metalvr_headset_json(const char* metalsharp_home);
char* ms_metalvr_set_headset_json(const char* metalsharp_home, const char* body, size_t length, int* status);
char* ms_metalvr_setup_json(const char* metalsharp_home, const char* body, size_t length, int* status);

#endif
