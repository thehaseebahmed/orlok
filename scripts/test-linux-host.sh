#!/usr/bin/env bash
# Compile and run standalone headless C11 unit tests for libs/gui2/linux/ and bookmarks_sqlite.
# Zero visible windows, zero real clipboard/display, zero external network.
#
# Live-display modes are intentionally excluded from headless runs (they require a fresh Xvfb):
#   - tests/hotkeys_linux_test.c --x11
#   - tests/keys_linux_test.c -DSB_TEST_X11 --x11 (also needs setxkbmap and libXtst)
#   - tests/os_linux_test.c --x11 (also needs xclip)
#
# Optional-dependency suites skip cleanly when their prerequisite is absent:
#   - a11y_linux_test enables -DSB_TEST_HAS_DBUS_H when pkg-config finds dbus-1
#   - hotkeys_linux_dbus_test and hotkeys_portal_linux_test need dbus-1 and dbus-run-session
#   - frost_linux_test and image_linux_wgpu_test need libs/ui/.build/linux/{libgui2linux,libwgpu_native}.a
#     and a Vulkan ICD (such as lavapipe)
#   - bookmarks_sqlite_test needs libsqlite3.so.0 at runtime
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

CC="${CC:-clang-23}"
if ! command -v "$CC" >/dev/null 2>&1; then
  if command -v clang >/dev/null 2>&1; then
    CC=clang
  else
    echo "test-linux-host.sh: clang not found; set CC." >&2
    exit 1
  fi
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/sb-linux-host-test.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

CFLAGS=(-std=c11 -O2 -Wall -Wextra -Werror -Ilibs/gui2/linux -Ilibs/ui/mac -Ilibs/switchblade_host/mac)
HOST_BUILD="libs/ui/.build/linux"

passed=0
skipped=0

run_suite() {
  local name="$1"
  shift
  echo "=== $name ==="
  "$CC" "${CFLAGS[@]}" "$@" -o "$WORK/$name"
  "$WORK/$name"
  passed=$((passed + 1))
}

skip_suite() {
  echo "=== $1 (SKIP: $2) ==="
  skipped=$((skipped + 1))
}

# Reuse prebuilt xdg-shell protocol and svg_linux objects from build-linux.sh when present;
# otherwise generate them into $WORK so this script also runs standalone.
if [ -f "$HOST_BUILD/xdg-shell-client-protocol.h" ] && [ -f "$HOST_BUILD/xdg-shell.o" ]; then
  XDG_INC="$HOST_BUILD"
  XDG_OBJ="$HOST_BUILD/xdg-shell.o"
else
  XDG_INC="$WORK/xdg"
  XDG_OBJ="$XDG_INC/xdg-shell.o"
  mkdir -p "$XDG_INC"
  XDG_XML="$(pkg-config --variable=pkgdatadir wayland-protocols)/stable/xdg-shell/xdg-shell.xml"
  wayland-scanner client-header "$XDG_XML" "$XDG_INC/xdg-shell-client-protocol.h"
  wayland-scanner private-code "$XDG_XML" "$XDG_INC/xdg-shell-client-protocol.c"
  # shellcheck disable=SC2046
  "$CC" -std=c11 -O2 -Wall -Wextra -Werror -I"$XDG_INC" $(pkg-config --cflags wayland-client) \
    -c "$XDG_INC/xdg-shell-client-protocol.c" -o "$XDG_OBJ"
fi

if [ -f "$HOST_BUILD/svg_linux.o" ]; then
  SVG_OBJ="$HOST_BUILD/svg_linux.o"
else
  SVG_OBJ="$WORK/svg_linux.o"
  "$CC" -std=c11 -O2 -Ilibs/gui2/linux -c libs/gui2/linux/svg_linux.c -o "$SVG_OBJ"
fi

HAS_DBUS_DEV=0
if pkg-config --exists dbus-1; then HAS_DBUS_DEV=1; fi

HAS_DBUS_RUN=0
if command -v dbus-run-session >/dev/null 2>&1; then HAS_DBUS_RUN=1; fi

