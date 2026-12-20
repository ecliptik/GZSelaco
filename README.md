# GZSelaco for macOS (Apple Silicon), unofficial

This is an unofficial native macOS arm64 port of [GZSelaco](https://github.com/TheCockatrice/GZSelaco), the GZDoom-based engine that [Selaco](https://store.steampowered.com/app/1592280/Selaco/) runs on. It isn't made or supported by Altered Orbit Studios. Please don't send them bug reports about it.

**Built with AI.** The changes on the `macos-arm64-public` branch were written by AI agents (Anthropic's Claude). A human directed the work and tested it by playing the game on an M1 Max MacBook Pro. Review the changes with that in mind.

## What it adds

**Native on Apple Silicon**
- Runs natively on arm64 Macs with the SDL backend, no Rosetta or translation layer. Savegames and settings go in the usual macOS places.
- Renders at the Retina panel's full native resolution, with the mouse mapped to match.
- Native macOS fullscreen, with no menu bar or title strip over the game.
- Sound, music and Vulkan work out of the box: OpenAL Soft, libsndfile, mpg123 and the Vulkan loader are bundled into the app at build time.

**Vulkan and HDR through Metal**
- Vulkan through MoltenVK, the fast renderer on a Mac, including HDR output (the "Enable HDR (Experimental)" video setting).
- OpenGL works too, as a fallback: Selaco's BC7 textures, which Apple's OpenGL 4.1 can't read, are decoded on the CPU in the background.

**Tuned for Apple GPUs.** Measured on an M1 Max MacBook Pro at the panel's native 3456x2168, with the same quality settings throughout:

| | Before this port's tuning | Now |
|---|---|---|
| Normal play | about 65 fps | held at the display's 120 Hz with vsync: about 115 frames a second reach the screen, evenly paced |
| Standing test, vsync off | about 65 fps | about 110 fps |
| Heavy explosion smoke | about 30 fps, seen in play | about 70 fps in a summoned worst case; about 100 fps with dynamic resolution and a 90 fps target |

What changed:
- The CPU prepares the next frame while the GPU draws the current one: two frames in flight (`vk_framesinflight`, 2 by default on macOS) and no wait for the GPU after every frame (`vk_deferframewait`).
- Metal command buffers are encoded as they are recorded, so the GPU starts sooner.
- Smoke and other translucent sprites blend into one render target instead of three.
- SSAO samples have a capped reach on screen (`gl_ssao_maxradius`, 0.1 of the screen height by default on macOS), which keeps the pass inside the GPU's cache: 1.2 ms instead of 3.3-4.5 ms. Set it to 0 for the stock look.

**Smoother play**
- Vsync is on by default on macOS (`vid_vsync`). Without it the game rendered more frames than the display showed, so some were dropped and others held for two or three refreshes. On a ProMotion display, frames slower than 120 Hz still go out at adaptive intervals instead of dropping to 60 fps. Turn it off for a fixed-refresh external monitor if you prefer.
- Shorter save stalls: about 90 ms instead of two hitches of about 210 and 120 ms. Saves use lighter compression and the ARM CRC instructions.
- Optional dynamic resolution, off by default (`vid_dynres 1` in the console). When frames fall below a target (`vid_dynres_fps`, 60 by default), mostly in heavy explosion smoke, the render scale drops for a moment (not below `vid_dynres_min`, 0.5) and comes back once there is room. In heavy smoke with a 90 fps target, frames went from 15 to 10 ms at 80% scale.

## You need your own copy of Selaco

No game data is included here. Buy Selaco on Steam, and copy the game folder from a Windows or Linux install of it (Steam has no Mac depot). What you need is `Selaco.ipk3`.

## Building

You need Xcode's command line tools and [Homebrew](https://brew.sh).

```sh
brew install cmake ninja pkgconf sdl2-compat openal-soft libvpx libsndfile mpg123 molten-vk vulkan-loader

# ZMusic (music and sound decoding), installed to a local prefix
git clone https://github.com/ZDoom/ZMusic.git
cmake -S ZMusic -B ZMusic/build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX="$HOME/.local/zmusic"
ninja -C ZMusic/build install

# The engine
git clone -b macos-arm64-public <this repository> gzselaco
cmake -S gzselaco -B gzselaco/build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DOSX_COCOA_BACKEND=OFF -DCMAKE_OSX_ARCHITECTURES=arm64 \
      -DCMAKE_PREFIX_PATH="$HOME/.local/zmusic;$(brew --prefix openal-soft);$(brew --prefix sdl2-compat)"
ninja -C gzselaco/build
```

Then run it with the game data:

```sh
gzselaco/build/Selaco.app/Contents/MacOS/Selaco -iwad /path/to/Selaco/Selaco.ipk3
```

The app links Homebrew's libraries in place, so it runs on the Mac that built it. The build copies the license texts into `Selaco.app/Contents/Resources/licenses`.

To make a self-contained app and DMG for other Macs, `tools/macos/make-dist.sh gzselaco/build dist` copies the libraries into the app, signs it with your Developer ID and notarizes it (see the script's header for the settings it needs).

The app icon in the repository is the engine's own. To use Dawn and the SELACO logo from the game's main menu instead, run `tools/icon/make-icons.sh /path/to/Selaco.ipk3` before building; it draws the icon from your copy of the game.

## iPhone (experimental)

This branch also builds for iPhone. The build targets iOS 17 and later, and it was played on an iPhone 16 running iOS 27. It runs Vulkan through MoltenVK and holds 60 fps.

- **Controls:** a move stick on the left half of the screen, gyro aiming, and buttons around FIRE. You can change the layout by editing a text file on the phone.
- **Controllers:** SDL's game controller support should handle them, but none has been tested.
- **What you need:** your own developer signing and your own copy of the game data.
- **How to build it:** see [tools/ios/README.md](tools/ios/README.md) for the steps, the dependency patches and the controls.

## Credits and license

- Thanks to [CrowEater](https://github.com/CrowEater/GZSelaco) for the earlier unofficial Mac port, distributed by [Mac Source Ports](https://www.macsourceports.com/game/selaco).
- BC7 decoding for OpenGL uses [bcdec](https://github.com/iOrange/bcdec) by Sergii Kudlai, under the MIT License (see `docs/licenses/bcdec.txt`).
- GZSelaco is by Altered Orbit Studios, on GZDoom by the ZDoom and GZDoom teams. This port is under the same GNU GPL v3 as the engine (see `LICENSE` and `docs/licenses`).

The original GZDoom README follows.

---

# Welcome to GZDoom!

[![Continuous Integration](https://github.com/ZDoom/gzdoom/actions/workflows/continuous_integration.yml/badge.svg)](https://github.com/ZDoom/gzdoom/actions/workflows/continuous_integration.yml)

## GZDoom is a modder-friendly OpenGL and Vulkan source port based on the DOOM engine

Copyright (c) 1998-2023 ZDoom + GZDoom teams, and contributors

Doom Source (c) 1997 id Software, Raven Software, and contributors

Please see license files for individual contributor licenses

Special thanks to Coraline of the EDGE team for allowing us to use her [README.md](https://github.com/3dfxdev/EDGE/blob/master/README.md) as a template for this one.

### Licensed under the GPL v3
##### https://www.gnu.org/licenses/quick-guide-gplv3.en.html
---

## How to build GZDoom

To build GZDoom, please see the [wiki](https://zdoom.org/wiki/) and see the "Programmer's Corner" on the bottom-right corner of the page to build for your platform.

# Resources
- https://zdoom.org/ - Home Page
- https://forum.zdoom.org/ - Forum
- https://zdoom.org/wiki/ - Wiki
- https://dsc.gg/zdoom - Discord Server
- https://docs.google.com/spreadsheets/d/1pvwXEgytkor9SClCiDn4j5AH7FedyXS-ocCbsuQIXDU/edit?usp=sharing - Translation sheet (Google Docs)
