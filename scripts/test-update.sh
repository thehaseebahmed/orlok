#!/usr/bin/env bash
# Let an installed copy of Orlok update itself for real, from a feed on this computer.
#
#   scripts/test-update.sh <installed> <new-dist-dir> <new-version> <key-file>
#
# <installed> is what someone has: an AppImage on Linux, Orlok.app on macOS, the folder with orlok.exe
# on Windows. It is replaced. <new-dist-dir> holds a newer version, as update-feed.sh wants it. Both
# builds must have the public half of <key-file>, a throwaway key, in src/updater/orlok_updates.blood.
#
# First come updates that must not install: a changed feed, someone else's key, a damaged download, an
# older version and, where it can be tried, a program that doesn't start. Then the good one.
set -euo pipefail
cd "$(dirname "$0")/.."

[ $# -eq 4 ] || { echo "usage: scripts/test-update.sh <installed> <new-dist-dir> <new-version> <key-file>" >&2; exit 2; }
installed=$1 dist=$2 version=$3 key=$4
port=${ORLOK_TEST_PORT:-8787}
work=$(mktemp -d)
www="$work/www"
mkdir -p "$www/orlok/desktop"

case "$(uname -s)" in
  Linux)  app="$installed"; ctl="$installed"; file="orlok-$version-linux-x64.AppImage" ;;
  Darwin) app="$installed/Contents/MacOS/orlok"; ctl="$app"; file="Orlok-$version-macos-arm64.zip" ;;
  *)      app="$installed/orlok.exe"; ctl="$installed/orlok.com"; file="Orlok-$version-windows-x64-update.exe" ;;
esac

server="" started=""
finish() {
  code=$?
  [ "$code" -eq 0 ] || { echo "--- requests"; cat "$work/requests" || true; echo "--- status"; "$ctl" ctl status || true; "$ctl" ctl logs --limit 30 || true; }
  "$ctl" ctl quit > /dev/null 2>&1 || true
  [ -z "$server" ] || kill "$server" 2> /dev/null || true
  rm -rf "$work" || true
}
trap finish EXIT

node -e '
  const [root, log, port] = process.argv.slice(1), fs = require("fs"), path = require("path");
  require("http").createServer((q, r) => {
    fs.appendFileSync(log, q.url + "\n");
    fs.readFile(path.join(root, q.url), (e, b) => { r.writeHead(e ? 404 : 200); r.end(e ? "" : b); });
  }).listen(+port, "127.0.0.1");' "$www" "$work/requests" "$port" &
server=$!
touch "$work/requests"
curl -s -o /dev/null --noproxy 127.0.0.1 --retry 30 --retry-delay 1 --retry-connrefused "http://127.0.0.1:$port/" ||
  { echo "FAIL: the feed on this computer doesn't start" >&2; exit 1; }

