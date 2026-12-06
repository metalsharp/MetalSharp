<div align="center">

<p align="center">
  
<img width="300" alt="MetalSharp X MetalSharp Wine" src="https://github.com/user-attachments/assets/59a8cd89-f8d5-41eb-ba1e-2bb5839ef8d6" />

</p>

<a href="https://github.com/metalsharp/MetalSharp/releases/tag/v1.10.0"><img src="https://img.shields.io/github/v/release/metalsharp/MetalSharp?filter=v1.10.0&style=for-the-badge" alt="Release"></a>
<a href="https://github.com/metalsharp/MetalSharp/releases"><img src="https://img.shields.io/github/downloads/metalsharp/MetalSharp/total?style=for-the-badge" alt="Downloads"></a>
<a href="LICENSE"><img src="https://img.shields.io/badge/License-AGPL--3.0-purple.svg?style=for-the-badge" alt="License"></a>
<a href="https://discord.gg/H3YrTQ9ZJU"><img src="https://img.shields.io/badge/Discord-Join%20Chat-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Discord"></a>

</div>

---

<div align="center">

<img width="1583" height="1071" alt="MetalSharp Library" src="https://github.com/user-attachments/assets/617915d4-f193-4d28-b8f3-7ce2f2dc3594" />


</div>

## Quick start: 

