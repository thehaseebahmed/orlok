#!/usr/bin/env bash
# Write the signed file that tells installed copies of Orlok what the newest version is.
#
#   ORLOK_UPDATE_KEY=<private key> scripts/update-feed.sh <dist-dir> <version> <stable|dev> <number> <out.json>
#
# <dist-dir> holds the release's files. The private key is the text of an `ssh-keygen -t ed25519` file
# without a passphrase (docs/RELEASING.md). Its public half must be the ORLOK_UPDATE_KEY in
# src/updater/orlok_updates.blood, because installed copies accept nothing else. The format is
# Switchblade's release protocol, checked by src/updater/release_protocol.blood.
# While the source has no public half, this writes nothing.
set -euo pipefail

[ $# -eq 5 ] || { echo "usage: scripts/update-feed.sh <dist-dir> <version> <stable|dev> <number> <out.json>" >&2; exit 2; }
dist=$1 version=$2 channel=$3 sequence=$4 out=$5
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/scripts/brand.sh"
fail() { echo "update-feed.sh: $1" >&2; exit 1; }

[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z][0-9A-Za-z.]*)?$ ]] || fail "'$version' is not a version"
[[ "$sequence" =~ ^[1-9][0-9]*$ ]] || fail "'$sequence' is not a number"
case "$channel:$version" in
  stable:*-*) fail "$version is a pre-release, so it can't go to everyone on full releases" ;;
  dev:*-dev.*|stable:*) ;;
  *) fail "$version doesn't belong in '$channel'" ;;
esac
pinned=$(sed -nE 's/^priv const ORLOK_UPDATE_KEY: str = "([^"]*)"$/\1/p' "$ROOT/src/updater/orlok_updates.blood")
if [ -z "$pinned" ]; then
  echo "No update key yet, so installed copies don't update themselves (docs/RELEASING.md)."
  exit 0
fi
[ -n "${ORLOK_UPDATE_KEY:-}" ] || fail "no private key in ORLOK_UPDATE_KEY"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
chmod 700 "$work"

# An OpenSSH file without a passphrase keeps an Ed25519 key at fixed places: the public half at byte
# 62, the private seed at byte 161. OpenSSL wants the seed behind a fixed 16-byte header.
part() { dd if="$work/ssh" bs=1 skip="$1" count="$2" status=none; }
printf '%s\n' "$ORLOK_UPDATE_KEY" | tr -d '\r' | sed '/^-----/d' | base64 -d > "$work/ssh" 2>/dev/null ||
  fail "ORLOK_UPDATE_KEY is not the text of a private key file"
[ "$(part 0 14)" = "openssh-key-v1" ] && [ "$(part 47 11)" = "ssh-ed25519" ] ||
  fail "ORLOK_UPDATE_KEY is not an ed25519 key made by ssh-keygen without a passphrase"
[ "$(part 62 32 | base64)" = "$(cut -d' ' -f2 <<< "$pinned" | base64 -d | tail -c 32 | base64)" ] ||
  fail "ORLOK_UPDATE_KEY doesn't belong to the public key in src/updater/orlok_updates.blood"
{ printf '\x30\x2e\x02\x01\x00\x30\x05\x06\x03\x2b\x65\x70\x04\x22\x04\x20'; part 161 32; } > "$work/key.der"

notes="$BRAND_REPO_URL/releases/tag/v$version"
targets="" signed=""
# In name order, as the signed text needs them.
for target in "linux-x64 orlok-$version-linux-x64.AppImage" \
              "macos-arm64 Orlok-$version-macos-arm64.zip" \
              "windows-x64 Orlok-$version-windows-x64-update.exe"; do
  name=${target%% *} file=${target#* }
  [ -s "$dist/$file" ] || fail "$dist/$file is missing"
  sha=$(sha256sum "$dist/$file" | cut -d' ' -f1)
  size=$(wc -c < "$dist/$file" | tr -d ' ')
  url="/release/$BRAND_CLI/files/$sha/$file"
  signed+=$'\n'"target:$name"$'\n'"sha256:$sha"$'\n'"size:$size"$'\n'"url:$url"
  targets+="${targets:+,}\"$name\":{\"url\":\"$url\",\"size\":$size,\"sha256\":\"$sha\"}"
done
printf '%s' "anomaly-release-v1-manifest
app:$BRAND_CLI
artifact:desktop
channel:$channel
sequence:$sequence
version:$version
rollout_percent:100
required:false
notes_url:$notes$signed
dist:direct
dist_version:
dist_command:" > "$work/signed"
openssl pkeyutl -sign -rawin -keyform DER -inkey "$work/key.der" -in "$work/signed" -out "$work/sig"
openssl pkey -inform DER -in "$work/key.der" -pubout -out "$work/pub.pem"
openssl pkeyutl -verify -rawin -pubin -inkey "$work/pub.pem" -in "$work/signed" -sigfile "$work/sig" > /dev/null ||
  fail "the signature doesn't check out"
signature=$(base64 < "$work/sig" | tr -d '\n')

printf '%s\n' "{\"schema\":1,\"app\":\"$BRAND_CLI\",\"artifact\":\"desktop\",\"channel\":\"$channel\",\"sequence\":$sequence,\"published_at\":\"$(date -u +%Y-%m-%dT%H:%M:%SZ)\",\"signature\":\"$signature\",\"release\":{\"version\":\"$version\",\"rollout_percent\":100,\"notes_url\":\"$notes\",\"targets\":{$targets},\"distributions\":[{\"kind\":\"direct\"}]}}" > "$out"
echo "update-feed.sh: signed $BRAND_NAME $version for $channel"
