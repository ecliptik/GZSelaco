#!/bin/sh
# Configures the engine for iOS against the libraries from build-deps.sh.
#
#   tools/ios/configure.sh <deps-dir> <host-build-dir> [build-dir]
#   SDK=iphonesimulator tools/ios/configure.sh <sim-deps-dir> <host-build-dir> build-ios-sim
#
# <host-build-dir> is a macOS build of this tree: its ImportExecutables.cmake
# provides the host tools (lemon, re2c, zipdir...).
set -eu
DEPS=$(cd "$1" && pwd); HOST=$(cd "$2" && pwd)
ROOT=$(cd "$(dirname "$0")/../.." && pwd); B=${3:-$ROOT/build-ios}
HERE=$(cd "$(dirname "$0")" && pwd)
[ -f "$HERE/local.env" ] && . "$HERE/local.env"
P=$DEPS/prefix
MVK=ios-arm64; SIM=
if [ "${SDK:-iphoneos}" = iphonesimulator ]; then MVK=ios-arm64_x86_64-simulator; SIM=-DCMAKE_OSX_SYSROOT=iphonesimulator; fi
# shellcheck disable=SC2086
cmake -S "$ROOT" -B "$B" -G Ninja -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 $SIM \
	-DCMAKE_BUILD_TYPE=Release -DIMPORT_EXECUTABLES="$HOST/ImportExecutables.cmake" \
	-DOSX_COCOA_BACKEND=OFF -DHAVE_GLES2=OFF -DCMAKE_PREFIX_PATH="$P" -DSDL2_DIR="$P/lib/cmake/SDL2" \
	-DCMAKE_FIND_ROOT_PATH="$P" -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH \
	-DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
	-DMOLTENVK_IOS_FRAMEWORK="$DEPS/src/MoltenVK/MoltenVK/dynamic/MoltenVK.xcframework/$MVK/MoltenVK.framework" \
	-DOPENAL_IOS_LIBRARY="$DEPS/build/openal/libopenal.1.dylib" \
	"-DIOS_EXTRA_LIBRARIES=$P/lib/libsndfile.a;$P/lib/libvorbisenc.a;$P/lib/libvorbis.a;$P/lib/libogg.a" \
	-DIOS_BUNDLE_ID="${IOS_BUNDLE_ID:-org.selaco.gzselaco}"
