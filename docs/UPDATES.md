# Updates

An installed copy of Orlok looks for a newer version on GitHub, downloads it, and installs it once you have been away from the computer for 5 minutes. Pressing **Check for Updates** in Settings does the same right away.

| Build | Follows | Looks |
| --- | --- | --- |
| Pre-release of `dev` | Pre-releases of `dev` | every 10 minutes |
| Full release | Full releases only | every hour |
| Beta that someone published by hand | Full releases only | every hour |
| Pull request, manual run or local build | Nothing | never |

- It never installs an older version.
- With **Automatic Updates** off, Orlok asks GitHub only when you press **Check for Updates**.
- It doesn't restart while its panel is open, a video or presentation keeps the screen awake (macOS and Windows), or you are at the computer. With tiling on, it first puts the windows back, as quitting does.
- GitHub sees the request, with Orlok's version in it. Nothing else is sent.

## By system

| Installed from | What happens |
| --- | --- |
| macOS `.dmg` or `.zip` | `Orlok.app` is swapped for the new one. If that one doesn't start, the old one comes back. |
| Windows installer or `.zip` | `orlok.exe` is swapped. Icons and `orlok.com` change only with the installer. |
| Linux AppImage | The AppImage is replaced where it is. |
| Linux `.deb` or `.rpm`, or a folder Orlok can't write to | Orlok says that there is a newer version and opens its page on GitHub. |

A failed or interrupted update leaves the installed copy as it was. On Windows and Linux the new program must first start and print its version.

## Why an update is trusted

Every release signs a small file, the feed, with [Orlok's update key](RELEASING.md#the-update-key). The feed names the version, its channel, and the size and SHA-256 of each download. The public half of the key is in [`orlok_updates.blood`](../src/updater/orlok_updates.blood), so an installed copy accepts only a feed signed by the private half, and only files that match the feed. On a Mac the new app must also carry the same certificate as the installed one, which is what keeps the Accessibility permission.

While the public half is empty, no build updates itself.

The feeds are `orlok/desktop/dev.json` and `orlok/desktop/stable.json` on the [`updates`](https://github.com/thehaseebahmed/orlok/tree/updates) branch. The Release workflow writes them after the files are up, and only for a newer version, because releases can finish out of order. To take back a bad version, publish a newer one.

## Testing

The [Updates workflow](../.github/workflows/updates.yml) builds two versions with a throwaway key and runs [`test-update.sh`](../scripts/test-update.sh) on each system: an installed copy must refuse a changed feed, another key, a damaged download, an older version and a program that isn't Orlok, and then update itself.

`ORLOK_UPDATE_SERVICE=http://127.0.0.1:<port>` points a copy at a feed on the same computer. No other address is accepted, and the signature still has to be right.
