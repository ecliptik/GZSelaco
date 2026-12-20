# An unofficial port of GZSelaco for Apple silicon Macs, iPhone and iPad

<p align="center"><a href="#game-assets">Game assets</a> · <a href="#on-the-mac">On the Mac</a> · <a href="#on-the-iphone-experimental">On the iPhone</a> · <a href="#on-the-ipad-simulator-only">On the iPad</a> · <a href="#performance">Performance</a> · <a href="#building-for-the-mac">Building for the Mac</a> · <a href="#building-for-iphone-and-ipad">Building for iPhone and iPad</a> · <a href="#changing-the-touch-controls">Touch controls</a> · <a href="#credits-and-license">Credits and license</a></p>

This is an unofficial native port of [GZSelaco](https://github.com/TheCockatrice/GZSelaco), the GZDoom-based engine that [Selaco](https://selacogame.com) by [Altered Orbit Studios](https://selacogame.com) runs on, for Apple silicon Macs, the iPhone and the iPad. It isn't made or supported by them. Please don't send them bug reports about it.

**Built with AI.** The changes in this fork were written by AI agents (Anthropic's Claude). A human directed the work and tested it by playing the game on an M1 Max MacBook Pro and an iPhone 16. It was ported solely so I could play Selaco more easily on these devices.

## Game assets

No game data is included here. Buy Selaco (it's amazing) from its [Steam store page](https://store.steampowered.com/app/1592280/Selaco/) (more about the game is on the [official website](https://selacogame.com)). Steam has no Mac version, so copy `Selaco.ipk3` from the game folder of a Windows or Linux install, then:

- **Mac:** put it in `~/Documents/Selaco-EA/` or `~/Library/Application Support/Selaco-EA/` (see [Setting it up](#setting-it-up)).
- **iPhone:** put it in the app's `Selaco-EA` folder with the Files app, or with Finder when the phone is connected to a Mac.

## On the Mac

- Runs natively on Apple silicon, with no Rosetta. Savegames and settings go in the usual macOS places.
- Renders at your display's full native resolution, in native macOS fullscreen.
- Vulkan through MoltenVK, including HDR output (the "Enable HDR (Experimental)" video setting). OpenGL works too, as a fallback.
- Sound, music and Vulkan work out of the box: OpenAL Soft, libsndfile, mpg123 and the Vulkan loader are bundled into the app at build time.
- **Getting it:** there's no download here; [build it](#building-for-the-mac) and make the self-contained app with `tools/macos/make-dist.sh`. If you'd rather not build it, [Mac Source Ports](https://www.macsourceports.com/game/selaco) has a ready-made Apple silicon build of a sibling fork.

### Setting it up

1. Drag `Selaco.app` into your Applications folder.
2. Put `Selaco.ipk3` in `~/Documents/Selaco-EA/`, creating the folder if needed. To keep the game file where it is instead of copying 3 GB, link it:
   ```sh
   mkdir -p ~/Documents/Selaco-EA
   ln -s /path/to/Selaco/Selaco.ipk3 ~/Documents/Selaco-EA/Selaco.ipk3
   ```
3. Open Selaco. macOS asks whether Selaco may access your Documents folder: choose **Allow**, since the game keeps its saves and settings there too.

"Cannot find a game IWAD (Selaco.ipk3)" means the file (or the link) isn't in `~/Documents/Selaco-EA/` or `~/Library/Application Support/Selaco-EA/`.

### Playing on a TV with Steam Link

Steam Link streams the Mac version to a TV, phone or tablet, with no extra work on the game's side.

1. On the Mac, in Steam: **Games → Add a Non-Steam Game to My Library… → Browse…**, pick `/Applications/Selaco.app` and add it. Remote Play must be on (**Steam → Settings → Remote Play**).
2. On the TV, install the Steam Link app (LG, Samsung and Android TVs have it in their app stores), open it, pick your Mac and enter the PIN it shows into Steam on the Mac.
3. The first stream asks for **Screen Recording** and **Accessibility** permissions for Steam in **System Settings → Privacy & Security**, so it can capture the game and pass on your input.
4. Pair a controller with the TV, then **Start Playing → Library → Selaco**. The Mac must stay awake and logged in; a wired network or 5 GHz Wi-Fi keeps the stream smooth.

## On the iPhone (experimental)

![Selaco on an iPhone 16 with the touch controls: FIRE with ALT, MELEE, USE, JUMP, THROW, DASH and RELOAD around it, and MENU, CODEX, MEDS, CROUCH, LIGHT and WPN along the top](docs/screenshots/iphone-play.jpg)

<table>
  <tr>
    <td align="center" width="50%"><a href="docs/screenshots/iphone-corridor.jpg"><img src="docs/screenshots/iphone-corridor.jpg" alt="A corridor on the iPhone, with an enemy waiting at the far end" width="100%"></a></td>
    <td align="center" width="50%"><a href="docs/screenshots/iphone-fight.jpg"><img src="docs/screenshots/iphone-fight.jpg" alt="A firefight on the iPhone at low health, with the DASH tutorial open and the buttons around FIRE" width="100%"></a></td>
  </tr>
</table>

- Runs natively with Vulkan through MoltenVK, at 60 fps on an iPhone 16. It needs iOS 17 or later.
- **Touch controls:** a move stick on the left half of the screen, gyro aiming, a FIRE button with the main actions around it (ALT, MELEE, USE, RELOAD, JUMP, DASH, THROW), and more along the top (MENU, CODEX for datapads, MEDS, CROUCH, LIGHT, WPN). In menus and the codex, a tap is a click and BACK in the top-left corner goes back. You can rearrange them; see [Changing the touch controls](#changing-the-touch-controls).
- **Controllers:** SDL's game controller support should handle them, but none has been tested yet.
- **Getting it:** there's no App Store or TestFlight build. You build it and install it with your own Apple developer signing; see [Building for iPhone and iPad](#building-for-iphone-and-ipad).

## On the iPad (simulator only)

![Selaco in the iPad simulator, an iPad Pro 11-inch, with the touch controls](docs/screenshots/ipad-simulator.jpg)

- The same app as the iPhone version. It reaches the title menu and plays in Xcode's iPad simulator, but hasn't been tried on a real iPad yet.
- On the iPad's wider screen, the row of buttons along the top closes up so it stays out of the move-stick half.
- The simulator can't read Selaco's compressed textures, so they're decoded on the CPU there; real iPads and iPhones use them directly. See [tools/ios/README.md](tools/ios/README.md) for building and running it in the simulator.

## Performance

| Device | Resolution | Vsync on | Vsync off | Heavy explosion smoke |
|---|---|---|---|---|
| MacBook Pro, M1 Max | 3456x2168 (native) | 120 fps, the display's limit, evenly paced | about 110 fps | about 70 fps; near 100 with dynamic resolution and a 90 fps target |
| iPhone 16 (A18) | 2556x1179 (native) | 60 fps, the display's limit; the slowest 1% of frames at 44-55 fps | not available: iOS always waits for the display | about 45-55 fps; 56-60 with dynamic resolution, on by default |
| iPad Pro 11-inch (M4), *estimate* | 2420x1668 (native) | *about 100 fps at native; 120 with dynamic resolution, at about 90% scale* | not available on iOS | *about 45-60 fps at native; 120 at about 65-70% scale* |
| iPad Pro 13-inch (M4), *estimate* | 2752x2064 (native) | *about 75 fps at native; 120 at about 80% scale* | not available on iOS | *about 30-45 fps at native; 120 at about 55-60% scale* |

The iPad rows are estimates. They scale a measurement from the iPhone 16 by GPU size and pixel count: at native resolution its GPU takes about 14 ms per frame in normal play and 20-32 ms in heavy fights, against the 16.7 ms a 60 Hz frame allows. An iPad Pro's ProMotion screen runs at up to 120 Hz, so dynamic resolution aims there and lowers the render scale to hold it. Newer M5 iPad Pros should need less of a drop. Other iPads have 60 Hz screens.

On both the Mac and the iPhone, an effect's first appearance can cause a short hitch while its shader compiles. Compiled shaders are kept, so each one happens only once. Saving pauses the game for about 90 ms on the Mac.

**Settings worth knowing**, in the console or the ini:
- `vid_vsync`, on by default on macOS. Turn it off for a fixed-refresh external monitor if you prefer. It has no effect on iPhone and iPad, where frames always wait for the display.
- `vid_dynres`, on by default on iPhone and iPad and off on the Mac, lowers the render scale for a moment when frames fall below `vid_dynres_fps`, but not below `vid_dynres_min` (0.5). `vid_dynres_fps` is 60 on the Mac. On iPhone and iPad it's 0, meaning "match the display": 120 on ProMotion screens, and 60 on other screens, in Low Power Mode or when the device is hot.
- `gl_ssao_maxradius`, 0.1 of the screen height by default on macOS, limits how far ambient occlusion reaches, which keeps it fast. Set it to 0 for the stock look.
- `vk_framesinflight`, 2 by default on Apple devices, is how many frames the CPU prepares ahead of the GPU.
- `vid_fpslog 1` logs the average frame rate, the slowest 1% and any stalls every 5 seconds.

## Building for the Mac

You need Xcode's command line tools and [Homebrew](https://brew.sh).

```sh
brew install cmake ninja pkgconf sdl2-compat openal-soft libvpx libsndfile mpg123 molten-vk vulkan-loader

# ZMusic (music and sound decoding), installed to a local prefix
git clone https://github.com/ZDoom/ZMusic.git
cmake -S ZMusic -B ZMusic/build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX="$HOME/.local/zmusic"
ninja -C ZMusic/build install

# The engine
git clone <this repository> gzselaco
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

## Building for iPhone and iPad

The iOS build is a universal app, so the same build installs on an iPhone or an iPad. It's played on an iPhone 16, and runs in the iPad simulator; it hasn't been tried on a real iPad yet.

You need:
- A Mac with Xcode (run `sudo xcodebuild -runFirstLaunch` once), CMake, Ninja and git.
- The Mac build above. The iOS build uses its host tools.
- An Apple developer account with a development certificate in your keychain, and a development provisioning profile for the bundle ID you choose.
- Your own `Selaco.ipk3`.

```sh
cd gzselaco                                         # the repository from the Mac build
tools/ios/build-deps.sh ~/ios-deps                  # SDL2, MoltenVK, Ogg/Vorbis, libsndfile, ZMusic, libvpx, OpenAL Soft
cp tools/ios/local.env.example tools/ios/local.env  # then fill in your bundle ID, profile and device
tools/ios/configure.sh ~/ios-deps build             # build = the Mac build directory
cmake --build build-ios
tools/ios/deploy.sh                                 # signs the app and installs it on the device
```

Then copy `Selaco.ipk3` into the app's `Selaco-EA` folder with the Files app, or with Finder while the device is connected.

[tools/ios/README.md](tools/ios/README.md) has the details: the dependency patches, the touch controls and how to change their layout.

### Changing the touch controls

The buttons are defined in a text file, `touchlayout.txt`. The game writes it with the default layout the first time it starts. Open it in the Files app (On My iPhone → Selaco → Selaco-EA), or in Finder while the phone is connected to a Mac.

Each line is one button:

```
LABEL   COMMAND            PLACE        A     B      SIZE   [toggle]
FIRE    +attack            bottomright  0.42  0.34   0.085
MELEE   meleeButton        fire         242   0.215  0.074
CROUCH  +crouch            topright     0.41  0.09   0.05   toggle
```

- **LABEL** is the text on the button, with no spaces.
- **COMMAND** is any console command, such as the ones in Selaco's controls menu (`codex`, `useGadget`, `usemeds`, `+switchGadget`...). A command starting with `+` is held for as long as you touch the button; others run once per tap.
- **PLACE** is where A and B are measured from:
  - `topleft`, `topright`, `bottomleft` or `bottomright`: A is the distance from that side of the screen, and B the distance from the top or bottom edge.
  - `fire`: around the FIRE button. A is an angle in degrees (0 is right of FIRE, 90 below, 180 left, 270 above), and B is the distance from FIRE's centre.
- **SIZE** is the button's radius.
- **toggle**, if present, makes a tap hold the button down until the next tap, as CROUCH does.

A button with the command `back` shows only in menus and the codex, and goes back like Escape. If your file has none, the game adds one in the top-left corner.

Distances and sizes are fractions of the screen height. To swap two buttons, swap their PLACE, A, B and SIZE. Lines starting with `#` are ignored, and the left half of the screen always stays the move stick.

Restart the game to apply your changes, or run `touch_reloadlayout` in the console. Delete the file to get the default layout back.

## Credits and license

- Thanks to [CrowEater](https://github.com/CrowEater/GZSelaco) for the earlier unofficial Mac port, distributed by [Mac Source Ports](https://www.macsourceports.com/game/selaco).
- BC7 decoding for OpenGL uses [bcdec](https://github.com/iOrange/bcdec) by Sergii Kudlai, under the MIT License (see `docs/licenses/bcdec.txt`).
- GZSelaco is by [Altered Orbit Studios](https://selacogame.com), on GZDoom by the ZDoom and GZDoom teams. This port is under the same GNU GPL v3 as the engine (see `LICENSE` and `docs/licenses`).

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
