#!/usr/bin/env bash
# Optional resident host, only with a watch-capable compiler.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/scripts/brand.sh"
. "$ROOT/scripts/toolchain.sh"
BLOOD="${ORLOK_HOT_BLOOD:-${SWITCHBLADE_HOT_BLOOD:-$BLOOD}}"

if [ ! -x "$BLOOD" ]; then
  echo "hot-build.sh: missing compiler ($BLOOD). Run ./scripts/bootstrap.sh first." >&2
  exit 1
fi
if ! "$BLOOD" --help-all | grep -E '(^|[[:space:]])watch[[:space:]]' >/dev/null; then
  echo "hot-build.sh requires a compiler with watch. Use scripts/dev.sh with the pinned release." >&2
  exit 1
fi
DB="$ROOT/.blood/hot-store"
APP="$ROOT/.build/$BRAND_APP_DEV"
BIN="$APP/Contents/MacOS/$BRAND_CLI_DEV"
mkdir -p "$ROOT/.build/hot" "$APP/Contents/MacOS" "$APP/Contents/Resources"
ensure_std_store
cd "$ROOT"
# Keep the compiler's publication lock outside the signed bundle.
"$BLOOD" --db "$DB" build switchblade_hot.main --dev --export-rt -o "$ROOT/.build/hot-host"
mv -f "$ROOT/.build/hot-host" "$BIN"
rm -f "$BIN.publish.lock"
for name in AppIcon.icns Assets.car icons mesh; do
  src="$ROOT/assets/$name"
  dst="$APP/Contents/Resources/$name"
  if [ -d "$src" ]; then
    mkdir -p "$dst"
    cp -R "$src/." "$dst/"
  elif [ -f "$src" ]; then
    cp -p "$src" "$dst"
  fi
done
VER="$(tr -d '[:space:]' < "$ROOT/VERSION")"
cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleIdentifier</key><string>$BRAND_DEV_BUNDLE_ID</string>
  <key>CFBundleName</key><string>$BRAND_NAME Dev</string>
  <key>CFBundleDisplayName</key><string>$BRAND_NAME Dev</string>
  <key>CFBundleExecutable</key><string>$BRAND_CLI_DEV</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$VER</string>
  <key>CFBundleVersion</key><string>1</string>
  <key>CFBundleIconFile</key><string>AppIcon</string>
  <key>CFBundleIconName</key><string>AppIcon</string>
  <key>LSMinimumSystemVersion</key><string>15.0</string>
  <key>LSUIElement</key><true/>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSCalendarsFullAccessUsageDescription</key><string>$BRAND_NAME displays and creates calendar events and opens meeting links locally.</string>
  <key>NSCalendarsUsageDescription</key><string>$BRAND_NAME displays and creates calendar events and opens meeting links locally.</string>
  <key>NSContactsUsageDescription</key><string>$BRAND_NAME searches your contacts and shows upcoming birthdays locally in memory.</string>
  <key>NSCameraUsageDescription</key><string>$BRAND_NAME previews your camera locally.</string>
  <key>NSAppleEventsUsageDescription</key><string>$BRAND_NAME uses Automation to show Now Playing info from music apps and browsers, list or switch your open browser tabs, save the current page, and run system or media commands you trigger.</string>
</dict>
</plist>
PLIST
if [ "${ORLOK_UNSIGNED:-${SWITCHBLADE_UNSIGNED:-0}}" != 1 ]; then
  SIGN_ID="${ORLOK_CODESIGN_ID:-${SWITCHBLADE_CODESIGN_ID:-}}"
  if [ -z "$SIGN_ID" ]; then
    SIGN_ID="$(security find-identity -v -p codesigning | awk -F'"' "/Developer ID Application:/ {print \$2; found=1; exit} /Apple Development:|$BRAND_SIGN_LOCAL|$BRAND_LEGACY_SIGN_LOCAL/ {if (fallback == \"\") fallback=\$2} END {if (!found) print fallback}")"
  fi
  if [ -z "$SIGN_ID" ]; then
    echo "hot-build: no persistent signing identity; run scripts/bootstrap.sh or set ORLOK_UNSIGNED=1" >&2
    exit 1
  fi
  codesign --force --timestamp=none --entitlements "$ROOT/assets/Switchblade.entitlements" --sign "$SIGN_ID" --identifier "$BRAND_DEV_BUNDLE_ID" "$APP"
fi
ln -sfn "$BRAND_APP_DEV/Contents/MacOS/$BRAND_CLI_DEV" "$ROOT/.build/$BRAND_CLI_DEV"