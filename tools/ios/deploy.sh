#!/bin/sh
# Signs build-ios/Selaco.app for a development device and installs it.
#
#   tools/ios/deploy.sh [build-dir] [--no-install]
#
# Needs tools/ios/local.env (git-ignored) with:
#   IOS_BUNDLE_ID=...   the bundle ID the build was configured with
#   IOS_PROFILE=...     a development .mobileprovision for that ID, e.g. from an
#                       Xcode automatic-signing build of any app with the same ID
#   IOS_DEVICE=...      the device UDID (xcrun devicectl list devices)
# The signing identity is the keychain's first "Apple Development" certificate.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$HERE/../.." && pwd)
. "$HERE/local.env"
APP=${1:-$ROOT/build-ios}/Selaco.app
ID=$(security find-identity -v -p codesigning | awk '/Apple Development/ {print $2; exit}')
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
security cms -D -i "$IOS_PROFILE" > "$T/profile.plist"
plutil -extract Entitlements xml1 -o "$T/ent.plist" "$T/profile.plist"
plutil -remove keychain-access-groups "$T/ent.plist" 2>/dev/null || true
cp "$IOS_PROFILE" "$APP/embedded.mobileprovision"
rm -f "$APP/zdoom.icns"
for lib in "$APP"/Frameworks/*.dylib "$APP"/Frameworks/*.framework; do
	[ -e "$lib" ] && codesign -f -s "$ID" --timestamp=none "$lib" 2>&1 | grep -v "replacing existing" || true
done
codesign -f -s "$ID" --timestamp=none --entitlements "$T/ent.plist" "$APP" 2>&1 | grep -v "replacing existing" || true
[ "${2:-}" = "--no-install" ] && exit 0
xcrun devicectl device install app --device "$IOS_DEVICE" "$APP"
