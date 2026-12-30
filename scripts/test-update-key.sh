#!/usr/bin/env bash
# Make a throwaway update key and put its public half in the source, for scripts/test-update.sh.
# Never commit the change: the key of real releases is made as docs/RELEASING.md says.
#
#   scripts/test-update-key.sh <key-file>
set -euo pipefail
cd "$(dirname "$0")/.."
ssh-keygen -q -t ed25519 -N "" -C "throwaway" -f "$1"
source=src/updater/orlok_updates.blood
sed -E "s|^(priv const ORLOK_UPDATE_KEY: str = \").*\"|\1$(cat "$1.pub")\"|" "$source" > "$1.source"
mv "$1.source" "$source"
grep "^priv const ORLOK_UPDATE_KEY" "$source"
