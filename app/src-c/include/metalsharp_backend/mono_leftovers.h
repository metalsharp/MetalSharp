#ifndef METALSHARP_BACKEND_MONO_LEFTOVERS_H
#define METALSHARP_BACKEND_MONO_LEFTOVERS_H

/*
 * What the native Mono/FNA route of MetalSharp 1.9 and earlier left behind. The route is gone: its games run through
 * Wine, which uses none of this.
 */

/* Removes the route's runtimes and configs from the home (runtime/mono-x86, mono-arm64, fnalibs, fna-kickstart,
 * steam-bridge, an empty runtime/fna, configs/<game>-mono.config). Returns how many it removed. Nothing else in the
 * home is touched; a link is removed, never what it points at. */
int ms_mono_leftovers_remove_home(const char* home);

/* The same on a thread of its own, as the Mono runtimes are over a gigabyte. */
void ms_mono_leftovers_remove_home_async(const char* home);

/* Undoes what a launch on the route did to a Windows game's folder: puts back the Terraria.exe it patched (kept beside
 * it as Terraria.exe.metalsharp-original) and removes the macOS libraries it copied in. A folder that is not a Windows
 * game's (no .exe in it, or a Mac .app) is left alone. Returns how many files it restored or removed. */
int ms_mono_leftovers_clean_game(const char* game_dir);

#endif