HAS_WGPU=0
if [ -f "$HOST_BUILD/libgui2linux.a" ] && [ -f "$HOST_BUILD/libwgpu_native.a" ] && \
   { [ -n "${VK_ICD_FILENAMES:-}${VK_DRIVER_FILES:-}" ] || compgen -G '/usr/share/vulkan/icd.d/*.json' >/dev/null; }; then
  HAS_WGPU=1
fi

# shellcheck disable=SC2207
read -r -a XCB_FLAGS <<< "$(pkg-config --cflags --libs xcb)"
read -r -a XCB_CFLAGS <<< "$(pkg-config --cflags xcb)"
read -r -a WL_XCB_FLAGS <<< "$(pkg-config --cflags --libs wayland-client xcb)"
read -r -a XKB_XCB_FLAGS <<< "$(pkg-config --cflags --libs xkbcommon xcb)"
read -r -a XKB_WL_XCB_FLAGS <<< "$(pkg-config --cflags --libs xkbcommon xcb wayland-client)"
read -r -a CAIRO_FLAGS <<< "$(pkg-config --cflags --libs cairo)"
read -r -a CAIRO_CFLAGS <<< "$(pkg-config --cflags cairo)"
read -r -a TEXT_FLAGS <<< "$(pkg-config --cflags --libs freetype2 harfbuzz fontconfig cairo)"
read -r -a ALL_WGPU_LIBS <<< "$(pkg-config --libs freetype2 harfbuzz fontconfig libpng cairo wayland-client xkbcommon xcb)"

if [ "$HAS_DBUS_DEV" = "1" ]; then
  read -r -a DBUS_FLAGS <<< "$(pkg-config --cflags --libs dbus-1)"
  run_suite a11y_linux_test -DSB_A11Y_TEST_HOOK -DSB_TEST_HAS_DBUS_H \
    tests/a11y_linux_test.c libs/gui2/linux/window_host_linux.c \
    "${DBUS_FLAGS[@]}" -ldl -lpthread -lm
else
  run_suite a11y_linux_test -DSB_A11Y_TEST_HOOK \
    tests/a11y_linux_test.c libs/gui2/linux/window_host_linux.c \
    -ldl -lpthread -lm
fi

run_suite appimage_linux_test \
  tests/appimage_linux_test.c \
  libs/gui2/linux/os_linux.c libs/gui2/linux/os_linux_apps.c libs/gui2/linux/os_linux_procs.c \
  -lpthread

if ldconfig -p 2>/dev/null | grep -q 'libsqlite3\.so\.0' || \
   [ -e /usr/lib/x86_64-linux-gnu/libsqlite3.so.0 ] || \
   [ -e /usr/lib/aarch64-linux-gnu/libsqlite3.so.0 ] || \
   [ -e /usr/lib/libsqlite3.so.0 ]; then
  run_suite bookmarks_sqlite_test \
    tests/bookmarks_sqlite_test.c libs/gui2/linux/bookmarks_linux.c -ldl -lpthread
else
  skip_suite bookmarks_sqlite_test "libsqlite3.so.0 not found"
fi

run_suite clip_paste_linux_test \
  tests/clip_paste_linux_test.c libs/gui2/linux/os_linux.c libs/gui2/linux/os_linux_clip.c \
  "${WL_XCB_FLAGS[@]}" -lpthread

run_suite daemon_linux_test \
  tests/daemon_linux_test.c libs/gui2/linux/shell_linux_daemon.c \
  "${XCB_CFLAGS[@]}"

run_suite desktop_launch_linux_test \
  tests/desktop_launch_linux_test.c \
  libs/gui2/linux/os_linux_sysmon.c libs/gui2/linux/os_linux_apps.c libs/gui2/linux/os_linux_procs.c \
  -lpthread

run_suite desktop_meta_linux_test \
  tests/desktop_meta_linux_test.c \
  libs/gui2/linux/os_linux.c libs/gui2/linux/os_linux_sysmon.c \
  libs/gui2/linux/os_linux_apps.c libs/gui2/linux/os_linux_procs.c libs/gui2/linux/icon_linux.c \
  "${TEXT_FLAGS[@]}" -lpthread -lm

