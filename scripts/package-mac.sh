#!/usr/bin/env bash
# Sign a built Orlok.app and package it as a .zip and a .dmg.
#
#   scripts/package-mac.sh <Orlok.app> <output-dir>
#
# Signs with the identity in ORLOK_CODESIGN_ID, or ad-hoc without one, unless
# ORLOK_ALREADY_SIGNED=1. Writes into <output-dir>:
#   Orlok-<version>-macos-arm64.zip
#   Orlok-<version>-macos-arm64.dmg   (Orlok.app beside an Applications link)
set -euo pipefail

if [ $# -ne 2 ]; then
  echo "usage: scripts/package-mac.sh <Orlok.app> <output-dir>" >&2
  exit 2
fi

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/scripts/brand.sh"
app="$1"
mkdir -p "$2"
out="$(cd "$2" && pwd)"

version="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$app/Contents/Info.plist")"
expected="$("$app/Contents/MacOS/$BRAND_CLI" --version)"
stem="$out/$BRAND_NAME-$version-macos-arm64"
work="$(mktemp -d)"
cleanup() {
  hdiutil detach -quiet "$work/mount" 2>/dev/null || true
  rm -rf "$work"
}
trap cleanup EXIT

if [ "${ORLOK_ALREADY_SIGNED:-0}" != "1" ]; then
  codesign --force --entitlements "$ROOT/assets/Switchblade.entitlements" --sign "${ORLOK_CODESIGN_ID:--}" "$app"
fi
codesign --verify --strict --verbose=2 "$app"
codesign --display --requirements - "$app"

/usr/bin/ditto -c -k --sequesterRsrc --keepParent "$app" "$stem.zip"

mkdir "$work/dmg" "$work/mount"
/usr/bin/ditto "$app" "$work/dmg/$BRAND_APP"
ln -s /Applications "$work/dmg/Applications"
# hdiutil on hosted runners fails now and then (Resource busy).
for attempt in 1 2 3 4 5; do
  hdiutil create -ov -fs APFS -format ULFO -volname "$BRAND_NAME" -srcfolder "$work/dmg" "$stem.dmg" && break
  [ "$attempt" -lt 5 ] || { echo "package-mac.sh: hdiutil create failed 5 times" >&2; exit 1; }
  sleep 10
done

# Open both the way a person would, and run what is inside.
/usr/bin/ditto -x -k "$stem.zip" "$work/zip"
hdiutil attach -quiet -nobrowse -readonly -mountpoint "$work/mount" "$stem.dmg"
for packed in "$work/zip/$BRAND_APP" "$work/mount/$BRAND_APP"; do
  codesign --verify --strict "$packed"
  actual="$("$packed/Contents/MacOS/$BRAND_CLI" --version)"
  if [ "$actual" != "$expected" ]; then
    echo "package-mac.sh: $packed reports '$actual', expected '$expected'" >&2
    exit 1
  fi
done

ls -lh "$stem.zip" "$stem.dmg"
