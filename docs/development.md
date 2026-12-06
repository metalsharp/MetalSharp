# Development
**Updated:** 2026-12-06

Build, run, test, package and release MetalSharp from source. Requires an Apple Silicon Mac. Native code targets macOS 14.0 (`CMAKE_OSX_DEPLOYMENT_TARGET` in `CMakeLists.txt`, `MACOSX_DEPLOYMENT_TARGET` in `app/src-c/Makefile`).

## The two builds

One source tree produces two builds. Both carry MetalSharp Wine 12.0 (`MS_WINE_RELEASE_VERSION` in `app/src-c/runtime/wine_runtime.c`) as a signed app that is copied into `MetalSharp.app` unchanged.

| | x86_64 build | Arm64 FEX build |
|---|---|---|
| `VARIANT` / `METALSHARP_VARIANT` | `regular` (default) | `fex` |
| Wine app carried in `Contents/Resources` | `MetalSharp-Wine-x86_64.app` (x86_64 Wine under Rosetta) | `MetalSharp-Wine.app` (arm64 Wine with FEX) |
| Packaging variable naming that app | `METALSHARP_WINE_X86_64_APP` | `METALSHARP_WINE_APP` |
| Rule set | `configs/mtsp-rules.toml` | `configs/mtsp-rules-fex.toml` (generated) |
| DMG | `MetalSharp-<version>-arm64.dmg` | `MetalSharp-<version>-arm64-FEX.dmg` |

