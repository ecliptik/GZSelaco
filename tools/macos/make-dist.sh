#!/bin/sh
# Makes a self-contained, Developer ID signed and notarized Selaco.app and DMG
# from a macOS build, for Macs without Homebrew.
#
#   tools/macos/make-dist.sh <build-dir> <out-dir> [--no-notarize]
#
# - Copies <build-dir>/Selaco.app to <out-dir>, then copies every non-system
#   library it uses (Homebrew's, ZMusic's, and theirs in turn) into
#   Contents/Frameworks and points the load commands there (@rpath).
# - Moves the game data out of Contents/MacOS into Contents/Resources.
# - Bundles MoltenVK with its own Vulkan driver file in
#   Contents/Resources/vulkan/icd.d; the engine uses only that one when present.
# - Bundles SDL3 as Frameworks/libSDL3.dylib, where sdl2-compat looks for it.
# - Signs everything with Developer ID and the hardened runtime, notarizes and
#   staples the app, then makes, signs, notarizes and staples Selaco.dmg,
#   with a Read Me (tools/macos/dmg-readme.txt) and the licenses beside it.
#
# Needs tools/macos/local.env (git-ignored) with NOTARY_PROFILE=<a notarytool
# keychain profile> and optionally MAC_BUNDLE_ID (default org.selaco.gzselaco)
# and MAC_VERSION (the app's version, e.g. 0.1.0);
# DEVID_IDENTITY defaults to the keychain's first
# "Developer ID Application" certificate.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
[ -f "$HERE/local.env" ] && . "$HERE/local.env"
BUILD=$(cd "$1" && pwd); OUT=$(mkdir -p "$2" && cd "$2" && pwd); NOTARIZE=${3:-}
BREW=$(brew --prefix 2>/dev/null || echo /opt/homebrew)
ID=${DEVID_IDENTITY:-$(security find-identity -v -p codesigning | awk -F'"' '/Developer ID Application/ {print $2; exit}')}
[ -n "$ID" ] || { echo "no Developer ID Application identity" >&2; exit 1; }

APP=$OUT/Selaco.app
rm -rf "$APP"
ditto "$BUILD/Selaco.app" "$APP"
FW=$APP/Contents/Frameworks
mkdir -p "$FW"
macho() { file "$1" | grep -q 'Mach-O'; }

