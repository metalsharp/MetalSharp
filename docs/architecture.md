# MetalSharp Architecture
**Updated:** 2026-12-06

How MetalSharp launches games, what it installs, and where state lives.

- Build, test and package: [development.md](development.md)
- Updates: [updates.md](updates.md)
- MetalSharp Wine is built in its own repository, [metalsharp/MetalSharp-Wine](https://github.com/metalsharp/MetalSharp-Wine).

## Parts

| Part | Where | Role |
|---|---|---|
| App | `app-gpui/` (Rust, GPUI) | UI. Starts and supervises the backend. |
| Backend | `app/src-c/` (C) | HTTP on the Unix socket `~/.metalsharp/run/backend.sock`. Owns setup, routing and every launch. |
| MetalSharp Wine | `~/.metalsharp/runtime/` | Wine with the graphics lanes. Runs the games. |

## Builds and Runtimes

Both builds come from one source tree and carry MetalSharp Wine 12.0 (`MS_WINE_RELEASE_VERSION` in `wine_runtime.c`, `METALSHARP_WINE_TAG` in `release.yml`).

| | x86_64 build | Arm64 FEX build |
|---|---|---|
| DMG | `MetalSharp-<version>-arm64.dmg` | `MetalSharp-<version>-arm64-FEX.dmg` |
| Backend | `make -C app/src-c` | `make -C app/src-c VARIANT=fex` |
| Name in code | `regular` | `fex` |
| Wine app carried in `Resources/` | `MetalSharp-Wine-x86_64.app` | `MetalSharp-Wine.app` |
| x86 code runs on | Rosetta 2 | FEX |
| Rule set | `configs/mtsp-rules.toml` | `configs/mtsp-rules-fex.toml` |

A build and a runtime are separate things:

- The **build** is fixed at compile time (`MS_BACKEND_VARIANT`). It decides which Wine app the DMG carries and which build updates install.
- The **active runtime** starts as the build's own. `POST /runtime/switch` changes it. The choice is kept in `~/.metalsharp/config/active-runtime`, and the backend restarts on the new runtime.
- `GET /status` reports the active runtime as `variant` and the build as `app_variant`.
- In the backend, `ms_wine_is_fex()` is the active runtime and `ms_wine_app_variant()` is the build. In the app, `variant::is_fex()` and `variant::app_is_fex()`.
- A runtime the app does not carry is downloaded from the MetalSharp-Wine release into `~/.metalsharp/downloads/` (`POST /runtime/download`).
- The inactive runtime's files are kept in `runtime/.inactive-<variant>/`. Prefixes are shared by both runtimes.

## Launch Flow

```text
Play clicked
  -> the app calls the backend, e.g. POST /steam/launch-game {"appid":<appid>,"launchMethod":"<pipeline>"}
  -> the backend resolves the route: the requested pipeline, or the rule set's choice for the game
  -> the backend applies the game's settings to its prefix and writes <game>/.metalsharp/launch.env
  -> Wine starts the game; Wine Steam stays running for Steamworks
  -> the backend writes the launch log
```

- MetalSharp Wine reads `launch.env` however the game starts: from Steam (`steam://run`, so cloud saves sync), from a launcher, or directly.
- `launch-exe` and `launch-args` beside it pick the executable and its arguments. `launch.local.env` holds the game's own environment variables.
- MetalSharp Wine serves each lane's Direct3D DLLs from inside the Wine app. No DLLs are copied into game folders.
- Launch endpoints: `POST /steam/launch-game`, `POST /game/launch-auto` (the rule set's route), `GET /game/running`, and each store's `launch-game`.

## Graphics Lanes

| Lane | ID | Runtime | Chain |
|---|---|---|---|
| Mullion (DXMT) | `dxmt`, `dxmt_32` | both | Direct3D 10 / 11 / 12 -> Mullion -> Metal |
| VKD3D / DXVK | `vkd3d` | both | Direct3D 12 -> VKD3D-Proton, Direct3D 11 and older -> DXVK, both -> MoltenVK -> Metal |
| OpenGL | `wine_bare` | both | Wine's own Direct3D and OpenGL -> WineMetalGL -> Metal |
| MetalVR | `metalvr` | both | Mullion, with the MetalVR server started before the game |
| D3DMetal | `d3dmetal` | x86_64 | Direct3D 11 / 12 -> Apple D3DMetal -> Metal |

- The lane lists the app shows are `X86_64_PIPELINE_OPTIONS` and `FEX_PIPELINE_OPTIONS` in `app-gpui/src/variant.rs`.
- These five are the only graphics lanes. The Homebrew Game Porting Toolkit lane (`m13`, `gptk`) is gone: a game saved on it runs on `d3dmetal`.
- Mono/FNA (`fna_arm64`, `fna_x86`) is not a graphics lane and the app does not offer it. See [Mono](#mono).
- Older IDs map onto these lanes (`variant.rs` `x86_64_pipeline`, `fex_pipeline`; `mtsp.c` `ms_mtsp_fex_lane`):

| Saved ID | x86_64 runtime | FEX runtime |
|---|---|---|
| `m13`, `gptk`, `d3dmetal` | `d3dmetal` | `vkd3d` |
| `d3d9`, `m9`, `dxvk`, `dxvk_32` | `vkd3d` | `vkd3d` |
| `dxmt_32`, `m10`, `m11` | `dxmt` | `dxmt` |
| `m32`, `wine` | `wine_bare` | `wine_bare` |

- Wine Steam itself runs on Mullion. Ubisoft Connect, Battle.net, the Rockstar Games Launcher and the Epic Games Launcher run on D3DMetal on the x86_64 runtime and on Mullion on the FEX runtime.
- D3DMetal's payload is in `~/.metalsharp/runtime/d3dmetal-gptk*/` (`d3dmetal.c`). `POST /d3dmetal/bottles/{status,save,repair-gptk-payload,seed-prefix,play}` are used by the Windows Programs tools.
- Executables in `later_gl_entry_point_apps` (`steam_actions.c`) get WineMetalGL's `LaterEntryPoints` registry value.

### Rule sets

| Runtime | File | Source |
|---|---|---|
| x86_64 | `configs/mtsp-rules.toml` | Edited by hand. Also compiled into `app/src-c/runtime/mtsp_catalog.c`. |
| FEX | `configs/mtsp-rules-fex.toml` | Generated by `tools/rules/generate-fex-rules.py`. Do not edit by hand. |

- Each file has a `[rule_set]` table (build, version, schema) and one `[overrides.<appid>]` table per game.
- The generator moves each x86_64 rule to its FEX lane, then applies the lanes verified on the FEX runtime (`FEX_VERIFIED`).
- The backend opens the active runtime's file from `~/.metalsharp/configs/`, then a checkout's `configs/`, then the app's `Resources/configs/` (`ms_mtsp_open_rules_file`).
- CI runs `tools/ci/validate-rules-toml.py` and `generate-fex-rules.py --check`.

## Wine Runtime

`~/.metalsharp/runtime/wine/` is what the backend runs on both runtimes.

| Runtime | Installed app | `runtime/wine/` |
|---|---|---|
| x86_64 | `runtime/MetalSharp-Wine-x86_64.app` | A copy of the app's `Contents` (`bin`, `lib`, `share`, `etc`), made by `stage_x86_64_runtime_from_app` in `setup.c` |
| FEX | `runtime/MetalSharp-Wine.app` | A facade: `bin/` scripts run the app's Wine, `lib` and `share` link into the app, `etc/` holds MetalSharp's config |

- The Wine apps are copied in unchanged and never re-signed. Re-signing `MetalSharp-Wine.app` would drop its cross-architecture entitlement.
- An install lock (`runtime/.metalsharp-wine.lock`) keeps two installs of a Wine app apart.
- Config: `runtime/wine/etc/mullion.conf` (`MULLION_CONFIG_FILE`), `vkd3d.conf`, `dxvk.conf`.
- `WINEMSYNC` follows the `msync` setting.
- Setup does not need Xcode's Command Line Tools. The x86_64 runtime needs Rosetta 2, which setup installs.

### Retina

- The global setting is `retinaMode` in the config. It is off by default.
- Each game has its own setting (Default, On, Off) in Game Settings > Presentation, on every store page. It is stored with the game's tuning (`GET`/`POST /game-tuning`, `~/.metalsharp/config/game-tuning/<launcher>/<id>.json`).
- At launch, `apply_prefix_retina` (`game_tuning.c`) writes `RetinaMode` and the DPI (192 or 96) to the prefix and notes the value in `<prefix>/.metalsharp-retina`.
- Wine keeps one Retina mode while it runs in a prefix. A running launcher decides for the games it starts.
- A Steam game that needs the other mode has Wine Steam stopped and started again by the launch (`ms_steam_retina_session_for` in `steam_actions.c`). If another game is running in the Steam prefix, the launch returns an error instead.

### Caches

| Lane | Folder under `shader-cache/` and `pipeline-cache/` |
|---|---|
| Mullion | `mullion/<appid>/`, `mullion_32/<appid>/` (shared by both runtimes) |
| Other lanes, x86_64 runtime | `<lane>/<appid>/` |
| Other lanes, FEX runtime | `fex-<lane>/<appid>/` |

- The folder name comes from `ms_cache_lane_folder` (`cache.c`). The launch sets `MULLION_SHADER_CACHE_PATH`, `VKD3D_SHADER_CACHE_PATH`, `DXVK_STATE_CACHE_PATH` and `MTL_SHADER_CACHE_DIR`.
- Metal's own pipeline cache for Mullion games is in the user's cache folder (`mullion/<exe>/com.apple.metal`) and is shared by every Mullion game.
- Endpoints: `GET /cache/size`, `POST /cache/clear`.

## Logs

| Path | Contents |
|---|---|
| `~/.metalsharp/logs/<date>.log` | The day's backend log, with a summary of each launch |
| `~/.metalsharp/logs/launches/<date>_<time>-<appid>-<route>-<game name>.log` | One log per launch (`launch_log.c`): the Mac, versions, prefix settings, command line, environment, Wine's errors, and how the game ended |
| `~/.metalsharp/logs/launches/last/<appid>` | The route and end of the game's last launch |

- Steam games, Windows programs, store launchers and the games they start all get a launch log.
- Endpoints: `GET /logs`, `GET /logs/stream`, `GET /logs/crash-reports`.
- Launcher secrets are never logged.

## Filesystem Layout

```text
~/.metalsharp/
├── run/                          backend.sock, steam-bridge.sock (0700, owner-only)
├── config/                       active-runtime, game-tuning/, game-executables/, library-locations.json
├── configs/                      rule sets staged from the app
├── runtime/
│   ├── MetalSharp-Wine.app       FEX runtime (read-only)
│   ├── MetalSharp-Wine-x86_64.app  x86_64 runtime
│   ├── wine/                     the active runtime: bin/, lib/, share/, etc/
│   ├── .inactive-<variant>/      the other runtime's files
│   ├── mono-arm64/, mono-x86/    native Mono
│   └── host/                     host runtime ABI dylib
├── downloads/                    a downloaded Wine app
├── prefix-steam/                 Wine Steam and its games; also the Rockstar Games Launcher
├── prefix-ubisoft/               Ubisoft Connect
├── prefix-battlenet/             Battle.net
├── prefix-epiclauncher/          Epic Games Launcher
├── bottles/
│   ├── steam_<appid>/            a Steam game's bottle record
│   ├── gog-prefix/prefix         shared GOG prefix
│   └── <id>/prefix               a Windows program's bottle
├── sharp-library/                library.json for Windows programs
├── shader-cache/, pipeline-cache/
├── cache/
└── logs/
```

## Steam

Wine Steam owns the account, downloads and sessions. MetalSharp owns the route, the prefix settings and the logs.

- `POST /steam/launch` starts Wine Steam. `POST /steam/launch-game` starts a game.
- A game normally starts through the Steam client with its route in `launch.env`. A few games start directly, with Steam running for the Steam API (`fex_direct_launch_game`).
- On the x86_64 runtime, Steam's `steamwebhelper.exe` is replaced by MetalSharp's wrapper; the original is kept as `steamwebhelper_real.exe` (marker `.ms_wrapper_deployed`).
- macOS Steam is separate: `POST /steam/mac-launch`, `/steam/mac-launch-game`, `/steam/mac-stop`.
- SteamCMD installs: `/steamcmd/*`.

## Stores and Launchers

| Store | Prefix | Source | Routes |
|---|---|---|---|
| Ubisoft Connect | `prefix-ubisoft` | `ubisoft.c` | `/ubisoft/{status,library,launch,stop,launch-game,save-pipeline,save-executable}` |
| Rockstar Games Launcher | `prefix-steam` | `rockstar.c` | `/rockstar/...` (same set) |
| Battle.net | `prefix-battlenet` | `battlenet.c` | `/battlenet/...` (same set) |
| Epic Games | `prefix-epiclauncher` | `epic_launcher.c` | `/epiclauncher/...` (same set) |
| GOG | `bottles/gog-prefix` | `gog.c` | `/sharp-library/gog/*` |
| Game Jolt | `prefix-steam` | `gamejolt.c` | `/gamejolt`, `/gamejolt/{sync,storage,engine,name,launch,stop,stop-all,running,cover,save-executable,uninstall}` |
| Windows programs | own bottle or `prefix-steam` | `sharp.c` | `/sharp-library`, `/sharp-library/{install,launch,stop,stop-all,running,set-engine,set-preferences,set-launch-args,save-executable,rename,uninstall}` |

- `store_launcher.c` holds what the launcher integrations share.
- MetalSharp installs each launcher from its vendor's installer.
- Every game gets its own route and a saved executable choice (`save-pipeline`, `save-executable`).
- `library_locations.c` maps each store's games folder to a drive letter in its prefix: `Y:` for Ubisoft, Battle.net and Epic, `R:` for Rockstar. Endpoints: `GET /library-locations`, `POST /library-locations/set`.
- Epic games start through `com.epicgames.launcher://apps/...?action=launch`, so the launcher hands them its sign-in.
- Game Jolt games are downloaded in the embedded browser. Their art is saved as `.metalsharp/gamejolt-{card,hero}.*` in the game folder.
- `POST /launchers/uninstall` removes a launcher and what MetalSharp keeps for it.

### Easy Anti-Cheat (FEX runtime)

- A game's **EAC** switch runs it on MetalSharp Wine's Linux engine (`wine-linuxhost`).
- For an Epic game the launcher stays on Wine, signed in. The game's `launch.env` sets `METALSHARP_LINUXHOST_HANDOFF=1`, and MetalSharp Wine hands the game to the engine.
- The backend checks that the installed runtime can do the handoff (`ms_wine_linuxhost_handoff_available`) and returns 409 when it cannot.

## Updates and Migration

Sparkle installs a newer version of the running build. Switching builds uses the release DMG and `app/updater/update.sh`. See [updates.md](updates.md).

After an update, `migration.c` picks a path from the running build, the build recorded in `setup.json` (`runtime_variant`) and its version (`ms_migration_path_for`):

| Path | When |
|---|---|
| `app_update` | Same runtime and it is ready: only the Wine app is swapped |
| `full` | x86_64 runtime, when the runtime has to be set up again |
| `fex_update` | FEX runtime, when the runtime has to be set up again |
| `regular_to_fex` | An x86_64 install moves to the FEX build: prefixes are converted, then a one-time welcome is shown |
| `fex_to_regular` | A FEX install moves to the x86_64 build: prefixes are restored |

- Converting a prefix keeps a backup in `.metalsharp-x86_64-backup` inside it.
- The updater tells the builds apart by the DMG name (`FEX` in it) and the app's `MetalSharpVariant` key. `update.sh --recover` reinstalls the installed build.
- Endpoints: `/update/check`, `/update/start`, `/update/progress`, `/update/migrate/{check,start,progress}`.

## Mono

| Mono | Path | Used for |
|---|---|---|
| Wine Mono 11.3.0 | `runtime/wine/share/mono/wine-mono-11.3.0/`, inside the Wine runtime | .NET programs inside Wine |
| Native Mono x86_64 | `runtime/mono-x86/bin/mono` | FNA games, under Rosetta |
| Native Mono arm64 | `runtime/mono-arm64/bin/mono` | Stardew Valley |

The Mono/FNA route (`steam_actions.c`, `spawn_fna_game`):

- A rule in `configs/mtsp-rules.toml` sends a Steam game to `fna_arm64` or `fna_x86`. The backend treats both as `fna_arm64`.
- The game runs on native Mono, without Wine, with a Mono config from `configs/` (`celeste-x86-mono.config`, `terraria-mono.config`, `stardew-mono.config`, else `generic-fna-mono.config`).
- In the FEX rule set, an `fna_arm64` rule becomes Mullion (the game runs as a Windows program) and an `fna_x86` rule stays. An x86_64 Mono game on the FEX runtime needs Rosetta 2.

Shim sources are in `src/fna/shims/`. Packaging copies them into the app as `runtime/shim-sources/fna/shims`:

- `csteamworks_shim.c`: Steamworks.NET's `CSteamworks` calls. `METALSHARP_FNA_STEAM_PASSTHROUGH=1` forwards them to the native Steam client. Build with `build_csteamworks.sh`.
- `fmod_stub.c`, `fmodstudio_stub.c`: silent FMOD stubs. Build with `build_fmod_stubs.sh`.
- `kernel32_shim.c`, `user32_shim.c`, `system_native_stub.c`: dllmap shims.
- `carbon_interpose.c`, `carbon_hiview_shim.m`: Carbon shims. The backend compiles `carbon_interpose.c` at launch when `clang` is available.

## Host Runtime ABI

`include/metalsharp/HostRuntimeABI.h` is the boundary between the shims and macOS services.

- Every struct has a `struct_size` field. Callers reject a different major version and accept larger structs.
- Structs: `MetalSharpHostAbiVersion`, `MetalSharpHostRuntimePaths`, `MetalSharpSteamBridgeConfig`, `MetalSharpManagedRuntimeConfig`, `MetalSharpHostCapabilities`.
- Functions: `metalsharp_host_get_abi_version()`, `metalsharp_host_query_capabilities()`, `metalsharp_host_self_test()`.
- The Steam bridge listens on the owner-only socket `$METALSHARP_HOME/run/steam-bridge.sock`.
- The host runtime's `manifest.json` names the Mono variables: `METALSHARP_MONO_LIB`, `METALSHARP_MONO_ROOT`, `METALSHARP_MONO_ASSEMBLY_DIR` and `METALSHARP_MONO_CONFIG_DIR`.
- Built as `libmetalsharp_host_runtime.dylib` (`CMakeLists.txt`), staged into `app/native/host` by `tools/package/create-host-runtime.sh`, installed to `runtime/host/`.
- Test: `tests/test_host_runtime_abi.cpp`.

## Packaging

- DMGs carry the Wine app for their build in `Contents/Resources/` and no runtime archives. `tools/dmg/verify-x86_64-dmg.sh` and `tools/dmg/verify-fex-dmg.sh` check this.
- An x86_64 app packaged without a Wine app carries no runtime. Setup downloads the Wine app.
- `release.yml` downloads the Wine apps from the pinned MetalSharp-Wine release and checks the zip's SHA-256.
- The `bundles` release holds the runtime archives listed in `tools/bundles/asset-manifest.tsv` and the D3D12 developer SDK built from them (`release.yml`, job `developer-sdk`). Check the SDK with `tools/bundles/verify-developer-sdk.sh`.
