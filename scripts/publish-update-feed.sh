#!/usr/bin/env bash
# Put a signed feed from scripts/update-feed.sh where installed copies look for it: the `updates` branch.
#
#   GH_TOKEN=... scripts/publish-update-feed.sh <feed.json> <stable|dev> [branch]
#
# Releases can finish out of order, so a feed only replaces an older version. GitHub refuses the write
# when the file changed after it was read; then this reads it again.
set -euo pipefail

feed=$1 channel=$2 branch=${3:-updates}
api="repos/${GITHUB_REPOSITORY:?}"
path="orlok/desktop/$channel.json"
version=$(jq -er .release.version "$feed")

for _ in 1 2 3 4 5; do
  if ! gh api "$api/git/ref/heads/$branch" > /dev/null 2>&1; then
    note="Installed copies of Orlok read these files to find updates. The Release workflow writes them (docs/UPDATES.md)."
    tree=$(gh api "$api/git/trees" -f "tree[][path]=README.md" -f "tree[][mode]=100644" -f "tree[][type]=blob" -f "tree[][content]=$note" --jq .sha)
    commit=$(gh api "$api/git/commits" -f message="chore(updates): start the update feed" -f tree="$tree" --jq .sha)
    gh api "$api/git/refs" -f ref="refs/heads/$branch" -f sha="$commit" > /dev/null || true
  fi
  args=(-f message="chore(updates): $channel is $version" -f branch="$branch" -f content="$(base64 < "$feed" | tr -d '\n')")
  if old=$(gh api "$api/contents/$path?ref=$branch" 2> /dev/null); then
    old_version=$(jq -r .content <<< "$old" | base64 -d | jq -r .release.version)
    if [ "$(printf '%s\n' "$old_version" "$version" | sort -V | tail -1)" = "$old_version" ]; then
      echo "$channel already offers $old_version, so $version stays out of it."
      exit 0
    fi
    args+=(-f sha="$(jq -r .sha <<< "$old")")
  fi
  if gh api -X PUT "$api/contents/$path" "${args[@]}" > /dev/null; then
    echo "$channel now offers $version."
    exit 0
  fi
  sleep 3
done
echo "publish-update-feed.sh: could not write $path to the $branch branch" >&2
exit 1
