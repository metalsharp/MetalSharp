# Environment Variables
**Updated:** 2026-12-14

Environment variables change how one game runs: its graphics lane, the FEX emulator, Wine, and what goes in the logs. Every variable here is optional. Most games need none.

This page covers MetalSharp Wine 17.0. Variables can change between releases.

- [Set a variable](#set-a-variable)
- [Common fixes](#common-fixes)
- [Which section do I need?](#which-section-do-i-need)
- [Mullion](#mullion)
- [VKD3D / DXVK](#vkd3d--dxvk)
- [OpenGL](#opengl)
- [D3DMetal](#d3dmetal)
- [MetalVR](#metalvr)
- [FEX](#fex)
- [Wine](#wine)
- [Metal HUD](#metal-hud)
- [Logs for a problem report](#logs-for-a-problem-report)
- [Variables you cannot set](#variables-you-cannot-set)
- [Games with EAC turned on](#games-with-eac-turned-on)

## Set a variable

1. Open the game's settings and go to **Advanced**.
2. Under **Environment variables**, type the variable as `NAME=value` and click **Add**.
3. Quit the game if it is running, then start it again.

| To do this | Type |
| --- | --- |
| Set one variable | `MULLION_ASYNC_PSO=1` |
| Set several, with a space between them | `MULLION_ASYNC_PSO=1 MULLION_TRACE_GPU=1` |
| Use a value that has spaces in it | `DXVK_CONFIG="dxvk.maxFrameRate = 60"` |
| Remove a variable MetalSharp sets | `-DXVK_LOG_LEVEL` |

Saved variables are listed one per row. **Edit** changes one, and **Remove** takes it out, which goes back to the default. **Copy all** copies the list as text, which you can paste into another game's field.

- Names are case-sensitive.
- What you type applies to that game only, and replaces the value MetalSharp sets for the same variable.
- A game can have up to 64 variables.
- If a setting in the app does the same thing, use the setting. The tables below name it.

## Common fixes

Try one at a time, and remove it if it does not help.

| Problem | Lane or runtime | Try |
| --- | --- | --- |
| Stutter the first time an effect appears | Mullion | `MULLION_ASYNC_PSO=1`. Objects can appear a frame or two late. |
| Stutter that comes back at every launch | D3DMetal, macOS 26 or later | **Graphics > D3DMetal cache**, or `METALSHARP_PIPELINE_CACHE=1`. Experimental. |
| A Direct3D 12 game runs out of memory | Mullion | **Graphics > Mullion > Memory saver**, or `MULLION_LOSSY_TEXTURES=1` (M2 and later) |
| RTX Remix says the GPU driver lacks extensions it needs | Any | **Graphics > RTX Remix**, or `MVK_CONFIG_ENABLE_EXPERIMENTAL_RAY_TRACING=1` |
| Crash or freeze with ray tracing | Mullion | `MULLION_D3D12_RAYTRACING=0` |
| Crash or freeze with ray tracing | VKD3D / DXVK | `VKD3D_CONFIG=nodxr` |
| A Direct3D 12 game draws wrongly on macOS 26 or later | Mullion | `MULLION_D3D12_METAL4=0` |
| An old OpenGL game runs too fast | OpenGL | `WINEMETALGL_MAX_FRAME_RATE=60` |
| A 64-bit game crashes or runs badly on the FEX runtime | FEX runtime, macOS 27 or later | **Graphics > CrossArchitecture**, or `METALSHARP_CROSSARCHITECTURE=1` |
| Wrong physics or graphics in an old 32-bit game | FEX runtime | `FEX_X87REDUCEDPRECISION=0`. Slower. |
| The mouse is stuck in a fullscreen game's window | Any | `METALSHARP_CONFINE_CURSOR=0` |

## Which section do I need?

A variable does nothing on a lane that does not read it. The game's lane is in the menu next to its **Play** button.

| Lane | Section | Variables start with |
| --- | --- | --- |
| Mullion | [Mullion](#mullion) | `MULLION_` |
| VKD3D / DXVK, Direct3D 12 games | [VKD3D-Proton](#direct3d-12-vkd3d-proton) and [MoltenVK](#moltenvk) | `VKD3D_`, `MVK_CONFIG_`, `METALSHARP_` |
| VKD3D / DXVK, Direct3D 11 and older | [DXVK](#direct3d-11-and-older-dxvk) and [MoltenVK](#moltenvk) | `DXVK_`, `MVK_CONFIG_`, `METALSHARP_` |
| OpenGL | [OpenGL](#opengl) | `WINEMETALGL_` |
| D3DMetal | [D3DMetal](#d3dmetal) | `METALSHARP_PIPELINE_CACHE`, `MTL_` |
| MetalVR | [MetalVR](#metalvr) and [Mullion](#mullion) | `METALVR_`, `MULLION_` |

[FEX](#fex) variables work on every lane, but only on the FEX runtime. [Wine](#wine) and [Metal HUD](#metal-hud) variables work on both runtimes.

## Mullion

Older `DXMT_` names still work: `DXMT_LOG_LEVEL` is read as `MULLION_LOG_LEVEL`.

### Performance and memory

| Variable | Values | What it does |
| --- | --- | --- |
| `MULLION_ASYNC_PSO` | `1` on, default off | Skips drawing an object while its shaders compile, so the game does not wait. |
| `MULLION_COMPILER_THREADS` | A number; default twice the Mac's cores | Limits the threads that compile shaders. |
| `MULLION_LOSSY_TEXTURES` | `1` on, default off | Halves the memory of large HDR textures, with a small loss of precision. M2 and later. App setting: **Memory saver**. |
| `MULLION_RESIDENCY_HEARTBEAT` | `0` off, default on | Keeps the game's GPU memory in place while it is idle. App setting: **Keep memory ready while idle**. |
| `MULLION_BUDGET_FACTOR` | `0.25` to `0.95`, default `0.7` | The share of GPU memory the game is told it can use. |
| `MULLION_SHADER_CACHE` | `0` off, default on | Keeps converted shaders on disk. Turn it off only to test. |

### Compatibility

| Variable | Values | What it does |
| --- | --- | --- |
| `MULLION_D3D12_METAL4` | `0` off, default on | Uses Metal 4 for Direct3D 12, on macOS 26 and later with an M3 or later. `0` uses Metal 3. |
| `MULLION_D3D12_RAYTRACING` | `0` off, default on | Reports ray tracing to the game. With `0`, a game that requires feature level 12_2 will not start. |
| `MULLION_D3D12_MESH_SHADERS` | `0` off, default on | Reports mesh shaders to the game. |
| `MULLION_D3D12_TILED_RESOURCES` | `0` to `4`, default `4` | The tiled resources tier reported to the game. Below `2`, a game that requires feature level 12_0 will not start. |
| `MULLION_D3D12_SHADER_MODEL` | `6.0` to `6.8` | Reports a lower shader model than the default. |
| `MULLION_SHADER_BLEND` | `1` on, default off | Follows Direct3D's exact blending rules for floating-point targets. Slower. |

### DLSS and MetalFX

| Variable | Values | What it does |
| --- | --- | --- |
| `MULLION_ENABLE_NVEXT` | `1` on, `0` off | Shows the game an NVIDIA GPU, so it offers DLSS, which runs on MetalFX. |
| `METALSHARP_DLSS_SCALE` | `ultra_performance`, `performance`, `balanced`, `quality`, `ultra_quality`, `dlaa`, or `0.25` to `1` | The render scale for every DLSS mode, for a game that picks the mode itself. |
| `MULLION_METALFX_SPATIAL_SWAPCHAIN` | `1` on | Upscales the game's picture. Use the app's **MetalFX** setting instead where you can: it also sets the factor. |

### Other options

`MULLION_CONFIG` sets any option from [`mullion.conf`](https://github.com/aaf2tbz/mullion/blob/metalsharp-2.1-main/mullion.conf), with `;` between options:

```text
MULLION_CONFIG=d3d11.preferredMaxFrameRate=60;d3d12.preferredMaxFrameRate=60
```

MetalSharp sets `MULLION_CONFIG` itself for a few games, such as Overwatch 2. Yours replaces it.

### Logs

| Variable | Values | What it does |
| --- | --- | --- |
| `MULLION_LOG_LEVEL` | `none`, `error`, `warn`, `info` (default), `debug`, `trace` | How much Mullion logs. |
| `MULLION_TRACE_GPU` | `1` or `heavy` | GPU errors and hangs |
| `MULLION_TRACE_MEMORY` | `1` or `heavy` | Memory use, and paging to disk |
| `MULLION_TRACE_SHADER` | `1` or `heavy` | Slow shaders, and shaders that fail |
| `MULLION_TRACE_PRESENT` | `1` or `heavy` | Late frames |
| `MULLION_TRACE_SYNC` | `1` or `heavy` | Hangs and deadlocks |
| `MULLION_TRACE_RESOURCE` | `1` or `heavy` | Textures and buffers made wrongly |
| `MULLION_TRACE_PASS` | `heavy` | Every render pass |
| `MULLION_TRACE_API` | `1` or `heavy` | Mullion's own messages about each call |
| `MULLION_TRACE_CPU` | `1` | Where each frame's CPU time goes |

`heavy` slows the game and writes large logs. The app's **Detailed log** switch turns on `GPU`, `MEMORY`, `SHADER` and `PRESENT`.

## VKD3D / DXVK

This lane runs Direct3D 12 with VKD3D-Proton, and Direct3D 11 and older with DXVK. Both run on MoltenVK.

### Direct3D 12 (VKD3D-Proton)

| Variable | Values | What it does |
| --- | --- | --- |
| `VKD3D_CONFIG` | A list, with commas between items (below) | Turns features on and off. |
| `VKD3D_FRAME_RATE` | A number; `0` is no limit | Frame rate limit. App setting: **Limit framerate**. |
| `VKD3D_METALFX_SPATIAL` | `1` on, `0` off | MetalFX upscaling, whatever the config file says. |
| `VKD3D_SWAPCHAIN_PRESENT_MODE` | `IMMEDIATE`, `MAILBOX`, `FIFO`, `FIFO_RELAXED`, `FIFO_LATEST_READY` | Forces a present mode, where it is supported. `FIFO` is VSync. |
| `VKD3D_DEBUG` | `none`, `err`, `info` (MetalSharp's default), `fixme`, `warn`, `trace` | How much VKD3D-Proton logs. |

Useful `VKD3D_CONFIG` items:

| Item | What it does |
| --- | --- |
| `nodxr` | Hides ray tracing from the game. |
| `dxr` | Offers ray tracing even where it is considered unsafe. |
| `single_queue` | Does not use separate compute and copy queues. |
| `skip_application_workarounds` | Turns off fixes for specific games. For testing. |

### Direct3D 11 and older (DXVK)

| Variable | Values | What it does |
| --- | --- | --- |
| `DXVK_HUD` | `1`, `full`, or a list such as `fps,devinfo,frametimes` | Shows DXVK's own HUD. |
| `DXVK_CONFIG` | Options, with `;` between them | Sets any option from [`dxvk.conf`](https://github.com/metalsharp/MetalVulkan/blob/main/dxvk/dxvk.conf). |
| `DXVK_ENABLE_NVAPI` | `1` on | Does not hide an NVIDIA GPU from the game. |
| `DXVK_SHADER_CACHE` | `0` off, default on | Keeps shaders on disk. Turn it off only to test. |
| `DXVK_PIPELINE_REPLAY` | `0` off, default on | Builds the shaders of earlier sessions again in the background. |
| `DXVK_LOG_LEVEL` | `none`, `error`, `warn`, `info` (MetalSharp's default), `debug`, `trace` | How much DXVK logs. |

To limit the frame rate:

```text
DXVK_CONFIG="dxvk.maxFrameRate = 60"
```

Below macOS 27, MetalSharp sets `DXVK_CONFIG` to `d3d9.shaderModel = 3` on this lane. For a Direct3D 9 game, keep it when you add your own option:

```text
DXVK_CONFIG="d3d9.shaderModel = 3; dxvk.maxFrameRate = 60"
```

### MoltenVK

These work for both halves of the lane.

| Variable | Values | What it does |
| --- | --- | --- |
| `MVK_CONFIG_ENABLE_EXPERIMENTAL_RAY_TRACING` | `1` on, `0` off | Ray tracing. App settings: **MoltenVK ray tracing**, for every game on this lane, and **RTX Remix**, for one game on any lane. |
| `MVK_CONFIG_MAXIMUM_PRESENT_FRAME_RATE` | A number | Shows at most this many frames a second. The result is the display's refresh rate divided by a whole number: on 120 Hz, `50` gives 40. |
| `MVK_CONFIG_MAX_VRAM_SIZE_MB` | Megabytes | The most video memory the game is told about, for games that pick settings the Mac cannot hold. |
| `MVK_CONFIG_MEMORY_BUDGET_FACTOR` | `0.25` to `1`, default `0.7` | The share of GPU memory the game is told it can use. |
| `MVK_CONFIG_CONSERVATIVE_RASTERIZATION` | `0` off, default on | `0` hides a slow, emulated feature. A game that requires feature level 12_1 will then not start. |
| `METALSHARP_MSC` | `0` off, `compute`, default on | Apple's Metal Shader Converter for Direct3D 12 shaders. `0` uses the older path, to test wrong graphics. |
| `METALSHARP_TRACE` | A list: `shader`, `present`, `memory`, `resource`, `sync`, `gpu`, `cpu`, `api`, `pass` or `all` | Writes logs for VKD3D-Proton and MoltenVK. Add `+heavy` to an item for more: `gpu+heavy`. |

The full list is in [MetalVulkan's runtime guide](https://github.com/metalsharp/MetalVulkan/blob/main/docs/runtime.md).

## OpenGL

This lane uses WineMetalGL. A game on another lane that uses OpenGL reads these too.

| Variable | Values | What it does |
| --- | --- | --- |
| `WINEMETALGL_MAX_FRAME_RATE` | A number, such as `60` or `59.94` | Frame rate limit, for games whose physics break at high frame rates. |
| `WINEMETALGL_UPSCALE` | `quality`, `balanced`, `performance`, `ultra`, a percentage such as `75%`, or `off` (default) | Renders fullscreen games smaller and scales them up with MetalFX. |
| `WINEMETALGL_METALFX` | `0` off, or a factor up to `4` | MetalFX scaling of the game's window. App setting: **MetalFX**. |
| `WINEMETALGL_EMULATE_MODES` | `0` off, default on | Emulates resolution changes, so the Mac's display does not switch. |
| `WINEMETALGL_FORCE_COMPAT_PROFILE` | `1` on, default off | Gives the game the compatibility profile when it asks for the core one. |
| `WINEMETALGL_SAFE_MATH` | `1` safe, `0` fastest; unset is in between | How strict shader math is. Try `1` for wrong colors or lighting. It can be much slower. |
| `WINEMETALGL_EXTENSIONS_LENGTH` | Bytes; `0` is no limit | Shortens the extension list, for old games that crash at startup. Games that ask for OpenGL 1.x or 2.x already get `3900`. |
| `WINEMETALGL_VENDOR`, `WINEMETALGL_RENDERER` | Any text | The GPU vendor and name the game sees. |
| `WINEMETALGL_LOG` | `0` errors, `1` warnings, `2` information, `3` everything | How much WineMetalGL logs. |
| `WINEMETALGL_STATS` | `1` on | Logs timing for each frame. |
| `OPENGL_BACKEND` | `wine` | Uses Wine's own OpenGL instead of WineMetalGL. |

The full list is in [WineMetalGL's environment table](https://github.com/metalsharp/WineMetalGL/blob/main/docs/building.md#environment).

## D3DMetal

D3DMetal is Apple's, and MetalSharp sets what it needs, including the GPU that DLSS games see. Use the [Metal HUD](#metal-hud) variables to check performance. `MULLION_`, `DXVK_` and `VKD3D_` variables do not change how it draws.

| Variable | Values | What it does |
| --- | --- | --- |
| `METALSHARP_PIPELINE_CACHE` | `1`, `full`, `hack`, `0` off (default) | Cuts stutter that comes back at every launch. The first run still compiles everything. `1` keeps the game's Metal pipelines for the next launch, on macOS 26 or later. `full` also keeps Metal 4's, which can make compiling slower. `hack` gives Metal's own shader cache 8 GB instead of 1, on macOS 27.2 or later; MetalSharp Wine 16.0 does not have it and takes it as off. Experimental, and not used with the **EAC** switch on. App setting: **D3DMetal cache** (**Pipelines** is `1`, **Metal 8 GB** is `hack`). |
| `METALSHARP_PIPELINE_CACHE_MAX_MB` | A size in MB, default `10240`, or `8192` with `hack` | With `1` and `full`, the most that cache may take for one game. It always leaves 10 GB free on the disk. With `hack`, the size of each of Metal's two stores for the game, from `1025` to `8192`. |

## MetalVR

VR games render with [Mullion](#mullion), so its variables work here too.

| Variable | Values | What it does |
| --- | --- | --- |
| `METALVR_HEADSET_WAIT` | Seconds | Waits this long for a headset before telling the game there is none. |
| `METALVR_METALFX_SPATIAL` | A factor such as `1.5`, at most `4`; `on`; `0` off | Renders each eye smaller and scales it up with MetalFX. |
| `METALVR_INTERACTION_PROFILE` | A path such as `/interaction_profiles/htc/vive_controller` | The controller layout to prefer, when a game has several. |
| `METALVR_LOG` | `1` on | Logs the VR runtime's messages. |

## FEX

FEX runs a game's x86 code on the FEX runtime. The x86_64 runtime uses Rosetta instead, and ignores these.

MetalSharp Wine already sets the best-tested values. Change them only for a game that has a problem.

| Variable | Values | Default | What it does |
| --- | --- | --- | --- |
| `FEX_TSOENABLED` | `1` on, `0` off | `1` | Keeps memory operations in the order x86 promises. `0` can be faster, but many games hang or crash without it. |
| `FEX_VECTORTSOENABLED` | `1` on, `0` off | `0` | Does the same for vector operations. Try `1` for random crashes. Slower. |
| `FEX_MEMCPYSETTSOENABLED` | `1` on, `0` off | `0` | Does the same for `REP MOVS` and `REP STOS` memory copies. Slower. |
| `FEX_HALFBARRIERTSOENABLED` | `1` on, `0` off | `1` | Uses a faster method for unaligned memory. Try `0` for random crashes. |
| `FEX_X87REDUCEDPRECISION` | `1` on, `0` off | `1` in 32-bit programs, `0` in 64-bit ones | Runs old x87 math in 64-bit precision. `0` is exact and much slower. |
| `FEX_MULTIBLOCK` | `1` on, `0` off | `1` | Compiles larger pieces of code at once. `0` can shorten compile stutter, but lowers speed. |
| `FEX_MAXINST` | A number | `5000` | The most instructions compiled as one block. |
| `FEX_SMCCHECKS` | `none`, `mtrack`, `full` | `mtrack` | How FEX notices code that changes itself. `full` is the safest and very slow. |
| `FEX_HOSTFEATURES` | `disableavx`, and other `enable…` or `disable…` names | Detected | Hides or shows a CPU feature. `disableavx` hides AVX from the game. |
| `FEX_HIDEHYPERVISORBIT` | `1` on, `0` off | `1` | Hides that the game runs under an emulator. |
| `FEX_SILENTLOG` | `1` silent, `0` logs | `1` | `0` puts FEX's messages in the launch log. |

- The three `TSO` variables after `FEX_TSOENABLED` do nothing when it is `0`.
- `FEX_DISABLEL2CACHE` and `FEX_DYNAMICL1CACHE` are both set to `0` by MetalSharp Wine for speed. `1` saves memory and can add stutter.
- `METALSHARP_CROSSARCHITECTURE=1` runs a 64-bit game in Apple's CrossArchitecture instead of FEX, on macOS 27 or later. The `FEX_` variables then do nothing for it. App setting: **CrossArchitecture**.
- Every FEX option has a variable: `FEX_` and the option's name in capitals. They are listed in [FEX's options file](https://github.com/metalsharp/MetalSharp-Wine/blob/a30542b0cdf82bc47c055d8c62b29baa56d6a4d5/FEXCore/Source/Interface/Config/Config.json.in).

## Wine

| Variable | Values | What it does |
| --- | --- | --- |
| `METALSHARP_CONFINE_CURSOR` | `0` off, default on | Keeps the mouse inside a fullscreen game. Cmd+left click in the window also switches it. |
| `WINEDEBUG` | Channels, such as `+seh,+loaddll` | Wine's own log. `+seh` shows crashes and `+loaddll` shows the DLLs a game loads. App setting for display problems: **Display log**. |

`WINEDEBUG=+all` makes a game too slow to use. `WINEDEBUG=-all` turns Wine's log off.

## Metal HUD

App setting: **Runtime > Metal HUD**, with **Metrics** to pick what it shows.

| Variable | Values | What it does |
| --- | --- | --- |
| `MTL_HUD_ENABLED` | `1` on, `0` off | Shows Apple's performance HUD over the game, on any lane. |
| `MTL_HUD_LOG_ENABLED` | `1` on | Also writes frame times to the log each second. |

## Logs for a problem report

1. Set the variables for the game's lane.
2. Start the game and make the problem happen.
3. Quit the game, then use **Advanced > Report a problem**.
4. Remove the variables.

| Lane | Set | Extra logs go to |
| --- | --- | --- |
| Mullion | **Graphics > Mullion > Detailed log** | `~/Library/Logs/Mullion/<program>/mullion.log` |
| VKD3D / DXVK | `METALSHARP_TRACE=gpu,memory,present` | `~/.metalsharp/logs/trace/<program>/` |
| OpenGL | `WINEMETALGL_LOG=2` | `~/Library/Logs/WineMetalGL/` |
| FEX runtime, any lane | `FEX_SILENTLOG=0` | The game's launch log, in `~/.metalsharp/logs/launches/` |

If a log in this table is not in the report's zip, attach it as well.

## Variables you cannot set

MetalSharp sets these for every launch, and the field refuses them. Use the setting instead.

| Variable | Use instead |
| --- | --- |
| `GRAPHICS_BACKEND`, `METALSHARP_PIPELINE` | The lane menu next to **Play** |
| `WINEDLLOVERRIDES` | **Advanced > DLL overrides** |
| `WINEMSYNC`, `WINEESYNC`, `WINEFSYNC` | **Graphics > msync** |
| `VK_DRIVER_FILES`, `VK_ICD_FILENAMES` | **Graphics > Vulkan renderer** |
| `WINEPREFIX`, `WINEARCH`, `WINELOADER`, `WINESERVER`, `WINEDLLPATH`, `METALSHARP_HOME` | No setting. They belong to the runtime. |
| `PATH`, `HOME`, `USER`, `TMPDIR`, `SHELL`, `PWD`, and names that start with `DYLD_`, `LD_` or `METALSHARP_DYLD_` | No setting. They belong to macOS. |

`ROSETTA_` variables are accepted, but Rosetta can read them before a game's own variables apply. Use **Graphics > x87 acceleration**. MetalSharp already turns on AVX on the x86_64 runtime.

## Games with EAC turned on

With **Runtime > EAC** on, the game runs on the Linux engine, and only some variables in a game's folder reach it:

- `DXVK_`, `VKD3D_` and `MESA_` variables, unless the value is a Mac path (it starts with `/`)
- `D3DM_` variables
- `MTL_HUD_ENABLED`
