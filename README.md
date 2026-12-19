# GZSelaco for macOS (Apple Silicon), unofficial

This is an unofficial native macOS arm64 port of [GZSelaco](https://github.com/TheCockatrice/GZSelaco), the GZDoom-based engine that [Selaco](https://store.steampowered.com/app/1592280/Selaco/) runs on. It isn't made or supported by Altered Orbit Studios. Please don't send them bug reports about it.

**Built with AI.** The changes on the `macos-arm64-public` branch were written by AI agents (Anthropic's Claude). A human directed the work and tested it by playing the game on an M1 Max MacBook Pro. Review the changes with that in mind.

## What it adds

- Builds and runs natively on Apple Silicon (arm64) with the SDL backend. Savegames and settings go in the usual macOS places.
- Fixes a startup hang. The texture-loading thread and the main thread deadlocked while creating the GL context.
- Renders at the Retina panel's native resolution instead of at half resolution scaled up. The mouse is mapped to match.
- Native macOS fullscreen, with no menu bar or title strip over the game.
- Vulkan through MoltenVK, including HDR output (the "Enable HDR (Experimental)" video setting). Without this the engine fell back to OpenGL 4.1, which has no HDR.
- Fixes the magenta start screen. Metal doesn't clear new render targets, and leftover NaNs showed through.
- Fixes a Vulkan swapchain semaphore reuse that the validation layers flagged.
- Makes OpenGL usable. Apple's OpenGL stops at 4.1 and can't read BC7 textures, the format of most of Selaco's art, so the menu, sprites and many walls drew black. They are now decoded on the CPU in the texture-loading thread. Vulkan is still the faster renderer on a Mac.
- Lets the GPU finish a frame while the game logic runs, instead of waiting for it after every frame. That gave about 20% more fps on an M1 Max (`vk_deferframewait`, on by default on macOS).
- Caps how far SSAO samples reach on screen (`gl_ssao_maxradius`, 0.1 of the screen height by default on macOS). Up close the uncapped samples thrashed the texture cache: the SSAO pass went from 3.3-4.5 ms to 1.2 ms, about 77 to 93 fps on an M1 Max. Set it to 0 for the stock look.
- Has MoltenVK encode each Metal command buffer when it is recorded instead of all at submit time, so the GPU starts sooner: about 93 to 100 fps on an M1 Max.
- Keeps two frames in flight on Vulkan, so the CPU records the next frame while the GPU draws the current one (`vk_framesinflight`, 2 by default on macOS; set it to 1 and restart for the old behaviour). About 9% more fps on an M1 Max at native resolution.
- Optional dynamic resolution, off by default. Turn it on with `vid_dynres 1` in the console. When frames fall below a target (`vid_dynres_fps`, 60 by default), mostly in heavy explosion smoke, the render scale drops for a moment (not below `vid_dynres_min`, 0.5) and comes back once there is room. It judges the median of recent frames and backs off when a lower scale doesn't help. In heavy smoke on an M1 Max with a 90 fps target, it took frames from 15 to 10 ms at 80% scale.
- Shorter save stalls: one hitch of about 90 ms instead of two of about 210 and 120 ms on an M1 Max. The level snapshot and thumbnail use lighter compression, the zip checksum uses the ARM CRC instructions, and `r_ticstability` no longer repeats a long tic's stall on the next frame.
- Bundles OpenAL Soft, libsndfile, mpg123 and the Vulkan loader into the app after each build, so sound, music and Vulkan work from a clean build.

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

The app links Homebrew's libraries in place, so it runs on the Mac that built it. It isn't packaged for handing to others. The build copies the license texts into `Selaco.app/Contents/Resources/licenses`.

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
