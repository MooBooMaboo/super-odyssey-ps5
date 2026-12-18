<p align="center"><img src="ps5/sce_sys/icon0.png" alt="Super Odyssey on PS5" width="160"></p>

# Super Odyssey on PS5

A native PlayStation 5 port of **[Super Odyssey PC Recomp](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp)**,
the static recompilation of Super Mario Odyssey (1.4.1). It runs as the homebrew title **PPSA90310** on a jailbroken
PS5, with the game's code compiled to native x86-64, RADV Vulkan graphics, **4K upscaled from 1440p with AMD FSR 3.1 at a
locked 60 fps, or 120 fps with AMD FSR frame generation**, DualSense controls and the recomp's own settings menu.

> [!IMPORTANT]
> **No game, no keys, no Nintendo code are included here, or in any release.** You need your own copy of Super
> Mario Odyssey (base game + the 1.4.1 update) and the `prod.keys` dumped from your own Switch. Never share them, and
> never share anything generated from them (`generated/`, `build/`, or an `eboot.bin` with the game code linked in).

> [!NOTE]
> **Made with AI.** Like the projects it builds on, the PS5 port's code was written by Claude (Anthropic's AI model,
> through Claude Code), directed and tested on a real PS5 by the port's maintainer.

## How it runs on PS5

- **4K from 1440p at a locked 60 fps**, with AMD FSR 3.1 rebuilding the 4K picture from a 1440p render. Measured on a
  real PS5 in the areas tested (Cap, Cascade, Sand and Tower); the first visit to a place can still stutter shortly.
- **120 fps with frame generation** (AMD FSR): the game renders 60 and a generated frame goes between each two. Measured
  on the console: 119.7 fps shown during play. Pause menus and 2D screens stay at 60.
- **Native, not emulated:** the game's code runs as x86-64 code on the PS5's own CPU, and its graphics through Vulkan
  (RADV) on the PS5's GPU.
- **DualSense:** buttons, sticks and motion controls, with PlayStation button icons in the game.
- **Nothing to build on a PC:** the first start makes the game code on the console from your own copy, in about 5
  minutes, with a progress bar on the screen. The result is saved for later starts.
- The recomp's settings menu works on the console: click the touchpad.

### Turning on FSR 3.1 and 120 fps

Both are off at first. Open the settings menu (touchpad click) and, under the upscaling settings:

1. **Upscale method:** AMD FSR 3.1. **FSR 3.1 mode:** Quality renders at 1440p for a 4K picture.
2. **Frame generation (AMD FSR):** on. It sets Frame rate to 60, the only one it works with: leave it there. It needs a
   120 Hz TV with 120 Hz output on in the PS5's settings, adds a little input delay, and can shimmer slightly on the HUD
   and in fast motion.

Leave Frame rate at 60 without frame generation too: above that, game version 1.4.1 only repeats the same 60 updates a
second, so motion does not get smoother.

## Status

| | |
|---|---|
| Boots and runs | ✅ |
| Gameplay at 60 fps (Cap, Cascade, Sand, Tower tested) | ✅ |
| AMD FSR 3.1, 1440p to 4K at 60 fps | ✅ |
| AMD FSR frame generation, 120 fps | ✅ new in 0.3.0, tested in the Sand Kingdom |
| AMD FSR 2, FSR 3.1 Native AA, native 4K | ⚠️ in the menu, not tested for a steady 60 fps |
| Game videos (door loads, help videos, world map) | ✅ |
| Settings menu | ✅ touchpad click, or Create + Options |
| First visit to a place | ⚠️ short stutter while its shaders compile; cached for later |
| Save files round trip | not yet verified |
| Later kingdoms | not yet played through |
| Release that builds the game code on the console | ✅ about 5 minutes on the first start, 60 fps |
| Importing your NSP / XCI and keys on the console | ⚠️ new, not yet tested on a console - please report how it goes |

## Requirements

- A jailbroken PS5 with homebrew enabled. Tested: firmware 12.20 with kstuff, etaHEN, ShadowMountPlus and elfldr.
- Your own Super Mario Odyssey base package and the 1.4.1 update (NSP), and your own `prod.keys`.

## Install (the release)

The release has no game code in it: the PS5 makes it from your own copy, on the first start.

1. Download `SuperOdyssey-PS5-<version>.zip` from Releases, copy its `PPSA90310` folder to
   `/data/homebrew/PPSA90310/` and register it.
2. Make the folder `/data/odyssey/import/` on the PS5 and copy into it your Super Mario Odyssey NSP or XCI, the 1.4.1
   update NSP, and your `prod.keys`.
3. Start Super Odyssey and leave the PS5 on. It imports your files, then builds the game code (about 5 minutes), with
   a progress bar on the screen. Later starts load the saved result.

Your files and keys stay on your PS5. After the first start you can delete what is in `/data/odyssey/import/`. If the
import fails, the screen says why; copying an already extracted game works too: `exefs/` and `romfs.bin` in
`/data/odyssey/extracted/`.

## Building from source

On Linux or WSL. Toolchain: the PS5 payload SDK fork and the patched RADV archive pinned in `ps5/deps.lock`
(`ps5/tools/setup-deps.sh`; RADV as built by the Savage Wind PS5 port).

**The release** (no game code, no game files needed): build the embedded compiler once with
`ps5/tools/build-llvm-ps5.sh` and `ps5/tools/build-capstone-ps5.sh`, then
`PS5_GAMECODE=console bash ps5/tools/build-odyssey.sh` -> `ps5/dist/odyssey-console/PPSA90310/`.
`ps5/tools/package-odyssey-release.sh <version>` zips it, after checking that nothing of the game is in it.

