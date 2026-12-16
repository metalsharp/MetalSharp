# AGENTS.md
**Updated:** 2026-12-15

Guide for AI agents working on MetalSharp.

## Project

MetalSharp is a native macOS app that runs Windows games and programs through Wine and Metal translation.

- **App:** Rust/GPUI, in `app-gpui/`.
- **Backend:** a C HTTP server, in `app/src-c/`. It owns setup, routing and every launch.
- **Runtime:** MetalSharp Wine 16.0 (`MS_WINE_RELEASE_VERSION` in `app/src-c/runtime/wine_runtime.c`), built in [metalsharp/MetalSharp-Wine](https://github.com/metalsharp/MetalSharp-Wine).

Two builds ship from one source tree:

| | x86_64 build | Arm64 FEX build |
|---|---|---|
| Backend | `make -C app/src-c` | `make -C app/src-c VARIANT=fex` |
| `MS_BACKEND_VARIANT` | `regular` | `fex` |
| Wine app carried | `MetalSharp-Wine-x86_64.app` (runs under Rosetta) | `MetalSharp-Wine.app` (native arm64, runs x86 code with FEX) |

Either build can run either runtime. The active runtime is kept in `~/.metalsharp/config/active-runtime` and changed with `POST /runtime/switch`.

- Runtime checks: `ms_wine_is_fex()` in the backend, `crate::variant::is_fex()` in the app (`app-gpui/src/variant.rs`).
- Build checks: `ms_wine_app_variant()` in the backend, `crate::variant::app_is_fex()` in the app.
- Every FEX behavior sits behind one of these. The x86_64 runtime must never take a FEX branch.

## Repository Structure

```text
app/
├── src-c/                      C HTTP backend (~/.metalsharp/run/backend.sock)
│   ├── include/                Backend headers
│   ├── runtime/                Routes, launch, stores, setup, migration
│   ├── tests/                  C unit tests and the HTTP smoke test
│   └── Makefile                Backend build and test entry point
├── native/                     Native helpers packaged into the app
├── tools/                      Bundled CLI tools (zstd, unar, wrestool, ...)
├── bundles/                    Steam web helper wrapper (`steamwebhelper.exe` and its source)
├── updater/                    Updater scripts (update.sh)
└── tests/                      Node source-contract tests for the backend

app-gpui/                       GPUI desktop app: UI, translations, backend supervision, packaging

src/wine/shims/                 CPU topology shim source; packaged, and compiled by the backend at launch
scripts/tools/native/           Source and build script of the process manager helper in app/native
tools/                          DMG, release, rules, CI, and Sparkle tooling; Wine patches (tools/bundles)
configs/                        Rule sets
docs/                           Architecture, development, updates, and user docs
LICENSES/                       License texts packaged into the app
CMakeLists.txt                  The app version only; nothing is built with CMake
```

The C backend is the only backend. Packaging builds it from `app/src-c` and installs it as `Contents/Resources/runtime/metalsharp-backend`. The app supervises it on `~/.metalsharp/run/backend.sock`.

## Runtime and Routing

- Steam games use `steam_<appid>` bottles in the shared Steam prefix. Wine Steam stays running as the background client.
- The backend writes each game's route to `<game>/.metalsharp/launch.env`. MetalSharp Wine applies it however the game starts.
- Lanes on both runtimes: Mullion (`dxmt`), VKD3D / DXVK (`vkd3d`), OpenGL (`wine_bare`), MetalVR (`metalvr`), D3DMetal (`d3dmetal`). On FEX, D3DMetal is there only where MetalSharp Wine carries Apple's arm64 one, on macOS 27 and later, and only as the user's choice: D3DMetal defaults are `vkd3d` there. A saved `m13` or `gptk` lane means `d3dmetal`.
- These five are the only lanes. The native Mono/FNA route is gone: XNA/FNA games run as Windows programs on Mullion. A saved `fna_arm64`, `fna_x86`, `fna_mono_xna` or `mono_fna_xna` lane means `dxmt`; a saved `m32` means `wine_bare`.
- The app shows each game's lane in the menu next to its Play button.
- The host runtime (`~/.metalsharp/runtime/host`) comes from MetalSharp Wine's app (`share/metalsharp/runtime/host`). It is not built here.
- Rule sets: `configs/mtsp-rules.toml` (x86_64) and `configs/mtsp-rules-fex.toml` (FEX). `tools/rules/generate-fex-rules.py` generates the FEX file. Do not edit it by hand.
- Details: [Architecture](docs/architecture.md).

Runtime paths:

| Path | Contents |
|---|---|
| `~/.metalsharp/` | Home (`$METALSHARP_HOME` overrides it) |
| `runtime/wine/` | The active Wine runtime |
| `runtime/MetalSharp-Wine.app`, `runtime/MetalSharp-Wine-x86_64.app` | The installed Wine apps. Never edit or re-sign them. |
| `prefix-steam/` | Steam prefix; the Rockstar Games Launcher also runs here |
| `prefix-ubisoft/`, `prefix-battlenet/`, `prefix-epiclauncher/` | Ubisoft Connect, Battle.net, Epic Games Launcher |
| `bottles/<bottle_id>/` | Bottles |
| `logs/` | Day logs; `logs/launches/` has one log per launch |
| `run/` | IPC sockets (`0700`, owner-only) |
| `shader-cache/<lane>/<appid>/`, `pipeline-cache/<lane>/<appid>/` | Caches. Mullion uses `mullion`; other FEX lanes use `fex-<lane>`. A link to `<game>/.metalsharp/…` for a game on another drive. |

## Backend API

The backend serves HTTP only on the owner-only Unix socket `$METALSHARP_HOME/run/backend.sock`. There is no TCP port. Query it with `curl --unix-socket`.

The router is `app/src-c/runtime/backend.c`. Domain code lives beside it:

| File | Area |
|---|---|
| `steam_actions.c` | Steam launches and routes |
| `wine_runtime.c`, `setup.c`, `migration.c` | Runtime install, setup, updates |
| `bottles.c`, `bottle_actions.c` | Bottles |
| `sharp.c`, `gog.c`, `gamejolt.c` | Windows programs, GOG, Game Jolt |
| `ubisoft.c`, `rockstar.c`, `battlenet.c`, `epic_launcher.c` | Store launchers |
| `store_launcher.c` | What the launcher integrations share |
| `game_tuning.c`, `launch_log.c` | Per-game settings, launch logs |

Representative endpoints:

- `GET /status`
- `GET /runtime/state`, `POST /runtime/switch`
- `GET /steam/library`, `POST /steam/launch-game`, `POST /steam/stop`
- `GET /ubisoft/library`, `POST /ubisoft/launch`, `POST /ubisoft/stop`
- `GET /rockstar/status`, `GET /rockstar/library`, `POST /rockstar/launch`, `POST /rockstar/launch-game` (the same under `/battlenet/` and `/epiclauncher/`)
- `GET /sharp-library`, `POST /sharp-library/save-executable`, `POST /gamejolt/save-executable`
- `GET /bottles`, `POST /bottles/edit`
- `GET`/`POST /game-tuning`
- `GET /setup/dependencies`, `POST /setup/install-all`
- `GET /logs`
- `POST /kill`

`app-gpui/backend-route-inventory.json` lists every route. Regenerate it with `python3 app-gpui/inventory-backend-routes.py` after changing routes.

## Build and Test

### C backend

```bash
make -C app/src-c test
make -C app/src-c VARIANT=fex BUILD_DIR="$PWD/app/src-c/build-fex" test
```

The FEX build needs its own `BUILD_DIR`: make does not rebuild objects when only `VARIANT` changes.

### GPUI app

```bash
cd app-gpui
cargo fmt --check && cargo test
python3 i18n-catalog.py --check
ACTOOL=/path/to/Xcode.app/Contents/Developer/usr/bin/actool ./package-app.sh
```

`package-app.sh` builds the C backend and the release app into `app-gpui/target/MetalSharp.app` (bundle id `com.metalsharp.app`).

- `METALSHARP_WINE_X86_64_APP=/path/to/MetalSharp-Wine-x86_64.app` makes the x86_64 build carry its Wine app, as releases do. Without it the app carries no runtime, and setup downloads the Wine app.
- `METALSHARP_VARIANT=fex METALSHARP_WINE_APP=/path/to/MetalSharp-Wine.app` packages the Arm64 FEX build.
- Release builds need a `CARGO_TARGET_DIR` on the internal disk.
- See [Development](docs/development.md).

### DMG

After `package-app.sh`:

```bash
# x86_64 build -> dist/gpui/MetalSharp-<version>-arm64.dmg
tools/dmg/package-gpui-dmg.sh app-gpui/target/MetalSharp.app dist/gpui
tools/dmg/verify-x86_64-dmg.sh dist/gpui/MetalSharp-*-arm64.dmg

# Arm64 FEX build -> dist/gpui-fex/MetalSharp-<version>-arm64-FEX.dmg
METALSHARP_VARIANT=fex tools/dmg/package-gpui-dmg.sh app-gpui/target/MetalSharp.app dist/gpui-fex
tools/dmg/verify-fex-dmg.sh dist/gpui-fex/MetalSharp-*-arm64-FEX.dmg
```

`tools/dmg/build-dmg.sh` runs all three steps (package, DMG, verify) for the build named by `METALSHARP_VARIANT`.

DMGs carry the Wine app and no runtime archives.

## CI

| Workflow | Runs |
|---|---|
| `pr-ci.yml` | Shell checks, both rule sets, doc freshness, DMG and Sparkle tooling tests, C backend tests for both builds, source contracts, clang-format |
| `ci.yml` | The same on `main`, with the x86_64 backend tests only |
| `gpui-preview.yml` | Rust format, route inventory check, translation catalog check, `cargo test`, backend smoke test, preview packaging |
| `tag-release.yml` | Tags a version bump merged to `main` and starts Release CI |
| `release.yml` | The x86_64 DMG (`build`) and the FEX DMG (`build-fex`): each downloads its Wine app from the pinned MetalSharp-Wine release, packages, signs, notarizes, verifies and publishes |

## Versioning

Use `tools/release/set-version.sh X.Y.Z`. It keeps these in sync:

- `CMakeLists.txt` (packaging reads the app version from here)
- `app/src-c/Makefile`
- `app-gpui/Cargo.toml` and `Cargo.lock`
- `app/src-c/include/metalsharp_backend/backend.h`, `app/src-c/runtime/migration.c`
- `README.md` release links

A release also needs a `CHANGELOG.md` section for the version.

## Required Practices

- The packaged C backend is authoritative.
- The backend has no TCP listener; validation isolates it with a temporary `METALSHARP_HOME`.
- Package and atomically install backend/frontend changes before final validation.
- Do not preview the GPUI app against a temporary `METALSHARP_HOME` except with `--connected-validation`.
- Never log or persist launcher secrets.
- User-visible text in the app goes through `t!("English text")` (`app-gpui/src/i18n.rs`). After adding or changing a text, run `python3 app-gpui/i18n-catalog.py`. See [Translations](docs/development.md#translations).
- Never use AppleScript to quit a possibly closed MetalSharp app; addressing it launches it first.
- Leave `/Applications/MetalSharp.app` closed after final validation unless the user requests otherwise.
- Validate C formatting, C tests, Rust formatting/tests, packaging, hashes, and deep code signing for release-facing changes.
