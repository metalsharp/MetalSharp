#ifndef METALSHARP_BACKEND_CACHE_H
#define METALSHARP_BACKEND_CACHE_H

#include <stdbool.h>
#include <stddef.h>

char* ms_cache_size_json(const char* metalsharp_home);
/* The folder of a lane's caches under shader-cache/ and pipeline-cache/ (out, returned). Mullion's lanes are one
 * folder for both runtimes where both run Mullion: its caches depend on the GPU and Mullion's version, not on the CPU
 * the runtime translates (FEX or Rosetta). The other lanes are each runtime's, the FEX runtime's as fex-<lane>. */
const char* ms_cache_lane_folder(const char* lane, char* out, size_t out_size);
/* Before a game's launch on a Mullion lane: where its shared folder has nothing yet, the caches either runtime made
 * for it in its own folder become the shared ones (the larger), and the other runtime's copy goes. */
void ms_cache_adopt_mullion_cache(const char* metalsharp_home, const char* lane, unsigned appid);
/* The folder a game's caches of a lane go in at a launch (out, made if missing): <kind>/<lane folder>/<appid>, kind
 * being "shader-cache" or "pipeline-cache". A game on another drive than MetalSharp's home keeps them in its own
 * folder there, <game_dir>/.metalsharp/<kind>/<lane folder>/<appid>, and the path under MetalSharp's home is a link
 * to it, which Settings measures and clears the caches by. Caches made elsewhere before (the game was moved, or an
 * older MetalSharp) are moved, unless a program has them open. They stay under MetalSharp's home with no game_dir, for
 * D3DMetal's lane (Metal does not write all of its cache on an external drive), and where the drive cannot take them.
 * false when out does not fit. */
bool ms_cache_game_folder(const char* metalsharp_home, const char* kind, const char* lane, unsigned appid,
                          const char* game_dir, char* out, size_t out_size);
/* Removes a tree of caches, and what its games' links to their own drives lead to; a link to a drive that is not
 * there stays, for when it is back. */
bool ms_cache_remove_tree(const char* path);
char* ms_cache_clear_json(const char* metalsharp_home, const unsigned char* body, size_t body_length);

/* Game Settings > Storage. The caches one game has made, per graphics route ("d3dmetal", "dxmt" for Mullion, "vkd3d"
 * for VKD3D / DXVK, "wine_bare" for OpenGL), of both runtimes and whichever launcher started it. The body names the
 * game: {"appid": a Steam game's, "gamejolt": true for a Game Jolt game, "gameDir": its folder, "executable": the
 * program it starts}.
 * POST /cache/game-size: {"lanes": {<lane>: {"bytes", "files"}}}.
 * POST /cache/game-clear, with "lane": removes that route's; {"ok": false, "in_use": true} while the game has them
 * open. */
char* ms_cache_game_size_json(const char* metalsharp_home, const unsigned char* body, size_t body_length);
char* ms_cache_game_clear_json(const char* metalsharp_home, const unsigned char* body, size_t body_length);
/* The app id a Game Jolt game launches and keeps its caches under, from its executable's path: the FEX runtime's has
 * the top bit, which marks an id that is not Steam's. */
unsigned ms_cache_gamejolt_id(const char* executable, bool fex);

#endif