MetalSharp Wine is built in a separate repository, [metalsharp/MetalSharp-Wine](https://github.com/metalsharp/MetalSharp-Wine). Building MetalSharp does not compile Wine.

## Prerequisites

```bash
xcode-select --install
/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
brew install cmake zstd
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh
```

- Packaging the `.app` needs full Xcode: `actool` compiles the app icon, and `swift`/`swiftc` build the dock artwork and the game app launcher.
- The checks in [Other checks](#other-checks) also use `clang-format`, `shellcheck`, `node`, and the Python `toml` module.

## Clone

```bash
git clone https://github.com/metalsharp/MetalSharp.git
cd MetalSharp
```

## Build the host runtime

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=ON
cmake --build build --parallel "$(sysctl -n hw.ncpu)"
tools/package/create-host-runtime.sh
```

- Output: `build/libmetalsharp_host_runtime.dylib`.
- `create-host-runtime.sh` copies the library, `HostRuntimeABI.h` and a `manifest.json` into `app/native/host`. It reads the build directory from `METALSHARP_BUILD_DIR` (default `build`).
- Packaging runs `create-host-runtime.sh` itself, so the library must exist in `build/` (or `METALSHARP_BUILD_DIR`) before you package.

## Build the C backend

```bash
# x86_64 build -> app/src-c/build/metalsharp-backend
make -C app/src-c

# Arm64 FEX build, in its own build directory
make -C app/src-c VARIANT=fex BUILD_DIR="$PWD/app/src-c/build-fex"
```

- `VARIANT` is compiled in as `MS_BACKEND_VARIANT`; `VERSION` as `MS_BACKEND_VERSION`.
- Give the FEX backend its own `BUILD_DIR`. Packaging uses `app/src-c/build/fex` (`METALSHARP_FEX_BACKEND_BUILD_DIR`).

## Build the GPUI app

```bash
(cd app-gpui && swift generate-dock-art.swift)
cargo build --locked --manifest-path app-gpui/Cargo.toml
```

- `generate-dock-art.swift` generates dock artwork that is not committed. Run it once before the first build or test.
- The app follows the backend's `variant` at run time (`app-gpui/src/variant.rs`); there is one app binary for both builds.

## Run from source

```bash
cargo run --locked --manifest-path app-gpui/Cargo.toml                             # production: ~/.metalsharp
cargo run --locked --manifest-path app-gpui/Cargo.toml -- --connected-validation  # isolated home
cargo run --locked --manifest-path app-gpui/Cargo.toml -- --preview               # offline sample UI
cargo run --locked --manifest-path app-gpui/Cargo.toml -- --preview=2560x1440     # offline, explicit size
```

- Production mode needs the backend built at `app/src-c/build/metalsharp-backend`. It terminates a stale `metalsharp-backend` on `~/.metalsharp/run/backend.sock`, starts its own, and stops it on quit. Quit any other MetalSharp first.
- `--connected-validation` uses the home in `METALSHARP_GPUI_HOME` (default: `metalsharp-gpui-validation` in the temporary directory), which must be an absolute path outside the production home, and protects its backend with a per-launch token.
- `--preview` is the offline sample UI. `WIDTHxHEIGHT` accepts widths 720 to 3840 and heights 540 to 2160.

| Variable | Used by | Meaning |
|---|---|---|
| `METALSHARP_GPUI_HOME` | app, validation mode | Data home for `--connected-validation` |
| `METALSHARP_GPUI_BACKEND` | app | Path of the backend binary to start instead of the default |
| `METALSHARP_HOME` | backend | Data home (default `~/.metalsharp`) |

## Query the backend

```bash
curl --unix-socket ~/.metalsharp/run/backend.sock http://localhost/status
```

- The backend serves HTTP only on the Unix socket `$METALSHARP_HOME/run/backend.sock`. There is no TCP listener.
- The `run` directory is `0700` and the socket `0600`; peers must run as the same user.
- The socket path has to fit in a `sockaddr_un`, so keep custom homes short.

## Test the C backend

```bash
make -C app/src-c test
make -C app/src-c VARIANT=fex BUILD_DIR="$PWD/app/src-c/build-fex" test
make -C app/src-c asan-test
```

- `test` runs the suite for `VARIANT`: `test-regular` or `test-fex`.
- `test-regular` includes the HTTP smoke test, the route test and the update-download test. `test-fex` leaves out the tests that describe the x86_64 runtime.
- `asan-test` rebuilds in `app/src-c/build-asan` with AddressSanitizer and UBSan and runs the smoke, updater and Steam process tests.
- CI installs `clang-format`, `zstd`, `unar` and Rosetta before these.

## Test the GPUI app

```bash
cd app-gpui
cargo fmt --check && cargo test
```

Tests that start a real backend in an isolated home are ignored by default. Build the backend first, then, from the repository root:

```bash
cargo test --locked --manifest-path app-gpui/Cargo.toml backend_host::tests -- --ignored
```

## Check the backend route inventory

```bash
python3 app-gpui/inventory-backend-routes.py --check
```

- Compares `app-gpui/backend-route-inventory.json` with the routes in `app/src-c/runtime/backend.c`.
- When you add or change a route, regenerate the file by running the script without `--check`, and commit it.

## Test the host runtime

```bash
cmake -S . -B build-native -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=ON
cmake --build build-native --parallel "$(sysctl -n hw.ncpu)"
ctest --test-dir build-native --output-on-failure
```

## Other checks

```bash
tools/ci/shellcheck.sh
python3 tools/ci/validate-rules-toml.py
python3 tools/rules/generate-fex-rules.py --check
python3 tools/ci/check-doc-freshness.py
python3 tools/ci/verify-dmg-workflow.py
python3 -m unittest tools.dmg.tests.test_sign_notarize_dmg -v
python3 -m unittest tools.sparkle.tests.test_sparkle_release -v
node --test app/tests/x87sidecar-gate.cjs app/tests/rosetta-avx-env.cjs
```

- `configs/mtsp-rules-fex.toml` is generated by `tools/rules/generate-fex-rules.py`. Do not edit it by hand.
- `check-doc-freshness.py` looks for an `Updated:` date in the first 20 lines of each doc and warns when it is missing or older than 120 days.

## Get MetalSharp Wine

Packaging needs the Wine app for the build you are making. Release CI downloads both from the MetalSharp Wine release pinned by `METALSHARP_WINE_TAG` in `.github/workflows/release.yml` (`v12.0`) and checks each zip against the release's `SHA256SUMS`:

```bash
mkdir -p wine-download wine-apps
gh release download v12.0 -R metalsharp/MetalSharp-Wine -D wine-download \
  -p MetalSharp-Wine-12.0-x86_64.zip -p MetalSharp-Wine-12.0-arm64.zip -p SHA256SUMS
(cd wine-download && shasum -a 256 -c --ignore-missing SHA256SUMS)

ditto -x -k wine-download/MetalSharp-Wine-12.0-x86_64.zip wine-apps   # x86_64 build
ditto -x -k wine-download/MetalSharp-Wine-12.0-arm64.zip wine-apps    # Arm64 FEX build
```

- Result: `wine-apps/MetalSharp-Wine-x86_64.app` and `wine-apps/MetalSharp-Wine.app`.
- Packaging refuses an app without `Contents/MacOS/wine` or one that fails `codesign --verify --deep --strict`.
- Never modify or re-sign either app. Packaging copies it with `ditto` and checks that its CDHash is unchanged.

## Package the app

Build the host runtime first. `package-app.sh` builds the backend and the release app itself.

x86_64 build:

```bash
ACTOOL=/Applications/Xcode.app/Contents/Developer/usr/bin/actool \
CARGO_TARGET_DIR=/tmp/metalsharp-target \
METALSHARP_WINE_X86_64_APP="$PWD/wine-apps/MetalSharp-Wine-x86_64.app" \
  app-gpui/package-app.sh
```

Arm64 FEX build:

```bash
ACTOOL=/Applications/Xcode.app/Contents/Developer/usr/bin/actool \
CARGO_TARGET_DIR=/tmp/metalsharp-target \
METALSHARP_VARIANT=fex \
METALSHARP_WINE_APP="$PWD/wine-apps/MetalSharp-Wine.app" \
  app-gpui/package-app.sh
```

- Output: `app-gpui/target/MetalSharp.app`, bundle id `com.metalsharp.app`, version from `CMakeLists.txt`. Each run replaces it.
- Keep `CARGO_TARGET_DIR` on the internal disk. Release builds can fail on an external volume.
- The app is ad-hoc signed unless `METALSHARP_GPUI_SIGN_IDENTITY` is set.
- The bundle holds the backend (`Contents/Resources/runtime/metalsharp-backend`), the host runtime, the tools from `app/tools`, the updater (`app/updater`), `configs`, Sparkle, and the Wine app.
- Without `METALSHARP_WINE_X86_64_APP`, the x86_64 build packages the runtime archives from `app/bundles` instead; see [Runtime bundles](#runtime-bundles).

| Variable | Default | Meaning |
|---|---|---|
| `METALSHARP_VARIANT` | `regular` | `regular` (x86_64 build) or `fex` (Arm64 FEX build) |
| `METALSHARP_WINE_X86_64_APP` | unset | `MetalSharp-Wine-x86_64.app` to carry |
| `METALSHARP_WINE_APP` | unset | `MetalSharp-Wine.app` to carry; required when `METALSHARP_VARIANT=fex` |
| `ACTOOL` | `xcrun --find actool` | Path of Xcode's `actool` |
| `CARGO_TARGET_DIR` | `app-gpui/target` | Cargo's build directory |
| `CARGO_BUILD_JOBS` | `3` | Parallel cargo jobs |
| `METALSHARP_BUILD_DIR` | `build` | CMake build directory holding the host runtime |
| `METALSHARP_FEX_BACKEND_BUILD_DIR` | `app/src-c/build/fex` | Where the FEX backend is built |
| `METALSHARP_GPUI_SIGN_IDENTITY` | `-` (ad-hoc) | Developer ID Application identity |
| `METALSHARP_GPUI_APP_VERSION` | version in `CMakeLists.txt` | App version |
| `METALSHARP_SPARKLE` | `1` | `0` packages without Sparkle |
| `METALSHARP_GPUI_BUNDLE_SOURCE` | `app/bundles` | Folder holding the runtime archives |
| `METALSHARP_GPUI_REQUIRE_BUNDLES` | `1` | Fail when a needed runtime archive is missing |

Each build may also carry the other build's Wine app: set both `METALSHARP_WINE_APP` and `METALSHARP_WINE_X86_64_APP`.

## Build a DMG

x86_64 build, from the packaged app:

```bash
tools/dmg/package-gpui-dmg.sh app-gpui/target/MetalSharp.app dist/gpui
METALSHARP_X86_64_VERIFY_ALLOW_ADHOC=1 \
  tools/dmg/verify-x86_64-dmg.sh dist/gpui/MetalSharp-*-arm64.dmg "$PWD/wine-apps/MetalSharp-Wine-x86_64.app"
```

Arm64 FEX build, packaging and DMG in one step:

```bash
METALSHARP_VARIANT=fex \
METALSHARP_WINE_APP="$PWD/wine-apps/MetalSharp-Wine.app" \
METALSHARP_FEX_VERIFY_ALLOW_ADHOC=1 \
  tools/dmg/build-dmg.sh
```

- `package-gpui-dmg.sh <MetalSharp.app> <output-dir>` reads the build from the app's `Info.plist` (`MetalSharpVariant`). `METALSHARP_VARIANT` must match it.
- `build-dmg.sh` runs `package-app.sh`, then `package-gpui-dmg.sh`, then the verifier. Its output directory is `dist/gpui` (`METALSHARP_DMG_OUT_DIR`). Pass it the same `ACTOOL` and `CARGO_TARGET_DIR` as `package-app.sh`.
- For the x86_64 build, `build-dmg.sh` verifies with `verify-dmg-runtime-assets.sh`, which expects the runtime archives in the app. Use it for an app packaged from [runtime bundles](#runtime-bundles); for an app carrying `MetalSharp-Wine-x86_64.app`, use the two commands above.
- The `*_VERIFY_ALLOW_ADHOC=1` variables accept an ad-hoc signed app. Leave them out for a Developer ID signed one.

| Script | Checks |
|---|---|
| `tools/dmg/verify-x86_64-dmg.sh <dmg> [MetalSharp-Wine-x86_64.app]` | x86_64 DMG carrying `MetalSharp-Wine-x86_64.app` and no runtime archives |
| `tools/dmg/verify-fex-dmg.sh <dmg> [MetalSharp-Wine.app]` | FEX DMG carrying `MetalSharp-Wine.app`, its entitlement and profile intact |
| `tools/dmg/verify-dmg-runtime-assets.sh <dmg>` | x86_64 DMG carrying the six runtime archives |

## Runtime bundles

The `bundles` release of `metalsharp/MetalSharp` holds six runtime archives, listed in `tools/bundles/asset-manifest.tsv`. Release DMGs do not ship them. They are needed only to package an x86_64 build without `MetalSharp-Wine-x86_64.app`.

```bash
tools/dmg/create-bundles.sh
```

- Downloads the archives into `app/bundles`, checks each against the release's manifest (SHA-256 and size), and copies them with a `metalsharp-bundle-manifest.tsv` into `dist/bundles`.
- By default it then repairs `metalsharp-runtime.tar.zst` with the local host runtime (`app/native/host`) and backend (`app/src-c/build/metalsharp-backend`), so build both first.
- Do not rebuild the runtime archive unless that is the task.

| Variable | Default | Meaning |
|---|---|---|
| `METALSHARP_BUNDLE_TAG` | `bundles` | Release tag to download from |
| `METALSHARP_BUNDLE_REPO` | `metalsharp/MetalSharp` | Repository holding that release |
| `METALSHARP_REPAIR_BUNDLES` | `1` | `0` uses the archives as downloaded |
| `METALSHARP_X87SIDECAR_PATH` | unset | A verified `x87sidecar` to copy into the runtime archive |

## Side-by-side test builds

These package the app under other bundle ids so it can sit beside the installed MetalSharp. They still use `~/.metalsharp` and its backend socket.

| Script | Output | Bundle id |
|---|---|---|
| `app-gpui/package-local-preview.sh` | `app-gpui/target/MetalSharp-GPUI-Preview.app` (debug build, no backend unless `METALSHARP_GPUI_PACKAGE_BACKEND=1`) | `dev.metalsharp.gpui-preview` |
| `app-gpui/package-local-testing-app.sh` | `app-gpui/target/MetalSharp-GPUI-Test.app` (runtime archives from `dist/bundles`) | `dev.metalsharp.gpui-test` |
| `app-gpui/package-local-testing-dmg.sh` | `dist/gpui-testing/MetalSharp-GPUI-<version>-test-arm64.dmg` | `dev.metalsharp.gpui-test` |
| `app-gpui/package-local-testing-fex-dmg.sh` | `dist/gpui-testing-fex/MetalSharp-<version>-arm64-FEX.dmg` (needs `METALSHARP_WINE_APP`) | `com.metalsharp.app` |

## Bump the version

```bash
tools/release/set-version.sh X.Y.Z
```

The script rewrites the version in these files and then verifies them:

| File | What changes |
|---|---|
| `CMakeLists.txt` | `project(metalsharp VERSION ...)`; packaging reads the app version from here |
| `app-gpui/Cargo.toml`, `app-gpui/Cargo.lock` | The `metalsharp-gpui` package version |
| `app/src-c/Makefile` | `VERSION ?=` |
| `app/src-c/include/metalsharp_backend/backend.h` | `MS_BACKEND_DEFAULT_VERSION` |
| `app/src-c/runtime/migration.c` | `MIGRATION_VERSION` and the fallback `version` |
| `app/src-c/tests/smoke.sh` | The expected `version` |
| `app/src-c/tests/updater_test.py` | `VERSION`, set to the next patch version (`X.Y.Z+1`) |
| `README.md` | The release link and badge |

- `CHANGELOG.md` is not touched. Add the `vX.Y.Z` section by hand; `check-doc-freshness.py` warns when it is missing.

## Release

1. Bump the version, add the `CHANGELOG.md` section, and merge to `main`.
2. `tag-release.yml` sees a version in `CMakeLists.txt` with no `v<version>` tag, tags the merged commit, and starts `release.yml` on the tag.
3. `release.yml` builds, signs, notarizes and publishes both DMGs and their Sparkle files. See [Updates](updates.md).

| Workflow | Trigger | Does |
|---|---|---|
| `pr-ci.yml` | Pull requests to `main` | ShellCheck, both rule sets, doc freshness, DMG workflow and Sparkle tooling tests, C backend tests for both builds, source contracts, format check, host runtime tests |
| `ci.yml` | Pushes to `main` | ShellCheck, rule sets, doc freshness, DMG workflow and Sparkle tooling tests, C backend tests, source contracts, format check, host runtime tests |
| `gpui-preview.yml` | Pull requests and pushes to `main` touching `app-gpui/` or `app/src-c/` | Rust format, route inventory, app tests, isolated backend test, side-by-side package |
| `tag-release.yml` | Pushes to `main` changing `CMakeLists.txt` | Tags a new version and starts `release.yml` |
| `release.yml` | `v*` tags, manual dispatch | Jobs `build` (x86_64 DMG), `build-fex` (FEX DMG), `release`; optional `developer-sdk` |
| `build-monokickstart.yml` | Monthly, manual dispatch | Builds the FNA kickstart |

Each build job in `release.yml` runs these steps:

1. `tools/release/set-version.sh` with the tag's version.
2. Download the Wine app (`METALSHARP_WINE_TAG`) and check it against `SHA256SUMS`.
3. Build the host runtime and the backend.
4. `tools/dmg/check-apple-signing-readiness.sh`, then `tools/dmg/prepare-apple-signing.sh`.
5. `app-gpui/package-app.sh` with `METALSHARP_GPUI_SIGN_IDENTITY` (hardened runtime, `tools/dmg/entitlements.mac.plist`).
6. `tools/sparkle/sparkle_release.py notarize`, then `publish`.
7. `tools/dmg/package-gpui-dmg.sh`, then `verify-x86_64-dmg.sh` or `verify-fex-dmg.sh`.
8. `tools/dmg/sign-notarize-dmg.sh`, then `tools/dmg/verify-notarization.sh`.

- If the `build-fex` job fails, the release ships the x86_64 DMG without it.
- Without the signing secrets, the jobs produce ad-hoc DMGs and skip the notarization and Sparkle steps. Each DMG comes with a `DMG-SIGNING.txt` (or `DMG-SIGNING-FEX.txt`) that says how it was signed.

## Release signing secrets

Releases must be Developer ID signed and notarized, or Gatekeeper blocks them. `release.yml` reads these GitHub Actions secrets:

| Secret | Purpose |
|---|---|
| `MACOS_CERTIFICATE_P12`, `MACOS_CERTIFICATE_PASSWORD` | Developer ID Application certificate (base64 `.p12`) and its password |
| `APPLE_ID`, `APPLE_APP_SPECIFIC_PASSWORD`, `APPLE_TEAM_ID` | Notarization, option 1 |
| `APPLE_API_KEY_P8_BASE64`, `APPLE_API_KEY_ID`, `APPLE_API_ISSUER` | Notarization, option 2 |
| `SPARKLE_ED_PRIVATE_KEY` | Signs Sparkle update files |

## Pre-commit hook

Opt in once per clone:

```bash
ln -s ../../.github/hooks/pre-commit .git/hooks/pre-commit
chmod +x .git/hooks/pre-commit
```

| Staged files | Check | If the tool is missing |
|---|---|---|
| `*.c`, `*.cpp`, `*.h`, `*.hpp`, `*.m`, `*.mm` | `clang-format --dry-run --Werror` | fail |
| `app-gpui/**/*.rs` | `cargo fmt --check` | fail |
| `configs/mtsp-rules.toml`, `configs/mtsp-rules-fex.toml`, `tools/rules/generate-fex-rules.py` | `python3 tools/ci/validate-rules-toml.py` and `python3 tools/rules/generate-fex-rules.py --check` | fail |
| `*.sh` | `shellcheck` | warn |
| `*.md` | `python3 tools/ci/check-doc-freshness.py` | warn |

Skip with `git commit --no-verify`. CI runs the same checks.

## Troubleshooting

| Problem | Fix |
|---|---|
| `cmake` fails | Check that `xcode-select -p` returns a path |
| `can't find crate` in a release build | Move `CARGO_TARGET_DIR` to the internal disk |
| `No metalsharp_host_runtime shared library found` | [Build the host runtime](#build-the-host-runtime) first |
| `Apple actool from full Xcode is required` | Install Xcode, or set `ACTOOL` or `DEVELOPER_DIR` |
| `The fex variant needs METALSHARP_WINE_APP` | Set it to a `MetalSharp-Wine.app`; see [Get MetalSharp Wine](#get-metalsharp-wine) |
| `Missing required runtime bundle` | Set `METALSHARP_WINE_X86_64_APP`, or run `tools/dmg/create-bundles.sh` |
