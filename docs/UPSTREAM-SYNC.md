# Upstream Sync Guide

Orlok is a fork of [Switchblade](https://github.com/anomalyco/switchblade) (`anomalyco/switchblade`). All user-facing branding is centralized in three boundary files so syncing upstream changes stays small and predictable.

## Brand Boundary Files

1. [`src/brand.blood`](../src/brand.blood) — Blood constants and helpers (`BRAND_NAME`, `BRAND_CLI`, `BRAND_CLI_DEV`, `BRAND_DIR`, `BRAND_SCHEME`, `BRAND_DEV_SCHEME`, `BRAND_BUNDLE_ID`, `brand_env`, `brand_version_line`, `brand_cli_text`, `brand_mcp_tool_name`, `brand_mcp_desc`, `brand_is_dev_binary`, `brand_is_self_*`).
2. [`libs/switchblade_host/mac/brand.h`](../libs/switchblade_host/mac/brand.h) — Shared C/ObjC branding header included by macOS (`libs/switchblade_host/mac/`), Linux (`libs/gui2/linux/`), and Windows (`libs/switchblade_host/win/`), plus `brand_getenv(primary, fallback)`.
3. [`scripts/brand.sh`](../scripts/brand.sh) — Shell branding variables sourced by build, dev, run, bootstrap, bench, snapshot, and packaging scripts.

## Intentionally Kept as `switchblade`

To keep `git merge` conflicts minimal and preserve ABI/data compatibility, these remain `switchblade`:

- **Blood packages & namespaces:** `workspace.blood`, `package.blood`, `namespace switchblade`, `libs/switchblade_host/`, `switchblade.main`, `switchblade_hot.hot_abi_entry`, `switchblade.LauncherState`.
- **Native ABI & FFI:** `libs/switchblade_host/host.blood`, `libs/switchblade_host/mac/switchblade_abi.h`, `switchblade_mac_*`, `switchblade_win_*`, `SWITCHBLADE_MENU_*`, `SWITCHBLADE_TICK_*`, `SWITCHBLADE_EV_*`, `SWITCHBLADE_KNOWN_*`, `switchblade-runas:`.
- **CLI arg parser & MCP tool table:** `src/cli_args.blood` and the raw `MCP_TOOLS` table in `src/control/mcp.blood` (rewritten at the output boundary via `brand_cli_text`, `brand_mcp_tool_name`, and `brand_mcp_desc`).
- **On-disk formats & internal identifiers:** TSV/cache headers (`SWITCHBLADE_CLIP_V2`, `SWITCHBLADE_SNIPPETS_V1`, `SWITCHBLADE_TIMERS_V1`, etc.), `ses_switchblade_*` / `"Switchblade Chat"`, `SWITCHBLADE_VERSION` / `SWITCHBLADE_BUILD_CHANNEL` build identifiers, `switchblade.mark`, `src/switchblade.ico`, `assets/Switchblade.entitlements`, `switchblade.bench.v1` / `switchblade.screens.v1`, `libs/switchblade_host/mac/hot_mac.m`, and internal `LogRing` messages.

## Replaced by Orlok

`.github/workflows/release.yml` is Orlok's own ([RELEASING.md](RELEASING.md)): upstream's needs Anomaly's Mac runners, signing accounts and release service. When a merge conflicts there, keep Orlok's file and leave the upstream-only `.github/release/` scripts deleted. Keep `push-aur.sh` and `push-homebrew.sh`, which are [for later](RELEASING.md#later-homebrew-and-aur). Check whether upstream's build steps gained a new dependency.

Upstream's website deploy is deleted, because it can only publish to Anomaly's addresses: `.github/workflows/deploy.yml`, `site-deploy/` and everything in `.github/release/` except `lib.sh`, `push-aur.sh` and `push-homebrew.sh`. When a merge brings any of it back, delete it again.

## Updates

Orlok updates from its own GitHub releases and trusts only its own key ([UPDATES.md](UPDATES.md)). The protocol and the state machine are upstream's. Orlok's rules are in `src/updater/orlok_updates.blood`, with tests beside it. When a merge conflicts in one of these, keep Orlok's side:

- **`src/build_info.blood`, `tools/write_build_info.blood`:** the `SWITCHBLADE_RELEASE_*` values are Orlok's. Upstream's address must not come back: a test checks both files.
- **`src/updater/updater.blood`:** a signature is always required, `update_only_forward` wraps `release_decide`, downloads go through `update_download_url`, and a service from the environment counts only on this computer.
- **`update_mac.m`:** an update must meet the running app's own code requirement. Upstream's Team ID, notarization and Gatekeeper checks can't pass, because Orlok's certificate is self-made. The new program must also start before the swap, and the relaunch script looks for it with `comm=`, because `command=` also finds the script itself.
- **`os_win.c`:** no Authenticode check, for the same reason. `sb_starts` tries the new program first.
- **`os_linux_updater*.c`:** AppImages are replaced in place, and `sb_upd_starts` tries the new program first.

The Updates workflow tries a real update on each system whenever these files change.

## OpenCode is switched off

Orlok runs AI on [Pi](PI.md) only. Upstream changes its OpenCode client often, so its files (`src/chat/opencode_*.blood`) and tests stay in the tree. They differ from upstream only in brand names and three labels: `kind_label` in `opencode_sessions.blood` and the default model's title and subtitle in `opencode_models.blood`.

- `AiEngine.from_slug` in `src/chat/pi_config.blood` doesn't know `opencode`, so the app never sets `AiEngine.OpenCode`. Only tests do.
- The `app_oc_*` functions in `src/host/host_http.blood` and `host_ai_engine.blood` return early, or call Pi, while the engine is Pi.
- When a merge adds an `oc_net_*` call, give it the same check. When it adds a label that says OpenCode, write "Pi" for who answers and "AI" for an action.
- `src/chat/pi_only_tests.blood` fails when startup, Settings, `ctl` or a label brings OpenCode back.

## Artwork

These files hold Orlok's artwork under Switchblade's names, so a sync shows a conflict when upstream changes one. Keep Orlok's version:

```sh
git checkout --ours -- assets/AppIcon-1024.png assets/AppIcon.icns assets/AppIcon.icon assets/Assets.car \
  assets/icons/vamp.png assets/icons/vamp-blood.png assets/icons/velvet.png assets/icons/velvet-blood.png \
  assets/switchblade-mark.svg libs/ui/switchblade_mark.h src/switchblade.ico packaging/windows/switchblade.ico
git rm --ignore-unmatch assets/AppIcon.icon/Assets/Dusk.png assets/AppIcon.icon/Assets/Scoop.svg
```

- `libs/ui/switchblade_mark.h` draws the `switchblade.mark` symbol on all three systems, and the macOS menu bar icon. Upstream's Linux copy in `libs/gui2/linux/icon_linux_render.c` stays replaced by a call to it.
- `assets/hicolor/` is Orlok's own: `scripts/package-linux.sh` installs it.
- `assets/Assets.car` is compiled from `assets/AppIcon.icon`. After changing that, run on a Mac with Xcode 26 or newer:
  `xcrun actool assets/AppIcon.icon --compile assets --app-icon AppIcon --platform macosx --minimum-deployment-target 15.0 --output-partial-info-plist /tmp/icon.plist`, then restore `assets/AppIcon.icns`, which `actool` also writes.
- `site/` is Switchblade's own website and keeps its artwork. Nothing here publishes it, but a test reads `site/skill.md`. Orlok's site is `website/`.
- Switchblade's alternate app icons (Comb, Spork, Bubble Wand, Tulip) are left out of Orlok's App Icon picker: `src/settings/app_icon.blood` lists only Vamp and Velvet, and `ctl config set app_icon` accepts only those. The PNGs stay in `assets/icons/` so merges stay small. When upstream adds another finish, leave it out the same way.
- A sync can bring new pictures. List them with `git diff --name-status ORIG_HEAD -- '*.png' '*.svg' '*.ico' '*.icns' '*.webp' '*.car'` and look at each one.

## Compatibility Fallbacks

Every user-facing surface prefers Orlok while still accepting legacy Switchblade inputs:

- **Environment variables:** `ORLOK_*` takes precedence and falls back to `SWITCHBLADE_*`.
- **MCP server:** advertises `serverInfo.name = "orlok"` and `orlok_*` tool names while still dispatching legacy `switchblade_*` tool calls.
- **Deep links:** emits/registers `orlok://` (`orlok-dev://`) while parsing legacy `switchblade://` (`switchblade-dev://`).
- **Extensions:** prefers `orlok.toml`, then `switchblade.toml`, then `manifest.toml`.
- **Scripts:** accepts `@orlok.*` alongside `@switchblade.*`, `@raycast.*`, and `@knife.*`.
- **Self-app protection & settings search:** matches both Orlok and Switchblade names, bundle IDs, and paths.

## Tests changed for Windows

Orlok's Windows check runs Switchblade's tests, and Switchblade doesn't run its own Windows check on `dev`. Some of its tests feed Linux or macOS path rules the Windows temp folder, which starts with a drive letter. Keep these changes when a sync touches the files:

- `test_slash_dir` in `src/search/latest_download_tests.blood` gives a folder that starts with `/` on Windows. It's used by the XDG download, Firefox XDG, Raycast clipboard import and recent projects tests.
- The SSH Include test (`src/ssh/ssh_hosts_tests.blood`) needs a file symlink, and the full-path file search test (`src/search/search_unicode_tests.blood`) needs the macOS or Linux indexer, so both return early on Windows and run on Linux and macOS.
- If upstream fixes one of these itself, take upstream's version.

## Merging `upstream/dev`

1. Fetch and inspect incoming changes:
   ```sh
   git fetch upstream
   git log --oneline HEAD..upstream/dev
   ```
2. Merge `upstream/dev` into a sync branch off `dev`:
   ```sh
   git checkout -b sync/upstream-dev dev
   git merge upstream/dev
   ```
   If an earlier sync was squash-merged, first identify the exact upstream commit it integrated. Verify that commit is an ancestor of the new `upstream/dev`, then record it with `git merge -s ours <verified-previous-upstream-commit>` on the sync branch before the real merge. This records the already-integrated history without replaying it. Use a merge commit (not squash) for the sync PR when possible so that the next sync can use Git's normal merge base.
3. Resolve any conflicts by keeping upstream logic intact and routing user-facing names, env vars, deep links, and copy through `src/brand.blood`, `libs/switchblade_host/mac/brand.h`, or `scripts/brand.sh`.
4. Watch for newly added user-facing literals (UI strings, CLI help, `std.os.env("SWITCHBLADE_...")`, `getenv("SWITCHBLADE_...")`, `switchblade://`, or `"Switchblade"` user-agents) and wrap them via the brand helpers while keeping legacy fallbacks where appropriate.
5. Note `libs/switchblade_host/mac/update_mac.m` verbatim assertions in `src/updater/updater_tests.blood` and the `website/src/data/{install,progress}.ts` checks against `README.md`.
6. Verify before merging:
   - `./scripts/style-lint.sh`
   - `bash -n scripts/*.sh`
   - `./scripts/build-linux.sh` (or `./scripts/build.sh` on macOS, `./scripts/build-windows.sh` on Windows)
   - `./scripts/test.sh` (including `src/brand_tests.blood`)
   - `./scripts/store.sh dead` and `./scripts/store.sh lint`
   - `./.build/orlok --demo --motion-trace`
   - Confirm `git diff --stat -- src/cli_args.blood workspace.blood package.blood libs/switchblade_host/host.blood libs/switchblade_host/mac/switchblade_abi.h` stays minimal/upstream-only.
