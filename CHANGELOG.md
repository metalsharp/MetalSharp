# Changelog

## v1.15.0 — 2026-12-19

MetalSharp 1.15.0 runs on [MetalSharp Wine 17.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v17.0) on both runtimes: DOOM Eternal with DLSS and ray tracing, RTX Remix games, Direct3D 9 on Mullion, Metal Reflex and more gamepads. The app can be used with a gamepad and from inside a VR headset, and has new settings for each game.

### Added

- **A gamepad works all of MetalSharp** (#919, #920) — PlayStation, Xbox, Nintendo, 8BitDo and Steam Controller gamepads move a white ring over everything that can be pressed. Text fields open an on-screen keyboard, and files are chosen in MetalSharp's own file chooser.
- **MetalSharp's window in the VR headset** (#919) — while the VR server runs, the controllers point and click on MetalSharp in the headset's home, so games start without taking the headset off.
- **Loading animations** (#920) — Play shows the spinning MetalSharp mark and "Loading…" until the game has a window. A light runs along the footer while a game starts or something installs.
- **Metal Reflex** (#920) — Game Settings > Graphics: Game, On, Boost or Off, where the installed Wine has it.
- **Mod loader** (#920) — Game Settings > Advanced finds BepInEx, MelonLoader, UE4SS, an ASI loader or a script extender in the game's folder and has the game load it.
- **Wine tools** (#920) — Game Settings > Advanced: Wine configuration, registry editor, task manager, command prompt, control panel, installed programs and **Run a program…**, each in the game's prefix.
- **Favorite** (#920) — Game Settings > Presentation puts a game first on its store page.
- **Three themes** (#920) — Ocean, Honey and Neon.
- **D3DMetal cache setting for each game** (#916) — Game Settings chooses between the pipeline cache's modes. Game Settings > Storage counts its files, and **Remove Shader Cache** deletes them.
- **RTX Remix setting for each game** (#917) — off by default. Games with Remix in their folder start the right program, run without Steam's overlay on the FEX runtime, and keep their own DXVK settings.
- **Quake II RTX** (#918) — dynamic resolution on the VKD3D and DXVK lanes.
- **Dune: Awakening sets itself up** (#921 by Apo-K, #923) — MetalSharp starts `DuneSandbox.exe` with the game's own `-nobattleye` option, and on D3DMetal turns Nanite and frame generation off in the game's `Engine.ini`.

### Changed

- **MetalSharp Wine 16.0 → 17.0** (#925) — both builds carry and download [MetalSharp Wine 17.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v17.0).
- **MetalVR 0.3.0 → 0.4.0** (#923), and **an installed MetalVR updates itself** (#924) — an older one is replaced after MetalSharp updates, in the background or when the VR server starts. A file `~/.metalsharp/metalvr/keep-installed` keeps the installed one.
- **Less memory** (#920) — only the chosen language's texts are read into memory.
- **A Wine put into `~/.metalsharp/runtime` by hand stays** (#919) when a note beside it names the bundled one it replaced.
- **Releases upload one file at a time** (#913, #914), each checked and retried, and publish when every file is there.

### Fixed

- **GPTK 3.0's D3DMetal below macOS 27** (#922, #923) — a game that the Steam client started could run on GPTK 4.0 beta 4. `launch.env` now always names D3DMetal's folder.
- **BattlEye's programs are not taken for a game** (#923) by the executable search.
- **Quest setup** (#919) — SteamVR's "Fail 461", the toast that asks to trust a headset, and the Screen Recording request, which is gone.

## v1.14.0 — 2026-12-15

MetalSharp 1.14.0 runs on [MetalSharp Wine 16.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v16.0) on both runtimes. Games no longer hang or crash in CrossArchitecture the way they did in 1.13.0, Diablo II: Resurrected signs in when you start it from MetalSharp, every store's games take launch arguments and a resolution of your own, and an update that was not installed no longer locks you out.

### Added

- **Launch arguments for every store's games** (#911) — Game Settings > Advanced > **Launch arguments** was only there for Windows programs. Steam, GOG, Epic Games, Battle.net, Ubisoft, Rockstar and Game Jolt games have it now.
- **Custom resolution** (#911) — Game Settings > Presentation takes any size from 320x200 to 16384x16384 besides the presets. A size larger than the display is fitted to it.
- **Scroll bars in the library** (#911) — the Collection grid and the Windows Programs, GOG and Game Jolt pages have a scroll bar you can drag.
- **D3DMetal pipeline cache, as an experiment** — the environment variable `METALSHARP_PIPELINE_CACHE=1` keeps a D3DMetal game's Metal pipelines from one launch to the next, on macOS 26 and later. It is off by default. By tlzxsun, with MetalSharp Wine 16.0.

### Changed

- **MetalSharp Wine 15.5 → 16.0** — both builds carry and download [MetalSharp Wine 16.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v16.0) (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`). Its release notes have the full list.
- **Battle.net starts its own games** (#909) — Play asks the Battle.net client to start the game, as its own Play button does, and waits up to a minute for you to be signed in. Betas, test versions and WoW Classic Era are still started directly.

### Fixed

- **Diablo II: Resurrected signs in** (#909) — started from MetalSharp, it said "Cannot Connect to Server". Other Battle.net games that need the client's sign-in should be fixed too.
- **"Migration failed" after an update that was not installed** (#910) — the older version stopped there at every launch. It now starts as before and says that the update was not installed.
- **AION 2 starts without Steam's overlay** (#908) — its anti-cheat closed the game about a minute in for a player whose game had the overlay loaded, even with it turned off in Steam.
- **CrossArchitecture** — with MetalSharp Wine 16.0, games no longer hang when a thread is suspended, lose track of errors they handle, run old copies of code they rewrote, or crash when they read a DLL as data. Phantom Blade Zero starts with it on.
- **Stella Sora's menu is no longer black** on D3DMetal on the FEX runtime, and **videos have the right colors** on FEX instead of green and yellow stripes — with MetalSharp Wine 16.0.
- **32-bit games start on FEX after switching from the x86_64 runtime** — with MetalSharp Wine 16.0.
- **Minecraft with the Create mod** no longer waits for the GPU in every frame — with MetalSharp Wine 16.0's WineMetalGL. By pparanoiidd.

## v1.13.0 — 2026-12-15

MetalSharp 1.13.0 runs on [MetalSharp Wine 15.5](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v15.5) on both runtimes. Games on the FEX runtime can run in Apple's CrossArchitecture instead, the Steam installer and BeamNG.drive no longer freeze, VRChat with Easy Anti-Cheat gets into its worlds, and each environment variable of a game has its own row in Game Settings.

### Added

- **CrossArchitecture, in place of FEX** (#904) — Game Settings > Graphics has a **CrossArchitecture** switch for each game. It runs the game's x86 code in Apple's own translator, from Game Porting Toolkit 4.0 beta 4, instead of FEX, on every graphics lane. It is off until you turn it on, applies at the game's next start, and is for 64-bit games on the FEX runtime with macOS 27 and later. It is not offered for VR games or on LinuxHost. If it can't be loaded, the game runs on FEX.
- **Environment variables one by one** (#899) — Game Settings > Advanced > **Environment variables** lists each saved variable in its own row, with **Edit** and **Remove**, and **Copy all** for the whole list. Text the backend refuses stays in the field, and nothing is saved.

### Changed

- **MetalSharp Wine 15.0 → 15.5** — both builds carry and download [MetalSharp Wine 15.5](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v15.5) (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`). Its release notes have the full list. On both runtimes:
  - **BeamNG.drive** no longer freezes itself and Steam as it starts. Wine's check of a large folder for changes held up every program.
  - **VRChat** no longer crashes when you enter a world, and with the EAC switch on it no longer stops at a black window.
  - **Mullion** `744b3941`, everything up to Mullion 0.5.1: Direct3D 12 games compile several pipelines at once while they draw, borderless full screen fills Retina displays, and Alt+Enter switches full screen. Games may compile their shaders once more, so expect some stutter the first time.
  - **MetalVulkan 13.0:** faster ray tracing with many fixes, and H.265 and AV1 video for Vulkan programs.
- **Vulkan on the x86_64 runtime is MetalVulkan's everywhere** (#901) — programs run outside a graphics lane, the Steam install among them, still pointed at Homebrew's MoltenVK. They use the one in MetalSharp Wine, and setup no longer suggests installing Homebrew's.

### Fixed

- **The Steam installer no longer freezes when you click Next** — with MetalSharp Wine 15.5.
- **The Steam install notices a closed installer** (#903) — closing SteamSetup before it had installed anything left MetalSharp waiting for up to five minutes, and another try did nothing until then. The wait now ends a few seconds after it closes.
- **Setting up FEX right after switching to it** (#902) — setup could fail with "this MetalSharp does not carry MetalSharp-Wine.app", although the runtime had just been downloaded and was whole.
- **The mouse, keyboard and controllers work right after switching runtimes** — with MetalSharp Wine 15.5. The first start after a switch could come up without them.
- **AION 2 starts further** — on FEX it no longer crashes a few seconds in, though its anti-cheat still closes it after that. On the x86_64 runtime, the fault its anti-cheat checks for is reported as on Windows; this has not been tried with the game yet.

## v1.12.0 — 2026-12-12

MetalSharp 1.12.0 runs on [MetalSharp Wine 15.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v15.0) on both runtimes. 5K, Retina and notched displays work properly, changing a game's resolution no longer changes the Mac's, frames are paced evenly at every refresh rate, and mouse and controller input is reworked. Your Discord profile can show the game you are playing, and setup recovers from a damaged MetalSharp Wine.

### Added

- **D3DMetal on the FEX runtime** — Apple's Game Porting Toolkit 4.0 beta 4 has an Arm64 D3DMetal, and MetalSharp Wine now runs it. On macOS 27 and later, 64-bit games have a **D3DMetal** lane in the menu next to Play. No game is moved to it: it is there to pick. A game with the **EAC** switch on, which runs on MetalSharp Wine's Linux engine, can use it too.
- **The game you are playing, on Discord** — **Settings > Integrations > Discord > Show the game I'm playing** puts the game's name, artwork and play time on your Discord profile, for games from every store page. It is off until you turn it on, and needs only the normal Discord app running on this Mac. A game you hid is not shown.
- **Remove one game's shader caches** — Game Settings has a **Storage** tab that shows what the game's caches take on D3DMetal, Mullion, VKD3D / DXVK and OpenGL, each with a **Remove Shader Cache** button. Other games' caches, saves and settings stay.

### Changed

- **MetalSharp Wine 14.0 → 15.0** — both builds carry and download [MetalSharp Wine 15.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v15.0) (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`). Its release notes have the full list. On both runtimes:
  - **Displays:** a game's resolution change is scaled instead of switching the whole Mac, every refresh rate is offered, the area beside a MacBook's camera is left out, and the Retina setting only applies to Retina displays.
  - **Frame pacing:** VSync and sync intervals follow the display the game is on, at its exact refresh rate, on every lane except D3DMetal, which is Apple's and paces itself.
  - **Mouse:** motion is no longer lost when a game locks, releases or recentres the cursor, the wheel moves one step per notch, and scrolling stops when your fingers leave the trackpad.
  - **Controllers:** many more work without setup, vibration lasts until the game stops it, triggers and sticks report their full resolution, and the Home button no longer opens Launchpad.
  - **Prefixes:** creating one no longer freezes when several programs start at once.
  - **Discord:** a game that supports Discord shows its own details through the Discord app on this Mac. Games with the EAC switch on do not have this yet.
  - **Graphics engines:** Mullion `a0a4ddfc`, with Phantom Blade Zero's upscaling fixed, faster Unreal shadows, and converted shaders that are still there after the Mac restarts; MetalVulkan 12.0 with later frame pacing work; WineMetalGL 4.8.0 and two later speedups for games like Minecraft; and KosmicKrisp and Zink from newer Mesa. DXVK compiles pipelines in the background, and games on it rebuild their shader cache once, so expect some stutter the first time. `DXVK_ASYNC=0` in a game's environment waits for pipelines as before.
  - **x86_64 runtime:** its D3DMetal is Game Porting Toolkit 4.0 beta 4's on macOS 27 and later, and still 3.0's below. It now has Zink and KosmicKrisp, so Game Settings' **OpenGL renderer** and **Vulkan renderer** work there too.
  - **FEX runtime:** 89 FEX changes for speed and correctness, among them AVX for 32-bit programs.
- **MetalVR 0.2.5 → 0.3.0** — a headset's Setup downloads and installs [MetalVR 0.3.0](https://github.com/metalsharp/MetalVR/releases/tag/v0.3.0), checked against its SHA-256. SteamVR games on a Quest stutter less and no longer flash an old view, clicking a VR game's window no longer slows the headset, and the HTC Vive Pro and its wands are recognised (its position tracking does not work yet). With MetalSharp Wine 15.0 it also plays VR games that draw with OpenGL, on WineMetalGL. With an older MetalVR installed, **Reinstall** in the **Headset** tab updates it.
- **One order for the graphics menu** — D3DMetal, Mullion, VKD3D / DXVK, OpenGL, MetalVR, on both runtimes. Which lane a game runs on does not change.
- **Mullion's switches are in Game Settings > Graphics** — Memory saver, Keep memory ready while idle and Detailed log were under Advanced.
- **Shader caches stay with the game** — a game on an external drive keeps its shader caches on that drive, in its own folder, instead of filling the Mac's. Caches it already has are moved the next time it starts, and **Settings > Storage > Cache** still measures and clears them. Apple's D3DMetal engine and Metal's own cache stay on the Mac.
- **Less work in the background** (#879, #880, #881, #882, #883, #884, by @Darkroom4364) — an idle backend no longer wakes about 100 times a second, the library reads its built-in rules once instead of once per installed game, the running-game and Steam checks share one process listing, and the window is drawn again only when something changed. Disk scans no longer run on the app's drawing thread.

### Fixed

- **Diablo II: Resurrected starts and plays on FEX again** — part of its loader is so large once translated that FEX gave up on it, and the game hung at a black window or ended as it started, on every graphics lane. FEX translates it now.
- **64-bit games on FEX get divide errors** — a game whose own code divides by zero was stopped. It now gets the error Windows gives it, and carries on if it handles it.
- **Setup recovers from a damaged MetalSharp Wine** (#887) — when the copy of MetalSharp Wine in MetalSharp.app has a missing or changed file, setup stopped at "MetalSharp Wine's signature did not verify" however often it was tried. It now downloads the same MetalSharp Wine release (about 1.5 GB) and installs that. A copy that goes wrong is made a second time another way. When it still can't be installed, the message and `logs/setup-metalsharp-wine.log` name the file and say what to do.
- **A failed MetalSharp Wine download says so** — it was reported as "the download is not a Wine runtime".

## v1.11.0 — 2026-12-06

MetalSharp 1.11.0 runs on [MetalSharp Wine 14.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v14.0) on both runtimes. On the FEX runtime the Battle.net setup gets past 25% and Microsoft's VC++ installers no longer hang, which had stopped prefix setup on 13.0. A game can be held to an aspect ratio, and video is decoded in hardware.

### Added

- **Hold a game to an aspect ratio** (#820) — Game Settings > Presentation > **Aspect ratio** (16:9, 16:10, 4:3 or 21:9) shows a game full screen in that shape, centered with black bars where the display has another. On a MacBook display, which is taller than 16:9 and has a camera housing, 16:9 keeps a game that was cut off or misplaced in full screen clear of both. It applies to Steam, GOG and Windows programs, which MetalSharp starts itself, and not in Windowed display mode or with a resolution chosen. It needs a MetalSharp Wine with the screen-covering virtual desktop (`WINEMAC_DESKTOP_FRAME=fullscreen`, `WINE_DESKTOP_SIZE`), which MetalSharp Wine 14.0 has; on an earlier one the game starts as before and the log says why. Saved as `aspectRatio` in the game's `/game-tuning`.

### Changed

- **MetalSharp Wine 13.0 → 14.0** — both builds carry and download [MetalSharp Wine 14.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v14.0) (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`). On the FEX runtime: the Battle.net setup gets past 25%, and Microsoft's VC++ 2022 installers no longer hang at "Updating session", which stopped prefix setup; both came with 13.0 and affected 32-bit programs. On both runtimes: video is decoded in hardware (H.264, HEVC, MPEG-2, JPEG and ProRes, through VideoToolbox), at about a quarter of the CPU time for 1080p H.264 and 4K HEVC; Mullion `9d73e8ae`, with which Diablo II Resurrected no longer takes a null pointer exception right after launch and Phantom Blade Zero's DLSS scaler is not made again each time its inputs change; MetalVulkan 8.1 on the VKD3D and DXVK lanes, where a draw after a partial clear no longer loses the device in Direct3D 9 games on DXVK; WineMetalGL 4.6.0; and MetalVR `9c76b0b3`, which identifies a Vive Pro's wands.

## v1.10.0 — 2026-12-06

MetalSharp 1.10.0 lets you hide games from their store pages, gives every game its own Retina setting on every store page, and adds **Choose EXE** to Windows programs and Game Jolt games. The whole app is now translated into 20 languages. Report a problem now finds the launch logs of Game Jolt games and Windows programs, and launch logs are named after the game. Both runtimes run on [MetalSharp Wine 13.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v13.0), which moves to Wine 12.0-rc1: Phantom Blade Zero no longer runs out of memory, a game no longer stops while DLSS starts, and GTA V Enhanced starts and plays.

### Added

- **Hide a game from its store page** — Game Settings > Presentation > **Hide from library** takes a game off its page, on every store page and in the Collection views, and the choice is saved. **Settings > General > Show hidden games** lists hidden games again (and says how many there are), where the same switch brings one back.
- **Choose EXE for Windows programs and Game Jolt games** — Game Settings > Runtime > **Launch executable** is now on the Windows Programs and Game Jolt pages, which did not have it. A Windows program's entry now takes the program you choose (and its folder, when the program is somewhere else), and a Game Jolt game starts the program you choose in its folder instead of the one MetalSharp found (`/sharp-library/save-executable`, `/gamejolt/save-executable`). A Game Jolt game that is a Mac app has none to choose.

- **The whole app in 20 languages** — the language you choose now covers the library, every store page, Game Settings, Logs, the Process Manager, dialogs, toasts and the menu bar, not only the setup wizard and part of Settings. It can be changed in Settings > General, in the setup wizard, and from the library's theme menu, and applies at once. The translations were made by machine and have not been reviewed by native speakers; a text a language lacks shows in English. In Settings, the eight texts that existed only in English are translated, and the game-services row no longer shows its old name in other languages.

### Changed

- **MetalSharp Wine 12.0 → 13.0** — both builds carry and download [MetalSharp Wine 13.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v13.0) (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`). On both runtimes: Wine 12.0-rc1, from Wine 11.22; Mullion `fc6c4d65`, with which Phantom Blade Zero no longer runs out of memory, a game no longer stops while DLSS starts, and GTA V Enhanced starts and plays; MetalVulkan 8.0 on the VKD3D and DXVK lanes, whose memory budget follows macOS's memory pressure; and MetalVR `4963c57f`. On the FEX runtime: Wine starts again on macOS versions where every start failed with "dyld cache '(null)' not loaded", and the Epic Games Launcher stays signed in. On the x86_64 runtime: every process in a prefix sees AVX, so the Rockstar Games Launcher no longer fails to reach its library service.
- **High resolution (Retina) per game, on every store page** — Game Settings > Presentation > **High resolution (Retina)** (Default, On, Off) is on the Steam page too. Wine keeps one Retina mode for as long as it runs in a prefix, so a Steam game whose setting is not the one Wine Steam is running with has Wine Steam restarted for it at launch; while another game is running there, the launch says to quit it first. A Windows program without a bottle of its own, and a Game Jolt game, do the same in Steam's prefix. A game started from a launcher that is already running (Ubisoft Connect, Rockstar, Battle.net, Epic) keeps the launcher's Retina: before, its setting was written under the running launcher and the game could draw at the wrong size.

### Fixed

- **Report a problem finds Game Jolt games' and Windows programs' launch logs, and launch logs are named after the game** (#834) — the zip had no launch logs for a Game Jolt game or a Windows program: MetalSharp looked for them by the game's folder, which it didn't know for either, and a Game Jolt game's log names its program through the Steam prefix's `Z:` drive. The report now finds a Windows program's logs by its executable and a Game Jolt game's by its folder, with their Mullion logs, and the Mac user's name is left out of them as it is for Steam games. In `~/.metalsharp/logs/launches`, a log's name now ends with the game's name: a Steam game's (`…-1245620-vkd3d-ELDEN-RING.log`, not its executable's), a Windows program's as the Sharp Library names it, a GOG game's folder, and what a launcher is (`…-7-dxmt-Steam-client.log`).

- **Open launch log opens the log** — on a Windows program whose last launch exited, **Open launch log** asked the backend for a route it never had and showed "Failed to open launch log". It now opens the program's newest launch log.
- **The Logs page groups crashes by the routes there are** — D3DMetal, VKD3D / DXVK, Mullion (DXMT), MetalVR and OpenGL (then System and Other). MetalVR was missing, and a report from a route of an older version is listed under the route it became.
- **Wording** — "Game Jolt" is written one way, Mullion is no longer called DXMT in Settings and the Process Manager, Settings says "game services" where it said "backend", the full uninstall names every prefix it deletes, and the search field no longer promises genres and tags.

### Removed

- **Code nothing used** — about 17,000 lines of the backend (the kernel-translation, diagnostics and Wine Mono routes, the unused MTSP, setup, Steam and bottle routes, and the Homebrew GPTK installer and `m13` launch path), 1,500 lines of the app (its typed backend client, the Sharp Library source picker, three launch flags), and the scripts, workflow and assets of the runtime archives the apps no longer carry. A game saved on `m13` runs on D3DMetal. `make asan-test`, which no longer ran, is gone.
- **The Mono/FNA route and the 32-bit Wine fallback** — the only routes are D3DMetal, VKD3D / DXVK, Mullion, MetalVR and OpenGL. Terraria, Celeste, Stardew Valley and DREDGE, which ran on native Mono, now run through Wine on Mullion, and a game saved on a Mono/FNA lane does too; one saved on `m32` runs on OpenGL. Setup no longer installs or asks for native Mono, and its "FNA & XNA" row is gone. What an earlier version left is cleaned up: at start, MetalSharp removes the route's runtimes and configs from `~/.metalsharp` (`runtime/mono-x86`, `mono-arm64`, `fnalibs`, `fna-kickstart`, `steam-bridge`, and the `*-mono.config` files, over a gigabyte), and when a Steam game starts it puts back the `Terraria.exe` that version patched and removes the macOS libraries it copied into the game's folder. A game's other files are not touched; if one still misbehaves, verify its files in Steam.
- **Sources this repository no longer builds from** — `vendor/dxmt`, the D3D12 developer SDK and its release job, the host runtime library and its cmake build (the installed one comes from MetalSharp Wine), the ntdll hook, the CEF wrapper sources and the FNA shims: about 255 MB. `CMakeLists.txt` only carries the version.
- **The Process Manager's GPU Acceleration card**, a placeholder for a feature that does not exist.

## v1.9.0 — 2026-12-04

MetalSharp 1.9.0 runs on [MetalSharp Wine 12.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v12.0) on both runtimes. The Epic Games page now runs the Epic Games Launcher instead of Legendary, and installs games to any drive. On the FEX runtime, an Easy Anti-Cheat game the launcher starts runs on the Linux engine, signed in. Direct3D 12 games hitch less: Mullion's shader converter is on LLVM 23 and its performance switches are on by default. Phantom Blade Zero no longer stalls on its loading screen, and a full-screen game fills the display below the notch.

### Changed

- **MetalSharp Wine 11.12 → 12.0** — both builds carry and download [MetalSharp Wine 12.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v12.0) (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`). On both runtimes: Mullion `6336fc32` moves its shader converter to LLVM 23 and turns its performance switches on by default (in Phantom Blade Zero the p99 frame time fell from 82 ms to 36 ms), a full-screen game fills the display below the notch (#820), WineMetalGL 4.5.0, and GTA Vice City on DXVK gets past its black screen (#866). On the FEX runtime: Phantom Blade Zero no longer stalls on its loading screen, SteamVR games run on MetalVR's own SteamVR driver, and the Epic Games Launcher hands an EAC game to the Linux engine, which the Epic Games page's **EAC** switch needs.
- **Epic Games runs on the Epic Games Launcher** — the Epic Games page now installs and runs the Windows Epic Games Launcher (**Install Epic Games** / **Run Epic Games**) instead of the Legendary client. Like Steam, the x86_64 and Arm64 FEX runtimes create and share one prefix (`prefix-epiclauncher`). **Install Epic Games** asks which drive games go on, maps it as `Y:` and makes it the launcher's default install folder, so games can install to an external drive. On the Arm64 FEX build, a game's **EAC** switch runs the game itself on the Linux engine. The launcher stays on Wine, signed in, and MetalSharp Wine hands the game it starts, with the launcher's sign-in, to the engine, from wherever it is installed. This needs a MetalSharp Wine that does the handoff. With an older one, MetalSharp says so instead of starting the game without its anti-cheat.

### Fixed

- **Liquid Glass: the library shelf is clear at 100 % transparency** — at Glass Transparency 100 the card shelf still had a frosted, white-tinted pane behind the cards. The shelf's glass now fades out over the last fifth of the slider, so at 100 the cards sit directly on the art. Other panels are unchanged.
- **The header's launcher button fits the open sidebar** — with the sidebar open, the sidebar's edge could run through the launcher button (Start Steam and its options, or another store's button), depending on the page. The sidebar toggle and the launcher button now end where the sidebar's items end on every page, a long label is shortened, and the search field starts past the sidebar.

### Removed

- **Legendary and TheGamesDB** — the Legendary-based Epic library (sign-in, sync, per-game bottles and the `/sharp-library/epic/*` routes) and the TheGamesDB artwork key it used are gone. Uninstalling Epic Games also removes what the Legendary page left in `~/.metalsharp`.

## v1.8.0 — 2026-12-01

MetalSharp 1.8.0 runs on [MetalSharp Wine 11.12](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v11.12) on both runtimes. On the FEX runtime, games with Easy Anti-Cheat can run with the anti-cheat on: a game's **EAC** switch (Game Settings > Runtime) runs it on MetalSharp Wine's Linux engine. ELDEN RING goes online this way, Rocket League starts with Easy Anti-Cheat enabled, and Fall Guys plays. Counter-Strike 2 no longer crashes half a minute in, and Phantom Blade Zero no longer hangs at startup. Windows programs, the Steam client and store launchers get launch logs of their own, and Report a problem finds every game's logs.

### Added

- **EAC: games with Easy Anti-Cheat, with the anti-cheat on** (#858) — on the FEX runtime, each game has an **EAC** switch in Game Settings > Runtime. With it on, Play runs the game on MetalSharp Wine's Linux engine (`wine -linuxhost`), where the anti-cheat takes its Linux path as under Proton. A Steam game uses the Windows Steam MetalSharp already runs: start Steam and stay signed in, turn EAC on, press Play. The game is the signed-in account's, goes online, and shows as running in Steam; Steam's Stop, MetalSharp's Stop and Cmd+Opt+Q all end it, and Steam then shows it stopped. Saves are shared with the game's normal prefix. Epic games work the same way. A game whose anti-cheat has no Linux version is still refused by it. The first launch sets the engine up, which takes a minute or two.
- **Launch logs for Windows programs, the Steam client, store launchers and their games** (#834) — only games MetalSharp starts itself had a launch log. Windows programs (with the bottle they run in), the Steam client, Battle.net, the Rockstar Games Launcher and Ubisoft Connect, and the Battle.net and Rockstar games they start, now get one too, with the same header, summary, output and ending. GOG and Epic games keep their output in gogdl's and legendary's own logs; their launch log has the header, the summary, where that output is, and how the game ended. A program's exit code is read through kqueue, so it is known whoever reaps the process. The Steam client and store launchers keep Wine's channels off, as before, for speed.
- **Report a problem takes the logs around the game** (#834) — the newest launch log of the launcher the game runs in (the Steam client, Battle.net, the Rockstar Games Launcher or Ubisoft Connect), a GOG or Epic game's store log (`store-logs`), and a Windows program's bottle's logs (`bottles/<id>`).
- **The Mac's displays in each launch log** (#834) — each display's size in points, its scale and pixels, its refresh rate, and which is built in and which is main.
- **Game Settings > Advanced > Display log** (#834) — the game's launch log also notes its window's frame and size, fullscreen, focus gained and lost, the app activated and deactivated, minimizing and display mode changes: Wine's Mac driver traces (`WINEDEBUG=fixme-all,+macdrv,+display`), on any route.

### Changed

- **MetalSharp Wine 11.0 → 11.12** — both builds carry and download [MetalSharp Wine 11.12](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v11.12) (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`). On the FEX runtime: the Linux engine behind the EAC switch, Counter-Strike 2 no longer crashing 25 to 45 seconds in, and Phantom Blade Zero no longer hanging at startup. On both: a crash on a GStreamer, CoreAudio or Metal thread is reported as what it was, Blade & Sorcery's shoreline renders whole (Mullion `a5469d53`), WineMetalGL 4.2.0, and smoother SteamVR games (MetalVR `2c1aecf9`). The FEX runtime carries the Linux engine now: allow about 6 GB.

### Fixed

- **Secrets no longer show in the process list** (#857) — the Steam Web API key, the GOG access token, TheGamesDB's API key and Sunshine's user and password were arguments of `curl`, where any local process could read them with `ps` while the request ran. They now reach curl on its standard input.
- **Age of Empires II: Definitive Edition starts again** (#853) — it stopped starting on 1.7.0. It runs on WineMetalGL without its display mode emulation, which the game's Direct3D 9 probe tripped over.
- **A Steam game installed both natively and for Windows keeps its Windows entry** (#854, by nunnsy) — discovery could lose the Wine install, so **Exclude native** hid the game instead of showing its Windows version.
- **The sidebar keeps its width** (#855, by nunnsy) — it was measured from the header's launcher button, so a change of that button's label made it jump.
- **Report a problem finds every game's launch and Mullion logs** (#834) — the zip only had the day logs and `system.txt` for Game Jolt, GOG and Epic games and Windows programs. The backend launches those under an id of its own (`399988997` for a Game Jolt game the library knows as `12244316440021285832`), and the report looked for the library's. A launch log now counts as the game's when its name has the game's app ID (after its time, whose fields a short app ID could match) or when the executable or folder its summary names is in the game's folder, and the game's Mullion logs are found under the id that log says it launched with.
- **`system.txt` gives MetalSharp's real version** (#834) — it said 1.1.0, the frontend crate's version, instead of the release (the backend's version, as the status bar shows it, or the app bundle's).
- **`system.txt` says which settings are the user's own** (#834) — its "Environment variables" and "DLL overrides" lines, `(none)` for most games, were read as what the game ran with. They are the game's Game Settings, and now say so; what the game ran with is in each launch log's summary.
- **A game launched again soon after it ended keeps its exit code** (#834) — its last launch's log said "its exit code isn't known": the new launch took the game's entry, and its launched process, before the last one's log was closed. That log now closes first, with the exit code.
- **Report a problem leaves out the Mac user's name** (#834) — `/Users/<name>` and Wine's `C:\users\<name>` read `USER` in every log the zip holds.

## v1.7.0 — 2026-11-28

MetalSharp 1.7.0 runs on [MetalSharp Wine 11.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v11.0) on both runtimes: Overwatch and Age of Empires II: Definitive Edition run on the FEX runtime, Phantom Blade Zero on both, games no longer freeze when they start a program, and DLSS Frame Generation stops flickering and ghosting. Every game launch gets a log of its own, with the Mac, versions, Wine settings, Wine's errors and how it ended, and Report a problem includes them. Newer Steam games show their covers, and Game Jolt downloads get their own name and portrait art.

### Added

- **A log for every game launch** (#834) — each launch MetalSharp starts has its own log, `logs/launches/<date>_<time>-<appid>-<route>.log`, and Report a problem puts the game's five newest in its zip. It starts with the Mac (chip, macOS and its build, memory), MetalSharp's and MetalSharp Wine's versions and the runtime's renderers (Mullion, DXVK, VKD3D-Proton and the rest, from their `VERSION`), and the prefix's Wine settings: its Windows version and DPI. The launch summary follows (route, command line, and the environment: sync mode, DLL overrides and the rest), then Wine's own errors, which `WINEDEBUG=-all` used to discard (fixmes and warnings stay off; Game Settings' own `WINEDEBUG` wins). When the game ends, a line Wine repeated is kept once with how many times it came, and the log, and the day's log, say how it ended: its exit code or the signal that stopped it, how long it ran, and whether it looks like a crash (a signal, a failing exit code, or Wine's unhandled exception), or that it was stopped from MetalSharp. When a game's route changes, its next launch says how the last one, on the other route, ended.

### Changed

- **MetalSharp Wine 10.5 → 11.0** — both builds carry and download [MetalSharp Wine 11.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v11.0) (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`). On the FEX runtime: Overwatch starts and no longer crashes loading into a match, Age of Empires II: Definitive Edition starts and plays, Phantom Blade Zero starts, and FEX compiles faster. On both: Phantom Blade Zero starts on the x86_64 runtime too, games no longer freeze for seconds when they start a program, Black Myth: Wukong can turn on DLSS Frame Generation, and Mullion's Frame Generation no longer flickers or ghosts. An update lays out the new runtime from the app it carries, or downloads it.
- **One Mullion cache for both runtimes** (#848) — a game's shader and pipeline caches are shared by the FEX and x86_64 runtimes where both run Mullion, so switching a game's runtime no longer converts and compiles everything again (Phantom Blade Zero kept 6.0 GB in one and 2.9 GB of the same in the other).
- **Quieter day logs** (#834) — the app's health checks no longer log "Backend status checked" every few seconds, and "Loading Steam library" is logged at most once in ten minutes, and on a refresh.

### Fixed

- **Newer Steam games' cards show their cover** — cards for recent Steam games, such as Phantom Blade Zero and CONTROL Resonant, were a dark blue blur in the dock and the collection. Steam keeps their art at content-hashed URLs, so every fixed CDN URL the library tries missed, and the card fell back to the store page's background. Cards and heroes now use the art the Steam client already downloaded for the game (its `appcache/librarycache`, in either layout, through the backend's new `/art/library/<appid>/<poster|hero|header>`) right after custom grid art. A card's last fallbacks are the store's own header image and the client's header; it no longer uses the store page's background. Cards already showing the blur replace it on their own.
- **Game Jolt downloads after the first get their own name and art** (#822) — a game downloaded after another could show up as the first one, with its name and art (Playtime with Percy as Five Nights at Frickbear's 3), or not at all. Game Jolt changes pages without the browser navigating, so the page a download was credited to could still be the first game's. A download is now credited to the game its own URL names (`…/data/games/…/<id>/files/…`), and a game whose build has the same file name as another game's (both `Windows.zip`, say) unpacks into a folder of its own (`Windows (2)`) instead of into the other game's. Downloading a game again still uses its folder.
- **Game Jolt cards use the game's own portrait art** (#822) — a card was the game's landscape thumbnail laid across a blurred card. A game with portrait key art on its page now gets that as its card, as it is; the thumbnail on a card is kept for games without any. Games downloaded before keep their card until they are downloaded again or given another with **Change Image**.
- **Black Myth: Wukong and Palworld run on D3D12 on Mullion** (metalsharp/MetalSharp-Wine#136) — on the Mullion (DXMT) lane they were started with `-dx11 -d3d11`, from when Mullion had no D3D12. Black Myth: Wukong's D3D11 renderer now exits about five seconds after it starts, with no window: it reads a D3D12 adapter it never made (for FSR). Both now start on their D3D12 renderer, which Mullion runs, with DLSS and Frame Generation.

## v1.6.0 — 2026-11-26

MetalSharp 1.6.0 runs on [MetalSharp Wine 10.5](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v10.5) on both runtimes: Wine 11.22 on both, a faster Mullion, the Rockstar Games Launcher on the x86_64 runtime too, and the Metal HUD and DLSS on every x86_64 lane. MetalSharp itself opens in about a second, Game Jolt has its own page with its games' art and names, and the GOG, Epic and Windows Programs Collection views are cleaner, with each game's Uninstall in its settings.

### Added

- **Game Jolt has its own page** (#822) — Game Jolt is a sidebar page above Windows Programs, with a lightning bolt, instead of a source in the Windows Programs Collection's picker. Its **Browse Game Jolt** button opens the Game Jolt browser over the whole page (on the window's glass under Liquid Glass, as the other pages are), and **Back to Library**, the same button, brings the page's games back. The Game Jolt Library view it replaces (its folder, sync and games list) is gone: the page lists the games.
- **Game Jolt art and names** (#822) — a game downloaded in the Game Jolt browser gets its card art (the game's thumbnail, whole, on a portrait card of its own over a blur of it), its hero art (its header) and its name (its title on Game Jolt, such as "The Joy of Creation: Story Mode") from its Game Jolt page, in place of its executable's icon and its download's folder name. They're saved in the game's folder (`.metalsharp/gamejolt-card.*`, `.metalsharp/gamejolt-hero.*`, and its Game Jolt id, page and title in `.metalsharp/gamejolt.json`). A download Game Jolt hands to its CDN keeps the game page it came from, and a game whose page isn't known (one downloaded before) finds its game on Game Jolt by its folder's name, taking only an exact title match. A game without either is named by its folder, without its dashes or underscores. **Change Image** and **Rename** still pick others.
- **Game Jolt browser toolbar** (#822) — back, forward, reload and the Game Jolt games page, and the page's zoom (50 % to 200 %).
- **Launch summary in the day's log** (#834) — each game launch writes how it runs to `logs/<date>.log`, which Report a problem includes: the runtime, the route, MetalSharp and MetalSharp Wine's versions, the executable and its folder, Wine's command line, and the environment that picks the game's rendering (Wine, Mullion, DXVK, VKD3D, Metal, Rosetta, FEX). A variable named like a credential is left out. With Settings > Graphics runtime logs on, the game's runtime log starts with it too.

### Changed

- **MetalSharp Wine 9.0 → 10.5** — both builds carry and download [MetalSharp Wine 10.5](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v10.5) (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`). Both runtimes are Wine 11.22, with Mullion's faster textures, render targets and draws, msync as WineForge's USync 6, and USB licence dongles; the x86_64 runtime runs the Rockstar Games Launcher. On the x86_64 runtime, games Steam starts now get the lane you picked, the Metal HUD, and DLSS on Mullion, D3DMetal and VKD3D / DXVK, which they lost since 9.0; and Game Settings > Advanced applies there. An update lays out the new runtime from the app it carries, or downloads it.

### Fixed

- **Game settings from every Collection grid** (#833) — the Collection grid's gear was only on Steam's. The GOG, Epic and Windows Programs Collection cards now have it too, and it opens the same settings (Graphics, Runtime, Advanced with Report a problem, Presentation).
- **Lanes left over from the other runtime after a FEX | x86_64 switch** (#835) — the backend host recorded the new backend's runtime as it started, so the app never saw the switch and kept the old runtime's lists: D3DMetal stayed in a GOG, Epic, Windows Programs or Game Jolt game's graphics menu on FEX, and was missing on x86_64, until MetalSharp was reopened. A switch is now judged against the runtime the lists were built for, and the Sharp Library, the Steam library and the selected game's lane are loaded again from the new backend.
- **Game Jolt's graphics lanes were the old ones** (#822) — a Game Jolt game was offered D3DMetal, VKD3D, DXMT, DXMT(32) and D3D9 on x86_64, and VKD3D-Proton and DXVK as two lanes on FEX. It now gets the runtime's lanes, as Steam games do: D3DMetal, VKD3D / DXVK, Mullion (DXMT) and OpenGL on x86_64, and Mullion (DXMT), VKD3D / DXVK and OpenGL on FEX. A game saved on an older lane keeps running on it and shows as its lane's.
- **Sign in with Google in the Game Jolt browser** — Game Jolt's "Sign in with Google" goes to Google's sign-in and back to Game Jolt, which the browser stopped at Game Jolt's own hosts. It now also opens Google's sign-in (`google.com`, and `youtube.com`, where Google sets its session) and, while that page shows, its frames.
- **Collection views under Liquid Glass** — the GOG, Epic and Windows Programs Collection views sit on the window's glass, as the other pages do, instead of their black background. Their header loses the "MetalSharp · Installers & Launchers" line above its title, and its settings gear (the shared launch settings) is gone: each card's gear opens that game's settings, shared display mode and resolution included (#833).
- **GOG, Epic and Game Jolt Collection cards** — their art fills the whole card, with the title and actions over its foot, instead of a banner over a dark bar. An installed game's card has its graphics lane (the dropdown the Steam Deck view's hero has) with **Play** beside it; the ⚗ bottle panel is gone, and **Choose EXE** is in the game's settings (its gear). An Epic game keeps its mouse mode under them. The GOG Collection header's prefix button is gone: the GOG button's settings uninstall GOG.
- **Uninstall in a game's settings** — a GOG, Epic or Game Jolt game's settings, and a Windows program's, have an **Uninstall** tab, which asks as the art menu's Uninstall… does. Collection cards no longer have an Uninstall button.
- **The store button's menu reads under Liquid Glass** — its Uninstall item ("Uninstall GOG…") was washed out over light glass; the menu is now nearly opaque, as the graphics selector's list is.
- **Glass at the top of every page** — with Liquid Glass, each header control ran up into the page's glass behind it, a band of the theme's color between the control and the window's title bar. Glass blends with glass near it, and the page's glass began at the window's top edge, just above the controls; it now starts above the window.
- **GTA V Enhanced from Epic showed "Buy now"** (#840) — Epic games start under an `EpicGamesLauncher.exe`, as on Windows, so launchers that look for it above them (the Rockstar Games Launcher) find it and keep the Epic entitlement. By @multision.
- **Diagnostic launch logs printed `\n`** — the FNA and Rain World launch headers wrote a literal backslash-n instead of a line break.
- **MetalSharp opens in about a second** — the backend's startup refresh held setup's state, and with it the window's first load, until the other runtime's Wine app was refreshed too: a deep signature check of a 4.4 GB app at best. On the FEX build, a damaged x86_64 Wine app was its own source, so every launch copied it onto itself, failed, and held the app for about 20 seconds. Setup's state now waits only for the active runtime, the other app is refreshed after it, and an app is never reinstalled from itself.

## v1.5.0 — 2026-11-22

MetalSharp 1.5.0 runs on [MetalSharp Wine 9.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v9.0) on both runtimes. VKD3D / DXVK is one lane on both of them, from Direct3D 12 down to Direct3D 3 with [MetalVulkan 7.0](https://github.com/metalsharp/MetalVulkan). This release also has game settings from the Collection grid, Report a problem, Glass Transparency, and black and white themes.

### Added

- **Game settings from the Collection grid** (#799) — each Collection card has a gear in its corner that opens the game's settings (Graphics, Runtime, Advanced, Presentation), so a game in a large library is one click away.
- **Report a problem** — Game Settings > Advanced > **Make report** zips what a bug report about a game needs onto the Desktop: today's and yesterday's MetalSharp logs, the game's Mullion logs and the three newest crash reports. Advanced also has switches for Mullion's memory and logging features.
- **Glass Transparency** (#807) — a slider under the Liquid Glass switch, from 0 % to 100 %: higher values let the game's art and the desktop show more clearly through the library's panels, like macOS's Tinted-to-Clear choice.
- **Remove a Windows program from the Steam Deck view** (#809) — its art menu has **Remove from Library…**, and a Game Jolt game's has **Uninstall…**.

### Changed

- **MetalSharp Wine 8.0 → 9.0** — both builds carry and download [MetalSharp Wine 9.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v9.0) (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`).
- **VKD3D / DXVK is one lane on the FEX runtime too**, as on x86_64. VKD3D-Proton runs Direct3D 12, and DXVK runs DXGI and Direct3D 11 down to 3, for 64-bit and 32-bit games, with d7vk's ddraw for Direct3D 7 to 3. The pipeline menus, the Sharp engine picker, crash report groups and the welcome page show it as one lane. A game saved on DXVK, 32-bit DXVK or the D3D9 route runs on it.
- **MetalVR 0.2.1 → 0.2.5** — a headset's Setup downloads and installs [MetalVR 0.2.5](https://github.com/metalsharp/MetalVR/releases/tag/v0.2.5), checked against its SHA-256, the MetalVR that MetalSharp Wine 9.0 carries.
- **32-bit games on DXVK** (FEX build) — `dxvk_32` runs on MetalSharp Wine's i386 DXVK lane (Direct3D 7 to 9, with d7vk's ddraw) instead of falling back to Mullion. The x86_64 app carries Wine's own ddraw as `ddraw_.dll`, which d7vk passes DirectDraw to.
- **Dark and Light themes are black and white** — Dark is a black UI with white text (white accent; the selected card keeps its blue glow), and Light a white UI with black text (blue accent, and the selected card glows blue, where the cream glow vanished on white). The library's fixed colors follow them: neutral grays, off-whites and near-blacks turn to the theme's black or white, and colored values (accents, status, art) stay. The other themes are unchanged.
- **Lava is a calm cabernet** — a slightly bright cabernet red (`#B0394D`) in place of the bright lava red, with softer surfaces and glow.
- **One sidebar with Liquid Glass and without** — the classic sidebar behaves as the Liquid Glass one does: as wide as the header's launcher button, with the larger rows and text, and always beside the page.

### Removed

- **The Skeleton theme.** A saved Skeleton choice opens in Dark.

### Fixed

- **Ubisoft Connect login blocked by bot protection again (#824)** — on 1.4.0's x86_64 runtime, a fresh login landed on DataDome's "Access is temporarily restricted" page, as before #723. MetalSharp-Wine-x86_64.app serves 32-bit Connect's D3D11 from its own Mullion, not wined3d, so the wined3d `AppDefaults` IDs #723 gave Connect no longer applied, and WebGL reported the Mac's GPU. Connect now starts with `MULLION_CONFIG` giving `UbisoftConnect.exe`, `upc.exe`, `Uplay.exe` and `UplayWebCore.exe` the same AMD Radeon RX 6800 XT (`dxgi.customVendorId=1002`, `dxgi.customDeviceId=73bf`), each in its own section, so a game Connect starts keeps its adapter. The SwiftShader switches MetalSharp Wine appends after Connect's own are a MetalSharp-Wine fix.
- **Glass Transparency reaches every store page** — a launcher page with no games (Battle.net, Rockstar, GOG, Epic, Windows Programs) had no glass for the slider to clear; it is now a pane of glass, as the library's shelf is. A game without art (most Windows programs) has a glass hero in place of dark scrims over nothing.
- **No theme color in the Liquid Glass sidebar** — the sidebar has its own neutral glass, tinted with the page's color instead of the accent, and keeps its blur at any transparency, so the theme's color doesn't wash into it.
- **The graphics selector reads over anything** — its list is a dark overlay of the theme's menu color that Glass Transparency doesn't thin, so the art and cards behind it don't show through.
- **Switching to FEX said MetalSharp lacked MetalSharp-Wine.app** (#811) — a Windows version change or a component install (VC++, DirectX, .NET) in a bottle left a process-wide child reaper that took the result of every command the backend waited for. Each bottle child is now waited for by its own pid.
- **Uninstall FEX / x86_64 for a runtime that is only downloaded** (#813) — Settings > Advanced offered them only when both runtimes were fully installed. A runtime whose app or download is on disk can now be uninstalled on its own.
- **A game's Retina setting in every prefix** — a Windows program running in Steam's prefix ignored its own High Resolution (Retina) choice, and a game that changed Steam's prefix left its value for the next ones. Each launch now sets its own. A stale launch wrapper is replaced at the next start.

## v1.4.0 — 2026-11-17

MetalSharp 1.4.0 runs on [MetalSharp Wine 8.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v8.0) on both runtimes, with one game settings panel for every library, MetalVR headsets and Liquid Glass.

### Added

- **Game settings in four tabs, the same for every library** — a game's gear opens one panel for Steam, GOG, Epic, Battle.net, Ubisoft, Rockstar and Windows programs, laid out like Settings (the same rows, switches and navigation):
  - *Graphics:* msync, MetalFX, x87 acceleration (x86_64 build), MoltenVK ray tracing (FEX build), and the game's **OpenGL renderer** (WineMetalGL or Mesa's **Zink**) and **Vulkan renderer** (MoltenVK or Mesa's **KosmicKrisp**, macOS 26 and later). The renderers are MetalSharp Wine 8.0's `SharpGL_Switch` and `SharpVK_Switch`, kept per game in `/game-tuning` (`openglRenderer`, `vulkanRenderer`) and set where MetalSharp starts the game.
  - *Runtime:* the Metal HUD with a list of the metrics it shows (`metalHudElements`, Apple's `MTL_HUD_ELEMENTS` names), the launch executable, the Steam emulator and controller input. The HUD now reaches every library's games, not only Steam's.
  - *Advanced:* the standalone app, a Windows program's launch arguments, environment variables, DLL overrides, Windows version, CPU cores and low priority.
  - *Presentation:* the name, display mode, resolution, frame rate limit, and a game's own **High Resolution (Retina)** for a game in a bottle of its own (#797).
- **MetalVR headsets** — a game on the MetalVR route has a Headset tab: the headset (Oculus Rift CV1 and S, Meta Quest 1 to Pro, Valve Steam Frame and Index, HTC Vive, Vive Pro and Vive Pro 2, PlayStation VR2), saved for every MetalVR game and the VR server's next start (`GET`/`POST /metalvr/headset`, `~/.metalsharp/metalvr/headset.json`), and one Setup button with a guided setup per headset from MetalVR's guides: what to connect, installing MetalVR 0.2.1 (checked against its SHA-256), letting macOS show the headset's display, SteamVR, pairing the Sense controllers and trusting a streamed headset's ALVR client (`POST /metalvr/setup`). The VR server starts with that headset's driver (`--driver`, `--headset`, `--trust`); MetalVR games keep msync, MetalFX and the Metal HUD.
- **Liquid Glass** (macOS 26 and later) — Settings > General: the window is blurred glass over the desktop, the game's art fills the page behind a frosted shelf, header, hero controls and footer, and panels are translucent. Off keeps the classic look, which earlier macOS versions always have; Low Performance Mode turns it off.

### Changed

- **MetalSharp Wine 7.0 → 8.0** — both builds carry and download [MetalSharp Wine 8.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v8.0) (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`).
- **Motion** — panels, settings tabs and the hero's art ease in (ease-out quint), and the sidebar slides more softly; Low Performance Mode keeps them still.
- **The header** has the sidebar button in the corner, without MetalSharp's logo and name.
- **An updated MetalSharp Wine leaves no earlier copy behind** — once a downloaded runtime is installed, its download in `~/.metalsharp/downloads` is removed instead of staying beside the runtime as a second copy; at start MetalSharp also removes a download from an earlier MetalSharp Wine release and an app an interrupted update set aside (`<app>.old`). An installed runtime of this release with no download stands as its own source, so switching to it needs nothing downloaded again.
- **Retina and Wine Steam (#797)** — changing High Resolution (Retina) while Wine Steam runs keeps a *Restart Wine Steam* button beside the setting until Steam has restarted with it.

### Fixed

- **An earlier MetalSharp's downloaded runtime is replaced by this release's** — the runtime a MetalSharp.app doesn't carry (x86_64 on the FEX build, FEX on the x86_64 build) is downloaded into `~/.metalsharp/downloads`, and one from an earlier MetalSharp stayed there and in `runtime/`: after updating to 1.3.0, switching the FEX build to x86_64 kept MetalSharp Wine 6.5, with nothing downloading 7.0.
  - A downloaded runtime counts as a source only when its version is the MetalSharp Wine release MetalSharp carries (`ms_wine_release_version`).
  - An installed runtime from an earlier release with nothing of this one to install from is *outdated* (`outdated` in `/runtime/state`). Switching to it downloads this release first ("Update and switch"), as for a runtime that isn't installed, and the backend's next start installs it.
  - An outdated runtime that is already the active one gets this release's download at the backend's start, then installed by the startup refresh.

### Removed

- **The old C++/Objective-C engine** — MetalSharp's own D3D11/D3D12/DXGI-on-Metal layer, XAudio2/XInput, OpenGL bridge, PE loader and Win32 shims (`src/metal`, `src/d3d`, `src/dxgi`, `src/audio`, `src/input`, `src/opengl`, `src/loader`, `src/win32`, `src/perf`, `src/runtime/*.cpp`), the `metalsharp`, `metalsharp_launcher` and `MetalSharpMigrator` tools, the Wine D3D11/D3D9/Mono unix bridges in `src/wine`, the lsteamclient build in `src/steam`, their tests, and the SPIRV-Cross, glslang and MojoShader submodules. Games run on D3DMetal, DXMT, Mullion, DXVK and VKD3D-Proton, and nothing loaded what the engine built: its macOS `d3d11.dylib`-style libraries were never PE DLLs Wine could load, and release CI's copy of them failed silently, so apps carried zero-byte placeholders. `CMakeLists.txt` now builds only the host runtime ABI library, `install.sh` and the 0.1 `tools/dmg/create-dmg.sh` are gone, and CI drops the Metal job.

## v1.3.0 — 2026-11-14

MetalSharp 1.3.0 runs on [MetalSharp Wine 7.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v7.0) on both runtimes.

### Changed

- **MetalSharp Wine 6.5 → 7.0** — both builds carry and download MetalSharp Wine 7.0 (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`), with Wine Mono 11.3.99 on both runtimes, Edge WebView2 programs, and every Chromium-based program drawing its UI in software so none of them freezes under FEX. MetalSharp's prefix installer installs Wine Mono 11.3.99 too.
- **Advanced game settings (#772)** — Game Settings has an Advanced Settings section, collapsed until opened, for each installed Windows game, kept in `~/.metalsharp/config/game-tuning/<launcher>/<id>.json` (`GET`/`POST /game-tuning`): its own environment variables (`NAME=value`, `-NAME` to remove one), DLL overrides and Windows version for its executable (`AppDefaults\<exe>` in its prefix, removed again when cleared), the number of CPU cores it sees, and low priority, which runs a game that keeps a CPU core busy (an old game a frame limit does not slow) at nice 10 so the rest of the Mac stays responsive. The variables go in `.metalsharp/launch.local.env` beside the game and its executable, which MetalSharp Wine reads however the game starts (MetalSharp's own lines there are marked, and yours are kept), and in the environment of a game MetalSharp starts itself. Steam, Ubisoft Connect, Rockstar, Battle.net, Epic, GOG, GameJolt and Windows Programs launches all apply them; the CPU core limit only reaches a game MetalSharp starts itself, not one the Steam client or another launcher starts, and low priority is also set on such a game once its process is seen.
- **A game as its own app in Applications (#775)** — a game's Advanced Settings (Steam, Ubisoft Connect, Rockstar, Battle.net, GOG and Epic games) have a *Pack as .app* button that puts `/Applications/<Game>.app` there, with the game executable's icon (or its card art). Opening it from Launchpad, Spotlight or the Dock opens MetalSharp hidden in the background if it is not running, starts the game's launcher first (Wine Steam for a Steam game, Ubisoft Connect, the Rockstar Games Launcher or Battle.net for theirs) and then the game on its last chosen graphics route. The app stays in the Dock while the game runs; when the game exits, or the app is quit from the Dock or with ⌘Q, MetalSharp stops the game and its launcher and quits again if the app opened it. *Remove .app* takes the app away; MetalSharp only ever replaces or removes an app it made for that game. New backend routes `/pack-app/create`, `/status`, `/remove`, `/launch`, `/running` and `/stop`; the app's launcher is `Resources/tools/metalsharp-game-app`.
- **Scrollbars in Settings and game settings** — each Settings page shows a scrollbar on its right while it scrolls, and a game's settings popup fits a small window, scrolling with a scrollbar of its own. The bar follows the scroll wheel, and clicking or dragging along it scrolls there.
- **Installing a Windows program runs its setup** — picking a setup or installer (`*setup*`, `*install*`, `.msi`) in Windows Programs now runs it straight away, and what it installs is added to the library when it exits. Before, the setup was only saved, hidden from the library and never started, so nothing seemed to happen; picking it again added another hidden entry. A setup picked again now reuses its entry, and a program added without a name is named by its file rather than its path.
- **Windows programs using Edge WebView2 (NoHesi Launcher)** — MetalSharp Wine installs the WebView2 Runtime in a prefix the first time a program there needs it; MetalSharp says so in a toast when a launch will ("Installing Microsoft Edge WebView2 for …"), as it takes about a minute. Microsoft Edge, its WebView2 Runtime and their updater are no longer added to the library as programs a setup installed.
- **DLSS on D3DMetal for Streamline games** — before a launch on D3DMetal (x86_64 runtime), MetalSharp points the prefix's NGX core registry values (`NGXCore\FullPath` and `nvlddmkm\NGXCore\NGXPath`) at System32, where MetalSharp Wine gives D3DMetal's programs Apple's `nvngx-on-metalfx`, so a game that gets DLSS through NVIDIA's Streamline offers DLSS and Frame Generation (Assassin's Creed Black Flag Resynced). The next launch on another lane takes those values back out, so Mullion's DXGI writes its own as before. Steam, Ubisoft Connect, Battle.net, Epic, GOG and Sharp Library launches all do this.
- **Ubisoft Connect's Y: is your external drive** — when Ubisoft's games folder is on an external drive, Y: in the Ubisoft prefix is that drive's root rather than the empty games folder, so Connect's folder picker can open it and reach any folder on it (both the FEX and x86_64 runtimes). Connect's default install folder (`misc.game_installation_path` and `installer_cache_path` in its `settings.yaml`) is set to the games folder on Y: when it starts, unless it is already on Y:. A default through Z: (the whole Mac) made Connect measure free space on the internal disk and refuse big games bound for the external drive. On This Mac, Y: is still the games folder.
- **A newly downloaded game comes first in the library** — the library is ordered by when each game was last played or, if later, when it finished downloading, so a game you just downloaded leads until you play something else. The backend remembers the first scan that sees a Steam game fully installed (`installed_at` in `/steam/library`, kept in `~/.metalsharp/config/steam-installed-at.json`); games already installed before this update keep their order, and an uninstalled game is forgotten, so reinstalling it counts as new.
- **Updates through Sparkle, with deltas** — an update to a newer version of the running build is downloaded, checked and installed by [Sparkle](https://sparkle-project.org) 2.9.6, drawn in MetalSharp's own update sheet. Each release carries a `.delta` from its last two Sparkle releases, so an update downloads only what changed, and every update file is checked against MetalSharp's EdDSA key before it is extracted. Switching between the x86_64 and FEX builds, and updating from a release before Sparkle, still use the release's DMG. Release CI notarizes and staples the app itself, and publishes each build's `.zip`, `.delta` files and appcast (`appcast.xml`, `appcast-fex.xml`) next to its DMG. See [docs/updates.md](docs/updates.md).
- **Keyboard navigation in the library's Steam Deck layout (#771)** — on the Play view, Left/Right (or A/D) move between cards, Up/Down (or W/S) a dock's worth of cards, Home/End to the first and last, and Enter plays the selected game (it doesn't stop a running one). Escape closes the open menu. A focused search field keeps its keys.
- **Back to Play from a Sharp Library collection (#771)** — the Windows Programs, GOG and Epic collections have a "⌂ Back to Play" button in their header, like Steam's collection, which returns to the page's Steam Deck layout without switching pages.
- **Play time for Windows programs (#771)** — the backend times each run of a Windows program it launched or tracks, adding it to the program's `playtime_seconds` in `~/.metalsharp/sharp-library/library.json` when the program exits or is stopped, and setting its `last_played_at`; `/sharp-library/running` reports when each run `started`. The Steam Deck layout's hero shows "Played 2h 5m" for these programs, and for Steam games from their Steam play time. Game Jolt, GOG and Epic games aren't timed yet.
- **Cards in your own order (#771)** — the selected card's [...] menu in the Steam Deck layout has Move left and Move right (Shift+Left/Right or Shift+A/D do the same), on every library page. Once you move a card the page keeps your order (`cardOrder` in `~/.metalsharp/gpui-ui-state.json`); games added later go after the ones you placed, most recent first. Reset order goes back to the usual most-recently-played order.
- **Settings for Windows programs and Game Jolt games in the Steam Deck layout (#771)** — their hero has the game settings gear, as Steam's, GOG's and Epic's games do. A Windows program's settings rename it, edit its launch arguments, and set its own display mode, resolution and controller input (each "Shared" by default, which keeps the collection's launch preferences; `POST /sharp-library/set-preferences`, kept in the program's library entry and applied over the shared ones at launch), alongside MetalFX, msync and x87 acceleration (hidden on FEX, as for Steam games). A Game Jolt game's settings rename it. Settings in Collection is still on the card's [...] menu.
- **Windows programs launch with their launch arguments** — the arguments saved for a Windows program (`user_launch_args`, and the `launch_args` it came with) were never passed to it; a launch now runs the program with them.
- **Frame rate limit for Sharp Library games on Mullion (#771)** — the game settings' Limit framerate (30, 60 or Off) shows for GOG, Epic, Windows program and Game Jolt games whose graphics engine is Mullion (DXMT), whose launches read the limit from `mullion.conf` like Steam's. It no longer shows for them on VKD3D-Proton, where only Steam launches apply it. D3DMetal has no frame rate limit to set.

- **The library sidebar (#783)** is 2px wider.

### Fixed

- **Mullion's frame rate limit holds on both runtimes, for D3D11 and D3D12 (#792)** — the limit lived only in each runtime's own `mullion.conf`, so after switching between FEX and x86_64 the other runtime's shipped default (D3D11 capped at 60, D3D12 not) applied even with Limit framerate off: D3D11 games ran at 48 FPS on a 144 Hz display. The limit now lives in `~/.metalsharp/etc/mullion-frame-rate`, and every Mullion launch writes it into the active runtime's `mullion.conf` for D3D11 and D3D12 alike.
- **Counter-Strike 2 on D3DMetal gets mouse movement in a match (#793)** — its D3DMetal launches start without MetalSharp Wine's fullscreen cursor confinement (`METALSHARP_CONFINE_CURSOR=0`), which left it no mouse movement in gameplay; a Cmd+left click on the window had worked around it. Mullion is unchanged.
- **Assetto Corsa launches (#791)** — MetalSharp writes the registry values a game needs into its prefix before it launches, once per prefix, as Wine's per-program `AppDefaults` keys that reach it however it starts. Assetto Corsa's launcher finds `CEF3.dll` in `launcher\support` (`AppDefaults\AssettoCorsa.exe\Mono` `PrivatePath`, which MetalSharp Wine 7.0's mscoree reads), and the game, `acs.exe`, uses Microsoft's `d3dx11_43` from the DirectX June 2010 runtime, which has the `D3DX11CreateShaderResourceViewFromFileW` Wine's lacks. With MetalSharp Wine 7.0, its menus work and races load on both runtimes.
- **A Wine app override that names a missing path is ignored (#779)** — a `METALSHARP_WINE_APP_SOURCE` or `METALSHARP_WINE_X86_64_APP_SOURCE` left set in the login environment (by `launchctl setenv`) made setup report that MetalSharp didn't carry MetalSharp-Wine.app. An override is now used only when its path exists; otherwise it is logged once and the app's own copy is used.

## v1.2.0 — 2026-11-13

MetalSharp 1.2.0 runs on [MetalSharp Wine 6.5](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v6.5) on both runtimes.

### Changed

- **MetalSharp Wine 6.0 → 6.5** — both builds carry and download MetalSharp Wine 6.5 (`MS_WINE_RELEASE_VERSION`, and Release CI's `METALSHARP_WINE_TAG`). On FEX: the Steam client starts again after Steam's November 2026 update, Proton's per-game rules for the games Steam starts, Valve's EasyAntiCheat and BattlEye support with the Linux module host, fourteen fixes from Wine's test suite, and a newer Mullion. On x86_64: the newer Mullion and VKD3D-Proton-MacOS 5.4.

### Fixed

- **Switching to x86_64 after an update no longer reopens the setup wizard (#769)** — the startup refresh rewrites the x86_64 runtime's stale DXMT manifest stamp when its files are in place. This is the fix 1.1.0's `fix-x86_64-setup-loop.sh` stood in for.
- **Switching the x86_64 app to FEX finishes setup (#774, [@bondarev](https://github.com/bondarev))** — when MetalSharp Wine was downloaded rather than carried in the DMG, setup's step 10 looked for the scripts, tools and rules next to the download instead of in MetalSharp.app's Resources, and failed with "Scripts/tools bundle is missing or incomplete".
- **Steam on x86_64 after Steam's November 2026 update (#777, [@ultima9](https://github.com/ultima9))** — MetalSharp keeps Steam's CEF wrapper, compatibility flags and DLL overrides on the x86_64 runtime instead of restoring Steam's own web helper, which crashed in a loop under Rosetta 2. FEX is unchanged.
- **Subnautica 2 on Mullion (#773)** — launches with Niagara sprite rendering off (`fx.EnableNiagaraSpriteRendering=0` in its `Engine.ini`), which removes flashing, misplaced triangles over the ocean. Other routes are unchanged, and switching route takes the setting back out.

### Security

- **rustls 0.23.46 (#770)** — Dependabot alerts #95–#98.

## v1.1.0 — 2026-11-08

### Added

- **Rockstar Games Launcher on its own** — MetalSharp installs the Rockstar Games Launcher into the Steam prefix when it isn't there (Rockstar's installer, run interactively), starts it without Steam, and lists the games it installed. Steam copies of Rockstar titles stay in the Steam library and launch as before. The launcher runs on D3DMetal with WFDXCompat on the x86_64 build and on Mullion on the FEX build. Stop ends only the launcher, its helpers and its games, never Steam. Games get a launch route per game, a saved executable choice and running/Stop tracking. Routes: `/rockstar/status`, `/rockstar/launch`, `/rockstar/stop`, `/rockstar/library`, `/rockstar/launch-game`, `/rockstar/save-pipeline`, `/rockstar/save-executable`.
- **Battle.net** — Battle.net is back, in its own MetalSharp Wine prefix (`prefix-battlenet`) like Ubisoft Connect, on Connect's lane (D3DMetal on x86_64, Mullion on FEX). MetalSharp installs it from Blizzard's installer and lists installed Blizzard and Activision games, which MetalSharp starts the way Battle.net's Play does: with Battle.net signed in, the game's executable runs with `-uid <uid>` with a launch route per game. Migration keeps the prefix and rebuilds it like the Ubisoft prefix. Routes: `/battlenet/status`, `/battlenet/launch`, `/battlenet/stop`, `/battlenet/library`, `/battlenet/launch-game`, `/battlenet/save-pipeline`, `/battlenet/save-executable`.

- **Where games go** — Ubisoft Connect, Battle.net, the Rockstar Games Launcher, GOG and Epic each install games into one MetalSharp folder on the drive you pick: `~/Games` on this Mac or the top of an external drive (`MetalSharp Ubisoft Games`, `MetalSharp Battle.net Games`, `MetalSharp Rockstar Games`, `MetalSharp GOG Games`, `MetalSharp Epic Games`). GOG and Epic installs go into the folder when no install path is given, and ask for a location (409, `needs_location`) when none is set. The other three see the folder as a drive letter in their prefix (Ubisoft `Y:`, Battle.net `Y:`, Rockstar `R:` in the Steam prefix), mapped again each time the launcher starts. A drive letter the user mapped elsewhere is kept. The choice is saved in `~/.metalsharp/config/library-locations.json`. Existing installs stay where they are. Routes: `GET /library-locations`, `POST /library-locations/set`.
- **Uninstall a launcher** — `POST /launchers/uninstall` (`{"launcher":"ubisoft"|"battlenet"|"rockstar"|"gog"|"epic","delete_games":bool}`) stops the launcher and its games (409 if they won't stop, and nothing is removed), then removes what MetalSharp keeps for it: the Ubisoft or Battle.net prefix; only the Rockstar Games Launcher's own folders and its `R:` mapping in the Steam prefix, never Steam or Steam copies of Rockstar games (its registry entries stay); GOG's prefix, keeping the sign-in; Epic's game bottles, Legendary's data, sign-in and tool. Each launcher's cache, per-game bottles and saved executable choices go too. With `delete_games`, its `MetalSharp <Name> Games` folder is deleted (links not followed) and its saved location forgotten, but only if the folder is still the launcher's own real folder in `~/Games` or at the top of a connected drive. Otherwise the request is refused with 409. Without it, the folder and its saved location stay, and the response's `kept_games_folder` names it.

### Removed

- **Console emulators** — PCSX2, RPCS3, shadPS4 and SharpEmu are gone from the Sharp Library, with their backend routes. On the first start after the update, the backend deletes their data folder, `~/.metalsharp/emulators` (runtimes, firmware, saves and any games stored there). Symlinks in it are removed without touching what they point to. Installers, GOG, Epic and GameJolt are unchanged.

## v1.0.0 — 2026-10-28

MetalSharp 1.0.0 comes in two builds from one release. Both share the app and its updater:

- **x86_64** (`MetalSharp-1.0.0-arm64.dmg`, macOS 15+): Wine 11.17 under Rosetta, as in 0.80.0.
- **Arm64 with FEX** (`MetalSharp-1.0.0-arm64-FEX.dmg`, macOS 26.4+, early access): MetalSharp Wine v4.0, a native Apple Silicon Wine 11.20 that runs x86_64 and 32-bit x86 games with FEX, with no Rosetta.

### Added

- **The Arm64 FEX build (#744)** — `make VARIANT=fex` builds a backend that runs MetalSharp Wine from its signed `MetalSharp-Wine.app`. The DMG carries the app, setup copies it read-only to `~/.metalsharp/runtime`, and setup installs offline from it. Its lanes:
  - **Mullion (DXMT fork):** D3D12, D3D11 and D3D10 for x86_64 games, D3D11 and D3D10 for 32-bit games, and the default lane.
  - **VKD3D-Proton:** D3D12. The D3DMetal and GPTK titles run here.
  - **DXVK:** D3D11/10/9 for x86_64 games. The D3D9 route runs here.
  - **OpenGL:** Wine's Direct3D over WineMetalGL.
  Each game's route goes into `<game>/.metalsharp/launch.env`, which MetalSharp Wine applies however the game starts: from Steam (so cloud saves sync), a launcher, or directly. No D3D DLLs are staged in game folders. Epic, GOG, Ubisoft and GameJolt use the same routing.
- **A rule set per build (#744)** — `configs/mtsp-rules-fex.toml` is the regular rules on MetalSharp Wine's lanes, generated by `tools/rules/generate-fex-rules.py`. Games verified on MetalSharp Wine are added on top: Dragon's Dogma 2 and Red Dead Redemption 2 on Mullion, God of War Ragnarök on Mullion and PEAK on VKD3D-Proton (both run on either lane). Each file names its build, version and schema in `[rule_set]`.
- **FEX game settings (#744)** — the hero card's game settings have a Metal HUD switch and a frame rate limit (30, 60 or off) for the Mullion and VKD3D-Proton lanes. Settings has a ray tracing switch for the VKD3D-Proton lane: MoltenVK's ray tracing pipelines, DXR 1.1 and feature level 12_2.
- **Caches per lane (#744)** — on the FEX build, Settings shows the Mullion, VKD3D-Proton and DXVK caches with their real size, each with its own Clear. Mullion's Clear empties MetalSharp's per-game caches, then asks before clearing the Metal cache that every Mullion game shares. The VKD3D-Proton and DXVK caches that earlier FEX builds left in game folders are removed once, at the game's next launch.
- **Welcome to the Arm64 FEX build (#744)** — after an x86_64 install moves to the FEX build, the library shows a three-page welcome once. It covers early access and how to report bugs, the new graphics lanes, and **Get Into It**.
- **Switching builds (#744)** — the updater installs the other build at the same version, and on the FEX build, Settings → Updates offers the x86_64 build as a switch. Moving to the FEX build converts every Wine prefix (Steam, GOG, Ubisoft, bottles), keeping an x86_64 backup. Moving back restores it. A FEX DMG installed by hand gets the same conversion.

### Changed

- **Migration paths (#744)** — migration decides from the build it runs, the build that set up the home (`runtime_variant` in `setup.json`) and its version:
  - x86_64 -> x86_64 updates take the regular migration.
  - x86_64 -> FEX takes the full conversion.
  - FEX -> FEX updates (1.0.0 -> later) install the new MetalSharp Wine and runtime pieces, with no prefix conversion.
  While a migration is pending or running, the backend's startup MetalSharp Wine refresh waits, and an install lock keeps the two apart.
- **Recovery reinstalls your build (#744)** — `update.sh --recover` on the FEX build reinstalls the FEX DMG and its MetalSharp Wine, at its own version too. The x86_64 build's recovery is unchanged.
- **MetalFX starts off (#744)** — MetalFX upscaling is off until it is turned on, on both builds.
- **Release (#744)** — the release builds the FEX DMG beside the x86_64 one, pinning MetalSharp Wine v4.0 against its `SHA256SUMS`. A failed FEX build no longer blocks the x86_64 release. PR CI also builds and tests the FEX backend.
- **Folder access (#744)** — the app explains its requests for Documents and external and network drives. The FEX build asks for them at the first Wine Steam start, so games' saves and external Steam libraries are reachable.

### Fixed

- **Deadlock launches (#741, #742)** — direct game launches wait until Wine Steam has logged on, so a Steamworks game no longer quits when it starts while Steam is still signing in. Deadlock (1422450) gets a D3DMetal rule (about 90 FPS at 1440p on an M4 Pro). Thanks to Mohamed Elghandour ([@MohamedElGhandour](https://github.com/MohamedElGhandour)).
- **Force Quit leaves no zombies (#744)** — force-quit reaps the games it drops from its list.

## v0.80.0 — 2026-10-23

### Added

- **What's new before updating (#733)** — an available update's release notes open in a **What's new** window, rendered from the release's Markdown (headings, lists, tables, code, links), from the update banner and from Settings → Updates.
- **Choose the 1.0.0 build (#733)** — when a release carries both builds, **Download & Install** asks which one to install: **MetalSharp Arm64 with FEX** (native Apple Silicon Wine, x86 games through FEX) or **MetalSharp x86_64** (the current Wine).
- **Library Layout setting (#736)** — Settings → Backend → **Library Layout** chooses **Steam Deck** (the featured game with its dock, as before) or **Grid** (the **View all** collection). The library opens in the chosen layout at every start, and switching it switches the library behind Settings too. Saved as `libraryLayout` in `gpui-ui-state.json`.
- **x87 acceleration for every pipeline (#736)** — the hero card's game settings have an **x87 acceleration** toggle (next to msync). On, every launch gets Rosetta's x87 sidecar (`ROSETTA_X87_PATH`, `bin/x87sidecar`), whatever its graphics pipeline (DXMT, VKD3D, D3DMetal, Wine) and Sharp Library apps too; off, only the D3D9 route has it, as before. Saved as `x87Acceleration` in `configs/config.json` (`/config`), off by default.
- **macOS 26.4 notice for the Arm64 build (#733)** — choosing Arm64 with FEX shows that it needs macOS 26.4 or newer and the Mac's own version, with a one-click switch to the x86_64 build. The backend reports `fex_recommended`, `fex_min_macos` and `macos_version` from `/update/check`.

### Changed

- **The FEX update is no longer limited to macOS 27 (#733)** — the backend's macOS 27 block is gone; below 26.4 the app recommends x86_64 but lets the user continue. Settings' separate **Update to FEX** row is replaced by **What's New**.
- **Runtime bundle: WineMetalGL 3.7.0, fonts and innoextract (#734)** — `metalsharp-runtime.tar.zst` carries WineMetalGL 3.7.0 (core, Wine module and x87sidecar), Liberation 2.1.5 built as Arial, Times New Roman and Courier New (copied with Tahoma into new prefixes' `C:\windows\Fonts` by `wine.inf`), and an arm64 innoextract 1.9 in `bin/`.

### Fixed

- **Red Dead Redemption 2's first launch (#737)** — RDR2 needs the Rockstar Games Launcher, which Steam installs on the game's first run, so its first launch from MetalSharp always failed: with no launcher yet, `RDR2.exe` started directly, reported "a serious issue" and exited. When RDR2 (or GTA V Enhanced) is first found installed, the backend now prepares its launcher route in the background once (`.rockstar-prepared` in its bottle): the D3DMetal DLLs for the game and, on D3DMetal, RDR2's DX12 `system.xml`. Until the launcher is installed, launching goes through the Wine Steam client started on D3DMetal, whose environment carries WFDXCompat's launcher companion, so Steam installs the launcher and it runs; once it is installed, launches start it directly as before.
- **Nothing launched after upgrading to macOS 27 (#735)** — upgrading to macOS 27 can leave Rosetta 2 uninstalled, and MetalSharp's Wine is x86_64, so every launch failed until a fresh install re-ran setup's Rosetta step. At startup the backend now records the macOS major version, and when it reaches 27 or changes there (or nothing was recorded yet), it reinstalls Rosetta (`softwareupdate --install-rosetta --agree-to-license`) even if it looks installed. The version is recorded only after a successful install, so an offline attempt retries at the next start; output goes to `logs/rosetta.log`.
- **Setup's Rosetta check works on macOS 27 (#735)** — setup and its dependency status looked for `/Library/Apple/System/Library/LaunchDaemons/com.apple.oahd.plist` or an `oahd` on the command path. macOS 27 has neither (`oahd` is in `/usr/libexec/rosetta`), so setup reinstalled Rosetta every time and the dependency status relied on `oahd` running. Both now check that x86_64 code runs (`arch -x86_64 /usr/bin/true`).
- **Setup no longer requires `metalsharp-opengl.dylib` (#735)** — the published runtime bundle no longer carries the old sidecar, which nothing loads, so setup from it stopped at "Runtime assets are missing"; installs worked only because the 0.79 DMG ships an older runtime that still has it.
- **Moonscraper Chart Editor installs and runs (#734)** — installing `MSCE.*.Installer.*.exe` from the Sharp Library no longer fails with "innoextract is required": the backend uses the runtime's innoextract before a Homebrew one. Moonscraper defaults to DXMT (on Wine's own D3D11 it overflows a stack at startup), and an install made before this moves to DXMT at its next launch. Sharp Library launches copy any of the runtime's fonts a prefix lacks into its `C:\windows\Fonts`, so Unity's dynamic fonts no longer leave Moonscraper's input fields blank in an existing prefix; a font already there is kept.

## v0.79.0 — 2026-10-14

### Added

- **Non-Steam games in the library (#727)** — games added to Wine Steam as non-Steam games (`shortcuts.vdf`) appear in MetalSharp's library automatically, with artwork from Steam's custom grid images, then SteamGridDB by name, then the game's icon. They start through Steam by default (`steam://rungameid`); choosing a route runs the game's executable directly. Stop works for them, and closing the game from inside clears its running state.
- **Game controllers through SDL (#724)** — the bundled SDL2 is linked into the Wine runtime so `winebus` uses its SDL bus. Controllers macOS exposes only as vendor-defined HID, such as an Xbox Series X|S controller on Apple's driver, now reach games as XInput and DirectInput devices.
- **Performance cores only for Elden Ring (#720)** — a small interpose shim reports only performance cores to Wine, so Elden Ring no longer oversubscribes its worker threads under Rosetta.

### Changed

- **Local IPC over Unix sockets (#726)** — the backend API, the Steam bridge and the in-game hook no longer use fixed loopback TCP ports (9274, 18733, 19384). The backend serves `$METALSHARP_HOME/run/backend.sock` in an owner-only directory, the Steam bridge moves to `run/steam-bridge.sock` (host ABI 2.0), the unused NT IPC bridge is removed, and the backend accepts only native-client requests.
- **WineMetalGL is MetalSharp's OpenGL (#716, #722)** — every launch uses WineMetalGL (the runtime bundle now carries 3.2.0). Dead Cells' and Mosa Lina's OpenGL loaders get the later GL entry points they require.
- **Start Steam waits for a cold start (#727)** — up to 30 s instead of 12 s before reporting that Wine Steam did not become ready; the app allows 60 s for the request.
- **`DYLD_INSERT_LIBRARIES` reaches games (#719)** — the `metalsharp-wine` wrapper restores it from `METALSHARP_DYLD_INSERT_LIBRARIES`, since macOS strips `DYLD_*` variables when it runs the wrapper.

### Fixed

- **Steam's UI never appeared after a Steam client update (#727)** — when a Steam update installed a new `steamwebhelper.exe`, MetalSharp's webhelper wrapper deployment deleted it and kept the previous webhelper, which cannot talk to the updated client: the UI loaded its JavaScript and stalled. A new Steam webhelper now always replaces the kept copy, and Start Steam, the update migration's last step and **Fix Steam** restore a stale one from Steam's downloaded update package, checked against Steam's client manifest.
- **Portal launches from MetalSharp (#727)** — Portal starts through the Steam client.
- **Start Steam when the Steam helper app is refused (#725)** — when LaunchServices refuses `MetalSharp Steam.app` (a quarantined or launch-disabled bundle), Wine Steam starts directly, and the issue log records the launch's real error.
- **DOOM (2016) (#722)** — launches `DOOMx64.exe` on its OpenGL 4.5 renderer instead of `DOOMx64vk.exe -vulkan`, which fails on MoltenVK.
- **A game closed from inside stops showing as running (#716)** — the running list no longer adopts an unrelated Wine program once a direct launch's process is gone.
- **Updater install progress (#715)** — the progress bar no longer jumps backwards while the update closes MetalSharp and stops the old runtime.
- **Ubisoft Connect login blocked by bot protection (#718, #723)** — after submitting credentials, a fresh login landed on DataDome's "Access is temporarily restricted" page, which judges the browser by its WebGL GPU. Connect's WebGL ran on SwiftShader (a headless browser's renderer), and 32-bit Connect's D3D11 (Wine's wined3d) reports a GeForce GTX 470 that no current Windows driver supports. Connect's Chromium now composites in software as before, but runs WebGL on ANGLE's D3D11 (`--disable-gpu-compositing`, `--use-angle=d3d11` instead of `--disable-gpu`, `--disable-d3d11` and SwiftShader WebGL), and the Ubisoft prefix gives `UbisoftConnect.exe`, `upc.exe` and `Uplay.exe` wined3d's AMD Radeon RX 6800 XT IDs (`AppDefaults\<exe>\Direct3D`, 1002:73bf), the GPU that let the reporter log in. Games in the prefix keep their own adapter.

### Documentation

- **Fix a Broken Update** — `docs/Fix a Broken Update.md` and the README link the recovery steps for an in-app update that left MetalSharp closed.
- **README** — clearer project description and launch instructions, updated acknowledgements, and a Hall of Fame for outside contributors.

## v0.78.0 — 2026-10-07

### Added

- **Space theme** — a clean galaxy theme with its own spiral-galaxy picker icon: deep-space indigo surfaces and page background, starlight-violet accent and lavender text, a cosmic blue → violet → nebula magenta chrome spectrum on violet-black header and footer ink, and a purple underglow beneath the library dock's cards. Page background, hero/dock fades and chrome ink are now per-theme (`page_bg`, `page_bg_raised`, `chrome_ink`); every existing theme keeps its exact colors.

- **Persistent artwork cache and new chrome (#709)** — resolved artwork is recorded in `~/.metalsharp/cache/gpui-artwork/index.json`, so relaunches show cards and heroes immediately; cached art refreshes in the background, fetches run on their own thread pool, and a Steam Art Manager change refreshes only the affected games. Custom grid art can be any image format, and the header and footer get chrome bars and new icons.

### Changed

- **License changed to AGPL-3.0-or-later** (from PolyForm Noncommercial 1.0.0).
- **Ubisoft Connect header button** — after **Launch Ubisoft**, the header's primary button becomes **Stop Ubisoft** (with the Ubisoft icon) and the Steam start/stop action moves into the dropdown, instead of leaving Stop Ubisoft hidden in the dropdown. Stopping Ubisoft, or the status poll seeing Connect closed, restores **Start Steam** as the primary button.
- **Bundle tars come only from the `bundles` release** — stop tracking the stale `app/bundles/metalsharp-graphics-dll.tar.zst` (an M12-era build) and `app/bundles/fnalibs.tar.zst` (an older build than the release), which were force-added past the `app/bundles/*.tar.zst` ignore rule. Because CI only downloads a bundle when `app/bundles/<asset>` is missing, the tracked copies meant CI never tested the published assets. PR CI's D3D12 gate no longer copies the retired `dxmt-m12` lane.
- **D3DMetal Steam launcher handoff** — EVE Online's launch path (start Wine Steam with the D3DMetal environment, stage D3DMetal DLLs next to the game client, hand off through `steam://run/<appid>//` with Chromium GPU-off switches) is now a small table of launcher-gated games instead of EVE-only code. Assassin's Creed Odyssey (812140) now uses it too, replacing its Ubisoft Connect first-run crash-reporter retry monitor. Odyssey's running detection and Stop (which also stops Ubisoft Connect) are unchanged.

### Fixed

- **`grid` overflow (GHSA-38c5-483c-4qqp)** — GPUI's layout engine pins `grid` 0.18 (gpui 0.2.2 → taffy 0.9.0), and the fix shipped only in `grid` 1.0.1; a vendored `grid` 0.18.0 with the upstream fix backported is patched in.
- **Grand Theft Auto V Enhanced on D3DMetal and VKD3D** — starts the Rockstar Games Launcher directly like RDR2. On D3DMetal the game crashed in System Init (`ERR_GFX_D3D_NOD3D12`) because D3DMetal's `d3d12.dll` never loads a `d3d12core.dll` and this Agility SDK title requires one; GTA now loads `d3d12.dll` through WFDXCompat's D3D12 frontend from a new per-game `wfdxcompat-agility` lane, patched to load `d3d12core.dll` at load time for apps that export `D3D12SDKVersion`/`D3D12SDKPath`. On VKD3D the game keeps its own route and WineForge's launcher policy moves only the launcher onto D3DMetal. `GTA5_Enhanced_BE.exe` is renamed to `GTA5_Enhanced_BE.old` and replaced by a copy of `GTA5_Enhanced.exe` so the launcher starts the game without BattlEye; the same anti-cheat stub swap is restored for Elden Ring and Armored Core VI (`start_protected_game.exe`, lost when the Rust backend was removed), and the copy is refreshed after game updates or Steam verify.
- **Red Dead Redemption 2 and the Rockstar Games Launcher on D3DMetal and VKD3D** — the launcher draws its UI with D3D10.1 and exited about 3 s after start because D3DMetal lacks `DXGID3D10CreateDevice`. The graphics bundle now ships WFDXCompat's launcher companion (`Graphics/dll/wfdxcompat/`), setup stages it to `~/.metalsharp/runtime/wfdxcompat/`, and the D3DMetal route sets `WFDXCOMPAT_RUNTIME_DIR` so MetalSharp's Wine loads it for `Launcher.exe` and `SocialClubHelper.exe`. RDR2 now starts the launcher directly (with Wine Steam running) instead of through a Steam handoff that lost the route environment; both routes run the launcher on D3DMetal, VKD3D passes `-api Vulkan` with its MoltenVK lane, and D3DMetal switches `system.xml` to `kSettingAPI_DX12` before each launch.
- **Ubisoft Connect client performance** — start Ubisoft Connect with the same Chromium switches EVE Online's launcher uses (`--disable-gpu`, `--in-process-gpu`, software WebGL through ANGLE), so its CEF UI no longer runs a GPU process under D3DMetal. Applies to Launch Ubisoft, the post-install launch, and the client start before a Ubisoft game.

### Documentation

- **Docs simplified into eight canonical files (#707)** — about 40 first-party docs collapse into `docs/README.md`, a user guide, architecture, compatibility and contributor docs, with one route table, one launch flow and one `~/.metalsharp` layout.
- **CI (#706, #708)** — GPUI Preview checks out submodules for the host runtime build; the PR readiness checklist workflow is removed.

## v0.77.0 — 2026-10-04

### Added

- **Graphics routes for every library and installed programs in Sharp** — routes are staged for Steam, GOG, Epic and GameJolt games on route save and launch, and Sharp adopts installed launchers and games.
- **Install owned Steam games from Collection** — through steamcmd.
- **GOG and Epic sign-in popups** — provider sign-in popups open inside the GOG and Epic sign-in windows.
- **Settings links** — the Steam Web API and TheGamesDB key pages are linked from Settings.

### Changed

- **Native GPUI app replaces Electron (#703)** — MetalSharp's desktop app is now a native GPUI application with the same behavior as the Electron app it replaces: it drives the same C backend with the same routes, setup flow, library, settings, Sharp Library, storefront sign-ins, streaming panel and updater. The release DMG packages the GPUI app (`MetalSharp.app`, Developer ID signed), and the Electron app is removed.
- **Steam window identity** — the Wine Steam client starts through a small `MetalSharp Steam.app` helper, so its windows and Dock tile carry the MetalSharp Steam icon instead of MetalSharp's.

### Fixed

- **The Elder Scrolls V: Skyrim Special Edition** — launches `SkyrimSE.exe` instead of its launcher, and NPC dialogue (xWMA) plays through FAudio's Windows build, installed for Skyrim only.
- **AMID EVIL** — launches through the Wine Steam client, where it starts reliably.
- **Saved bottle routes** — a saved DXMT route is honored when saving, launching, checking readiness and diagnosing, and a `<Name>Launcher.exe` next to `<Name>.exe` no longer wins on directory order.
- **Steam start and stop, uninstall, shutdown and browser logins** — fixes for Steam start/stop, a crash on uninstall, slow app shutdown and in-app browser logins.
- **Runtime and release packaging (#705)** — the pinned `ntdll.so` again carries the x87 cooperative hook that release bundle verification requires, GPUI Preview CI builds the host runtime library it packages, and release signing on the self-hosted runner keeps the login keychain searchable.

## v0.76.0 — 2026-10-01

### Added

- **Per-game executable selection** — choose and persist an installed Windows game's `.exe` from Steam/Ubisoft hero settings or the GOG/Epic game card. Choices are validated to stay within the game's install folder and are applied on subsequent launches.

### Changed

- **Dependency updates (#695, #696, #698, #699)** — `@types/node`, Vite, marked and Prettier.
- **CI (#693)** — the runtime-routes test tolerates the backend's `SIGCHLD` handler reaping its child first.

### Fixed

- **Baldur's Gate 3 launch and stop (#688)** — defaults to D3DMetal with a plain Steam handoff, selects `bin/bg3_dx11.exe`, migrates bottles from the old DXMT default once, and Stop and Cmd+Opt+Q end both the Larian launcher and the game.
- **In-app updater recovery (#690, fixes #689)** — stable updates hand off to the verified recovery installer (`update.sh --recover`) after download, instead of the direct-DMG path that could leave MetalSharp closed without restarting.
- **Storefront executable selection and Ubisoft visibility (#694)** — BeamNG.drive uses its 64-bit executable on Steam, The Witcher 3 launches `witcher3.exe` instead of REDlauncher on Steam, Epic and GOG, and an installed Ubisoft copy is no longer hidden by an uninstalled Steam entry.
- **Sharp Library Open Folder (#700)** — **Tools → Open Folder** opens the selected app's bottle prefix in Finder, replacing the broken Add Asset flow.
- **`fast-uri` host confusion (#691, GHSA-58mr-gqgx-xq4g)** — the override moves to the patched 3.1.7, with a regression test.

### Documentation

- **Supported games and README** — `GAMES-SUPPORTED.md` and README updates.

## v0.75.0 — 2026-09-28

### Added

- **Ubisoft Connect library support** — launch/stop Ubisoft Connect in a dedicated D3DMetal-configured Wine prefix, map a writable external volume as Y: for game installs, discover locally installed games without account/API access, extract executable icons asynchronously into a local cache, and save/apply per-game graphics routes. Selecting a route stages its DLLs beside the chosen game executable; official Ubisoft page artwork is preferred for mapped titles, then SteamGridDB artwork is resolved with the saved Steam Art Manager API key if Ubisoft art is absent/unavailable, with local executable icons as the final fallback. Runtime migration preserves the Connect prefix and rebuilds Wine drive mappings. The user confirmed Far Cry 6 launches; other Ubisoft titles remain unverified.

### Fixed

- **Marvel Rivals launch lifecycle** — route Steam App ID 2767030 to D3DMetal by default through a Steam `-windowed` handoff, rediscover its detached game PID, and target its installed game processes for Stop and Cmd+Opt+Q.
- **Generic Wine process tracking** — recover game status from MetalSharp-managed non-Steam Wine executables when a launcher PID is lost, and let Stop/Cmd+Opt+Q kill those fallback processes.
- **Cyberpunk 2077 executable selection** — prefer `bin/x64/Cyberpunk2077.exe` for D3DMetal launches instead of relying on filesystem traversal that can select the RED launcher.
- **Ubisoft library/search lifecycle** — use the installed-game display name from Ubisoft's local uninstall registry, make search focus the matching hero game, keep Ubisoft Connect separate from Assassin's Creed Odyssey process detection, and retain Connect's tracked PID through its launcher-to-client handoff.
- **Ubisoft game process tracking** — rediscover live Ubisoft game PIDs from the exact executable command and install-directory working directory so Stop and Cmd+Opt+Q target the game, not the Connect client.
- **Ubisoft game launch selection** — ignore support/redistributable folders when selecting the game executable so launch and D3DMetal staging don't target bundled VC redistributers.
- **Steam Launch with D3DMetal Env** - Launch Steam with D3DMetal Environment so Steam can use it naturally without work-around hacks.
- **EVE Online** - Fix EVE Online Launcher loading and x64 client hand-off. 

## v0.74.0 — 2026-09-26

Launcher routing and artwork fixes, Sharp Library/setup polish, D3D9 route documentation, and the Age of Empires IV executable-selection fix.

### Added

- **D3D9 launch route** — documented the D3D9 option in the engine routes table and compatibility guide; added compatibility entries for Blasphemous 2, Balatro, and Assassin’s Creed Odyssey.
- **Assassin’s Creed Odyssey route** — launch it through Steam using D3DMetal.
- **Epic artwork fallback** — use TheGamesDB artwork when Epic metadata has no usable image.

### Fixed

- **Age of Empires IV executable selection** — Steam App ID `1466860` now prefers `RelicCardinal.exe` over competing executables such as `EssenceEditor.exe`. This selects the intended executable; it does not establish that the game successfully starts.
- **Epic graphics pipeline setup and launch** — repair Epic pipeline configuration and ensure launches use the selected route.
- **GOG Play and graphics routing** — restore Play behavior and selected-graphics-route handling.
- **Native macOS Steam launches** — route native macOS titles through the host instead of Wine.
- **Sharp Library executable routing** — select and launch the intended executable.
- **Helldivers 2 launch directory** — launch from the game install root.
- **Legacy updater recovery** — repair installations stuck in the older update/shutdown flow.

### Changed

- Polished Sharp Library and setup flows; refreshed the game compatibility page, engine-route descriptions, installation guidance, and README release links.
- Updated internal application, backend, and native project version metadata to `0.74.0`; included the release dependency batch.

## v0.73.0 — 2026-09-24

Restored library controls and VKD3D/D3D9 routes, external-library path resolution, and broad localization.

### Added

- **20-language UI localization** across the application.
- **D3D9 route** exposed in the renderer and runtime pipeline list.

### Fixed

- **Library controls and route inference** — restore missing library controls and infer the appropriate graphics route for games.
- **External Steam libraries** — resolve Wine drive paths for games installed outside the primary Steam library.
- **VKD3D route** — restore VKD3D runtime handling and its user-facing selector.

### Documentation

- Updated installation instructions and release-badge references.

## v0.72.0 — 2026-09-23

Release signing/notarization, Rosetta AVX support, VKD3D x87sidecar integration, and launch-architecture documentation.

### Added

- **Cooperative x87sidecar for VKD3D** — integrate the helper for compatibility-sensitive floating-point behavior.
- **Rosetta AVX advertisement** — advertise AVX capability to Wine games running under Rosetta; launch Isaac on the 32-bit DXMT route.
- **Compatibility entries** for Dredge and Hogwarts Legacy.
- **Star History** chart in the README.

### Changed

- License changed to PolyForm Noncommercial.
- Simplified runtime documentation to the five public launch routes and clarified D3DMetal modes, Goldberg behavior, dependency bundles, and VKD3D.

### Fixed

- Final DMG signing and notarization now run on the actual release artifact.
- Removed the VirusTotal release-scanning job and unnecessary Developer SDK validation from the DMG path.
- Made selected-member archive extraction safe, fixed zstd/hash-check error handling, and removed a stale Wine GSBASE hash check.

## v0.71.0 — 2026-09-20

Sunshine/Moonlight streaming, hardened migration verification, and setup-wizard recovery fixes.

### Added

- **Game streaming** — stream games to mobile devices through Sunshine and Moonlight, with bounded blocking operations, status re-arbitration, listener cleanup, and permission/process handling.
- **Palworld** compatibility entry.

### Fixed

- **Setup wizard completion** — restore the final “Launch MetalSharp” reference, correct the invalid page index, and remove the obsolete VC++ setup step.
- **VC++ migration/setup** — make installation asynchronous, make setup tests repeatable, recover from orphan installers, reject out-of-range PIDs and unsafe names, and handle `EPERM` as an alive process.
- **Migration verification** — pin the DXMT bridge signature/CDHash, use strict signature verification, and remove content verification that rejected valid preserved data. Existing Steam/GOG prefixes no longer receive the migration wineboot pass.
- **Streaming controls** — fix the Stream button’s drag-region hit target and restore the absolute curl path.
- **Window/theme behavior** — disable High Resolution (Retina) by default, reset corrupt saved window geometry, and correct light-theme chrome.

### Documentation

- Refreshed supported-game entries and README installation/quick-start images and instructions; clarified the VKD3D route.
- Batched dependency updates for `marked`, Biome, `@types/node`, `unplugin-icons`, and Vite.

## v0.70.0 — 2026-09-18

Major library redesign and runtime-routing cleanup, with a first-launch experience, Steam Art Manager, Wine/OpenGL work, setup improvements, and release hardening. The version was deliberately advanced from `0.61.0` to `0.70.0` to mark the major product update and complete visual overhaul—not because releases were omitted.

### Added

- **Library redesign** — themed top bar, collections/actions, settings overlay, refreshed logs and Sharp Library surfaces, themed header menus, and improved draggable window regions.
- **Steam Art Manager** — bundle the companion tool, add its launcher/control, remember the Steam path and API keys, provide first-use guidance, automatically refresh library artwork when Steam grid art changes, and let custom hero artwork override CDN art.
- **Quit guidance** — slide in a launch overlay reminding players to use Cmd+Opt+Q; leave Steam running when the shortcut force-quits games.
- **Startup and updater UX** — add the first-launch video, updater download progress and periodic release checks, and Markdown-formatted release notes.
- **Steam setup and runtime support** — show installation stages, prepare Wine wrappers before launch, make preflight actionable/best-effort, and bundle required archive/icon/zstd tools.
- **WineMetalGL OpenGL lane** — port the host OpenGL driver to Wine 11.17, record its host-driver hash, and select the appropriate `ntdll` variant for each Wine launch.
- **Unified gated ntdll runtime** — promote the unified runtime and ship the Wine GSBASE build for Unity/DXMT; update the pinned runtime hash for the Overwatch-safe rebuild.
- **Game compatibility and launch routing** — add/default routes for Witcher 3, Master Duel, Team Fortress 2, Ori, Nidhogg 2, and selected D3DMetal titles; select the CS2 executable correctly.
- **Steam route persistence** — create bottle manifests when saving routes and provide a 32-bit DXMT native-host bridge.
- **Wine Mono 11.3.0** bundled by default, with licensing documented.
- **macOS 14 support work** — target runtime components appropriately and harden the DXC container shim.
- **Installation** — clear Gatekeeper quarantine during install steps, use bundled tools without requiring Homebrew, and improve Steam installation setup.

### Changed

- Consolidated graphics route names and behavior: retired M12 runtime checks, folded DXVK fallback into VKD3D, rebuilt the DXVK lane for x86_64, and retired its i386 lane; preserve the selected `ntdll` variant and route-specific graphics environment.
- Retired outdated documentation/roadmaps and rewrote the install, route, Wine, D3DMetal, and Vulkan guidance; added a Steam repair guide/script.
- Refreshed the brand icon, default Electron window size, Retina behavior, Steam display scaling, and draggable header controls.
- Updated release and dependency workflows; dependency updates included Electron 44, `marked`, Iconify/Lucide, Biome, and the Vue Vite plugin.

### Fixed

- **Steam launch/runtime** — keep Wine Steam startup responsive; repair Steam installation-button behavior; restore Steam wrapper functionality; keep setup and launch controls responsive.
- **Backend routing and games** — reconcile Steam graphics routes with D3DMetal launches, preserve the correct route when switching, and ensure the Helldivers 2/CS2 launch paths are correct.
- **Updater/release** — publish progress atomically, derive DMG version from package metadata, report backend-version mismatches, narrow verification extraction, synchronize graphics/ICD checksums, and accept the DXMT manifest emitted by setup.
- **Security/dependencies** — address `js-yaml`, `tar`, `nanoid`, `fast-uri`, and `xmldom` advisories; authenticate VirusTotal uploads.
- **Setup and UI** — fix Steam installation preflight and separate library drag regions from interactive header controls.
- **Uninstall** — remove MetalSharp-owned data safely without deleting unrelated user data.

## v0.61.0 — 2026-08-28

Hand-written C backend becomes the active runtime; adds third-party launchers, GameJolt, emulators, and signed-runtime migration/release work.

### Added

- **Hand-written C backend** — make it the active runtime reference, implement launch/runtime and Steam-sync behavior, and add backend parity comparison/normalization tests and crash reports. Remove the Rust backend after parity work; remove obsolete “basic” file suffixes and local absolute rule paths.
- **Launcher integrations** — add GameJolt and isolated Epic, Ubisoft, Rockstar, EA App, and Battle.net launcher/library support; add a native Epic library. Battle.net was subsequently removed as a supported launcher and isolated on Wine Staging while that integration was evaluated.
- **Emulator libraries** — add managed PCSX2, RPCS3, and SharpEmu environments; add experimental shadPS4 library/capability manifests and safe update handling; add emulator library sidebars and setup actions. Remove the dormant RPCS4 provider, simplify emulator actions, and accept PS2 images.
- **FEX update channel** for runtime updates.
- **Theme polish** for Beach and Forest themes; official PS3 firmware link/button and firmware onboarding for RPCS3.
- **PolyForm Noncommercial licensing** and community health files.

### Changed

- Keep the C backend alive for long operations; keep it alive during the update handoff while managed Wine processes are stopped; make migration and ordinary relaunch paths work with the new backend.
- Preserve GOG installation state when stopping and correctly resolve installed GOG games for launch. Keep the dedicated Sharp Library launcher setup out of the general setup flow.
- Add native tool paths and bundle/runtime hash refreshes; document Homebrew-tap installation and compatibility testing.
- Refresh release bundles from the published manifest, pin signed-runtime hashes, split and scan release DMGs with VirusTotal, and update CI for Rosetta/native C-backend and PCSX2 archive/capability tests.
- Batch Electron, Biome, Node type, and Rust `libc` dependency updates.

### Fixed

- **Steam library** — refresh library contents and executable routing, preserve external-library/game sync, fix TF2 executable selection and Steam setup, and align C migration with Rust preservation behavior.
- **GOG and launchers** — preserve GOG install state after Stop; resolve installed GOG games; repair GOG auth artwork and Mono persistence; make launcher environments isolated.
- **Emulators** — make PCSX2 capability and PS2 image indexing exact; complete RPCS3 folder onboarding; avoid redundant shadPS4 manifest writes and clean interrupted updates safely; bind imports to detected runtime capabilities.
- **Migration/runtime** — match C migration behavior to existing data preservation, normalize quarantined assets, use fixed macOS tool paths for bundle staging, and keep signed-runtime verification aligned with release bundles.

## v0.60.0 — 2026-08-17

Standalone VKD3D-Proton lane, global game controls, route-aware library refresh, and the glass-header/theme experience.

### Added

- **Independent VKD3D-Proton lane** for D3D12 through Vulkan/MoltenVK, with pinned runtime payloads staged during install/migration and protected from DXMT route contamination.
- **VKD3D route support** — deploy DXVK components for D3D9/10/11, configure MoltenVK and DXVK runtime options, add diagnostics and `dxvk.conf`, and route games that resolve to M12/VKD3D through the lane. Keep an explicit DXMT rollback and seed DXMT configuration/markers for DXMT bottles.
- **Global Cmd+Opt+Q** to force-quit running games while leaving Steam alive.
- **Sidebar controls** for MetalFX scale (`1.75`, `1.50`, or off), Msync, and controller input; bundle the XInput controller shim DLLs.
- **Library lifecycle refresh** — refresh library state automatically and return a stopped game’s card to Play, including when a game exits externally; discover installed games in shared external Steam libraries and refresh after installs.
- **Glass migration wizard** and redesigned setup wizard; refresh the library/logs UI, theme picker, and game cards.
- **Themes** — add Banana, Lava, Beach, and Xray; make the picker scrollable and remove the developer theme from normal selection.
- **Noncommercial license and runtime installer**, plus community health files.

### Changed

- Move the HTTP backend from `tiny_http` to multi-threaded Axum with a blocking pool.
- Replace M9/M10/M11/M12 labels with the public graphics route names; retire M9 and remove M12 from user-facing selectors.
- Keep VKD3D’s Vulkan/MoltenVK surface in its own runtime lane and never deploy it into DXMT `system32`; avoid re-running the VKD3D installer during bottle saves.
- Update compatibility rules and pipeline labels, including the Sons of the Forest DXMT route and the 9 Kings VKD3D diagnostic override.

### Fixed

- **Process control** — restore force-kill ownership checks for Wine argv, parse Windows executable arguments correctly, register the `/game/running` IPC route, poll registered PIDs, and keep library cards in sync with game exits.
- **Steam library** — show the library before slow scans, make `/scan` single-flight, detect new installs promptly, make Refresh perform a full scan/reload, sync external-library games, hide Wine Steam desktop shortcuts, and stage the Steam runtime for D3DMetal bottles.
- **Protected launches** — prepare D3DMetal protected games without blocking non-D3D12 titles on Agility SDK setup.
- **Pipeline transitions** — quarantine stale VKD3D `d3d12core.dll` when switching to DXMT and self-heal `dxmt.conf`.
- **Security and dependencies** — patch the `undici` Dependabot alerts and tighten release/DMG bundle handling.

## v0.59.9 — 2026-08-15

### Fixed

- Pin the DXMT Metal shader version to Metal 3.1 (`310`) for the shipped graphics runtime.
- Correct the README release badge.

## v0.59.7 — 2026-08-15

### Fixed

- Rebuild the DXMT graphics DLLs for the macOS 14 / Metal 3 minimum deployment target.
- Clarify public graphics-route descriptions in the README.

## v0.59.5 — 2026-08-13

Major security/stability hardening across the local API, process control, Wine compatibility shims, DXMT/VKD3D routes, installer/updater, and release packaging.

### Added

- **VKD3D-Proton public lane** — rename M12 to VKD3D, retire the separate M9 route, unify M10/M11 as DXMT and their 32-bit variants as DXMT (32-bit), and use DXVK-MacOS for D3D9/10/11 on the Vulkan route. Keep DXMT and VKD3D payloads separate; pin MoltenVK/DXVK assets, configure Vulkan, deploy the expected DLLs, and add route/bundle checks.
- **GPTK 4 beta 2 optional overlay** with allowlisted repair endpoint and conditional download; retarget the optional overlay to GPTK 3.0 and refresh its state after D3DMetal settings changes.
- **EAC support substrate** — package the Linux EAC substrate, stage it across installs/migrations, add opt-in game-card controls and protected-game rules, validate assets on clean builds, and verify protected launcher files remain untouched.
- **Force-quit and stuck-game recovery** — add backend process-tree ownership, detach/reap Wine helper processes, and allow the UI to evacuate hung games safely.
- **FNA/Mono and native host compatibility** — add a managed-executable bridge and harden Win32, loader, networking, audio, and threading behavior (details in Fixed).

### Changed

- Remove Developer SDK packaging and requirements from DMG/release manifests and stop verifying the retired DXMT-VKD3D SDK lane.
- Use a version-aware WineMetal shader configuration and rebuild DXMT for the supported macOS/Metal baseline.
- Update setup/migration screens to glass styling and redesign setup with the application logo, Rethink Sans, glass, and foil styling.
- Batch Electron, Vue, Vite, Iconify, Biome, Rust networking/database, and support-library dependency updates; restore formatting gates in CI.

### Fixed

- **Local API and process security** — authenticate local backend requests; bound request bodies; validate Steam AppIDs; constrain process termination to MetalSharp-owned executable/process trees; fix game-process argv ownership; reject unsafe GOG auth flags; prevent local path traversal in Sharp Library artwork/cover writes; reject symlinked cover directories; guard uninstall targets; safely handle privileged updater paths and DMG ejection; verify downloaded installer artifacts.
- **Updater/install/release** — compare prerelease versions correctly, publish DMG versions from package metadata, surface backend-version mismatch as an error, clean failed Steam staging prefixes, never delete a Steam prefix before reinstall succeeds, inject the EAC substrate into the scripts-tools bundle, verify pinned bundle checksums, and harden package preparation.
- **Win32/kernel32/loader** — back SRW locks with mapped pthread state; fix `LoadLibrary` resolution, `GetModuleFileNameA`, `RtlLookupFunctionEntry` null-image handling, environment-variable shims, UTF-16 entry points/string termination, PE relocation/import/export/resource bounds, module find-data filenames, thread exit/completion reporting, named-pipe directory/handle behavior, and per-call pipe handles.
- **Networking/audio** — implement `WSAWaitForMultipleEvents` over real events, honor `TIMEVAL` in `select`, bound `GetAdaptersAddresses`, guard DirectSound buffer lifetime, synchronize CoreAudio callback state, bound stereo render output, clamp X3DAudio matrix stride, and release Mach send rights on every error path.
- **FNA/Mono and launch** — handle `LoadLibrary` failures and UTF-16 names; preserve borrowed handles in `CloseHandle`; pass managed executable parameters through the mscoree bridge; constrain FNA game directories; stop returning the game directory when executable resolution fails; scope Process Manager shutdown; and restrict teardown to owned process trees.
- **API and settings** — atomically persist settings and synchronize state; remove duplicate Rust-bridge listener lookups; isolate compatibility database fixtures; add tests for the security and runtime fixes.

## v0.59.1 — 2026-08-08

Stabilizes the new Mono/FNA and VKD3D launch routes, improves game-stop controls, and adds consented developer diagnostics.

### Added

- **Cmd+Q game stop** and UI launch controls; center sidebar launch controls and update registered-process polling so cards return to Play on game exit.
- **PostHog developer diagnostics** for consented diagnostic reporting.
- **Reminiscence** M11 compatibility rule; **Stardew Valley** routes through the FNA/Mono path.

### Fixed

- **Mono/FNA** — restore Steamworks before FNA handoff, stage Terraria launcher by executable name, support Terraria WinForms/ReLogic.Native shims and Stardew Steamworks.NET, route .NET Core games correctly, repair wrapper/Mono/.NET 6/GDI+ and Unity launch regressions, and guard runtime directory and DLL staging.
- **VKD3D/MoltenVK** — synchronize VKMT/MoltenVK on install; resolve its lane before Wine’s own libraries; use the validated VKMT stack to boot Control; deploy DXVK `dxgi` + `d3d11` for D3D11-on-VKD3D; direct-launch with real Steam files; refresh caches/diagnostics; isolate `system32` deployment and freeze the bottle route during save.
- **DXMT** — select macOS-appropriate Metal shader versions.
- **Pipeline state** — isolate graphics DLLs when switching routes and mutate runtime pipeline rules consistently with bottle state.
- Preserve the saved theme on startup and fix Steam launch/bottle-spinner races.
- Update `js-yaml` and resolve Rust/clang formatting CI failures.

## v0.59.0 — 2026-08-06

Introduces versioned Mono/FNA profiles, launch routing and payload deployment; adds controller and graphics controls.

### Added

- **Mono profile discovery and routing** for Unity Mono, FNA, XNA, MonoKickstart, and IL2CPP. Detect baseline versus modern Mono requirements, deploy version-matched prebuilt runtime payloads when saving a bottle, and dispatch kickstart launches without compiling at launch time.
- Bundle version-matched Unity Mono, XNA, SDL3, and related runtime payloads; add readiness checks and route-specific configs.
- **Controller input** selector for XInput/DInput shims and ship the corresponding DLLs in `lib/metalsharp`.
- **Sidebar MetalFX and Msync toggles**, including MetalFX scale selection and passthrough of the selected factor.
- Move the D3D12/M12 stack to VKD3D-Proton (D3D12 → Vulkan → MoltenVK), with DXMT rollback available.

### Fixed

- Isolate MetalFX/MSync settings and stop environment overrides from leaking into the wrong launches.
- Repair bottle-save races, stale component state, migration config survival, M12 install reconciliation, and failed Wine-prefix migration cleanup.
- Isolate MetalSharp’s Wine runtime from foreign launchers such as CrossOver/SakuraGiri, disable verbose Wine tracing by default, and preserve legacy OpenGL compatibility contexts.
- Fix the mapped-address virtual-memory test and add the Mono-route discovery roadmap/changelog and bundle manifest updates.
- Batch Dependabot dependency updates.

## v0.58.0 — 2026-08-04

### Added

- Banana, Lava, Beach, and Xray theme packs; make the theme picker scrollable and remove the developer theme from user-facing selection.
- Noncommercial license and a runtime installer.
- Community health files and support guidance.

### Fixed

- Patch `undici` security advisories across affected dependency lines.
- Clarify README graphics-route names, 32-bit D3D10/D3D11 coverage, Apple Silicon/ARM64 build details, Homebrew installation, and release/download links.

## v0.57.0 — 2026-07-27

### Added

- New library column layout, theme-aware cards and photo textures; ship theme packs, a theme picker, and developer library-preview mode.
- Document Homebrew-tap installation.

### Fixed

- Clean migration state before relaunch.
- Correct the Jedi: Fallen Order title and refresh supported-game entries.
- Update Electron, Electron Builder, Vite, Vue plugin, Biome, and Rust `libc` dependencies.

## v0.56.8 — 2026-07-22

### Changed

- Refresh the library and Logs interfaces.
- Update the vulnerable `fast-uri` dependency to 3.1.4 and refresh README information.

## v0.56.5 — 2026-07-21

### Added

- **MoonScraper installer support** — detect Inno Setup installers, extract their payload natively, install the discovered app into the right Sharp Library bottle, and document the fallback.

### Fixed

- Automatically synchronize installer bottles and support WineBare installers.
- Tighten Java/WebView detection so scan noise from large files does not cause false positives.
- Remove an installer bottle when uninstalling its app and use standard fallback artwork.
- Refresh app screenshots and description.

## v0.56.3 — 2026-07-21

### Added

- **OpenGL 2–4 bridge** — port the OpenGL bridge from PR #307 and complete its CMake/cherry-pick integration.
- Port the library UI and visual polish; add SharpView M12 dry-run/timeouts and Settings restart UX.

### Fixed

- Repair Homebrew installation in the setup wizard and parse `mtsp-rules.toml` using the TOML 1.x document API.
- Enforce i386 DXMT installer lanes, gate the Developer SDK, and stop rebuilding M12 in the installer CI path.
- Patch the `brace-expansion` ReDoS advisory and synchronize dependency locks; update Prettier, Electron, Vue, Node types, Iconify, TOML/Rust crates, and GitHub Actions.
- Exclude third-party submodules and SDK caches from clang-format checks; fix Rust map iteration lint.

## v0.56.1 — 2026-07-17

### Fixed

- Restrict release migration to the prefix-only operation and preserve the expected runtime/migration contract.
- Repair clean M12 runtime setup and cover all Agility SDK cache surfaces with tests.
- Keep the bottle workspace inside its game card.

### Changed

- Refine sidebar glass/translucency and active-navigation styling, synchronized with the selected app theme.

## v0.56.0 — 2026-07-17

### Added

- **M12/DXMT runtime separation** — isolate the M12 DXMT lane, freeze validated DXMT production surfaces, enforce bundle/deployment and direct-launch contracts, and add conformance gates.
- Gate Agility SDK setup on game requirements; update the default M12 rule to the proven launch shape and repair Agility installation/routing.
- Add a glass migration window and simplify bottle runtime-status UI.

### Fixed

- Verify M12 bottle saves, protected launches, and runtime receipts; refresh preserved bottles during migration.
- Restore sidebar glass outside low-performance mode and keep loading spinners active in low-performance mode.
- Clarify migration phase UI; remove redundant DMG-clean setup checks and Wine probes from release gates.
- Update release tooling/dependencies, including artifact actions, electron-builder, Vite, Iconify, Biome, and CodeQL actions.

## v0.55.1 — 2026-07-15

### Added

- Make the Developer SDK an opt-in release artifact and detach DMG release creation from it.

### Fixed

- Harden post-update migration handoff and bottle operations/backend recovery.
- Use native TLS for backend downloads.
- Keep long-running GOG backend requests alive.
- Synchronize application, backend, and native version metadata.

## v0.55.0 — 2026-07-15

Introduces the standalone C backend/release path and its contract tests, architecture checks, and release-bundle pipeline.

### Added

- **Standalone C backend** — create the C runtime and tests, ship it through the pinned Rust-to-C compiler, capture a standalone link manifest, force a portable SHA-2 backend, and validate Electron calls against C routes.
- **Backend contract suite** and test-count enforcement; validate the C backend in DMG workflows and keep production DMGs on the C-only backend path.
- **Release pipeline restoration/hardening** — restore bundle builds, refresh stale locked release bundles, validate C-only bundle setup, verify the DMG and release inputs, and make backend updater port handoff reliable.
- Make macOS target architectures explicit and keep Wine test targets x86_64.
- Restore CodeQL C++/TypeScript analysis and add release/build job-control contracts.

### Fixed

- Fix the backend contract for `0.55`, Homebrew setup detection, Terminal launch, Electron backend import order, C-only installer bundle resolution, DXMT MinGW GUID formatting, and release-bundle refresh.
- Address Rust clippy warnings on Rust 1.97; remove obsolete Rust CodeQL analysis.

### Changed

- Clarify C backend runtime ownership and use C backend artifacts consistently.
- Update README and batch Electron, Vue, Iconify, Biome, Node types, and GitHub Actions dependencies.
- Add and then revert a post-Rosetta exit-strategy roadmap pending further evaluation.

## v0.54.5 — 2026-07-09

Testing-surface hardening, pre-commit strictness, and compatibility database refresh.

### Added

- **`tools/ci/validate-rules-toml.py`** — lightweight Python validator for `configs/mtsp-rules.toml`. Catches: TOML parse errors, duplicate `[overrides.APPID]` sections, missing/empty `name`, missing/unknown `pipeline`, and unrecognized sub-table keys.
- **`tools/ci/check-doc-freshness.py`** — warns on docs without an `Updated:` header or older than 120 days; also verifies `CHANGELOG.md` has a section for the current version. Warn-only by default; `--strict` makes it an error.
- **`.github/hooks/pre-commit`** + README — opt-in shared pre-commit hook. Runs `clang-format --dry-run --Werror`, `tsc --noEmit`, `biome ci`, `prettier --check`, and the rules-TOML/doc-freshness validators locally when relevant files are staged.
- **609 default rule entries** for Steam AppIDs — bulk-add of game compatibility rules for DX9/10/11/12 pipelines, sourced from Steam store data and community testing. Pipeline distribution: m9: 54, m10: 2, m11: 471, m11_32: 70, m12: 12.

### Changed

- **Pre-commit policy: fail-hard on missing toolchains.** The hook fails when required formatting, Node, or Python tooling is absent instead of silently skipping checks.
- **Compatibility database** — `docs/compatibility/GAMES-SUPPORTED.md` now documents the M9, M10, M11, M11-32, M12, and D3DMetal pipeline coverage and corrects the Party Animals AppID (1260320; the prior 1823720 was incorrect).

### Fixed

- **Party Animals AppID correction** — was 1823720 (Mail Mole); correct ID is 1260320.

### Documentation

- Added `**Updated:** 2026-07-08` headers to 37 docs that lacked a date stamp.
- Archived dead/historical roadmaps to `docs/archive/roadmaps/`. `docs/archive/README.md` documents the archive policy.
- Removed `docs/compatibility/game-compat.md` (a 4-line redirect stub pointing to GAMES-SUPPORTED.md).

## v0.54.1 — 2026-07-08

M11(32)/M10(32) bottle visual fix, GOG/OAuth hardening, Wine Mono bundling, Steam DLL cache, and D3DMetal save feedback.

### Fixed

- **M11(32)/M10(32) bottle visual dropdown** — (#256, #258) bottles and library cards now correctly surface the 32-bit variants; the dropdown expands only the active row, and `(32)` annotations appear in the right places.
- **GOG OAuth** — (#258, #259) replace the Safari AppleScript browser polling with a bundled Electron `BrowserWindow` helper. Restores the app icon on the OAuth window and surfaces GOG as a fully-supported library source.
- **Wine Mono install** — (#258) bundled wine-mono-11.2.0 installs asynchronously with progress; old mono is cleaned up before reinstall; `wine-mono-11.2.0.marker` written on success.
- **Steam DLL cache** — (#258) for `steam_interfaces.txt` Goldberg toggle, ensure DLLs are present and the cache is regenerated if empty/incomplete.
- **D3DMetal save feedback** — (#258) library cards now show the actual D3DMetal bottle state on save; stale manifests are normalized.
- **`winemetal.so` deploy** — removed an incorrect copy of `winemetal.so` to `system32` during i386 repair that was being overwritten on every save.

### Documentation

- **README** — GOG compatibility section, Discord badge, and a few wording passes.

## v0.53.5 — 2026-07-08

M11(32)/M10(32) bottle save correctness.

### Fixed

- **Bottle save / DLL surface for 32-bit pipelines** — the i386 DXMT lanes now save bottles correctly. The previous implementation swapped DLLs but did not rebind the bottle manifest to the right `bottle_id`, so saves appeared to succeed but pointed at the wrong `drive_c` snapshot. Also resolves the `(32)` exe-resolution edge case where the loader would pick the 64-bit exe on a 32-bit pipeline.

## v0.53.0 — 2026-07-08

32-bit DXMT routes for M11/M10, MetalFX live toggle, and Process Manager GPU overlay.

### Added

- **M11(32) and M10(32) DXMT routes** — (#253) 32-bit D3D11 and D3D10 games now route through the i386 DXMT lanes. The new `M11_32` and `M10_32` PipelineId values are wired through the rules engine, the bottle doctor, and the graphics runtime repair path.
- **M11(32)/M10(32) staging + doctor** — the i386 DXMT lanes are staged alongside the existing x86_64 lanes, and the bottle doctor checks the right DLLs for each variant.
- **Process Manager performance overlay** — ported from the 0.51 branch, with an interactive vcrun2019 repair button and honest CPU temperature reporting (no more `kIO*` shim).
- **MetalFX Spatial Upscaling live toggle** — in the Process Manager overlay, the user can flip MetalFX on/off per-process without restarting.
- **GPU load overlay** — the Process Manager now reports real GPU utilization, not the placeholder value.

### Fixed

- **Hades + Titan Quest through M11(32)** — (#254) Hades and Titan Quest now resolve to the `(32)` exe and the bottle DLL surface checks the right DXMT files.
- **GOG migration metadata** — preserves GOG bottle metadata across migrations.
- **CI bundle hook list** — adds a missing line continuation in `verify-bundles.sh`'s runtime hook list.

## v0.51.0 — 2026-07-01

GOG MetalSharp Games launcher, M12 release path, D3DMetal GPTK explicit lane, dependency hygiene, and Electron theme polish.

### Added

- **GOG MetalSharp Games launcher** — (#242) a fully separate GOG launcher built on the `gogdl` downloader. GOG OAuth now flows through a bundled Electron `BrowserWindow` (replacing the previous Safari AppleScript bridge). GOG prefixes are managed end-to-end, GOG cards get artwork, and the GOG install path is shared with the Steam path for compatibility surface purposes.
- **M12 release runtime path** — release CI now installs the DXMT build tools and MinGW toolchain and verifies the M12 archive layout. The `chore: bump release version` script verifies all 5 version locations are in sync.
- **D3DMetal GPTK explicit lane** — #231 adds a dedicated `D3DMetal` lane separate from `M12`, with its own bottle repair actions, runtime staging, and Titan Quest M9 rule.
- **D3DMetal → M12 route switching** — bottles can be switched between D3DMetal and M12 with the right DLLs swapped automatically.
- **M12 winemetal sidecar validation** — release CI validates the staged `winemetal.dylib` and `winemetal.so` sidecars.
- **Process Manager performance + process controls** — the in-game overlay now has explicit performance and process controls (per-process kill, GPU usage, etc.).
- **Developer theme preview** — a new developer theme that uses neutral sidebar active text and an honest library card grid.

### Changed

- **Library card grid** — cards now lay out in a fixed 2-column grid; glass sidebar active route shimmers on route change; the developer theme is opt-in.
- **Dependency bumps** — bumps `vue`, `lucide-icons`, `biome`, and `electron`. Patches vulnerable npm transitive deps.
- **CI: CodeQL C** — restored and then removed (job was kept active in the meantime).
- **Subnautica 2** — now launches directly on M12 (no more guard).

### Fixed

- **M12 normal launch pipeline** — guarded staging for normal launches (not just Steam).
- **M12 Steam launch artifact staging** — guarded.
- **GOG OAuth callback capture** — OAuth callback tabs are now captured correctly.
- **GOG prefix setup state refresh** — GOGDL is provisioned during prefix setup.
- **GOG uninstall + retry state** — hardened.
- **Bottle profile save isolation** — saves no longer share state between D3DMetal and M12.
- **M12 runtime repair contract** — CI checks added.
- **M12 unix sidecar staging** — staged for game launches.
- **M12 command/present milestone logging** — milestones are now logged in the runtime.

## v0.50.0 — 2026-06-13

M12 DXIL vertex input hardening, RE4 diagnostic capture, and the M12 cube pipeline CI gate.

### Added

- **M12 DXIL vertex input mapping** — uses vertex pulling for DXIL vertex inputs (replaces an earlier "share unix winemetal" attempt that was reverted). The shared IA metadata builder is now used by both the M12 cube runner and the game launch path.
- **M12 fragment bindings hardened** — compute binding completeness logs added; zero-draw swapchain presents classified; direct swapchain clear work recorded; command list lifecycle traced.
- **M12 render encode path hardened** — encodes go through the new M12 render encode path.
- **M12 shader present path hardened** — and a defined M12 shader engine contract.
- **M12 game-local launch path** — defined; a bottle repair checklist and a native repair fallback were added.
- **Steam prefix init without wineboot** — speeds up launch on cold bottles.
- **DXMT winemetal migration staging** — verified.
- **Elden M12 shader corpus** — added for shader testing.
- **MTSP game rules + M12 fallback DLL checks** — updated.
- **Sharp artwork fallback** — uses fallback art for games missing images.
- **Phase 1–9 hardening** — diagnostic observability, bottle route contract hardening, M12 artifact verification, shader/PSO cache diagnostics, Metal binding descriptor hardening, command replay/barriers/visibility contract, runtime/migration perf cleanup, Mono/FNA/XNA reliability, release gates.
- **M12 cube pipeline CI check** — the standalone M12 cube runner is restored and hardens the M12 cube unix dylib staging; release CI runs it on every push.
- **Ad-hoc deep signing for DMG packaging** — the DMG build now signs deeply (Developer ID + notarization).
- **M12 dxmt surface isolated** — (#201) the updated M12 DXMT surface is isolated from M11.

### Fixed

- **RE4 DXMT diagnostics** — captured and staged.
- **mscompatdb disabled for M12 launches** — bypass wrapper load for M12; the wrapper is no longer needed because M12 uses the native DXMT surface.

## v0.46.5 — 2026-06-11

Steam secure launch args for protected games, FNA asset repair, GPTK prefix seeding, and D3DMetal offline launches.

### Added

- **GPTK repair, launch routing, and library UI hardening** — (#197) GPTK repair status is now surfaced in the library UI, with a clear launch-routing decision.
- **FNA runtime asset repair** — (#198) bottles with FNA games now repair their runtime assets (fnalibs bundle) on save.
- **FNA asset bundle repair (release)** — (#199) the release DMG verifier checks the fnalibs bundle.
- **GPTK prefix reseeding** — GPTK prefixes are now seeded with the D3DMetal DLLs and reseed themselves when the prefix is regenerated.
- **Party Animals steam secure args** — `PartyAnimals` (correctly appid 1260320) now launches with `-steam -secure`.
- **GTA V steam secure args** — `GTA5.exe` now launches with `-steam -secure`. Rockstar runtime prerequisites (C++ redist, scripthook) are preflighted.
- **BeamNG M11 secure rule** — `BeamNG.drive` routed through M11 with secure args.
- **Researched default launch args** — Epic and Ubisoft launcher bottles (and other researched titles) get default secure launch args.
- **Sharp Library launcher defaults** — the Sharp Library store launches games with sane default args; PR review state warnings are fixed.
- **D3DMetal offline launches** — D3DMetal Steam launches now default to running offline (no Steam client needed for single-player titles).
- **GPTK VC redist seeding** — GPTK prefixes now include the VC redistributable.
- **Mono FNA bottle save verification** — Mono FNA bottles are verified on save.

### Changed

- **Steam secure launch args** — deployed for `PartyAnimals`, `GTA5`, and `BeamNG.drive`; skipped on D3DMetal launches (which are offline).
- **Migration post-wineboot Steam updater dismissal** — the post-wineboot Steam updater is dismissed during migration so it doesn't block completion.


## v0.46.0 — 2026-06-11

Install hardening, backend lifecycle, Lucide icons, uninstall, and compatibility updates.

### Added

- **VC++ 2015-2022 runtime setup step** — new step in the setup wizard with x64 and x86 install cards. Downloads from Microsoft, runs via Wine `/install`, idempotent.
- **Kingdom Hearts HD 1.5+2.5 ReMIX** (appid 2552430) and **HD 2.8** (appid 2552440) — M11 pipeline rules, preferred EXE names, process patterns.
- **Uninstall MetalSharp** — Settings → Danger Zone button. Confirms, kills processes, `rm -rf ~/.metalsharp/`, shows success dialog, detached shell trashes `.app` from `/Applications`.
- **Lucide icons** — 26 inline SVGs replaced with tree-shaken `unplugin-icons` + `@iconify-json/lucide` components across 6 Vue files.
- **Dev-mode backend auto-restart** — `ensureRunning()` auto-restarts in dev mode so binary swaps work without manual restart.

### Changed

- **Backend lifecycle** — `killProcess()` sends SIGTERM then SIGKILL on quit. Production `ensureRunning()` no longer auto-restarts — only `start()` spawns. `cleanup()` is async and awaited in `before-quit`.
- **Goldberg emulator hardened** — install idempotency checks only core DLLs; `steam_interfaces.txt` regenerated if empty/incomplete; diagnostic logging on missing runtime.
- **Sharp Library Steam routing** — `SteamSetup.exe` routed to `steam::install_steam()` (correct `~/.metalsharp/prefix-steam/`); `Steam.exe` routed to `steam::launch_wine_steam()`.
- **GPTK prefix seeding** — macOS `ditto` replaces file-by-file copy for ~2GB/9000+ files; post-wineboot validation.
- **What's New modal** — fixed 640px width with compositing layer isolation and enlarged Close button tap target.

### Fixed

- **Dosdevice symlink guards** — snapshot/restore all dosdevice links around wineboot; post-check verifies `c:→drive_c` survived.
- **Wineboot migration window wait** — blocks completion until Steam self-update windows close.
- **External drive Z: drive** — `Z:\Volumes\...` fallback for external Steam libraries with idempotent `z:→/` dosdevice symlink.
- **Install wizard hardening** — Celeste `steam_api` fallback paths; Steam installer crash suppression.
- **Goldberg appid at toggle time** — `ensure_steam_emu_if_active()` repairs DLLs only; `ensure_real_steam_dlls()` deploys real Steam DLLs for normal launches.
- **Library grid row isolation** — bottle dropdown expands current row only.
- **CI test race** — unique migration preserve temp dir per thread.
- **CodeQL alerts** — resolve 3 `cpp/integer-multiplication-cast-to-long` in `CoreAudioBackend.cpp`.

## v0.45.5 — 2026-06-10

Migration prefix external drive support.

### Fixed

- **External Steam library migration** — migration handles Steam libraries on external drives by discovering their volume roots and creating correct dosdevice symlinks.
- **Wineboot on Steam prefix** — migration runs `wineboot -u` on the Steam prefix after update to register new Wine DLLs and registry entries.

## v0.45.0 — 2026-06-08

Post-update migration wizard, FNA Mono hardening.

### Added

- **Post-update migration wizard** — when the updater completes, MetalSharp re-launches into a migration view that preserves user data (settings, bottles, compatdata, Sharp Library apps) while installing the refreshed runtime.
- **VC++ and DirectX redistributable preflight** — runtime doctor checks and installs common redistributables.

### Fixed

- **FNA/Mono config templates** — ships Mono config templates in app bundle, guards against empty config files.
- **Setup wizard welcome page** — updated descriptions to match actual feature set.

## v0.44.0 — 2026-06-04

EAC toggle, kernel translation IPC bridge.

### Added

- **EAC offline toggle** — per-game `_winhttp.dll` deployment for offline EAC bypass with toggle UI in game cards.
- **Kernel translation IPC** — native macOS IPC bridge for Wine kernel32 translation layer.

## v0.40.0 — 2026-05-28

DXMT D3D12 support, M12 pipeline.

### Added

- **D3D12 to Metal via DXMT** — M12 pipeline for D3D12 games using DXMT's Metal backend.
- **Per-game shader and pipeline cache** — persistent cache dirs under `~/.metalsharp/shader-cache/` and `~/.metalsharp/pipeline-cache/`.

## v0.38.0 — 2026-05-24

Bottle manifest system, runtime doctor.

### Added

- **Runtime bottles** — bottle manifests under `~/.metalsharp/bottles/` with per-bottle prefixes, profiles, component state, and launch logs.
- **Runtime doctor** — per-bottle diagnostics for profile, compatibility, redistributables, and component repair.

## v0.35.0 — 2026-05-20

Linux packaging, anti-cheat evidence.

### Added

- **Linux DEB packages** — Debian package build and publish to GHCR via CI.
- **Anti-cheat evidence endpoints** — Steam anti-cheat evidence, module probe, and delta audit for protected launcher handoff analysis.

## v0.33.0 — 2026-05-19

Beta 7. Runtime bottles, installer profiles, migration wizard.

### Added

- **Installer bottle support** — Sharp Library classifies `.exe`/`.msi` installers, launches in bottle-aware Wine prefixes, scans for installed apps.
- **Migration wizard** — preserves user settings, Steam metadata, Sharp Library apps, and bottle settings across updates.
- **Runtime profile routing** — explicit bottle profiles for M9/M10/M11/M12/M32/Steam/Wine/installer flows.

## v0.24.0 — 2026-05-14

Auto-updater fix, Metal CI.

### Fixed

- **Auto-updater never ran install script** — `electron.remote` was undefined; replaced with `app:quit` IPC channel.

## v0.22.0 — 2026-05-14

Native C++ engine, DXVK MoltenVK for 32-bit D3D9.

### Added

- **Native C++ engine** — D3D11, D3D12, DXGI, XAudio2, XInput implementations via CMake.
- **DxvkMetal32 engine** — DXVK d3d9.dll through MoltenVK Vulkan→Metal for 32-bit games.
- **HTTP backend uses tiny_http** — replaced Actix.

## v0.18.0 — 2026-05-12

GPTK D3DMetal integration, MetalFX upscaling, 7 games confirmed.

### Added

- **GPTK D3DMetal for Steam DRM games** — `WINEDLLPATH` + `DYLD_FALLBACK_LIBRARY_PATH` for Apple's D3DMetal.
- **MetalFX 2x spatial upscaling** — half-resolution rendering with MetalFX upscaling to native.
- **DXMT config file** — `dxmt.conf` with MetalFX, 60fps cap, feature level 12_1.

## v0.17.0 — 2026-05-11

Beta 3. DXMT Metal-native D3D11, Wine 11.5 from source.

### Added

- **DXMT Metal-native D3D11** — renders through Metal directly, no GPTK or Vulkan needed.
- **MetalSharp Wine 11.5 from source** — built with 7 custom patches for DXMT integration.

## v0.6.0 — 2025-05-03

Windows Steam integration, DRM support.

### Added

- **Windows Steam** — MetalSharp Wine runs full Steam client with DRM support.
- **Uninstall button** — removes game files and appmanifest.

## v0.4.0 — 2025-04-13

Initial public release. 7 supported games, setup wizard, per-game auto-configuration, Electron UI.
