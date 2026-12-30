# Releasing

## Pre-releases

Every merge to `dev` that can change the app publishes a pre-release such as `v0.2.1-dev.57`, once all platforms have built. A merge that changes only the website or docs doesn't; the paths are under `paths-ignore` in the [Release workflow](../.github/workflows/release.yml). Its version is the patch after the newest full release (`VERSION` before the first one) plus the run number.

## Full releases

A full release only happens when someone publishes one:

1. On GitHub, open **Releases › Draft a new release**.
2. Create a tag on `dev`, such as `v0.2.0`, or `v0.2.0-beta.1` for a pre-release. The tag is the version.
3. Write the notes and publish.

Publishing starts the [Release workflow](../.github/workflows/release.yml), which builds the tagged commit and attaches the files.

## Files

| Platform | Files |
| --- | --- |
| macOS 15+, Apple silicon | `Orlok-<version>-macos-arm64.dmg`, `.zip` |
| Windows 11 x64 | `Orlok-<version>-windows-x64-setup.exe`, `.zip`, and `-update.exe` for installed copies |
| Linux x64 | `orlok-<version>-linux-x64.AppImage`, `.deb`, `.rpm` |
| All | `SHA256SUMS.txt` |

Nothing is published until every platform has built. If a job fails for a passing reason, use **Re-run failed jobs** on the run. If the code needs a fix, the merge that brings it publishes its own pre-release; for a full release, delete it and its tag, then publish again from the fixed commit.

The Mac app is built on [Namespace](https://namespace.so), with the runner profile `orlok` in Haseeb's account there, because GitHub rarely has a Mac free. If a Mac job stays queued, look at that profile. The job loads the signing certificate, so its two secrets reach that machine for merges and releases, never for pull requests. The update key doesn't: a GitHub machine signs the feed.

To try the builds without releasing, run the workflow by hand from the Actions tab and download the files from the run's page.

## Signing

- **macOS:** set the repository secrets `ORLOK_MAC_CERT_BASE64` (the `Orlok Signing` certificate as a base64 `.p12`) and `ORLOK_MAC_CERT_PASS`. Without them the app is signed ad-hoc, and macOS forgets its Accessibility permission at every update. Neither is notarized, so the first launch needs **System Settings › Privacy & Security › Open Anyway**.
- **Windows:** the installer is unsigned, so SmartScreen warns about it.

## Updates

Installed copies update themselves from these releases ([UPDATES.md](UPDATES.md)). Pre-releases of `dev` go to people on pre-releases of `dev`, and full releases to people on full releases. A beta goes to nobody by itself.

### The update key

Every release signs its update feed with one key. Its public half is in the source since December 30, 2026. Without the private half as the secret `ORLOK_UPDATE_KEY`, releases still build and publish, but no copy hears of them.

To make a new one, on your own computer:

1. Make the key. This writes `orlok-update-key`, which is secret, and `orlok-update-key.pub`, which isn't:
   ```sh
   ssh-keygen -t ed25519 -N "" -C "orlok updates" -f ~/orlok-update-key
   ```
2. Give the secret file to the Release workflow, as the repository secret `ORLOK_UPDATE_KEY`:
   ```sh
   gh secret set ORLOK_UPDATE_KEY --repo thehaseebahmed/orlok < ~/orlok-update-key
   ```
   Without `gh`: **Settings › Secrets and variables › Actions › New repository secret**, with everything in the file, first and last line included.
3. Put the one line of `orlok-update-key.pub` between the quotes of `ORLOK_UPDATE_KEY` in [`src/updater/orlok_updates.blood`](../src/updater/orlok_updates.blood), and merge that into `dev`.
4. Keep `orlok-update-key` in a password manager and delete the file.

The first release after that has to be installed by hand. Later ones arrive by themselves.

- **If the key is lost**, make a new one the same way. Everyone installs by hand once more.
- **If someone else gets it**, replace it at once. To send out an update of their own they would also need to change this repository.
- **If the secret and the public line don't belong together**, the release is still published, and its **Offer the update** job fails and says so.

## Later: Homebrew and AUR

Orlok is not on Homebrew or the AUR yet. Switchblade's files for both are in the repository, but nothing runs them, and they still use Switchblade's name, download server and accounts. Both should follow full releases only, not pre-releases.

**Homebrew** (`packaging/homebrew/`, `scripts/release-homebrew.sh`, `.github/release/push-homebrew.sh`)

- Create a tap repository, such as `thehaseebahmed/homebrew-tap`, and a deploy key that can write to it.
- Rename the cask to `orlok`, with Orlok's bundle ID and folders.
- Download the `.dmg` from the GitHub release, and check for new versions there.
- Keep `auto_updates true`: Orlok replaces its own app.

**AUR** (`packaging/aur/`, `scripts/release-aur.sh`, `.github/release/push-aur.sh`)

- Create an AUR account with an SSH key.
- Rename the package to `orlok-bin`, with Orlok's binary, icons and `orlok://` links.
- Package a file the release has, such as the `.deb`: the scripts expect a bare Linux executable, which Orlok's releases do not attach.

Then add a job for each to `release.yml`, with its key as a repository secret. Switchblade's own jobs are a starting point: `git show e81c4fd7b:.github/workflows/release.yml`.
