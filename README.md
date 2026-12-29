# Orlok

A small, sharp keyboard launcher for macOS, Linux and Windows, written in [Blood](https://blood-lang.org). Press a key to open apps, find files, search your clipboard and get quick answers.

Visit [orlok.thehaseebahmed.com](https://orlok.thehaseebahmed.com).

Orlok is based on [Switchblade](https://github.com/anomalyco/switchblade) by Anomaly. The earlier version of Orlok is archived at [thehaseebahmed/orlok-legacy](https://github.com/thehaseebahmed/orlok-legacy).

## What’s inside

- **Search:** apps, files, settings and commands, ranked by what you use most.
- **Answers:** type `20% off 150`, `72 F to C` or `3pm pst in est` and press Return to copy the result.
- **Clipboard history:** find a clip by app or by day, or queue several and paste them together. It stays in files only your account can read, and skips password managers.
- **Windows:** snap windows into place and switch between them.
- **Storage and Uninstall** (macOS): see what fills your disk, and remove apps with the files they leave behind.
- **Everyday tools:** emoji, snippets, Quicklinks, translation, weather and timers.
- **Extensions:** add commands with a text file, or write sandboxed WebAssembly plugins in Blood.
- **Command line:** script the launcher with `switchblade ctl`, or connect an agent with `switchblade mcp`.

> [!NOTE]
> Internal binary, package, config, and CLI command names are still `switchblade` until the full Orlok rebrand lands.

> [!WARNING]
> Uninstall normally moves apps to the Trash, but Homebrew removals are permanent. The optional Deep Clean runs Homebrew’s `--zap`, which can also delete data that isn’t on the list you reviewed.

## Roadmap

| Priority | Feature | Summary | Status |
| --- | --- | --- | --- |
| 1 | **Full Orlok rebrand and distribution** | Rename binary, packages, config paths (`~/.config/orlok`), and `orlok://` deep links; publish signed macOS, Linux, and Windows releases with one-line installers | Planned |
| 2 | **Pi as the AI engine** | Built-in [Pi](https://pi.dev/) integration with self-managed setup, OS keychain/keyring API keys, OAuth plan sign-in, Ollama/LM Studio discovery, chat history, and per-server MCP tool consent | Planned |
| 3 | **Hyprland-style automatic tiling** | Dynamic tiling tree, workspaces, scratchpad, smooth glides, focus border, crash-safe restore, and native Hyprland/Sway delegation | Planned |
| 4 | **GNOME and KDE Wayland desktop bridge** | GNOME Shell extension and KWin script for window management, automatic tiling, clipboard paste-back, and automatic row shortcuts on Wayland | Planned |
| 5 | **P2P clipboard and notification sync** | Serverless Tailscale sync (6-digit HMAC-SHA256 pairing, HLC ordering) for live clipboard sync, Android-to-desktop notification mirroring, and the Blood Android arm64 companion app | Planned |
| 6 | **Local Markdown notes** | `Search Notes` and `Create Note` over a plain local Markdown folder | Planned |
| 7 | **Non-Latin script search and polish** | Transliteration for Cyrillic/kana app names, selected-text AI quick actions, and optional extra visual styles alongside Liquid Glass | Planned |

## Build

Prebuilt Orlok releases are coming soon. For now, build from source:

```sh
git clone https://github.com/thehaseebahmed/orlok
cd orlok
```

**macOS** on Apple Silicon, with the Xcode Command Line Tools:

```sh
./scripts/bootstrap.sh   # installs the pinned Blood compiler and a local signing certificate
./scripts/build.sh
./scripts/run.sh
```

**Linux x64**, with Clang, [wgpu-native](https://github.com/gfx-rs/wgpu-native) and the packages listed in the [release workflow](.github/workflows/release.yml):

```sh
./scripts/install-toolchain.sh linux-x86_64
./scripts/build-linux.sh   # builds .build/switchblade
```

Linux needs glibc 2.38 or newer (`getconf GNU_LIBC_VERSION`). Start `.build/switchblade --background`, then bind a shortcut to `.build/switchblade` in your compositor.

**Windows 11 x64**, from Git Bash with LLVM, the MSVC Build Tools and the Windows SDK:

```sh
./scripts/install-toolchain.sh windows-x86_64
./scripts/build-windows.sh   # builds .build/win/switchblade.exe
```

To contribute, read [AGENTS.md](AGENTS.md) and open a pull request against `dev`.

## Docs

- [Deep links](docs/DEEP-LINKS.md)
- [Extensions](docs/EXTENSIONS.md)
- [WebAssembly plugins](docs/PLUGINS.md)
- [Moving from Raycast or Alfred](docs/MIGRATING-FROM-RAYCAST.md)
- [Syncing your settings](docs/SYNC.md)
- [Architecture](docs/ARCHITECTURE.md)
- [Website](website/README.md)

## Credits

- **[Switchblade](https://github.com/anomalyco/switchblade)** by Anomaly — Orlok builds on Switchblade's codebase, GPU UI runtime, and core feature foundation. Orlok is not affiliated with or endorsed by Anomaly.
- **[Blood](https://blood-lang.org)** — the systems programming language Orlok is written in.

## License

[MIT](LICENSE)
