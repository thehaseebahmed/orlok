#!/usr/bin/env bash
# Compile and run standalone headless Objective-C unit tests for libs/switchblade_host/mac/
# and libs/ui/mac/. Zero visible windows, zero audio playback, zero TCC prompts, and zero
# access to real clipboard, calendar, contacts, or workspace state (all use fakes/swizzles;
# tests/open_dialog.m and tests/ax_selection_mac.m run against in-memory NSDictionary AX trees).
#
# Other tests/*.m files are already run by their own harnesses:
#   - tests/clip_watch_mac_test.m, tests/watch_mac_test.m -> src/host/abi_native_tests.blood
#   - tests/panel_placement_test.m                        -> src/app/panel_placement_tests.blood
#   - tests/hyperkey_mac_test.m, tests/ax_access_mac_test.m -> scripts/test-summon-keys.sh
#   - tests/storage_scan.m                                -> scripts/test-storage.sh
#   - tests/launcher_import.m                             -> scripts/test-launcher-import.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

if [ -n "${CC:-}" ]; then
  CLANG=("$CC")
else
  CLANG=(xcrun clang)
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/sb-mac-host-test.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

MIN_MACOS="${MACOSX_DEPLOYMENT_TARGET:-15.0}"
OBJC_FLAGS=(-fobjc-arc -O2 -Wall -Wextra -Werror "-mmacosx-version-min=$MIN_MACOS"
  -Ilibs/switchblade_host/mac -Ilibs/ui/mac)
C23_FLAGS=(-std=c23 "${OBJC_FLAGS[@]}")

passed=0

run_suite() {
  local name="$1"
  shift
  echo "=== $name ==="
  "${CLANG[@]}" "$@" -o "$WORK/$name"
  "$WORK/$name"
  passed=$((passed + 1))
}

run_suite audio_mac_test "${C23_FLAGS[@]}" \
  -framework Foundation -framework CoreAudio -framework AudioToolbox \
  tests/audio_mac_test.m

run_suite ax_selection_mac "${OBJC_FLAGS[@]}" \
  -framework Foundation -framework ApplicationServices \
  tests/ax_selection_mac.m

echo "=== calendar_mac_test ==="
"${CLANG[@]}" "${C23_FLAGS[@]}" \
  -framework Cocoa -framework EventKit -framework AVFoundation \
  tests/calendar_mac_test.m -o "$WORK/calendar_mac_test"
"$WORK/calendar_mac_test" -AppleLocale en_US@calendar=gregorian
"$WORK/calendar_mac_test" -AppleLocale th_TH@calendar=buddhist
"$WORK/calendar_mac_test" -AppleLocale ja_JP@calendar=japanese
passed=$((passed + 1))

run_suite clip_image_mac_test "${C23_FLAGS[@]}" \
  -framework Cocoa -framework ImageIO -framework UniformTypeIdentifiers \
  -framework Quartz -framework Vision \
  tests/clip_image_mac_test.m

run_suite clip_pasteback_mac_test "${C23_FLAGS[@]}" \
  -framework Cocoa -framework Carbon -framework ApplicationServices -framework QuartzCore \
  -Wl,-dead_strip \
  tests/clip_pasteback_mac_test.m

run_suite confetti_mac_test "${C23_FLAGS[@]}" \
  -framework Cocoa -framework Metal -framework QuartzCore \
  tests/confetti_mac_test.m

run_suite contacts_mac "${OBJC_FLAGS[@]}" \
  -framework Cocoa -framework Contacts -framework ImageIO \
  tests/contacts_mac.m

run_suite ctl_mac_test "${C23_FLAGS[@]}" \
  -framework Cocoa -framework ApplicationServices -framework CoreGraphics \
  tests/ctl_mac_test.m

run_suite cursor_rects_mac_test "${OBJC_FLAGS[@]}" \
  -framework Cocoa \
  libs/ui/mac/a11y_mac.m tests/cursor_rects_mac_test.m

run_suite dict_mac_test "${C23_FLAGS[@]}" \
  -framework Cocoa -framework CoreServices -Wl,-dead_strip \
  tests/dict_mac_test.m

run_suite keys_mac_test "${C23_FLAGS[@]}" \
  -framework Cocoa -framework Carbon \
  tests/keys_mac_test.m

run_suite open_dialog "${OBJC_FLAGS[@]}" \
  -framework Foundation -framework ApplicationServices \
  tests/open_dialog.m

run_suite open_file_with_mac_test "${C23_FLAGS[@]}" \
  -framework Cocoa -framework Carbon -framework ApplicationServices \
  -framework QuartzCore -framework CoreGraphics \
  tests/open_file_with_mac_test.m

run_suite snippets_mac_test "${C23_FLAGS[@]}" \
  -framework Cocoa -framework Carbon -framework ApplicationServices \
  tests/snippets_mac_test.m

run_suite storage_dataless_mac_test "${C23_FLAGS[@]}" \
  -framework Cocoa \
  tests/storage_dataless_mac_test.m

run_suite tiling_border_mac_test "${C23_FLAGS[@]}" \
  -framework Cocoa -framework QuartzCore \
  tests/tiling_border_mac_test.m

run_suite window_actions_mac_test "${C23_FLAGS[@]}" \
  tests/window_actions_mac_test.m

run_suite window_frame_write_test "${C23_FLAGS[@]}" \
  -framework ApplicationServices -framework CoreGraphics \
  tests/window_frame_write_test.m

echo "test-mac-host.sh: all $passed suites passed"
