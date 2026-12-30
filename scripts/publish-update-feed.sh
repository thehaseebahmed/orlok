#!/usr/bin/env bash
# Put a signed feed from scripts/update-feed.sh where installed copies look for it: a branch of its own.
#
#   GH_TOKEN=... scripts/publish-update-feed.sh <feed.json> <stable|dev> <repository-url> [branch]
#
# Releases can finish out of order, so a feed only replaces an older version. When another release
# pushes at the same moment, git refuses this push; then this looks again.
set -euo pipefail

feed=$(realpath "$1") channel=$2 remote=$3 branch=${4:-updates}
path="orlok/desktop/$channel.json"
version=$(jq -er .release.version "$feed")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
git init -q "$work"
cd "$work"
git config user.name "github-actions[bot]"
git config user.email "41898282+github-actions[bot]@users.noreply.github.com"
if [ -n "${GH_TOKEN:-}" ]; then
  # shellcheck disable=SC2016
  git config credential.helper '!f() { echo username=x-access-token; echo "password=$GH_TOKEN"; }; f'
fi

for _ in 1 2 3 4 5; do
  found=0
  git ls-remote --exit-code --heads "$remote" "refs/heads/$branch" > /dev/null || found=$?
  case $found in
    0) git fetch -q --depth 1 "$remote" "refs/heads/$branch" && git checkout -q -B feed FETCH_HEAD ;;
    2) git checkout -q --orphan feed
       echo "Installed copies of Orlok read these files to find updates. The Release workflow writes them (docs/UPDATES.md)." > README.md ;;
    *) sleep 5; continue ;;
  esac
  if [ -f "$path" ]; then
    old=$(jq -er .release.version "$path")
    if [ "$(printf '%s\n' "$old" "$version" | sort -V | tail -1)" = "$old" ]; then
      echo "$channel already offers $old, so $version stays out of it."
      exit 0
    fi
  fi
  mkdir -p "$(dirname "$path")"
  cp "$feed" "$path"
  git add README.md "$path"
  git commit -q -m "chore(updates): $channel is $version"
  if git push -q "$remote" "HEAD:refs/heads/$branch"; then
    echo "$channel now offers $version."
    exit 0
  fi
  sleep 3
done
echo "publish-update-feed.sh: could not write $path to the $branch branch" >&2
exit 1