Install with [Homebrew](https://brew.sh), choosing your build:

```bash
# x86_64 build (Arm64.dmg): x86_64 Wine under Rosetta 2
brew install --cask metalsharp/tap/metalsharp-x86_64
```

```bash
# FEX build (Arm64-FEX.dmg): arm64 Wine with FEX
brew install --cask metalsharp/tap/metalsharp-fex
```

Or let Homebrew pick the build your Mac already uses (x86_64 on a Mac that never had MetalSharp):

```bash
brew install --cask metalsharp/tap/metalsharp
```

Update with Homebrew, keeping the build you have:

```bash
brew upgrade --cask --greedy
```

Or install a specific version (1.0.0 and newer), in either build:

```bash
brew install --cask metalsharp/tap/metalsharp@1.10.0
```

```bash
brew install --cask metalsharp/tap/metalsharp-fex@1.10.0
```

These are all the same `MetalSharp.app`, so install one of them; to change build, `brew uninstall --cask` the one you have and install the other. You can also download either DMG from [Releases](https://github.com/metalsharp/MetalSharp/releases/latest).

MetalSharp 1.10.0 ships two different runtimes, both [MetalSharp Wine 13.0](https://github.com/metalsharp/MetalSharp-Wine/releases/tag/v13.0) and both using the same graphics engines; 

- X86_64 Wine 12.0-rc1 under Rosetta 2, for MacOS 15+
- Arm64/Arm64EC/Linux Wine 12.0-rc1 with FEX, for MacOS 26.4+

Download your preferred DMG, and run it. Move MetalSharp into the applications folder, and launch it. Setup sets up everything you need, and you should install Steam from here to create your main prefix, or 'bottle'. That's it! Optionally, you can switch between both builds, and run games under both versions. 

## Graphics Routes

- To launch your game, save your desired pipeline in MetalSharp and launch through MetalSharp.
- MetalSharp automatically assigns your game a pipeline based on [Game-Compatibility](https://github.com/metalsharp/MetalSharp/blob/main/docs/games-supported.md) testing.

| Route | Engine |
|---|---|
| **_VKD3D/DXVK_** | One Lane For D3D12 Down To D3D3: VKD3D-Proton D3D12, DXVK D3D11/10/9/8, And D3D7/6/5/3 Through d7vk's DDraw, For 64-bit And 32-bit Games, Through Vulkan ([MetalVulkan](https://github.com/metalsharp/MetalVulkan)) -> MetalSharp's MoltenVK -> Metal. On Both Versions |
| **_Mullion (DXMT Fork)_** | D3D12 / D3D11 / D3D10 -> Metal |
| **_OpenGL_** | WineMetalGL (OpenGL 1.0 through 4.6) -> Metal |
| **_MetalVR_** | Play VR Games Through Many Headsets With D3D11 / 12 |
| **_D3DMetal_** | D3D12/11/10 Through Apple's D3DMetal. Only Available On The x86_64 Version |


## Features

| Feature | Notes |
|---|---|
| **_Windows Programs_** | Import and Run Standalone Windows Programs, Installers, and Launchers |
| **_Steam Integration_** | Detects your Steam library, manages the Wine Steam session. Set Custom Artwork Images For Any Game's Hero / App Card |
| **_Launcher Support_** | Supports GOG, Ubisoft Connect, Battle.Net, Rockstar, and Epic Games |
| **_Per-Game Settings_** | Select Launch Method, MetalHUD Options, x87 Acceleration, Frame-rate Limits, And More  |
| **_VR Support_** | Launch Games With SteamVR For Oculus CV1/S, PSVR2, Quest 2/3/3s/Pro, Valve Index, and HTC Vive | 
| **_Game Streaming_** | Streams games to a phone or tablet with Sunshine + Moonlight |
| **_Easy Anti-Cheat Games_** | Runs Games Whose Anti-Cheat Supports Linux, With The Anti-Cheat On, Through MetalSharp Wine's Linux Engine. FEX Version Only |

## Easy Anti-Cheat Games

Some games refuse to run, or to go online, because their anti-cheat doesn't work under Wine on macOS. The FEX version can run such a game on MetalSharp Wine's Linux engine instead, where the anti-cheat takes the path it takes on Linux. ELDEN RING runs this way with Easy Anti-Cheat and goes online, Rocket League starts with it enabled, and Fall Guys plays.

1. Use the FEX version (the Arm64 DMG with FEX).
2. For a Steam game, start Steam from MetalSharp as usual and stay signed in. It is the normal Windows Steam; the game uses it.
3. Open the game's **Game Settings > Runtime** and turn on **EAC**.
4. Press Play. The first launch sets the Linux engine up, which takes a minute or two.

The game shows as running in Steam, and Steam's Stop button, MetalSharp's, and Cmd+Opt+Q all end it. Saves are shared with the game's normal prefix. Turn EAC off again to run the game the usual way.

- It only helps games whose anti-cheat has a Linux version. A game without one (Fortnite) is still refused by its anti-cheat.
- After force-quitting a game, wait a minute before starting it again: some games' servers refuse the new session until the old one has timed out.

**Disclaimer;** Metalsharp takes no responsibility for accounts banned by turning on EAC support. Use at your own discretion. 

## Requirements

**_For x86_64 Version Under Rosetta:_**

- Apple Silicon Mac M1-M5, MacOS 15+
- About ~4 GB Free Space (Extra Prefixes, or 'Bottles' Take up More Space. 

**_For Arm64 Version with FEX (MetalSharp Wine 13.0):_**

- Apple Silicon Mac M1-M5, MacOS 26.4+
- About ~6 GB Free Space (Extra Prefixes, or 'Bottles' Take up More Space.

## Links / Docs

- [Tested And Verified Games](https://github.com/metalsharp/MetalSharp/blob/main/docs/games-supported.md)
- [MetalVR](https://github.com/metalsharp/MetalVR)
- [MetalSharp Wine](https://github.com/metalsharp/MetalSharp-Wine)
- [MetalVulkan](https://github.com/metalsharp/MetalVulkan) (VKD3D-Proton, DXVK and MoltenVK; formerly VKD3D-Proton MacOS)
- [WineMetalGL](https://github.com/metalsharp/WineMetalGL)
- [Updates](https://github.com/metalsharp/MetalSharp/blob/main/docs/updates.md)

## License

Licensed under the `GNU Affero General Public License v3.0` or later (AGPL-3.0-or-later). Third-party components keep their original licenses; see [THIRD_PARTY_LICENSES](THIRD_PARTY_LICENSES).

## Special Thanks To These Projects, Which Enable a Lot of What MetalSharp Is / Does; 

[Mullion](https://github.com/dttdrv/mullion), 
[Wine](https://www.winehq.org/), 
[FEX-Emu](https://github.com/FEX-Emu/FEX), 
[VKD3D-Proton](https://github.com/HansKristian-Work/vkd3d-proton), 
[MoltenVK](https://github.com/KhronosGroup/MoltenVK), 
[DXVK](https://github.com/doitsujin/dxvk), 
[DXVK-MacOS](https://github.com/Gcenx/DXVK-macOS), 
[d7vk](https://github.com/WinterSnowfall/d7vk), 
[Steam Art Manager](https://github.com/Tormak9970/Steam-Art-Manager), 
[GPUI](https://github.com/zed-industries/zed), 
[Wine-Mono](https://github.com/wine-mono/wine-mono), 
[Legendary](https://github.com/legendary-gl/legendary), 
[Heroic](https://github.com/Heroic-Games-Launcher/HeroicGamesLauncher),
[WineForge](https://github.com/Alien4042x/WineForge)

Without their work, this project would not have been possible. 

## Hall Of Fame; 

Users who have contributed to MetalSharp in it's active development:

[TimDarcet](https://github.com/TimDarcet) , [erenaspire7](https://github.com/erenaspire7) , [eth0-re](https://github.com/eth0-re) , [MohamedElGhandour](https://github.com/MohamedElGhandour) , [renewrocha](https://github.com/renewrocha) , [bondarev](https://github.com/bondarev) , [ultima9](https://github.com/ultima9) , [Multision](https://github.com/multision) , [Nunnsy](https://github.com/nunnsy)