**With the game code linked in** (for your own console only, never to share):

1. Extract the 1.4.1 ExeFS and the merged RomFS from your packages with the recomp's own reader
   (`runtime/nxpkg.c`, keys read in place, never copied).
2. Generate the game's C: `python3 tools/gen.py sdk|main|subsdk0 ... --simd c`, then compile it for the PS5:
   `ps5/tools/build-gamecode.sh` -> `build/ps5/gamecode/libgamecode.a`.
3. `bash ps5/tools/build-odyssey.sh` -> `ps5/dist/odyssey/PPSA90310/`.

## Controls on PS5

- **Settings menu:** touchpad click (the PS button belongs to the system), or Create + Options.
- **L3 + R3:** writes a thread dump to the console log (for bug reports).
- Text entry uses the PS5 system keyboard.

## Credits

This port exists because of the people below. Please star and support the original projects.

**The game port it runs**
- **[Super Odyssey PC Recomp](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp)** by
  [Simon3Sarkis](https://github.com/Simon3Sarkis) and its contributors - the recompiled Super Mario Odyssey, its
  runtime, renderer, menu and tools, which this PS5 port runs unchanged apart from the PS5 platform layer (MIT).
- Everyone Super Odyssey credits, whose work is in here too - see the [Credits in README-PC.md](README-PC.md#credits):
  **Power Moon Recomp** and its contributors; **[LAS Recomp](https://github.com/peiikai/LASRecomp)** by Peiikai (the
  static recompiler, runtime and renderer all of this is built on); **[Odyssey Recomp](https://github.com/rwwo8/OdysseyRecomp)**;
  **[PrimeRecomp](https://github.com/gminustwo/primerecomp)**; **[MacNativeGames](https://github.com/ly05010419/MacNativeGames)**;
  **[TotK PC Recomp](https://github.com/valentderah/totk-pc-recomp)**; **[mkw-recomp](https://github.com/adriadam10/mkw-recomp)**;
  [OdysseyDecomp](https://github.com/MonsterDruide1/OdysseyDecomp), [Switchbrew](https://switchbrew.org) and
  [envytools](https://github.com/envytools/envytools); and all of
  Super Odyssey's contributors and bug reporters.
- The app icon is Super Odyssey's own original drawing (`tools/make_icon.py`), filled edge to edge for the PS5 tile
  (`ps5/tools/make-ps5-icon.py`).

**The PS5 port it is built on**
- **[Savage Wind Recomp on PS5](https://github.com/bizkut/SavageWindRecomp)** by bizkut - the PS5 port of
  [Savage Wind Recomp](https://github.com/Revivedx/SavageWindRecomp) (Revivedx and contributors). Its PS5 build
  tooling (`ps5/`), title packaging and PS5 host layer (`runtime/ps5/`: VideoOut, DualSense, audio, heap, SDL shim,
  system keyboard) are what made this port possible; this port adds the Odyssey-specific parts on top
  (GPL-3.0-or-later for the PS5 code, MIT upstream).
- **[ps5-payload-dev SDK](https://github.com/ps5-payload-dev/sdk)** and its contributors, and the fork
  **[bizkut/ps5-forever-sdk](https://github.com/bizkut/ps5-forever-sdk)** - the toolchain and PS5 platform library.
- **[mihawk-99](https://github.com/mihawk-99)** - [PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa) and
  [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan), the Vulkan-on-PS5 work behind the RADV build
  ([bizkut/ps5-forever-mesa](https://github.com/bizkut/ps5-forever-mesa)), and the **[Mesa](https://mesa3d.org)**
  developers for RADV itself.
- The PS5 homebrew scene whose tools a player needs (not bundled): kstuff, etaHEN, ShadowMountPlus and elfldr, and
  everyone behind the PS5 jailbreak.

**AMD FSR 3.1 and frame generation**
- **[AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)** 1.1.4 (MIT) - the upscaler, frame
  interpolation and optical flow, and [FSR 2](https://github.com/GPUOpen-Effects/FidelityFX-FSR2) (MIT).
- **[Savage Wind Recomp](https://github.com/Revivedx/SavageWindRecomp)** and its PS5 port - the SDK built from source for
  Vulkan (`third_party/FidelityFX`) and the code that drives it without AMD's Windows-only parts, which
  `runtime/nvn/vulkan/fsr3_ps5.cpp` is based on.

**Libraries in the PS5 title:** [LLVM and Clang](https://llvm.org) (the on-console compiler),
[Capstone](https://www.capstone-engine.org), [FFmpeg](https://ffmpeg.org) (LGPL-3.0), [shaderc](https://github.com/google/shaderc)
with glslang and SPIRV-Tools, [Zstandard](https://github.com/facebook/zstd), [Dear ImGui](https://github.com/ocornut/imgui),
[Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator),
[stb](https://github.com/nothings/stb), [SMAA](https://github.com/iryoku/smaa), the [Roboto](https://github.com/googlefonts/roboto)
font and LLVM's libc++. Licences and sources: [ps5/release/notices/](ps5/release/notices/THIRD_PARTY_NOTICES.txt).

Super Mario Odyssey is a trademark of Nintendo. This project is not affiliated with or endorsed by Nintendo.

## License

Super Odyssey PC Recomp's code is MIT ([LICENSE](LICENSE)). The PS5 code taken from the Savage Wind PS5 port, and this
port's PS5 additions, are GPL-3.0-or-later ([ps5/LICENSE-GPL-3.0.txt](ps5/LICENSE-GPL-3.0.txt)), so a built PS5
title as a whole is GPL-3.0-or-later and its complete source is this repository. Third-party parts keep their own
licences. None of it grants anything for Nintendo's game, which you must own and supply yourself.
