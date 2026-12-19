# User Guide
**Updated:** 2026-12-14

MetalSharp runs Windows games and programs on an Apple Silicon Mac. This guide covers installing it, playing games from each store, and the settings you are most likely to need.

## Contents

- [Builds and runtimes](#builds-and-runtimes)
- [Install](#install)
- [Switch runtime](#switch-runtime)
- [Find your way around](#find-your-way-around)
- [Use a gamepad](#use-a-gamepad)
- [Play a Steam game](#play-a-steam-game)
- [Graphics lanes](#graphics-lanes)
- [Play games from other stores](#play-games-from-other-stores)
- [Run a Windows program](#run-a-windows-program)
- [Where games go](#where-games-go)
- [Uninstall a launcher](#uninstall-a-launcher)
- [Game settings](#game-settings)
- [Hide a game](#hide-a-game)
- [Stream to a phone or tablet](#stream-to-a-phone-or-tablet)
- [Logs and problem reports](#logs-and-problem-reports)
- [App settings](#app-settings)
- [Update](#update)
- [Uninstall MetalSharp](#uninstall-metalsharp)

## Builds and runtimes

MetalSharp comes as two downloads. Both run on MetalSharp Wine 16.0.

| Build | File | Runs x86 games with | Needs |
| --- | --- | --- | --- |
| x86_64 | `MetalSharp-<version>-arm64.dmg` | Rosetta 2 | macOS 15 or newer, about 4 GB free |
| Arm64 with FEX | `MetalSharp-<version>-arm64-FEX.dmg` | FEX, without Rosetta | macOS 15 or newer (macOS 26.4 or newer for 32-bit games), about 6 GB free |

Each build starts on its own runtime. Either build can also set up the other runtime and switch between the two (see [Switch runtime](#switch-runtime)).

## Install

1. Get MetalSharp one of two ways:
   - Download a DMG from [Releases](https://github.com/metalsharp/MetalSharp/releases) and drag MetalSharp into `/Applications`.
   - Run `brew install --cask metalsharp/tap/metalsharp-x86_64` for the x86_64 build or `brew install --cask metalsharp/tap/metalsharp-fex` for the FEX build. `metalsharp/tap/metalsharp` installs the build your Mac already uses.
2. Open MetalSharp. If macOS blocks it, go to **System Settings > Privacy & Security** and click **Open Anyway**.
3. Let the setup wizard install the runtime. Homebrew is not required.
4. On the **Steam** page, click **Start Steam** and sign in.
5. Install a Windows game in Steam.

macOS may ask for access to Documents and external drives. Games keep saves in Documents, and Steam libraries can live on external drives.

If Windows Steam is missing, open **Settings > Integrations** and click **Install Steam**, or click **Run Setup Wizard**.

## Switch runtime

The **FEX | x86_64** switch is in the header, right of the search field.

1. Click the runtime you want.
2. Confirm. MetalSharp closes Steam and any running games first.
3. If that runtime is not on this Mac yet, MetalSharp downloads it (about 1.5 GB) and sets it up.

Your Steam login, games, saves and prefixes carry over. The first start of each prefix after a switch takes a few seconds longer.

To remove a runtime you do not use, open **Settings > Advanced > Danger Zone** and click **Uninstall FEX** or **Uninstall x86_64**. Your prefixes, games and settings stay.

## Find your way around

| Where | What it is |
| --- | --- |
| Sidebar | One page per store: Steam, Ubisoft, Battle.net, Rockstar, GOG, Epic Games, Game Jolt, Windows Programs. **Logs** is here too. |
| Header | The page's launcher button (for example **Start Steam**), search, the runtime switch, the theme menu and **Settings**. |
| Gear beside the launcher button | **Fix Steam** on the Steam page. **Uninstall …** on the other launcher pages. |
| Hero | The selected game, with its graphics menu, **Play**, and the game settings gear. |
| Footer | **Stream**, and the update status. A light runs along its top edge while a game starts or something installs. |

**Play** shows the spinning MetalSharp mark and **Loading…** from the click until the game has a window of its own. The theme menu's newest themes are **Ocean**, **Honey** and **Neon**.

The library has two layouts. Pick one in **Settings > General > Library Layout**.

- **Steam Deck** shows the selected game with a dock of games. **View collection** opens every game.
- **Grid** shows every game.

Keyboard shortcuts:

| Keys | Action |
| --- | --- |
| Left / Right, or A / D | Previous or next card |
| Up / Down, or W / S | Move a dock's worth of cards |
| Home / End | First or last card |
| Enter | Play the selected game |
| Shift+Left / Shift+Right, or Shift+A / Shift+D | Move the selected card |
| Escape | Close the open menu |
| <kbd>⌘</kbd><kbd>,</kbd> | Open Settings |
| <kbd>⌘</kbd><kbd>⌥</kbd><kbd>Q</kbd> | Force quit running games |

The card shortcuts work in the Steam Deck layout.

The selected card's **[...]** menu sets its card art and hero art, moves the card left or right, and resets the order.

## Use a gamepad

All of MetalSharp works with a PlayStation, Xbox or other controller that macOS knows as a gamepad, over USB or Bluetooth. A white ring shows where you are. It appears at the first press and goes when you use the mouse or the keyboard.

| PlayStation | Xbox | Action |
| --- | --- | --- |
| D-pad or left stick | D-pad or left stick | Move the ring; left and right turn the selected game's cards and move sliders |
| Right stick | Right stick | Scroll |
| Cross | A | Select; on the selected game's card, play |
| Circle | B | Back: closes what is open |
| L1 / R1 | LB / RB | Previous or next page, or tab in the settings |
| Square | X | The selected game's settings |
| Triangle | Y | Switch between the Steam Deck layout and the collection |
| Options | Menu | Open Settings |
| Create / Share | View | Show or hide the sidebar |

A Steam Controller, a Nintendo Switch Pro Controller and Joy-Cons work the same way.

In a text field, Cross or A opens a keyboard on the screen. There Square or X deletes, Triangle or Y is the space bar, L1 or R1 is shift, and Circle or B closes it.

While a game runs, the gamepad is the game's. In a VR headset's home, press both sticks to use it in MetalSharp, and again to give it back. Signing in to a store on its web page still needs a keyboard.

## Play a Steam game

1. Open the **Steam** page and click **Start Steam**.
2. Select a game.
3. Click **Play**.

MetalSharp picks a graphics lane for the game. If the game does not run well, pick another lane from the graphics menu beside **Play** and try again. Tested picks are in [Supported Games](games-supported.md).

Other things you can do:

- **Stop a game.** Click **Stop**, or press <kbd>⌘</kbd><kbd>⌥</kbd><kbd>Q</kbd>.
- **Play without the Steam client.** Turn on **Game Settings > Runtime > Steam emulator**. It puts Goldberg's Steam API in the game's folder, for that game only.
- **Play a game with Easy Anti-Cheat (FEX runtime).** Start Steam and stay signed in. Turn on **Game Settings > Runtime > EAC**, then click **Play**. The game runs on MetalSharp Wine's Linux engine. The first launch takes a minute or two. This only helps games whose anti-cheat supports Linux.
- **Play in VR.** Pick the **MetalVR** lane. The game's settings then have a **Headset** tab with a guided **Setup**. Click **Start VR Server** on the hero before you click **Play**. After an update of MetalSharp, an installed MetalVR that is older than the one MetalSharp comes with is updated by itself: in the background once MetalSharp is open, or when you start the VR server. A file named `~/.metalsharp/metalvr/keep-installed` keeps the installed one as it is.
- **Start games from inside the headset.** While the VR server runs and no VR game does, the headset shows MetalSharp. Point a controller at it and pull the trigger to click, push the thumbstick to scroll, press B or Y to go back. A [gamepad](#use-a-gamepad) works too.
- **Play other games in the headset.** Steam's window and a game that is not for VR get a screen of their own beside MetalSharp's. Pull the trigger on the glowing bar under a screen and move it to another place; the others make room. Play with a gamepad, or the Mac's mouse and keyboard. This needs a MetalSharp Wine newer than 16.0.
- **Fix Steam.** Click the gear beside **Start Steam** and choose **Fix Steam**.

## Graphics lanes

A lane is the graphics engine a game runs on. Each runtime offers its own list.

| Lane | What it runs | x86_64 runtime | FEX runtime |
| --- | --- | --- | --- |
| D3DMetal | Direct3D 10, 11 and 12 through Apple's D3DMetal | Yes | macOS 27 and later |
| Mullion (DXMT) | Direct3D 10, 11 and 12 on Metal | Yes | Yes |
| VKD3D / DXVK | Direct3D 12 down to Direct3D 3, through Vulkan | Yes | Yes |
| OpenGL | Wine's own Direct3D over OpenGL, on Metal through WineMetalGL | Yes | Yes |
| MetalVR | Mullion with a VR headset | Yes | Yes |

On the FEX runtime D3DMetal is for 64-bit games, and no game starts on it unless you pick it. Below macOS 27, a game saved on D3DMetal runs on VKD3D / DXVK there.

The [README](../README.md#graphics-routes) has more detail on each lane.

## Play games from other stores

Every store works the same way:

1. Open the store's page in the sidebar.
2. Click the launcher button in the header to install the launcher.
3. Pick where its games go (see [Where games go](#where-games-go)).
4. Start the launcher, sign in, and install a game.
5. Select the game in MetalSharp, pick a graphics lane if you want, and click **Play**.

MetalSharp starts the launcher for you if it is not running when you click **Play**.

| Store | Header button | Wine prefix |
| --- | --- | --- |
| Ubisoft Connect | **Install** / **Launch** / **Stop** | `~/.metalsharp/prefix-ubisoft` |
| Battle.net | **Install** / **Launch** / **Stop** | `~/.metalsharp/prefix-battlenet` |
| Rockstar Games Launcher | **Install** / **Launch** / **Stop** | `~/.metalsharp/prefix-steam`, shared with Steam |
| Epic Games | **Install** / **Run** / **Stop** | `~/.metalsharp/prefix-epiclauncher` |
| GOG | **Create Prefix**, **Login**, **Sync Library** | Its own prefix |
| Game Jolt | **Browse Game Jolt** / **Back to Library** | None of its own |

Ubisoft Connect, Battle.net and the Rockstar Games Launcher themselves run on D3DMetal on the x86_64 runtime and on Mullion on the FEX runtime. Their games run on the lane you pick.

### Ubisoft Connect

See the [Ubisoft Connect guide](ubisoft-connect.md).

### Battle.net

- When Blizzard's installer asks, keep the Battle.net app in its default `C:` folder.
- Install games to drive `Y:` inside Battle.net.
- Sign in to Battle.net before you click **Play** on a game.
- **Stop** shuts down Battle.net and its games.

### Rockstar Games Launcher

- Set up Steam in MetalSharp first. The launcher lives in the Steam prefix.
- Keep the default install location for the launcher itself.
- Install games to drive `R:` inside the launcher.
- **Stop** ends only the launcher, its helpers and the games it installed. Steam and your Steam games keep running.
- Rockstar games you own on Steam stay on the Steam page.

### Epic Games

1. Click **Install Epic Games** and pick where games go. MetalSharp runs Epic's installer and makes drive `Y:` the launcher's default install folder.
2. Click **Run Epic Games** and sign in.
3. Install a game in the launcher. It shows up on the **Epic Games** page.
4. Select the game and click **Play**.

- Both runtimes share the Epic prefix, so you sign in and install games once.
- **Easy Anti-Cheat (FEX runtime).** Turn on the game's **Game Settings > Runtime > EAC** switch. The game runs on MetalSharp Wine's Linux engine, signed in through the launcher.

### GOG

1. On the **GOG** page, click **Create Prefix**.
2. Click **Login** and sign in to GOG.
3. Click **Sync Library** to list your games.
4. Install a game from the Collection view, then click **Play**.

### Game Jolt

1. On the **Game Jolt** page, click **Browse Game Jolt**.
2. Download a game in the browser.
3. Click **Back to Library**. The game is on the page, with its name and art from Game Jolt.
4. Select it and click **Play**.

## Run a Windows program

1. Open the **Windows Programs** page.
2. Click **Install Program**.
3. Pick an `.exe` or `.msi`.

- A setup or installer runs straight away. What it installs is added to the page when it exits.
- Any other program is added to the page as it is.

To change a program:

| To do this | Go to |
| --- | --- |
| Rename it | **Game Settings > Presentation > Name** |
| Start a different executable | **Game Settings > Runtime > Launch executable** |
| Pass launch arguments | **Game Settings > Advanced > Launch arguments** |
| Change its cover | **Tools > Change Image** on its Collection card (JPEG, PNG or WebP) |
| Take it off the page | **Game Settings > Uninstall > Remove from Library**. Its files stay on disk. |

### HoYoPlay and other launchers without a page of their own

A launcher that has no page in MetalSharp installs like any Windows program: download its Windows installer (HoYoPlay's, for one) and pick it with **Install Program**. The launcher is then on the **Windows Programs** page, and installs and starts its games itself.

- MetalSharp does not get around a game's anti-cheat. A game whose anti-cheat refuses Wine does not start this way either.
- A mod manager for such a game (XXMI Launcher, for one) has to run in the same Wine prefix as the game. Start the launcher once, then use **Game Settings > Advanced > Wine tools > Run a program…** on the launcher's entry and pick the mod manager's `.exe`. Mods are against some games' terms: that is between you and the game.

## Where games go

When you install a launcher or set up GOG, MetalSharp asks whether games go on this Mac or on an external drive. Each launcher gets its own folder.

| Launcher | Folder | In the launcher |
| --- | --- | --- |
| Ubisoft Connect | `MetalSharp Ubisoft Games` | Drive `Y:` |
| Battle.net | `MetalSharp Battle.net Games` | Drive `Y:` |
| Rockstar Games Launcher | `MetalSharp Rockstar Games` | Drive `R:` |
| Epic Games | `MetalSharp Epic Games` | Drive `Y:`, the default install folder |
| GOG | `MetalSharp GOG Games` | Each game in its own folder |

- On this Mac, the folders are in `~/Games`.
- On an external drive, they are at the top of the drive, for example `/Volumes/MyDrive/MetalSharp GOG Games`.
- Network shares, Time Machine disks and read-only drives are not offered.
- GOG and Epic Games install into their folder by default.
- In Battle.net and the Rockstar Games Launcher, choose the drive letter yourself when you install a game.
- If you already use that drive letter for a folder of your own, MetalSharp leaves it alone and uses another letter.
- If the drive is unplugged, games on it will not start. Plug it in and start the launcher again.
- Changing the location only affects new installs. Nothing is moved.

## Uninstall a launcher

1. Open the launcher's page.
2. Click the gear beside the launcher button and choose **Uninstall …**.
3. To delete the games too, tick **Also delete the games folder and every game in it**.
4. Click **Uninstall**.

MetalSharp stops the launcher and its games first. If something will not stop, nothing is removed. Quit it and try again.

| Launcher | What is removed | What stays |
| --- | --- | --- |
| Ubisoft Connect | The launcher and its Wine prefix | The games folder, unless you tick the box |
| Battle.net | The launcher and its Wine prefix | The games folder, unless you tick the box |
| Rockstar Games Launcher | The launcher, from the Steam prefix | Steam, and Rockstar games you own on Steam |
| GOG | The GOG prefix | Your GOG sign-in |
| Epic Games | The launcher, its Wine prefix and its sign-in | The games folder, unless you tick the box |

Games installed outside the launcher's own games folder are never deleted.

## Game settings

Click the gear on the hero, or the gear on a Collection card, to open the selected game's settings. Changes apply when the game next starts.

Some rows only show for certain games, stores or runtimes.

### Graphics

| Setting | What it does |
| --- | --- |
| msync | Faster synchronization. Applies to every game. |
| MetalFX | Renders below the display's resolution and upscales: **1.5×**, **1.75×**, **2×** or **Off**. Applies to every game. |
| x87 acceleration | Speeds up old x87 floating point under Rosetta. x86_64 runtime only. |
| MoltenVK ray tracing | Ray tracing on the VKD3D / DXVK lane. FEX runtime only. |
| Metal Reflex | Cuts the delay between your input and the picture, on Mullion and on the VKD3D / DXVK lane, as NVIDIA Reflex does: each frame starts as late as it can and still be on time. **Game** leaves it to the game's own Reflex setting, **On** turns it on for any game, **Boost** also keeps the game's threads at the highest priority, **Off** hides it from the game. Shown when the installed runtime has it. |
| CrossArchitecture | Runs the game's x86 code in Apple's CrossArchitecture instead of FEX, for a game that crashes or runs badly on FEX. 64-bit games only. FEX runtime on macOS 27 or later. |
| RTX Remix | For a Direct3D 9 game with NVIDIA's RTX Remix added to its folder. Turns on the ray tracing Remix needs. Off by default, experimental, and not available on LinuxHost. See [RTX Remix](#rtx-remix). |
| D3DMetal cache | For stutter that comes back at every launch on the D3DMetal lane. **Pipelines** keeps the pipelines the game compiled, up to 10 GB, on macOS 26 or later. **Metal 8 GB** gives Metal's own shader cache 8 GB instead of 1, for large games. It needs macOS 27.2 or later and a MetalSharp Wine later than 16.0, and is not shown without them. Off by default, experimental, and not available on LinuxHost. |
| OpenGL renderer | **WineMetalGL** or **Zink**, for this game. |
| Vulkan renderer | **MoltenVK** or **KosmicKrisp**, for this game. KosmicKrisp needs macOS 26 or newer. |
| Mullion | Switches for the Mullion lane, for this game: **Memory saver**, **Keep memory ready while idle** and **Detailed log**. Each one is a variable in **Advanced > Environment variables**. |

#### RTX Remix

[RTX Remix](https://github.com/NVIDIAGameWorks/rtx-remix) is NVIDIA's path tracer for old Direct3D 9 games. MetalSharp does not include it: you add it to a game yourself.

1. Download the RTX Remix release for x86 games.
2. Copy its files into the folder that holds the game's program. For a 32-bit game, that is `d3d9.dll` with the `.trex` and `.trex_arm64` folders beside it. Finder hides names that start with a dot: press **Cmd+Shift+.** to show them.
3. Turn on **Game settings > Graphics > RTX Remix** for the game. Leave **Vulkan renderer** on **MoltenVK**.
4. Start the game. The first start takes longer while the shaders compile.

- It works with any graphics lane: the game uses Remix's `d3d9.dll` instead of the lane's.
- Not every Direct3D 9 game works with Remix. Games that draw with shaders of their own often need a mod made for them.
- NVIDIA's DLSS Ray Reconstruction runs on Apple's MetalFX, with a MetalSharp Wine newer than 16.0. With an older one Remix uses its own upscaler and denoiser.
- Remix's sparse rendering, which traces only part of the pixels each frame, is off, also in games that turn it on themselves, such as Portal with RTX. `RTX_SPARSE_RENDERING_ENABLE=1` in the game's launch options turns it on: about 12% faster, with what is behind glass smeared where the picture moves.
- `METALSHARP_DLSS_SCALE=ultra_performance` in the game's launch options has Remix render at a third of the screen's width (640x360 for 1080p) instead of half: in a test room behind glass, frames took about half the time, a little softer.
- Leave **Ray Reconstruction** on in Remix's menu while DLSS is chosen. Without it Remix renders at full resolution, which is much slower.
- Remix writes its logs to `rtx-remix/logs` beside the game.
- A game with Remix in its folder uses its own `dxvk.conf`, not the lane's. On the FEX runtime it also runs without Steam's overlay, which crashes Remix there.
- To go back, turn the setting off and remove Remix's files from the game's folder.

### Runtime

| Setting | What it does |
| --- | --- |
| Metal HUD | Shows Apple's performance HUD over the game. **Metrics** picks what it shows. |
| Launch executable | The program MetalSharp starts for the game. Click **Choose EXE** to pick another. Available on every store page, including Windows Programs and Game Jolt. A Game Jolt game that is a Mac app has none to choose. |
| Steam emulator | Starts a Steam game without the Steam client. Steam page only. |
| EAC | Runs a game with Easy Anti-Cheat on the Linux engine. FEX runtime only. |
| Controller input | The controller API the game is given: **Off**, **XInput** or **DInput**. x86_64 runtime only. On the FEX runtime, controllers work without it. |

### Advanced

| Setting | What it does |
| --- | --- |
| Standalone app | **Pack as .app** puts the game in Applications as its own app. **Remove .app** takes it away. |
| Report a problem | **Make report** puts a zip of logs on the Desktop (see [Logs and problem reports](#logs-and-problem-reports)). |
| Launch arguments | Options for the game, such as `-dx11 -windowed`, passed at each start. Quotes keep spaces in an argument: `"-path C:\My Games"`. For every store's games and for Windows programs. Leave out Steam's `%command%`. |
| Environment variables | The game's variables, each with **Edit** and **Remove**. To add some, type `NAME=value`, separated by spaces, and click **Add**. `-NAME` removes one at launch. **Copy all** copies the list as text. See [Environment Variables](environment-variables.md) for what each lane and FEX accept. |
| Mod loader | Finds the mod loader in the game's folder (BepInEx, MelonLoader, UE4SS, an ASI loader, a script extender) and has the game load it. Put the loader in the folder first; **Open Folder** shows it. |
| DLL overrides | For the game's executable: `name=n`, `b`, `n,b`, `b,n` or `d`. |
| Windows version | The Windows version Wine reports to the game. |
| CPU cores | How many processor cores the game sees, where MetalSharp starts the game itself. |
| Low priority | Runs the game at a lower priority so the Mac stays responsive. |
| Display log | Adds window, fullscreen, focus and display mode changes to the game's launch log. |

**Wine tools** opens Wine's own tools in the Wine prefix the game last started in. The game has to have been started once.

| Button | Opens |
| --- | --- |
| **Run a program…** | A Windows program of yours (`.exe`, `.msi`, `.bat`, `.cmd`) in that prefix: a mod manager, a trainer, a configuration tool |
| **Wine configuration** | `winecfg`: Windows version, libraries, drives, audio |
| **Registry editor** | `regedit` |
| **Task manager** | The prefix's running programs, to end one that hangs |
| **Command prompt** | `cmd` in a console window |
| **Control panel** | Game controllers, internet settings |
| **Installed programs** | Wine's uninstaller: remove what an installer added |

### Presentation

| Setting | What it does |
| --- | --- |
| Name | Renames a Windows program or Game Jolt game. |
| Display mode | **Game default**, **Windowed** or **Fullscreen**. |
| Resolution | **Game default**, **720p**, **1080p**, **1440p** or **4K**. |
| Custom resolution | Any other size, typed as width and height, such as `1600x900` (320x200 to 16384x16384). One larger than the display is fitted to it. |
| Limit framerate | **30**, **60** or **Off**, where the game's lane supports it. |
| High resolution (Retina) | **Default**, **On** or **Off**. Available on every store page, including Steam. |
| Favorite | Puts the game first on its store page. |
| Hide from library | Takes the game off its store page (see [Hide a game](#hide-a-game)). |

Notes on **High resolution (Retina)**:

- **Default** follows the app-wide setting, **Settings > General > High Resolution (Retina)**.
- Wine keeps one Retina mode for as long as it runs in a prefix.
- A Steam game whose setting differs from the one Wine Steam is running with makes Wine Steam restart when you click **Play**.
- If another game is running in Steam at that moment, MetalSharp asks you to quit it first.
- A game started from a launcher that is already running keeps the launcher's Retina mode.

### Storage

How much room the game's shader caches take, with a **Remove Shader Cache** button for each graphics lane: **D3DMetal**, **Mullion**, **VKD3D / DXVK** and **OpenGL**.

- Removing a cache can help when a game draws wrongly or crashes after an update. The game makes its shaders again as it runs, so it can stutter or load slower the first time.
- Only this game's caches are removed. Saves and settings stay.
- Quit the game first. The buttons do nothing while it runs.
- If you moved a cache yourself with an environment variable, such as `MULLION_SHADER_CACHE_PATH`, MetalSharp leaves that folder alone.
- Programs of different games that have the same file name, such as `Launcher.exe`, share part of their caches. The other game makes its part again too.
- OpenGL's translated shaders, and Zink's and KosmicKrisp's caches, are shared by all games and stay.

### Uninstall

GOG games, Game Jolt games and Windows programs have an **Uninstall** tab.

- **GOG:** deletes the game's folder. Saves, settings and your GOG library stay.
- **Game Jolt:** removes the game's Game Jolt folder.
- **Windows program:** **Remove from Library** stops listing it. Its files, saves and settings stay on disk.

## Hide a game

1. Open the game's settings.
2. Go to **Presentation**.
3. Turn on **Hide from library**.

The game leaves its store page. This works on every store page.

To see hidden games again:

1. Open **Settings > General**.
2. Under **Library & display**, turn on **Show hidden games**. The row says how many games are hidden.
3. To bring a game back for good, open its settings and turn **Hide from library** off.

## Stream to a phone or tablet

MetalSharp streams games with [Sunshine](https://github.com/LizardByte/Sunshine) on the Mac and [Moonlight](https://moonlight-stream.org) on the device.

1. Click **Stream** in the footer.
2. Click **Install Sunshine**, then **Start Streaming Host**.
3. Install Moonlight on the device ([App Store](https://apps.apple.com/app/moonlight-game-streaming/id1000551566), [Google Play](https://play.google.com/store/apps/details?id=com.limelight)).
4. Put the device on the same Wi-Fi network as the Mac.
5. Start your game in MetalSharp.
6. In Moonlight, tap your Mac. It shows a 4-digit PIN.
7. Enter the PIN in MetalSharp and click **Pair Device**.
8. Tap the game in Moonlight.

Good to know:

- Sunshine on macOS is experimental. A gamepad connected to the phone reaches the game only with Sunshine's own Virtual HID Broker, a paid add-on from Sunshine's makers that MetalSharp does not install; without it, use Moonlight's touch controls. A gamepad connected to the Mac works as always.
- macOS asks for **Screen Recording** permission the first time you stream. Approve it.
- Ports 47984–48010 must be reachable between the two devices.
- **Unpair all devices** removes every paired device.

## Logs and problem reports

### Report a problem

1. Open the game's settings and go to **Advanced**.
2. Click **Make report**.
3. Attach the zip from your Desktop to an issue on [GitHub](https://github.com/metalsharp/MetalSharp/issues).

Nothing is sent anywhere. The zip holds:

- MetalSharp's logs from today and yesterday.
- The game's five newest launch logs. This includes Game Jolt games and Windows programs.
- The game's Mullion logs.
- The newest launch log of the launcher the game runs in.
- The three newest crash reports.
- The game's settings and the Mac's details.

Your Mac user name is left out of the logs.

### Where logs are

| Path | What it holds |
| --- | --- |
| `~/.metalsharp/logs/` | MetalSharp's log for each day |
| `~/.metalsharp/logs/launches/` | One log per game launch |

A launch log's name ends with the game's name, for example `…-1245620-vkd3d-ELDEN-RING.log`. A launcher's own log is named for what it is, for example `…-dxmt-Steam-client.log`.

Each launch log lists the Mac, the versions in use, the graphics lane, how the game was started, Wine's errors, and how the game ended.

### The Logs page

**Logs** in the sidebar has three tabs:

- **Live:** the live log stream.
- **Crash Reports:** recent crash reports.
- **Log Files:** recent log files.

**Open Logs** opens the logs folder in Finder.

## App settings

Open **Settings** from the header, or press <kbd>⌘</kbd><kbd>,</kbd>.

| Page | What is there |
| --- | --- |
| General | Device name, language, **Library Layout**, window size, **Low Performance Mode**, **Show hidden games**, **Liquid Glass** and **Glass Transparency**, **High Resolution (Retina)** |
| Integrations | **Steam Web API Key**, Wine Steam and Mac Steam start and stop, **Discord** |
| Storage | **Open Logs**, **Open Data**, **Data Location**, and the shader caches |
| Updates | The installed version, **Check Now**, and **Download & Install** |
| Advanced | **Restart Backend**, **Developer Tools**, **Data Access Check**, and the **Danger Zone** |

Things worth knowing:

- **Steam Web API Key** loads your full Steam library. Without a key, only installed games are shown.
- **Data Location** moves MetalSharp's data to an external drive, or back to this Mac. The drive then needs to be connected to use MetalSharp.
- **Cache** has one row per graphics engine, each with its own **Clear**. Games on an external drive keep their shader caches on that drive, next to the game, and **Clear** removes those too while the drive is connected. Mullion's **Clear** asks before it also clears the Metal cache that every Mullion game shares.
- **Discord > Show the game I'm playing** puts the game's name, artwork and play time on your Discord profile while the Discord app is running. It is off until you turn it on. With several games running, it shows the one started last. It leaves out games you hid. Discord's own activity settings still decide who sees it.
- **Liquid Glass** needs macOS 26 or newer. **Low Performance Mode** turns it off.
- **Danger Zone** has **Force Kill Processes**, the runtime uninstall buttons, **Delete Wine Steam** and **Uninstall MetalSharp**.
- **Delete Wine Steam** removes the Windows Steam client. Installed games and saves stay.

## Update

1. When an update is available, click **Download & Install** in the banner, or in **Settings > Updates**.
2. If the update comes in two builds, pick the one for this Mac.
3. Confirm. MetalSharp closes, updates and opens again on its own.

- **What's New** shows the release notes first.
- Do not close MetalSharp while an update is running.
- On the Arm64 with FEX build, **Settings > Updates > Switch build** offers the x86_64 build of the same version.

## Uninstall MetalSharp

1. Open **Settings > Advanced**.
2. Under **Danger Zone**, click **Uninstall MetalSharp**.
3. Confirm.

This permanently deletes MetalSharp's Wine prefixes, bottles, Steam installation, both runtimes, shader caches and settings, then moves the app to the Trash.
