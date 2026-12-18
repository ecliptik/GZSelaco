#!/bin/sh
# Copy the libraries the engine loads at runtime with dlopen() into the app
# bundle, because dyld doesn't search Homebrew's lib directory:
#   OpenAL Soft            -> Contents/Frameworks (oalsound.cpp looks there)
#   libsndfile, mpg123     -> Contents/MacOS (ZMusic tries the program dir)
#   Vulkan loader, MoltenVK -> Contents/MacOS (@executable_path rpath), with
#                             MoltenVK's ICD manifest in Resources/vulkan/icd.d
# A missing library is reported and skipped: the engine runs without it
# (no sound, no music or no Vulkan).
#
# Usage: bundle-runtime-libs.sh /path/to/Selaco.app [homebrew-prefix]

set -u
app=${1:?usage: $0 App.app [prefix]}
prefix=${2:-$(brew --prefix 2>/dev/null || echo /opt/homebrew)}
contents="$app/Contents"
mkdir -p "$contents/Frameworks" "$contents/MacOS" "$contents/Resources/vulkan/icd.d"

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
copy "$prefix/lib/libMoltenVK.dylib" "$contents/MacOS"

if [ -e "$contents/MacOS/libMoltenVK.dylib" ]; then
	# Relative to the manifest: Resources/vulkan/icd.d -> Contents/MacOS
	cat > "$contents/Resources/vulkan/icd.d/MoltenVK_icd.json" <<'EOF'
{
    "file_format_version" : "1.0.0",
    "ICD": {
        "library_path": "../../../MacOS/libMoltenVK.dylib",
        "api_version" : "1.4.0",
        "is_portability_driver" : true
    }
}
EOF
fi
exit 0
