# Building GZSelaco for iPhone

An arm64 build for iOS 17 and later. It is tested on an iPhone 16 (A18) running iOS 27, with Vulkan through MoltenVK and SDL2's UIKit backend.

## What you need

- Xcode, with its first-launch components installed. Run `sudo xcodebuild -runFirstLaunch` once.
- CMake, Ninja and git.
- A macOS build of this tree. It provides the host tools (lemon, re2c, zipdir) through `ImportExecutables.cmake`.
- An Apple developer team with a development certificate in the keychain, and a development provisioning profile for your bundle ID. Any Xcode automatic-signing build of an app with the same ID leaves one in the app's `embedded.mobileprovision`. For roomier memory limits, ask for the `increased-memory-limit` and `extended-virtual-addressing` capabilities.
- Selaco itself: `Selaco.ipk3` from your copy of the game.

## Steps

```sh
tools/ios/build-deps.sh ~/ios-deps                # SDL2, MoltenVK, Ogg/Vorbis, libsndfile, ZMusic, libvpx, OpenAL Soft
cp tools/ios/local.env.example tools/ios/local.env  # then fill in your bundle ID, profile and device
tools/ios/configure.sh ~/ios-deps build-sdl        # build-sdl = the macOS build directory
cmake --build build-ios
tools/ios/deploy.sh                                # signs and installs on the device
```

Copy the game data to the app's Documents folder, for example with `xcrun devicectl device copy to --domain-type appDataContainer --domain-identifier <bundle id> --source Selaco.ipk3 --destination Documents/Selaco-EA/Selaco.ipk3`. Files sharing is also on, so the Files app and Finder can see the folder.

## iPad simulator

The scripts can also build for the arm64 simulator. Set `SDK=iphonesimulator` and use separate deps and build folders:

```sh
SDK=iphonesimulator tools/ios/build-deps.sh ~/ios-sim-deps
SDK=iphonesimulator tools/ios/configure.sh ~/ios-sim-deps build-sdl build-ios-sim
cmake --build build-ios-sim
codesign -f -s - build-ios-sim/Selaco.app/Frameworks/* && codesign -f -s - build-ios-sim/Selaco.app
xcrun simctl install <device> build-ios-sim/Selaco.app
D="$(xcrun simctl get_app_container <device> <bundle id> data)/Documents/Selaco-EA"
mkdir -p "$D" && cp Selaco.ipk3 "$D/"
xcrun simctl launch --console-pty <device> <bundle id>
```

- The simulator build needs `MoltenVK-all.tar` (about 180 MB). `MoltenVK-ios.tar` has no simulator slice.
- libvpx has no arm64 simulator target, so it is built as plain C, without NEON.
- The game runs to the title menu and into play. Add `+snd_mastervolume 0` to the launch line if the Mac should stay quiet.
- The simulator's Metal has no BC texture formats, so Selaco's BC7 and BC1 textures are decoded to RGBA8 on the CPU, mostly in the texture loader thread. The log says so at startup. Devices with BC support upload the textures as before.
- The simulator's Metal can't draw with a base vertex either. In simulator builds only, triangle fans move the vertex buffer binding instead.
- A Mac keyboard works in the menus: the arrow keys and Return. The frame rate in the simulator says nothing about a real iPad.

## Dependency patches (`patches/`)

- **SDL2 2.32.10, `SDL2-2.32.10-uiscene.patch`.** Adds UIScene lifecycle support (`SDLUIKitSceneDelegate`). iOS 27 stops an app at launch when it has no scene manifest, and SDL2 has no scene support of its own.
- **OpenAL Soft 1.25.2, `openal-soft-1.25.2-ios.patch`.** Its replacement aligned `operator new` was meant for macOS before 10.13 only. iOS headers also define `MAC_OS_X_VERSION_MIN_REQUIRED`, so on iOS every aligned allocation threw `bad_alloc`, and effects and filters failed with `AL_OUT_OF_MEMORY`. OpenAL Soft is used rather than Apple's OpenAL because Selaco's audio effects need EFX.
- **libsndfile 1.2.2, `libsndfile-1.2.2-vorbis-only.patch`.** Builds with Ogg Vorbis but without FLAC and Opus. All of Selaco's audio is Ogg Vorbis.
- **ZMusic, `zmusic-ios.patch`.** Applies at ZDoom/ZMusic ce5402a. It adds a small pthread stand-in for the GLib calls FluidSynth makes, and host-time helpers for CoreMIDI, because iOS has no `CoreAudio/HostTime.h`.

## Touch controls

These are in `src/common/platform/posix/sdl/i_touch.cpp` and `i_gyro.mm`.

- **In menus,** a tap is a click. BACK, in the top-left corner, goes back like Escape; it's the only way out of the codex and other full-screen panels.
- **In play:**
  - the left half of the screen is a floating move stick;
  - turning and tilting the phone aims (gyro, CoreMotion);
  - dragging on the right half also looks, for big turns, and a quick tap there fires.
- **The FIRE button:** a drag that starts on it looks without shooting. Holding it still fires, and you can aim while firing.
- **Around FIRE:** MELEE sits above, between USE and ALT. ALT, RELOAD and DASH sit to the left and below. USE, JUMP and THROW (the selected grenade or other throwable) sit to the right.
- **Along the top, from the left:** MENU, CODEX (datapads and the game's log), MEDS, CROUCH, LIGHT and WPN. CROUCH stays down until you tap it again. The top-left corner is left clear for the game's notifications. On an iPad's squarer screen the row moves closer to the right corner, so it stays out of the move stick's half.
- **Changing the layout:** the buttons are defined in `Documents/Selaco-EA/touchlayout.txt` on the device. You can edit it in the Files app or Finder, and the file describes its own format. Each line sets a button's label, command, position and size, and positions can be measured from a screen corner or around FIRE. Run `touch_reloadlayout` in the console to apply your changes, or restart the game. Delete the file to get the default layout back. The default is `DefaultLayout` in `i_touch.cpp`.
- **Key presses:** each button presses the key bound to its action, so things that wait for a key, such as tooltips, respond.
- **Settings:** the cvars `touch_controls`, `touch_alpha`, `touch_looksensitivity`, `touch_gyro`, `touch_gyrosensitivity` (default 2×) and `touch_gyroinvert` adjust the controls.

A game controller works through SDL's game controller support.

## Performance notes

- `+vid_fpslog 1` prints the average fps, the 1% low and the worst frame every 5 s, and names any frame over 200 ms.
- **iPhone 16:** play holds the 60 fps vsync cap, with the slowest 1% of frames at 44–55 fps.
- **Hitches:** the ones in play are first-time shader compiles of 0.2–1.1 s each. Metal's own cache and the Vulkan pipeline cache remove them in later sessions. The pipeline cache is saved when the app goes to the background.
- **Long freezes:** the 1–2.4 s freezes are save loads.
