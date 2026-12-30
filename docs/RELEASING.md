# Releasing

## Pre-releases

Every merge to `dev` publishes a pre-release such as `v0.2.1-dev.57`, once all platforms have built. Its version is the patch after the newest full release (`VERSION` before the first one) plus the run number.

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
| Windows 11 x64 | `Orlok-<version>-windows-x64-setup.exe`, `.zip` |
| Linux x64 | `orlok-<version>-linux-x64.AppImage`, `.deb`, `.rpm` |
| All | `SHA256SUMS.txt` |

Nothing is published until every platform has built. If a job fails for a passing reason, use **Re-run failed jobs** on the run. If the code needs a fix, the next merge publishes its own pre-release; for a full release, delete it and its tag, then publish again from the fixed commit.

### The Mac build

GitHub is short of Mac runners, so a release asks Haseeb's own Mac first. If that Mac doesn't answer within 5 minutes, fails, or isn't done within an hour, GitHub's Mac builds the app. GitHub gives up on a Mac job after about 15 minutes without a runner; the [Retry Mac build workflow](../.github/workflows/retry-mac.yml) then restarts it, for up to 5 hours, so a release can arrive late. Pull requests always use GitHub's Mac and are not retried.

The [Own Mac workflow](../.github/workflows/own-mac.yml) has three steps:

1. The Mac builds and tests the app inside [`scripts/mac-sandbox.sh`](../scripts/mac-sandbox.sh). The build can write only to its own checkout and to temporary folders, has an empty home folder, and can't reach the clipboard, other apps, personal files or the network.
2. A Linux machine of GitHub's signs it with [`scripts/sign-mac-elsewhere.sh`](../scripts/sign-mac-elsewhere.sh). The certificate never reaches the Mac, whose keychains stay as they are.
3. The Mac makes the `.dmg` and `.zip`, checks the signature, and empties the checkout.

That Mac needs Xcode with its Metal toolchain (`xcodebuild -downloadComponent MetalToolchain`), and a runner with the labels `self-hosted`, `macOS` and `ARM64` that doesn't run as root.

**Keep strangers off that Mac.** This repository is public, and a pull request can bring its own workflow that asks for any runner. Keep **Settings › Actions › General › Approval for running fork pull request workflows** on *Require approval for all external contributors*, and look at `.github/workflows/` in a pull request before approving its run. No workflow here that a pull request starts asks for the self-hosted runner; keep it so.

To try the builds without releasing, run the workflow by hand from the Actions tab and download the files from the run's page.

## Signing

- **macOS:** set the repository secrets `ORLOK_MAC_CERT_BASE64` (the `Orlok Signing` certificate as a base64 `.p12`) and `ORLOK_MAC_CERT_PASS`. Without them the app is signed ad-hoc, and macOS forgets its Accessibility permission at every update. Neither is notarized, so the first launch needs **System Settings › Privacy & Security › Open Anyway**.
- **Windows:** the installer is unsigned, so SmartScreen warns about it.

## Updates

Releases are stamped with the `github` channel, which keeps the in-app updater off. Never use `stable` or `dev`: they poll upstream's release service and would replace Orlok with Switchblade.

## Later: Homebrew and AUR

Orlok is not on Homebrew or the AUR yet. Switchblade's files for both are in the repository, but nothing runs them, and they still use Switchblade's name, download server and accounts. Both should follow full releases only, not pre-releases.

**Homebrew** (`packaging/homebrew/`, `scripts/release-homebrew.sh`, `.github/release/push-homebrew.sh`)

- Create a tap repository, such as `thehaseebahmed/homebrew-tap`, and a deploy key that can write to it.
- Rename the cask to `orlok`, with Orlok's bundle ID and folders.
- Download the `.dmg` from the GitHub release, and check for new versions there.
- Remove `auto_updates true`, because Orlok's updater is off.

**AUR** (`packaging/aur/`, `scripts/release-aur.sh`, `.github/release/push-aur.sh`)

- Create an AUR account with an SSH key.
- Rename the package to `orlok-bin`, with Orlok's binary, icons and `orlok://` links.
- Package a file the release has, such as the `.deb`: the scripts expect a bare Linux executable, which Orlok's releases do not attach.

Then add a job for each to `release.yml`, with its key as a repository secret. Switchblade's own jobs are a starting point: `git show e81c4fd7b:.github/workflows/release.yml`.