digest() { if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
running() { "$ctl" ctl status 2> /dev/null | grep '"running":true' | sed -nE 's/.*"version":"([^"]*)".*/\1/p' || true; }
# What Orlok says about updates, which is the second line of its Check for Updates command.
says() { "$ctl" ctl search "Check for Updates" 2> /dev/null | grep -o '"subtitle": *"[^"]*"' | head -1 || true; }
until_true() { # <seconds> <what> <command...>
  local end=$((SECONDS + $1)) what=$2; shift 2
  until "$@"; do
    [ "$SECONDS" -lt "$end" ] || { echo "FAIL: $what. Orlok $(running) says: $(says)" >&2; exit 1; }
    sleep 0.5
  done
}
is_running() { [ "$(running)" = "$1" ]; }
says_like() { [[ "$(says)" == *"$1"* ]]; }
check() { until_true 20 "Orlok takes commands" asks; }
asks() { "$ctl" ctl run "Check for Updates" > "$work/asked" 2>&1 || { cat "$work/asked" >&2; return 1; }; }

# Put a feed up: <version> <key> <dir with the files>
serve() {
  ORLOK_UPDATE_KEY="$(cat "$2")" bash scripts/update-feed.sh "$3" "$1" dev 1 "$work/feed.json" > /dev/null
  local url
  for f in "$3"/*"$1"*; do
    url="$www/release/orlok/files/$(digest "$f")"
    mkdir -p "$url"
    cp "$f" "$url/"
  done
  cp "$work/feed.json" "$www/orlok/desktop/dev.json"
}
# A directory with the three files of <version>, all copies of <file>.
stand_in() {
  mkdir -p "$work/$1"
  for name in "orlok-$1-linux-x64.AppImage" "Orlok-$1-macos-arm64.zip" "Orlok-$1-windows-x64-update.exe"; do cp "$2" "$work/$1/$name"; done
}

old=$("$ctl" --version | sed -E 's/^orlok ([^ ]+) .*/\1/')
before=$(digest "$app")
export ORLOK_UPDATE_SERVICE="http://127.0.0.1:$port"
# Someone is at the computer. Nobody touches GitHub's machines, so Orlok would install at once.
export ORLOK_UPDATE_IDLE_SECS=0
"$app" --background > "$work/orlok.log" 2>&1 &
started=$!
until_true 60 "the installed copy starts" is_running "$old"
echo "ok - Orlok $old is running"

unchanged() { # <what> <what Orlok says>
  check
  until_true 60 "$1 is refused" says_like "$2"
  is_running "$old" && kill -0 "$started" && [ "$(digest "$app")" = "$before" ] || { echo "FAIL: $1 changed the installed copy" >&2; exit 1; }
  echo "ok - $1: \"$2\""
}

mkdir "$work/files"
cp "$dist/"*"$version"* "$work/files/"
for name in "orlok-$version-linux-x64.AppImage" "Orlok-$version-macos-arm64.zip" "Orlok-$version-windows-x64-update.exe"; do
  [ -f "$work/files/$name" ] || echo other > "$work/files/$name"
done

serve "$version" "$key" "$work/files"
sed "s/\"version\":\"$version\"/\"version\":\"9.9.9-dev.9\"/" "$work/feed.json" > "$www/orlok/desktop/dev.json"
unchanged "a feed that was changed" "signature verification failed"

ssh-keygen -q -t ed25519 -N "" -f "$work/other"
cp -r scripts "$work/repo-scripts"
mkdir -p "$work/repo/src/updater"
mv "$work/repo-scripts" "$work/repo/scripts"
sed -E "s|^(priv const ORLOK_UPDATE_KEY: str = \").*\"|\1$(cat "$work/other.pub")\"|" src/updater/orlok_updates.blood > "$work/repo/src/updater/orlok_updates.blood"
ORLOK_UPDATE_KEY="$(cat "$work/other")" bash "$work/repo/scripts/update-feed.sh" "$work/files" "$version" dev 1 "$www/orlok/desktop/dev.json" > /dev/null
unchanged "a feed signed with someone else's key" "signature verification failed"
if grep -q /release/ "$work/requests"; then echo "FAIL: something was downloaded for a feed that isn't Orlok's" >&2; exit 1; fi

stand_in 0.0.1-dev.1 "$work/feed.json"
serve 0.0.1-dev.1 "$key" "$work/0.0.1-dev.1"
unchanged "an older version" "is up to date"
if grep -q /release/ "$work/requests"; then echo "FAIL: an older version was downloaded" >&2; exit 1; fi

serve "$version" "$key" "$work/files"
sha=$(digest "$work/files/$file")
damaged="$www/release/orlok/files/$sha/$file"
printf 'X' | dd of="$damaged" bs=1 seek=4096 conv=notrunc status=none
unchanged "a damaged download" "SHA-256 verification failed"

# Signed by the right key, but not an Orlok that runs here.
case "$(uname -s)" in
  Linux) stand_in 0.0.9-dev.1 /usr/bin/true ;;
  Darwin)
    ditto "$installed" "$work/Orlok.app"
    codesign --force --sign - "$work/Orlok.app" 2> /dev/null
    ditto -c -k --sequesterRsrc --keepParent "$work/Orlok.app" "$work/adhoc.zip"
    stand_in 0.0.9-dev.1 "$work/adhoc.zip" ;;
  *) stand_in 0.0.9-dev.1 "$(cygpath "$SYSTEMROOT")/System32/whoami.exe" ;;
esac
serve 0.0.9-dev.1 "$key" "$work/0.0.9-dev.1"
if [ "$(uname -s)" = Darwin ]; then
  unchanged "an app with another certificate" "invalid code signature"
else
  check
  until_true 60 "the update is ready" says_like "0.0.9-dev.1 is ready to install"
  unchanged "a program that isn't Orlok" "doesn’t start here"
fi

serve "$version" "$key" "$work/files"
check
until_true 90 "the new version is ready" says_like "$version is ready to install"
is_running "$old" && [ "$(digest "$app")" = "$before" ] || { echo "FAIL: it installed without being asked while in use" >&2; exit 1; }
echo "ok - $version is ready, and $old still runs"

if [ "$(uname -s)" = Darwin ]; then
  check
else
  # Nobody at the computer for long enough: it installs by itself.
  "$ctl" ctl quit > /dev/null
  until_true 30 "the old copy quits" is_running ""
  ORLOK_UPDATE_IDLE_SECS=600 "$app" --background > "$work/orlok.log" 2>&1 &
  started=$!
fi
until_true 180 "the new version runs" is_running "$version"
if kill -0 "$started" 2> /dev/null; then echo "FAIL: the old copy is still running" >&2; exit 1; fi
[ "$(digest "$app")" != "$before" ] || { echo "FAIL: the installed file is still the old one" >&2; exit 1; }
[ "$("$ctl" --version | sed -E 's/^orlok ([^ ]+) .*/\1/')" = "$version" ] || { echo "FAIL: the installed copy isn't $version" >&2; exit 1; }
echo "ok - Orlok replaced itself with $version and started again"

if [ "$(uname -s)" = Darwin ]; then
  # macOS started the new version, without this script's settings.
  "$ctl" ctl quit > /dev/null
  until_true 30 "the new version quits" is_running ""
  "$app" --background > "$work/orlok.log" 2>&1 &
  until_true 60 "the new version starts again" is_running "$version"
fi
downloads=$(grep -c /release/ "$work/requests")
check
until_true 60 "the new version is up to date" says_like "is up to date"
[ "$(grep -c /release/ "$work/requests")" = "$downloads" ] || { echo "FAIL: it downloaded the same version again" >&2; exit 1; }
echo "ok - and it has nothing left to update"