run_suite dict_linux_test \
  tests/dict_linux_test.c \
  libs/gui2/linux/os_linux.c libs/gui2/linux/dict_linux.c libs/gui2/linux/os_linux_sysmon.c \
  libs/gui2/linux/os_linux_http_curl.c libs/gui2/linux/os_linux_http_parse.c \
  -lpthread

if [ "$HAS_WGPU" = "1" ]; then
  run_suite frost_linux_test \
    tests/frost_linux_test.c "$HOST_BUILD/libgui2linux.a" "$HOST_BUILD/libwgpu_native.a" \
    "${ALL_WGPU_LIBS[@]}" -lpthread -ldl -lm
else
  skip_suite frost_linux_test "requires $HOST_BUILD/{libgui2linux,libwgpu_native}.a and a Vulkan ICD"
fi

run_suite hotkeys_linux_test \
  tests/hotkeys_linux_test.c libs/gui2/linux/shell_linux_xkb.c \
  "${XKB_XCB_FLAGS[@]}" -ldl -lpthread

if [ "$HAS_DBUS_DEV" = "1" ] && [ "$HAS_DBUS_RUN" = "1" ]; then
  echo "=== hotkeys_linux_dbus_test ==="
  "$CC" "${CFLAGS[@]}" -DSB_TEST_DBUS \
    tests/hotkeys_linux_test.c libs/gui2/linux/shell_linux_xkb.c \
    "${XKB_XCB_FLAGS[@]}" "${DBUS_FLAGS[@]}" -ldl -lpthread \
    -o "$WORK/hotkeys_linux_dbus_test"
  dbus-run-session -- "$WORK/hotkeys_linux_dbus_test" --dbus
  passed=$((passed + 1))

  echo "=== hotkeys_portal_linux_test ==="
  "$CC" "${CFLAGS[@]}" \
    tests/hotkeys_portal_linux_test.c \
    "${XKB_XCB_FLAGS[@]}" "${DBUS_FLAGS[@]}" -ldl -lpthread \
    -o "$WORK/hotkeys_portal_linux_test"
  dbus-run-session -- "$WORK/hotkeys_portal_linux_test"
  passed=$((passed + 1))
else
  skip_suite hotkeys_linux_dbus_test "requires dbus-1 dev headers and dbus-run-session"
  skip_suite hotkeys_portal_linux_test "requires dbus-1 dev headers and dbus-run-session"
fi

run_suite image_linux_test \
  tests/image_linux_test.c libs/gui2/linux/image_linux.c \
  "${CAIRO_FLAGS[@]}" -lpthread -ldl -lm

if [ "$HAS_WGPU" = "1" ]; then
  run_suite image_linux_wgpu_test -DSB_TEST_WGPU "${CAIRO_CFLAGS[@]}" \
    tests/image_linux_test.c "$HOST_BUILD/libgui2linux.a" "$HOST_BUILD/libwgpu_native.a" \
    "${ALL_WGPU_LIBS[@]}" -lpthread -ldl -lm
else
  skip_suite image_linux_wgpu_test "requires $HOST_BUILD/{libgui2linux,libwgpu_native}.a and a Vulkan ICD"
fi

run_suite ime_linux_test \
  tests/ime_linux_test.c "${WL_XCB_FLAGS[@]}" -lpthread -lm

run_suite input_linux_test -I"$XDG_INC" \
  tests/input_linux_test.c libs/gui2/linux/shell_linux_xkb.c "$XDG_OBJ" \
  "${XKB_WL_XCB_FLAGS[@]}" -ldl -lm

run_suite keys_linux_test -DSB_XKB_TEST_HOOK \
  tests/keys_linux_test.c libs/gui2/linux/shell_linux_xkb.c \
  "${XKB_XCB_FLAGS[@]}" -ldl

run_suite media_linux_test \
  tests/media_linux_test.c libs/gui2/linux/os_linux.c \
  libs/gui2/linux/os_linux_image.c libs/gui2/linux/os_linux_http_parse.c \
  "${CAIRO_FLAGS[@]}" -lpthread -lm

run_suite media_scripts_linux_test \
  tests/media_scripts_linux_test.c libs/gui2/linux/os_linux.c \
  libs/gui2/linux/os_linux_scripts.c libs/gui2/linux/media_linux.c \
  libs/gui2/linux/os_linux_image.c libs/gui2/linux/os_linux_http_parse.c \
  "${CAIRO_FLAGS[@]}" -lpthread -lm

