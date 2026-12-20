#!/bin/sh
# Rebuilds the macOS and iOS app icons from Selaco's own art: Dawn cropped from
# the main menu key art with the SELACO logo over it, both read from the game's
# Selaco.ipk3. Writes the macOS rounded-square icon (src/posix/osx/zdoom.icns)
# and the opaque iOS icon (src/posix/ios/Assets.xcassets/AppIcon.appiconset/AppIcon-1024.png).
#   tools/icon/make-icons.sh /path/to/Selaco.ipk3
set -eu
IPK3=${1:?usage: make-icons.sh /path/to/Selaco.ipk3}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
python3 -I - "$IPK3" "$T" <<'EOF'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
for name, out in (('menu1.dds', 'scene.dds'), ('SELOGO01.dds', 'logo.dds')):
    member = next(n for n in z.namelist() if n.replace('\\', '/').lower() == 'graphics/main_menu/' + name.lower())
    open(sys.argv[2] + '/' + out, 'wb').write(z.read(member))
EOF
sips -s format png "$T/scene.dds" --out "$T/scene.png" > /dev/null
sips -s format png "$T/logo.dds" --out "$T/logo.png" > /dev/null
swift "$ROOT/tools/icon/compose.swift" "$T/scene.png" "$T/logo.png" "$T/ios.png" "$T/mac.png"
mkdir -p "$T/icon.iconset"
for s in 16 32 128 256 512; do
	sips -z $s $s "$T/mac.png" --out "$T/icon.iconset/icon_${s}x${s}.png" > /dev/null
	sips -z $((s * 2)) $((s * 2)) "$T/mac.png" --out "$T/icon.iconset/icon_${s}x${s}@2x.png" > /dev/null
done
iconutil -c icns "$T/icon.iconset" -o "$ROOT/src/posix/osx/zdoom.icns"
mkdir -p "$ROOT/src/posix/ios/Assets.xcassets/AppIcon.appiconset"
cp "$T/ios.png" "$ROOT/src/posix/ios/Assets.xcassets/AppIcon.appiconset/AppIcon-1024.png"
echo "icons written"
