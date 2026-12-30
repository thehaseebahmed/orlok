#!/usr/bin/env bash
# Run a build command on somebody's own Mac without letting it change that Mac.
#
#   scripts/mac-sandbox.sh <command> [args...]
#
# The command can write only to this checkout and to temporary folders, gets an
# empty home folder of its own, and can't reach the clipboard, other apps, the
# files of the person whose Mac it is, or the network (scripts/mac-sandbox.sb).
# Refuses to run anything when macOS doesn't enforce that.
set -euo pipefail
[ $# -gt 0 ] || { echo "usage: scripts/mac-sandbox.sh <command> [args...]" >&2; exit 2; }
ROOT="$(cd "$(dirname "$0")/.." && pwd -P)"
real_home="$(cd "$HOME" && pwd -P)"

# A short path: tests put sockets in it, and macOS allows 103 bytes for one.
temp="$(mktemp -d /private/tmp/orlok-build.XXXXXX)"
trap 'chmod -R u+w "$temp" 2>/dev/null || true; rm -rf "$temp"' EXIT
mkdir "$temp/home" "$temp/t"

# Only what a build needs: no SSH agent, no tokens, no tools from elsewhere.
keep=()
for name in CI GITHUB_ACTIONS ORLOK_VERSION ORLOK_BUILD_CHANNEL ORLOK_BUILD_NUMBER ORLOK_RUN_TESTS DEVELOPER_DIR; do
  if [ -n "${!name:-}" ]; then keep+=("$name=${!name}"); fi
done
contained() {
  env -i PATH=/usr/bin:/bin:/usr/sbin:/sbin LANG=en_US.UTF-8 USER="$(id -un)" LOGNAME="$(id -un)" \
    HOME="$temp/home" TMPDIR="$temp/t" ORLOK_HOME="$temp/home/orlok" xcrun_nocache=1 ${keep[@]+"${keep[@]}"} \
    /usr/bin/sandbox-exec -f "$ROOT/scripts/mac-sandbox.sb" \
    -D "WORK=$ROOT" -D "TEMP=$temp" -D "HOME=$real_home" "$@"
}

probe="$real_home/.orlok-build-probe.$$"
contained /usr/bin/true
if contained /usr/bin/touch "$probe" 2>/dev/null || [ -e "$probe" ]; then
  rm -f "$probe"
  echo "mac-sandbox.sh: macOS did not keep the build out of the home folder; not running it." >&2
  exit 1
fi
if contained /bin/ls "$real_home" >/dev/null 2>&1; then
  echo "mac-sandbox.sh: macOS let the build read the home folder; not running it." >&2
  exit 1
fi

cd "$ROOT"
contained "$@"
