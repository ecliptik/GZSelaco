#!/bin/sh
# Copy the libraries the engine loads at runtime with dlopen() into the app
# bundle, because dyld doesn't search Homebrew's lib directory:
#   OpenAL Soft            -> Contents/Frameworks (oalsound.cpp looks there)
#   libsndfile, mpg123     -> Contents/MacOS (ZMusic tries the program dir)
#   Vulkan loader          -> Contents/MacOS (@executable_path rpath)
# and the license texts from docs/licenses -> Contents/Resources/licenses, so
# a copy of the app carries the notices of the code built into it.
# MoltenVK is not bundled: the loader already finds Homebrew's through
# $prefix/etc/vulkan/icd.d, and a second copy in the bundle gets loaded as
# well (duplicate Objective-C classes, "may cause mysterious crashes").
# A missing library is reported and skipped: the engine runs without it
# (no sound, no music or no Vulkan).
#
# Usage: bundle-runtime-libs.sh /path/to/Selaco.app [homebrew-prefix]

set -u
app=${1:?usage: $0 App.app [prefix]}
prefix=${2:-$(brew --prefix 2>/dev/null || echo /opt/homebrew)}
contents="$app/Contents"
mkdir -p "$contents/Frameworks" "$contents/MacOS"

copy() { # copy <source> <dest dir> [<dest name>]
	if [ -e "$1" ]; then
		dest="$2/${3:-$(basename "$1")}"
		cmp -s "$1" "$dest" || cp -fL "$1" "$dest"
	else
		echo "bundle-runtime-libs: $1 not found, skipped" >&2
	fi
}

copy "$prefix/opt/openal-soft/lib/libopenal.1.dylib" "$contents/Frameworks"
copy "$prefix/lib/libsndfile.1.dylib" "$contents/MacOS"
copy "$prefix/lib/libmpg123.0.dylib" "$contents/MacOS"
copy "$prefix/lib/libvulkan.1.dylib" "$contents/MacOS"
licenses="$(cd "$(dirname "$0")/../.." && pwd)/docs/licenses"
mkdir -p "$contents/Resources/licenses"
for f in "$licenses"/*; do copy "$f" "$contents/Resources/licenses"; done
rm -f "$contents/MacOS/libMoltenVK.dylib" "$contents/Resources/vulkan/icd.d/MoltenVK_icd.json"
[ -e "$prefix/etc/vulkan/icd.d/MoltenVK_icd.json" ] ||
	echo "bundle-runtime-libs: no MoltenVK ICD in $prefix/etc/vulkan/icd.d (brew install molten-vk), Vulkan unavailable" >&2
exit 0
