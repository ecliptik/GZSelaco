#!/bin/sh
# Rebuilds the macOS and iOS app icons from the game icon in src/win32/icon1.ico
# (Selaco's own icon art, 256 px): the art on a dark navy background, as the
# macOS rounded-square icon (src/posix/osx/zdoom.icns) and the opaque iOS icon
# (src/posix/ios/Assets.xcassets/AppIcon.appiconset/AppIcon-1024.png).
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
sips -s format png "$ROOT/src/win32/icon1.ico" --out "$T/art.png" > /dev/null
swift "$ROOT/tools/icon/compose.swift" "$T/art.png" "$T/ios.png" "$T/mac.png"
mkdir -p "$T/icon.iconset"
for s in 16 32 128 256 512; do
	sips -z $s $s "$T/mac.png" --out "$T/icon.iconset/icon_${s}x${s}.png" > /dev/null
	sips -z $((s * 2)) $((s * 2)) "$T/mac.png" --out "$T/icon.iconset/icon_${s}x${s}@2x.png" > /dev/null
done
iconutil -c icns "$T/icon.iconset" -o "$ROOT/src/posix/osx/zdoom.icns"
mkdir -p "$ROOT/src/posix/ios/Assets.xcassets/AppIcon.appiconset"
cp "$T/ios.png" "$ROOT/src/posix/ios/Assets.xcassets/AppIcon.appiconset/AppIcon-1024.png"
echo "icons written"
