<p align="center"><img src="ps5/sce_sys/icon0.png" alt="Super Odyssey on PS5" width="160"></p>

# Super Odyssey on PS5

A native PlayStation 5 port of **[Super Odyssey PC Recomp](https://github.com/Simon3Sarkis/super-odyssey-pc-recomp)**,
the static recompilation of Super Mario Odyssey (1.4.1). It runs as the homebrew title **PPSA90310** on a jailbroken
PS5, with the game's code compiled to native x86-64, RADV Vulkan graphics, 4K output (1440p render by default),
DualSense controls and the recomp's own settings menu.

> [!IMPORTANT]
> **No game, no keys, no Nintendo code are included here, or in any release.** You need your own copy of Super
> Mario Odyssey (base game + the 1.4.1 update) and the `prod.keys` dumped from your own Switch. Never share them, and
> never share anything generated from them (`generated/`, `build/`, a built `eboot.bin`).

> [!NOTE]
> **Made with AI.** Like the projects it builds on, the PS5 port's code was written by Claude (Anthropic's AI model,
> through Claude Code), directed and tested on a real PS5 by the port's maintainer.

## Status

| | |
|---|---|
| Boots and runs | ✅ |
| Gameplay at 60 fps (Cap, Cascade, Tower tested) | ✅ |
| Game videos (door loads, help videos, world map) | ✅ |
| Settings menu | ✅ touchpad click, or Create + Options |
| First visit to a place | ⚠️ short stutter while its shaders compile; cached for later |
| Save files round trip | not yet verified |
| Later kingdoms | not yet played through |
| Store release (set up on the console from your own files) | 🔧 in progress - see below |

## Requirements

- A jailbroken PS5 with homebrew enabled. Tested: firmware 12.20 with kstuff, etaHEN, ShadowMountPlus and elfldr.
- Your own Super Mario Odyssey base package and the 1.4.1 update (NSP), and your own `prod.keys`.

## Building from source (today's route)

The title is currently built on a PC (Linux or WSL), because the game's code has to be recompiled from **your**
copy and is linked into the eboot. The result is for your own console only.

1. Toolchain: the PS5 payload SDK fork and the patched RADV archive pinned in `ps5/deps.lock`
   (`ps5/tools/setup-deps.sh`; RADV as built by the Savage Wind PS5 port).
2. Extract the 1.4.1 ExeFS and the merged RomFS from your packages with the recomp's own reader
   (`runtime/nxpkg.c`, keys read in place, never copied).
3. Generate the game's C: `python3 tools/gen.py sdk|main|subsdk0 ... --simd c`, then compile it for the PS5:
   `ps5/tools/build-gamecode.sh` -> `build/ps5/gamecode/libgamecode.a`.
4. `bash ps5/tools/build-odyssey.sh` -> `ps5/dist/odyssey/PPSA90310/`.
5. Copy that folder to `/data/homebrew/PPSA90310/`, and your `extracted/exefs/` and `extracted/romfs.bin` to
   `/data/odyssey/extracted/`. Register and start the title. The first start unpacks the game's videos.

**Coming next:** a release with no game code in it, where you put your own packages and `prod.keys` in a folder on
the PS5 and the title builds the game code on the console at first start, as the Savage Wind PS5 port does.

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
- Everyone Super Odyssey credits, whose work is in here too - see the [Credits in README.md](README.md#credits):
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

**Libraries in the PS5 title:** [FFmpeg](https://ffmpeg.org) (LGPL-3.0), [shaderc](https://github.com/google/shaderc)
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