# Code signing allows only code in Contents/MacOS: move the game data
# (gzdoom.pk3, lights.pk3, soundfonts, fm_banks...) to Contents/Resources,
# where the engine looks when it finds gzdoom.pk3 there.
for f in "$APP"/Contents/MacOS/*; do
	if [ -d "$f" ] || ! macho "$f"; then mv "$f" "$APP/Contents/Resources/"; fi
done

# Where @rpath libraries of the build come from (the main executable's rpaths).
SEARCH=$(otool -l "$APP/Contents/MacOS/Selaco" | awk '/LC_RPATH/ {getline; getline; print $2}' | grep '^/' || true)
SEARCH="$SEARCH $BREW/lib"

resolve() { # resolve <load path>: the real file it names
	case "$1" in
	/*) [ -e "$1" ] && { echo "$1"; return; } ;;
	esac
	n=$(basename "$1")
	for d in $SEARCH; do [ -e "$d/$n" ] && { echo "$d/$n"; return; }; done
	echo "make-dist: cannot find $1" >&2; exit 1
}
bundled() { [ -e "$FW/$1" ] || [ -e "$APP/Contents/MacOS/$1" ]; }

# MoltenVK and its driver file.
cp -L "$BREW/lib/libMoltenVK.dylib" "$FW/"
mkdir -p "$APP/Contents/Resources/vulkan/icd.d"
sed 's#"library_path"[^,]*#"library_path": "../../../Frameworks/libMoltenVK.dylib"#' \
	"$BREW/etc/vulkan/icd.d/MoltenVK_icd.json" > "$APP/Contents/Resources/vulkan/icd.d/MoltenVK_icd.json"
# SDL3, loaded by sdl2-compat from beside itself.
cp -L "$BREW/lib/libSDL3.0.dylib" "$FW/libSDL3.dylib"

# Copy dependencies until nothing new turns up, rewriting each load command.
changed=1
while [ $changed = 1 ]; do
	changed=0
	for f in "$APP"/Contents/MacOS/* "$FW"/*; do
		[ -f "$f" ] && macho "$f" || continue
		chmod u+w "$f"
		self=$(otool -D "$f" | sed -n 2p)
		otool -L "$f" | tail -n +2 | awk '{print $1}' | while read -r dep; do
			case "$dep" in
			/System/*|/usr/lib/*) continue ;;
			"$self") continue ;;
			esac
			n=$(basename "$dep")
			if ! bundled "$n"; then
				cp -L "$(resolve "$dep")" "$FW/$n"
				chmod u+w "$FW/$n"
				touch "$OUT/.changed"
			fi
			[ "$dep" = "@rpath/$n" ] || install_name_tool -change "$dep" "@rpath/$n" "$f" 2>/dev/null ||
				echo "make-dist: could not point $f at @rpath/$n" >&2
		done
		if [ -e "$OUT/.changed" ]; then rm -f "$OUT/.changed"; changed=1; fi
	done
done
for f in "$FW"/* "$APP"/Contents/MacOS/*.dylib; do
	[ -f "$f" ] && macho "$f" || continue
	install_name_tool -id "@rpath/$(basename "$f")" "$f" 2>/dev/null
	# Search paths only for libraries that load others through @rpath (some,
	# like MoltenVK, have no header room for more load commands).
	otool -L "$f" | tail -n +3 | grep -q '@rpath/' || continue
	for r in @loader_path @loader_path/../Frameworks; do
		otool -l "$f" | grep -q "path $r " ||
			install_name_tool -add_rpath "$r" "$f" 2>/dev/null || echo "make-dist: could not add rpath $r to $f" >&2
	done
done
EXE=$APP/Contents/MacOS/Selaco
for r in $(otool -l "$EXE" | awk '/LC_RPATH/ {getline; getline; print $2}' | grep '^/' || true); do
	install_name_tool -delete_rpath "$r" "$EXE"
done
otool -l "$EXE" | grep -q "path @executable_path/../Frameworks " || install_name_tool -add_rpath @executable_path/../Frameworks "$EXE"

# Nothing may point outside the app or the system any more.
bad=0
for f in "$APP"/Contents/MacOS/* "$FW"/*; do
	[ -f "$f" ] && macho "$f" || continue
	if otool -L "$f" | tail -n +2 | awk '{print $1}' | grep -vE '^(/System/|/usr/lib/|@rpath/|@loader_path/|@executable_path/)'; then
		echo "make-dist: $f still loads the above" >&2; bad=1
	fi
	vtool -show-build "$f" | grep -q 'platform MACOS' || { echo "make-dist: $f is not a macOS binary" >&2; bad=1; }
done
[ $bad = 0 ] || exit 1

# Its own name and identity, rather than GZDoom's.
PB=/usr/libexec/PlistBuddy
$PB -c "Set :CFBundleName Selaco" "$APP/Contents/Info.plist"
$PB -c "Delete :CFBundleDisplayName" "$APP/Contents/Info.plist" 2>/dev/null || true
$PB -c "Add :CFBundleDisplayName string Selaco" "$APP/Contents/Info.plist"
$PB -c "Set :CFBundleIdentifier ${MAC_BUNDLE_ID:-org.selaco.gzselaco}" "$APP/Contents/Info.plist"
if [ -n "${MAC_VERSION:-}" ]; then
	$PB -c "Set :CFBundleShortVersionString $MAC_VERSION" "$APP/Contents/Info.plist"
	$PB -c "Delete :CFBundleVersion" "$APP/Contents/Info.plist" 2>/dev/null || true
	$PB -c "Add :CFBundleVersion string $MAC_VERSION" "$APP/Contents/Info.plist"
fi
# The licenses travel with the app.
ROOT=$(cd "$HERE/../.." && pwd)
mkdir -p "$APP/Contents/Resources/licenses"
cp "$ROOT/LICENSE" "$ROOT"/docs/licenses/* "$APP/Contents/Resources/licenses/"

# The app runs only where every library it carries does (Homebrew's bottles are
# built for the Mac's own macOS version): say so in Info.plist.
MINOS=$(for f in "$APP"/Contents/MacOS/* "$FW"/*; do
	[ -f "$f" ] && macho "$f" && vtool -show-build "$f" | awk '/minos/ {print $2}'; done | sort -V | tail -1)
/usr/libexec/PlistBuddy -c "Set :LSMinimumSystemVersion $MINOS" "$APP/Contents/Info.plist"
echo "needs macOS $MINOS or later"

# Sign from the inside out with the hardened runtime.
for f in "$FW"/* "$APP"/Contents/MacOS/*; do
	[ -f "$f" ] && macho "$f" && [ "$f" != "$EXE" ] || continue
	codesign -f -s "$ID" --options runtime --timestamp "$f"
done
codesign -f -s "$ID" --options runtime --timestamp "$APP"
codesign --verify --deep --strict "$APP"
echo "signed: $APP"
[ "$NOTARIZE" = "--no-notarize" ] && exit 0
: "${NOTARY_PROFILE:?set NOTARY_PROFILE in tools/macos/local.env}"

ditto -c -k --keepParent "$APP" "$OUT/Selaco.zip"
xcrun notarytool submit "$OUT/Selaco.zip" --keychain-profile "$NOTARY_PROFILE" --wait
xcrun stapler staple "$APP"
rm -f "$OUT/Selaco.zip"

T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
ditto "$APP" "$T/Selaco.app"
ln -s /Applications "$T/Applications"
cp "$HERE/dmg-readme.txt" "$T/Read Me.txt"
cp -R "$APP/Contents/Resources/licenses" "$T/Licenses"
rm -f "$OUT/Selaco.dmg"
hdiutil create -quiet -volname Selaco -srcfolder "$T" -format UDZO "$OUT/Selaco.dmg"
codesign -f -s "$ID" --timestamp "$OUT/Selaco.dmg"
xcrun notarytool submit "$OUT/Selaco.dmg" --keychain-profile "$NOTARY_PROFILE" --wait
xcrun stapler staple "$OUT/Selaco.dmg"
spctl -a -t exec -vv "$APP"
spctl -a -t open --context context:primary-signature -vv "$OUT/Selaco.dmg"
echo "done: $OUT/Selaco.dmg"
