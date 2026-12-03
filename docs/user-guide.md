# User Guide
**Updated:** 2026-10-28

## Install

MetalSharp 1.0.0 comes in two builds:

- **x86_64** (`MetalSharp-<version>-arm64.dmg`, macOS 15+): Wine 11.17 under Rosetta, with the D3DMetal, DXMT, D3D9, VKD3D and Mono/FNA routes.
- **Arm64 with FEX** (`MetalSharp-<version>-arm64-FEX.dmg`, macOS 26.4+, early access): MetalSharp Wine, a native Apple Silicon Wine that runs x86 games with FEX, with the Mullion, VKD3D-Proton, DXVK and OpenGL lanes. It needs no Rosetta.

1. Download a DMG from [Releases](https://github.com/metalsharp/MetalSharp/releases) and drag MetalSharp into `/Applications`, or run `brew install --cask metalsharp/tap/metalsharp`.
2. Open it. If macOS blocks it, go to **System Settings → Privacy & Security → Open Anyway**.
3. Let the setup wizard install the runtime (Wine, graphics libraries, redistributables). Homebrew is not required. The Arm64 FEX build installs MetalSharp Wine from the app itself, with nothing to download.
4. Start Wine Steam, sign in, and install a Windows game. On the Arm64 FEX build the first start asks macOS for access to Documents and external drives, where games keep saves and Steam libraries.

The in-app updater asks which build to install when an update comes in both. On the Arm64 FEX build, **Settings → Updates** also offers the x86_64 build of the same version as a switch. Moving an x86_64 install to the Arm64 FEX build converts its Wine prefixes, keeping a backup, and shows a short welcome once. Moving back restores the backup.

## Steam Games

Click **Play** on the Library page. MetalSharp picks a graphics route automatically; if a game doesn't run, pick another from the launch mode dropdown. The routes are listed in the [README](../README.md#graphics-routes), and tested picks are in [Supported Games](games-supported.md).

**Steam-Emu (Goldberg)** lets supported games, mostly older ones, run offline without Wine Steam. Turn it on from the game card. MetalSharp backs up the original Steam DLLs as `.orig` and restores them when you turn it off.

**Choose EXE:** For Steam and Ubisoft games, open the game's **Settings** popover in the Library hero. For GOG games, use the gear on the game card. Pick an `.exe` inside the game's install folder. The choice is saved for that game.

## Other Stores and Programs

The **Sharp Library** holds Windows apps, launchers, installers, and non-Steam games. GOG, Epic Games, Windows Programs and Game Jolt each have a page in the sidebar; a game's gear on its Collection card opens its settings. On the **Game Jolt** page, **Browse Game Jolt** opens the Game Jolt browser over the page, and **Back to Library** closes it: a game you download there is added to the page with its art from Game Jolt. For Ubisoft Connect, see the [Ubisoft Connect guide](ubisoft-connect.md). The Rockstar Games Launcher and Battle.net are covered below.

- **Install Windows Program** takes an `.exe` or `.msi`. MetalSharp imports it directly, or runs the installer in its own bottle and picks up the installed app.
- Rename an app with the pencil next to its title, and change its cover with **Change Image** (JPEG, PNG, or WebP).
- **Tools → Open Folder** opens the app's bottle in Finder. Install runtime components through the bottle tools; don't copy them in by hand.

### Where Games Go

When you install Ubisoft Connect, Battle.net, the Rockstar Games Launcher or Epic Games, or set up GOG, MetalSharp asks whether games go on this Mac or on an external drive. Each launcher gets its own folder there:

| Launcher | Folder | In the launcher |
| --- | --- | --- |
| Ubisoft Connect | `MetalSharp Ubisoft Games` | drive `Y:` |
| Battle.net | `MetalSharp Battle.net Games` | drive `Y:` |
| Rockstar Games Launcher | `MetalSharp Rockstar Games` | drive `R:` |
| GOG | `MetalSharp GOG Games` | each game in its own folder |
| Epic Games | `MetalSharp Epic Games` | drive `Y:` (its default install folder) |

On this Mac the folders are in `~/Games`. On an external drive they're at the top of the drive, for example `/Volumes/MyDrive/MetalSharp GOG Games`. Network shares, disk images, Time Machine disks and read-only drives aren't offered.

- **GOG** installs straight into its folder.
- **Epic Games** sets `Y:` as the Epic Games Launcher's default install folder, so new games go there.
- **Ubisoft Connect, Battle.net and Rockstar** install games themselves. In the launcher's install or download settings, choose its drive (`Y:` or `R:`) as the install location. MetalSharp doesn't change the launcher's own settings. If you already mapped that letter to a folder of your own, MetalSharp leaves it alone and uses the first free letter from `X:` down instead.
- **Unplugged drive.** If the drive isn't connected, games on it won't start, and GOG installs ask where games go. Plug it back in and start the launcher again. MetalSharp maps the drive letter each time a launcher starts.
- **Changing the location** only affects new installs. Games already installed somewhere else stay there and keep working. Nothing is moved.

### Rockstar Games Launcher

The Rockstar Games Launcher lives in the Steam prefix (`~/.metalsharp/prefix-steam`), where Steam also installs it the first time you play a Steam copy of a Rockstar game. Set up Steam in MetalSharp first. MetalSharp doesn't start Steam for the launcher.

1. **Install.** Launch the Rockstar Games Launcher from MetalSharp. If it isn't installed, MetalSharp downloads Rockstar's installer and runs it. Click through the installer and keep the default install location for the launcher itself. MetalSharp starts the launcher when it finishes. To install games into the folder you chose, pick drive `R:` in the launcher (see [Where Games Go](#where-games-go)).
2. **Start and stop.** The launcher runs on D3DMetal with WFDXCompat on the x86_64 build, and on Mullion on the Arm64 FEX build. Stop ends only the launcher, its helpers (Social Club, Rockstar Service) and the games it installed. Steam and your Steam games keep running.
3. **Play.** Games the launcher installs show up in the library. Steam copies stay in your Steam library. Pick a launch route and press **Play**. MetalSharp starts the launcher if it isn't running, then the game. On the x86_64 build, a launcher already running on another game's route restarts on this one's, because games inherit the launcher's environment.

### Battle.net

Battle.net runs in its own prefix (`~/.metalsharp/prefix-battlenet`) on the same lane as Ubisoft Connect: D3DMetal on the x86_64 build, Mullion on the Arm64 FEX build.

1. **Install.** Launch Battle.net from MetalSharp. If it isn't installed, MetalSharp sets up the prefix, downloads Blizzard's installer and runs it. To install games into the folder you chose, pick drive `Y:` in Battle.net's download settings (see [Where Games Go](#where-games-go)).
2. **Start and stop.** Stop shuts down the whole Battle.net prefix, including its games.
3. **Play.** Installed Blizzard and Activision games show up in the library. Pick a launch route and press **Play**. MetalSharp starts Battle.net if it isn't running and asks it to start the game, so sign in first. On the x86_64 build, a Battle.net already running on another route restarts on the game's route.

### Epic Games

The Epic Games Launcher runs in its own prefix (`~/.metalsharp/prefix-epiclauncher`). The x86_64 and Arm64 FEX runtimes share it, so you sign in and install games once.

1. **Install.** Click **Install Epic Games** and pick where games go. MetalSharp downloads Epic's installer, runs it and sets drive `Y:` as the launcher's default install folder (see [Where Games Go](#where-games-go)).
2. **Run and stop.** **Run Epic Games** starts the launcher; sign in there. Stop ends the launcher and its games.
3. **Play.** Games the launcher installs show up on the Epic Games page. Pick a launch route and press **Play**. MetalSharp starts the launcher if it isn't running, then asks it to start the game.
4. **Easy Anti-Cheat (Arm64 FEX build).** Turn on a game's **EAC** switch in Game Settings > Runtime to run it, with the launcher, on MetalSharp Wine's Linux engine.

### Uninstalling a launcher

Uninstalling a launcher stops it and its games first. If something won't stop, nothing is removed. Quit it and try again.

- **Ubisoft Connect and Battle.net** lose their whole prefix, cache, per-game settings and saved executable choices.
- **Rockstar Games Launcher** loses only its own folders in the Steam prefix (the launcher, Social Club and its ProgramData folder), its cache, per-game settings and the `R:` drive MetalSharp mapped. Steam, your Steam games and Rockstar games installed through Steam are not touched. The launcher's registry entries in the Steam prefix stay; they're harmless.
- **GOG** loses its prefix and saved executable choices. You stay signed in.
- **Epic Games** loses the Epic Games Launcher's prefix (with its sign-in), its cache, per-game settings and the `Y:` drive.

Your games folder (see [Where Games Go](#where-games-go)) is kept unless you choose to delete it, and a reinstall uses it again. MetalSharp deletes it only if it's still the launcher's own `MetalSharp <Name> Games` folder in `~/Games` or at the top of a connected drive, and not a link. Games installed anywhere else are never deleted.

## Game Settings

The gear on the Library hero opens the selected game's settings. On both builds: MetalFX upscaling (off by default), msync and Steam-Emu. On the x86_64 build: controller input and x87 acceleration. On the Arm64 FEX build: the Metal HUD and a frame rate limit (30, 60 or off) for the Mullion and VKD3D-Proton lanes. **Settings** on the Arm64 FEX build also has a ray tracing switch for the VKD3D-Proton lane.

## Controller Input (x86_64 build)

The **Controller input** setting sets which input shims MetalSharp deploys to the game folder and Steam prefix. The Arm64 FEX build has none: MetalSharp Wine's own XInput and DirectInput see controllers through SDL.

- **Off** (default): none.
- **X**: XInput (`xinput1_1`–`xinput1_4.dll`, `xinput9_1_0.dll`).
- **D**: DirectInput (`dinput.dll`, `dinput8.dll`).

Switching modes removes the previous set. If the game shipped its own copy of a shim, MetalSharp backs it up and restores it.

## Game Streaming

MetalSharp can stream games to a phone or tablet using [Sunshine](https://github.com/LizardByte/Sunshine) on the Mac and [Moonlight](https://moonlight-stream.org) on the device.

1. Click **Stream** in the footer, then **Install Sunshine**, then **Start Streaming Host**.
2. Install Moonlight ([iOS](https://apps.apple.com/app/moonlight-game-streaming/id1000551566), [Android](https://play.google.com/store/apps/details?id=com.limelight)) and put the device on the same Wi-Fi network as the Mac.
3. In Moonlight, tap your Mac. Enter the PIN it shows into MetalSharp and click **Pair Device**.

Sunshine on macOS is experimental, and gamepads don't work yet, so use Moonlight's touch controls. Approve **Screen Recording** for Sunshine on first use, or the stream will be black. Sunshine uses ports 47984–48010 (TCP and UDP). If you change the login in Sunshine's web UI (<https://localhost:47990>), delete `~/.metalsharp/streaming-creds.json` and restart streaming. PINs work once; if pairing fails, tap the Mac again in Moonlight to get a new one.

## Logs, Settings, and Uninstall

- **Logs** has live logs, crash reports, and recent log files.
- **Settings** covers Steam API sync, backend restart, cache cleanup, runtime maintenance, and updates. Updates download, verify, then ask before closing MetalSharp and stopping Steam/Wine. On the Arm64 FEX build, the cache rows are per lane (Mullion, VKD3D-Proton, DXVK). Mullion's Clear asks before also clearing the Metal cache that every Mullion game shares.
- **Bugs:** the Arm64 FEX build is early access. Report problems on [GitHub](https://github.com/metalsharp/MetalSharp/issues) with the game's log and crash report from **Logs**.
- **Settings → Danger Zone → Uninstall MetalSharp** removes all prefixes, bottles, Steam, the runtime, caches, and settings, then moves the app to the Trash.
