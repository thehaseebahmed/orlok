#!/usr/bin/env bash
# Stamp src/build_info.blood from SWITCHBLADE_VERSION / SWITCHBLADE_BUILD_CHANNEL.
# Shared by scripts/build.sh and scripts/build-linux.sh so both platforms write identical bytes;
# with neither an argument nor the matching environment variable set, it leaves the file alone.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

DEFAULT_VER="0.1.0"
if [ -f "$ROOT/VERSION" ]; then
  DEFAULT_VER="$(tr -d '[:space:]' < "$ROOT/VERSION")"
fi
VERSION="${1:-${ORLOK_VERSION:-${SWITCHBLADE_VERSION:-}}}"
CHANNEL="${2:-${ORLOK_BUILD_CHANNEL:-${SWITCHBLADE_BUILD_CHANNEL:-}}}"
[ -n "$VERSION" ] || [ -n "$CHANNEL" ] || exit 0
VERSION="${VERSION:-$DEFAULT_VER}"
CHANNEL="${CHANNEL:-local}"

cat > "$ROOT/src/build_info.blood" <<BUILDINFO
/// Build-time release metadata for Switchblade. Local dev builds keep these defaults;
/// release builds override \`SWITCHBLADE_VERSION\` and \`SWITCHBLADE_BUILD_CHANNEL\` in \`scripts/build.sh\`.
namespace switchblade

pub const SWITCHBLADE_VERSION: str = "$VERSION"
pub const SWITCHBLADE_BUILD_CHANNEL: str = "$CHANNEL"
priv const SWITCHBLADE_RELEASE_SERVICE: str = "https://anoma.ly/release"
priv const SWITCHBLADE_RELEASE_APP: str = "switchblade"
priv const SWITCHBLADE_RELEASE_ARTIFACT: str = "desktop"
priv const SWITCHBLADE_RELEASE_TARGET: str = "macos-arm64"
priv const SWITCHBLADE_LINUX_TARGET: str = "linux-x64"
priv const SWITCHBLADE_WINDOWS_TARGET: str = "windows-x64"
priv const SWITCHBLADE_RELEASE_TEAM: str = "5NZ4Q7NXJ4"
priv const SWITCHBLADE_LINUX_TEAM: str = "linux"
priv const SWITCHBLADE_WINDOWS_TEAM: str = "windows"
BUILDINFO
