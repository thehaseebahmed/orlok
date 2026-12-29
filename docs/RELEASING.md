# Releasing

1. On GitHub, open **Releases › Draft a new release**.
2. Create a tag on `dev`, such as `v0.2.0`, or `v0.2.0-beta.1` for a pre-release. The tag is the version; `VERSION` only names test builds.
3. Write the notes and publish.

Publishing starts the [Release workflow](../.github/workflows/release.yml), which builds the tagged commit and attaches:

| Platform | Files |
| --- | --- |
| macOS 15+, Apple silicon | `Orlok-<version>-macos-arm64.dmg`, `.zip` |
| Windows 11 x64 | `Orlok-<version>-windows-x64-setup.exe`, `.zip` |
| Linux x64 | `orlok-<version>-linux-x64.AppImage`, `.deb`, `.rpm` |
| All | `SHA256SUMS.txt` |

The release has no files until every platform has built. If a job fails, nothing is attached: use **Re-run failed jobs** on the run. If the code needs a fix, delete the release and its tag, then publish again from the fixed commit.

To try the builds without releasing, run the workflow by hand from the Actions tab and download the files from the run's page.

## Signing

- **macOS:** set the repository secrets `ORLOK_MAC_CERT_BASE64` (the `Orlok Signing` certificate as a base64 `.p12`) and `ORLOK_MAC_CERT_PASS`. Without them the app is signed ad-hoc, and macOS forgets its Accessibility permission at every update. Neither is notarized, so the first launch needs **System Settings › Privacy & Security › Open Anyway**.
- **Windows:** the installer is unsigned, so SmartScreen warns about it.

## Updates

Releases are stamped with the `github` channel, which keeps the in-app updater off. Never use `stable` or `dev`: they poll upstream's release service and would replace Orlok with Switchblade.