run_suite os_linux_test -DSB_UPD_OPT_PREFIX='"/tmp/sb-opt-test/"' \
  tests/os_linux_test.c libs/gui2/linux/os_linux.c libs/gui2/linux/os_linux_clip.c \
  libs/gui2/linux/os_linux_apps.c libs/gui2/linux/os_linux_wm.c libs/gui2/linux/notify_linux.c \
  libs/gui2/linux/os_linux_scripts_tools.c libs/gui2/linux/os_linux_updater_verify.c \
  "${WL_XCB_FLAGS[@]}" -lpthread

run_suite perf_audio_linux_test -DSB_CLIP_WATCH_TEST_HOOK \
  tests/perf_audio_linux_test.c libs/gui2/linux/os_linux.c libs/gui2/linux/os_linux_clip.c \
  libs/gui2/linux/os_linux_scripts_tools.c libs/gui2/linux/text_linux.c \
  libs/gui2/linux/text_linux_fallback.c libs/gui2/linux/icon_linux.c \
  "${TEXT_FLAGS[@]}" "${WL_XCB_FLAGS[@]}" -lpthread -lm

run_suite proc_desktop_linux_test \
  tests/proc_desktop_linux_test.c \
  libs/gui2/linux/os_linux_sysmon.c libs/gui2/linux/os_linux_apps.c libs/gui2/linux/os_linux_procs.c \
  -lpthread

run_suite procs_net_linux_test \
  tests/procs_net_linux_test.c \
  libs/gui2/linux/os_linux_apps.c libs/gui2/linux/os_linux_procs.c \
  libs/gui2/linux/os_linux_sysmon.c libs/gui2/linux/watch_linux_scan.c \
  -lpthread

run_suite scripts_trunc_linux_test \
  tests/scripts_trunc_linux_test.c libs/gui2/linux/os_linux.c libs/gui2/linux/os_linux_scripts.c \
  -lpthread

run_suite selection_linux_test \
  tests/selection_linux_test.c libs/gui2/linux/os_linux.c libs/gui2/linux/os_linux_clip.c \
  "${WL_XCB_FLAGS[@]}" -lpthread

run_suite sys_linux_test \
  tests/sys_linux_test.c \
  libs/gui2/linux/os_linux_apps.c libs/gui2/linux/os_linux_procs.c \
  libs/gui2/linux/os_linux_sysmon.c libs/gui2/linux/os_linux_wm.c \
  libs/gui2/linux/watch_linux_scan.c \
  "${XCB_FLAGS[@]}" -lpthread -lm

run_suite text_linux_test \
  tests/text_linux_test.c libs/gui2/linux/text_linux.c libs/gui2/linux/text_linux_fallback.c \
  "${TEXT_FLAGS[@]}" -lm

run_suite theme_linux_test \
  tests/theme_linux_test.c -lpthread

run_suite watch_linux_test \
  tests/watch_linux_test.c -lpthread

run_suite wayland_backdrop_linux_test \
  tests/wayland_backdrop_linux_test.c "${WL_XCB_FLAGS[@]}" -lm

run_suite wayland_repeat_linux_test -I"$XDG_INC" \
  tests/wayland_repeat_linux_test.c libs/gui2/linux/shell_linux_xkb.c "$XDG_OBJ" \
  "${XKB_WL_XCB_FLAGS[@]}" -ldl -lm

run_suite wayland_svg_linux_test \
  tests/wayland_svg_linux_test.c libs/gui2/linux/icon_linux_render.c "$SVG_OBJ" \
  "${CAIRO_FLAGS[@]}" "${WL_XCB_FLAGS[@]}" -ldl -lpthread -lm

run_suite wm_linux_test \
  tests/wm_linux_test.c libs/gui2/linux/os_linux_wm.c \
  "${XCB_FLAGS[@]}" -lpthread -lm

if [ "$skipped" -gt 0 ]; then
  echo "test-linux-host.sh: $passed suites passed, $skipped skipped"
else
  echo "test-linux-host.sh: all $passed suites passed"
fi
