#!/bin/sh
# Builds the libraries the iOS engine needs, for arm64 iOS 17+, into $DEPS/prefix.
#
#   tools/ios/build-deps.sh <deps-dir>
#   SDK=iphonesimulator tools/ios/build-deps.sh <deps-dir>   # for the arm64 simulator
#
# Sources are downloaded into <deps-dir>/dl (reused when already there), patched
# with tools/ios/patches, and built with CMake/Ninja (libvpx with its own configure).
set -eu
DEPS=$(mkdir -p "$1" && cd "$1" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
PATCHES=$HERE/patches
P=$DEPS/prefix
DL=$DEPS/dl
mkdir -p "$DL" "$P"

IOS="-G Ninja -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0
 -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DCMAKE_INSTALL_PREFIX=$P -DCMAKE_PREFIX_PATH=$P
 -DCMAKE_FIND_ROOT_PATH=$P -DCMAKE_POLICY_VERSION_MINIMUM=3.5"
MVK_TAR=MoltenVK-ios.tar
VPX_TARGET=arm64-darwin-gcc; VPX_CFLAGS=-miphoneos-version-min=17.0; VPX_LDFLAGS=
if [ "${SDK:-iphoneos}" = iphonesimulator ]; then
	IOS="$IOS -DCMAKE_OSX_SYSROOT=iphonesimulator"
	MVK_TAR=MoltenVK-all.tar # the iOS-only release has no simulator slice
	# libvpx has no arm64 simulator target; its darwin targets force the device
	# or macOS SDK, so build the plain C version (no NEON) with the simulator SDK.
	VPX_TARGET=generic-gnu
	VPX_CFLAGS="-isysroot $(xcrun --sdk iphonesimulator --show-sdk-path) -mios-simulator-version-min=17.0"
	VPX_LDFLAGS=$VPX_CFLAGS
fi

fetch() { # url file
	[ -f "$DL/$2" ] || curl -sSLf -o "$DL/$2" "$1"
}
unpack() { # file dir [patch]
	rm -rf "$DEPS/src/$2"; mkdir -p "$DEPS/src"
	tar -xf "$DL/$1" -C "$DEPS/src"
	[ -z "${3:-}" ] || (cd "$DEPS/src/$2" && patch -s -p1 < "$PATCHES/$3")
}
cmake_build() { # name srcdir extra-args...
	name=$1; src=$2; shift 2
	# shellcheck disable=SC2086
	cmake --fresh -S "$src" -B "$DEPS/build/$name" $IOS "$@" > "$DEPS/build-$name.log" 2>&1
	cmake --build "$DEPS/build/$name" >> "$DEPS/build-$name.log" 2>&1
	echo "built $name"
}

# SDL2 with UIScene support (iOS 27 traps at launch without a scene manifest)
fetch https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz SDL2-2.32.10.tar.gz
unpack SDL2-2.32.10.tar.gz SDL2-2.32.10 SDL2-2.32.10-uiscene.patch
cmake_build sdl2 "$DEPS/src/SDL2-2.32.10" -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST=OFF
cmake --install "$DEPS/build/sdl2" > /dev/null

# MoltenVK, prebuilt (dynamic framework, embedded in the app)
fetch https://github.com/KhronosGroup/MoltenVK/releases/download/v1.4.2/$MVK_TAR $MVK_TAR
rm -rf "$DEPS/src/MoltenVK"; tar -xf "$DL/$MVK_TAR" -C "$DEPS/src"
echo "unpacked MoltenVK"

# Ogg, Vorbis and a Vorbis-only libsndfile (Selaco's audio is all Ogg Vorbis)
fetch https://ftp.osuosl.org/pub/xiph/releases/ogg/libogg-1.3.6.tar.gz libogg-1.3.6.tar.gz
unpack libogg-1.3.6.tar.gz libogg-1.3.6
cmake_build libogg "$DEPS/src/libogg-1.3.6"; cmake --install "$DEPS/build/libogg" > /dev/null
fetch https://ftp.osuosl.org/pub/xiph/releases/vorbis/libvorbis-1.3.7.tar.xz libvorbis-1.3.7.tar.xz
unpack libvorbis-1.3.7.tar.xz libvorbis-1.3.7
cmake_build libvorbis "$DEPS/src/libvorbis-1.3.7"; cmake --install "$DEPS/build/libvorbis" > /dev/null
fetch https://github.com/libsndfile/libsndfile/releases/download/1.2.2/libsndfile-1.2.2.tar.xz libsndfile-1.2.2.tar.xz
unpack libsndfile-1.2.2.tar.xz libsndfile-1.2.2 libsndfile-1.2.2-vorbis-only.patch
cmake_build libsndfile "$DEPS/src/libsndfile-1.2.2" -DCMAKE_C_FLAGS=-DSF_NO_FLAC_OPUS \
	-DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF -DENABLE_CPACK=OFF -DENABLE_MPEG=OFF \
	-DINSTALL_MANPAGES=OFF -DCMAKE_DISABLE_FIND_PACKAGE_FLAC=ON -DCMAKE_DISABLE_FIND_PACKAGE_Opus=ON \
	-DCMAKE_DISABLE_FIND_PACKAGE_ALSA=ON -DCMAKE_DISABLE_FIND_PACKAGE_Sqlite3=ON
cmake --install "$DEPS/build/libsndfile" > /dev/null

# ZMusic (ZDoom/ZMusic ce5402a) with a pthread GLib stand-in for FluidSynth;
# its copy of FModule is renamed so it doesn't clash with the engine's.
if [ ! -d "$DL/zmusic" ]; then git clone -q https://github.com/ZDoom/ZMusic.git "$DL/zmusic"; fi
rm -rf "$DEPS/src/zmusic"; git -C "$DL/zmusic" worktree prune
cp -R "$DL/zmusic" "$DEPS/src/zmusic"; git -C "$DEPS/src/zmusic" checkout -q ce5402a
(cd "$DEPS/src/zmusic" && patch -s -p1 < "$PATCHES/zmusic-ios.patch")
cmake_build zmusic "$DEPS/src/zmusic" -DDYN_SNDFILE=OFF \
	"-DCMAKE_CXX_FLAGS=-DFModule=ZMFModule -DFModule_SetProgDir=ZMFModule_SetProgDir -DFModule_GetProgDir=ZMFModule_GetProgDir"
cmake --install "$DEPS/build/zmusic" > /dev/null

# libvpx (VP8/VP9 decoders; Selaco's intro and tutorial videos)
fetch https://github.com/webmproject/libvpx/archive/refs/tags/v1.17.0.tar.gz libvpx-1.17.0.tar.gz
unpack libvpx-1.17.0.tar.gz libvpx-1.17.0
mkdir -p "$DEPS/build/libvpx"
(cd "$DEPS/build/libvpx" && LDFLAGS="$VPX_LDFLAGS" "$DEPS/src/libvpx-1.17.0/configure" --target=$VPX_TARGET --prefix="$P" \
	--disable-examples --disable-tools --disable-docs --disable-unit-tests --disable-vp8-encoder \
	--disable-vp9-encoder --disable-shared --enable-static --extra-cflags="$VPX_CFLAGS" \
	&& make -j"$(sysctl -n hw.ncpu)" && make install) > "$DEPS/build-libvpx.log" 2>&1
echo "built libvpx"

# OpenAL Soft as a dylib (dlopen'ed from the app's Frameworks folder; has EFX)
fetch https://openal-soft.org/openal-releases/openal-soft-1.25.2.tar.bz2 openal-soft-1.25.2.tar.bz2
unpack openal-soft-1.25.2.tar.bz2 openal-soft-1.25.2 openal-soft-1.25.2-ios.patch
cmake_build openal "$DEPS/src/openal-soft-1.25.2" -DLIBTYPE=SHARED -DALSOFT_UTILS=OFF \
	-DALSOFT_EXAMPLES=OFF -DALSOFT_INSTALL=OFF -DALSOFT_TESTS=OFF -DHAVE_WFUNCTION_EFFECTS=OFF

echo "done: $P"
