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

## Dependency patches (`patches/`)

- **SDL2 2.32.10, `SDL2-2.32.10-uiscene.patch`.** Adds UIScene lifecycle support (`SDLUIKitSceneDelegate`). iOS 27 stops an app at launch when it has no scene manifest, and SDL2 has no scene support of its own.
- **OpenAL Soft 1.25.2, `openal-soft-1.25.2-ios.patch`.** Its replacement aligned `operator new` was meant for macOS before 10.13 only. iOS headers also define `MAC_OS_X_VERSION_MIN_REQUIRED`, so on iOS every aligned allocation threw `bad_alloc`, and effects and filters failed with `AL_OUT_OF_MEMORY`. OpenAL Soft is used rather than Apple's OpenAL because Selaco's audio effects need EFX.
- **libsndfile 1.2.2, `libsndfile-1.2.2-vorbis-only.patch`.** Builds with Ogg Vorbis but without FLAC and Opus. All of Selaco's audio is Ogg Vorbis.
- **ZMusic, `zmusic-ios.patch`.** Applies at ZDoom/ZMusic ce5402a. It adds a small pthread stand-in for the GLib calls FluidSynth makes, and host-time helpers for CoreMIDI, because iOS has no `CoreAudio/HostTime.h`.

## Touch controls

These are in `src/common/platform/posix/sdl/i_touch.cpp`.

- **In menus,** a tap is a click.
- **In play:**
  - the left half of the screen is a floating move stick;
  - dragging on the right half looks around;
  - a quick tap on the right half fires;
  - the buttons fan around FIRE. CROUCH stays down until you tap it again.
- **Settings:** the cvars `touch_controls`, `touch_looksensitivity` and `touch_alpha` adjust the controls.

A game controller works through SDL's game controller support.
