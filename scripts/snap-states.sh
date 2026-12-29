#!/usr/bin/env bash
# Generates headless Retina PNGs for every major Switchblade UI state + annotated HTML contact sheet.
# Usage: ./scripts/snap-states.sh [out_dir]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/scripts/brand.sh"
BIN="$ROOT/.build/$BRAND_CLI"
OUT="${1:-$ROOT/.build/ui-audit}"
mkdir -p "$OUT/states"

if [ ! -x "$BIN" ]; then
  echo "snap-states.sh: missing $BIN — run ./scripts/build.sh first" >&2
  exit 1
fi

snap() {
  local name="$1"; shift
  "$BIN" --demo "$@" --headless-render "$OUT/states/${name}.png" >/dev/null 2>&1 &
}

# Wave 1 (12 states in parallel)
snap "01-root-empty"              --headless-mode root --widgets weather,schedule
snap "02-root-strip-selected"     --headless-mode root --widgets weather,schedule --headless-strip
snap "03-root-search-results"     --headless-mode root --headless-query "saf"
snap "04-root-convert-partial"    --headless-mode root --headless-query "12 pounds in"
snap "05-root-color-answer"       --headless-mode root --headless-query "#3b82f6"
snap "06-root-actions-popover"    --headless-mode root --headless-query "saf" --headless-actions
snap "07-root-light-mode"         --headless-mode root --widgets weather,schedule --light
snap "08-quicklinks-browse"       --headless-mode quicklinks
snap "09-quicklinks-new-form"     --headless-mode quicklinks --headless-card new-quicklink
snap "10-quicklinks-actions"      --headless-mode quicklinks --headless-actions
snap "11-snippets-browse"         --headless-mode snippets
snap "12-clipboard-browse"        --headless-mode clipboard
wait

# Wave 2 (12 states in parallel)
snap "13-clipboard-light"         --headless-mode clipboard --light
snap "14-emoji-grid"              --headless-mode emoji
snap "15-chat-demo"               --headless-mode chat
snap "16-weather-view"            --headless-mode weather
snap "17-schedule-view"           --headless-mode schedule
snap "18-processes-view"          --headless-mode processes
snap "19-audio-view"              --headless-mode audio
snap "20-camera-view"             --headless-mode camera
snap "21-widgets-view"            --headless-mode widgets
snap "22-settings-view"           --headless-mode settings
snap "23-popover-hotkey-recorder" --headless-mode root --headless-card hotkey
snap "24-card-ax-primer"          --headless-mode root --headless-card ax
snap "25-settings-tab-clipboard"  --headless-mode settings --settings-tab clipboard
snap "26-settings-ignored-apps"   --headless-mode settings --settings-page ignored-apps
wait

# Build a 3-column dark-mode HTML contact sheet referencing states/*.png
. "$ROOT/scripts/toolchain.sh"
if [ ! -x "$BLOOD" ]; then
  echo "snap-states.sh: missing compiler ($BLOOD). Run ./scripts/bootstrap.sh first." >&2
  exit 1
fi
ensure_std_store
"$BLOOD" run "$ROOT/tools/snap_sheet.blood" -- "$OUT"
