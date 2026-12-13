# Updates
**Updated:** 2026-12-06

How MetalSharp updates itself, and how a release produces the update files. Building and releasing are covered in [Development](development.md).

## Overview

MetalSharp has two update paths. It draws both in its own update sheet.

| Path | Used for | Installs |
|---|---|---|
| [Sparkle](https://sparkle-project.org) 2.9.6 | A newer version of the build that is running | The release's `.delta`, else its full `.zip` |
| DMG and `app/updater/update.sh` | Switching between the x86_64 build and the Arm64 FEX build; a release whose appcast has nothing newer; apps packaged without Sparkle | The release's DMG |

- The backend's `GET /update/check` compares the latest GitHub release with the running build. The update sheet (release notes, choice of build, build switch) is driven by it.
- Sparkle never checks on its own (`SUEnableAutomaticChecks` is false) and never sends a system profile. MetalSharp decides when to look.

## Sparkle update

Code: `begin_update_download` in `app-gpui/src/ui_live.rs`, `app-gpui/src/sparkle.rs`, `app-gpui/sparkle/MSSparkleBridge.m`.

1. Sparkle reads the build's appcast (`SUFeedURL`).
2. It downloads the `.delta` made from the running version, or the full `.zip` when there is none.
3. It checks the download's EdDSA signature (`SUPublicEDKey`) before extracting it, and the update's code signature against the running app's.
4. When the update is ready, MetalSharp stops Steam and Wine (`POST /steam/stop`), writes `~/.metalsharp/.post-update-migration` for the new version's first launch, and stops the backend.
5. Sparkle installs: MetalSharp quits, Sparkle's installer replaces `MetalSharp.app` and relaunches it.
6. The relaunched app runs the post-update migration.

- `MSSparkleBridge.m` is a Sparkle user driver that never shows Sparkle's own windows.
- `sparkle::state()` is what the sheet draws: phase, version, bytes expected and received, extraction progress, error.
- If Sparkle reports nothing newer in the feed, MetalSharp falls back to the DMG update.

| Build | Appcast | Feed URL |
|---|---|---|
| x86_64 build | `appcast.xml` | `https://github.com/metalsharp/MetalSharp/releases/latest/download/appcast.xml` |
| Arm64 FEX build | `appcast-fex.xml` | `https://github.com/metalsharp/MetalSharp/releases/latest/download/appcast-fex.xml` |

## DMG update

Code: `app/src-c/runtime/updater.c`, `app-gpui/src/updater_bridge.rs`, `app/updater/update.sh`.

1. The backend downloads the release's DMG (`POST /update/start`, `GET /update/progress`).
2. The app starts `update.sh` detached and reads its progress from `update_install_status.json` in the MetalSharp home.
3. `update.sh` checks the DMG, replaces the app and relaunches it.

`update.sh` accepts a DMG only when:

- it is named `MetalSharp-<version>-arm64.dmg` (x86_64 build) or `MetalSharp-<version>-arm64-FEX.dmg` (Arm64 FEX build);
- the app inside has bundle id `com.metalsharp.app` and passes `codesign --verify --deep --strict`;
- that app is signed by the same Developer ID team as the installed app.

An ad-hoc signed release cannot be installed through the updater. `update.sh` installs a newer version, or the other build at the same version (a build switch).

## Package with Sparkle

```bash
tools/sparkle/fetch-sparkle.sh
```

- Downloads Sparkle 2.9.6 (checksum-pinned) into `build/sparkle/2.9.6` and prints that path. It holds `Sparkle.framework` and `bin/` (`BinaryDelta`, `sign_update`, `generate_keys`, `generate_appcast`).
- `app-gpui/package-app.sh` calls it for you. Through `package-local-preview.sh` it then:
  - builds with the `sparkle` cargo feature;
  - copies `Sparkle.framework` into `Contents/Frameworks`;
  - writes `SUFeedURL`, `SUPublicEDKey` and the other Sparkle keys into `Info.plist`;
  - signs Sparkle inside-out: `Installer.xpc`, `Downloader.xpc` (keeping its own entitlements), `Autoupdate`, `Updater.app`, then the framework. None of them gets MetalSharp's entitlements.
- `app-gpui/build.rs` compiles `MSSparkleBridge.m` and links the framework only with the `sparkle` feature. Without it (`cargo test`, `cargo run`), nothing is linked and `sparkle::available()` is false.

| Variable | Default | Meaning |
|---|---|---|
| `METALSHARP_SPARKLE` | `1` in `package-app.sh`, `0` in `package-local-preview.sh` | `1` packages with Sparkle |
| `METALSHARP_SPARKLE_FEED_URL` | The build's feed URL above | Overrides `SUFeedURL` |
| `SPARKLE_DIR` | `build/sparkle/2.9.6` | Where `fetch-sparkle.sh` unpacks Sparkle |
| `SPARKLE_FRAMEWORK_DIR` | `build/sparkle/2.9.6` | Folder holding `Sparkle.framework`, read by `build.rs` |

`package-local-preview.sh` and `package-local-testing-app.sh` leave Sparkle off by default, so those builds never follow the release feed.

## Release files

`.github/workflows/release.yml` runs these for each build, after the app is packaged and signed and before its DMG is made. Both steps run only on a `v*` tag with the signing secrets present.

```bash
tools/sparkle/sparkle_release.py notarize --app app-gpui/target/MetalSharp.app
tools/sparkle/sparkle_release.py publish --app app-gpui/target/MetalSharp.app \
  --variant regular --version X.Y.Z --out dist/gpui
```

- `notarize` notarizes the app itself and staples its ticket, because Sparkle installs the app, not the DMG. The DMG is then made from the stapled app and notarized separately.
- `publish` writes the files below, each signed with `SPARKLE_ED_PRIVATE_KEY`.
- The FEX job uses `--variant fex --out dist/gpui-fex`.

| File | Contents |
|---|---|
| `MetalSharp-X.Y.Z-arm64.zip`, `MetalSharp-X.Y.Z-arm64-FEX.zip` | The full update |
| `MetalSharp-X.Y.Z-arm64-from<old>.delta`, `MetalSharp-X.Y.Z-arm64-FEX-from<old>.delta` | A patch from each of the last two releases that published this build's `.zip` |
| `appcast.xml`, `appcast-fex.xml` | One item: this version, its archive and its deltas |

- Each delta is applied to a copy of the old release's app. The result must be identical to the new app and pass `codesign --verify --deep --strict`, or the release stops.
- No delta is made from or to an app containing a file whose code signature is stored in extended attributes (a `.dSYM`, for example): `BinaryDelta` cannot diff those. The log names the file, and Sparkle installs the full `.zip`.
- A release built on GitHub's runners makes no deltas for the FEX build: they take too long there. Sparkle installs the full `.zip`.
- The release job publishes the files next to the DMGs. Apps read `releases/latest/download/<appcast>`, so the newest published, non-prerelease release is the feed.

## Signing key

- Updates are signed with an EdDSA key made for MetalSharp. The public half is in `tools/sparkle/public-key.txt` and becomes `SUPublicEDKey`.
- The private half is the repository secret `SPARKLE_ED_PRIVATE_KEY`. `sparkle_release.py publish` reads it from that environment variable or from `--ed-key-file`.
- Installed apps reject updates signed with any other key. A replacement key has to ship first in a release that is still signed with the current one.

## Test

```bash
python3 -m unittest tools.sparkle.tests.test_sparkle_release -v
cargo test --manifest-path app-gpui/Cargo.toml sparkle
make -C app/src-c test
```

- The Python tests cover file naming, which releases deltas come from, `sign_update` output parsing, and the appcast.
- `sparkle::tests` cover the bridge's state, the sheet's progress, and the migration marker.
- `make -C app/src-c test` runs the `update.sh` tests in `app/updater/tests` and, for the x86_64 build, `app/src-c/tests/updater_test.py`.

End-to-end, on a Mac with a Developer ID Application identity and the EdDSA private key in the login keychain:

```bash
tools/sparkle/e2e/run-e2e.sh <scratch folder>
```

1. Builds a small host app (`tools/sparkle/e2e/host.m`) around `MSSparkleBridge.m` at 1.0.1 and 1.0.2.
2. Makes 1.0.2's archive, delta and appcast with `sparkle_release.py publish`.
3. Serves them locally and lets 1.0.1 update itself.

It passes only if 1.0.1 relaunches as 1.0.2, the installed app verifies, and the delta, not the archive, was downloaded. `SPARKLE_E2E_IDENTITY` selects the signing identity.
