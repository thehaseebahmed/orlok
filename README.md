# Orlok

A small, sharp keyboard launcher for macOS, Linux and Windows, written in [Blood](https://blood-lang.org). Press a key to open apps, find files, search your clipboard and get quick answers.

## What’s inside

- **Search:** apps, files, settings and commands, ranked by what you use most.
- **Answers:** type `20% off 150`, `72 F to C` or `3pm pst in est` and press Return to copy the result.
- **Clipboard history:** find a clip by app or by day, or queue several and paste them together. It stays in files only your account can read, and skips password managers.
- **Windows:** snap windows into place and switch between them.
- **Storage and Uninstall** (macOS): see what fills your disk, and remove apps with the files they leave behind.
- **Everyday tools:** emoji, snippets, Quicklinks, translation, weather and timers.
- **AI (Pi):** built-in [Pi](https://pi.dev/) chat with self-managed setup, OS keychain/keyring API keys, OAuth plan sign-in, loopback Ollama/LM Studio discovery, persistent chat history (`⌘H`), and per-server MCP tool consent. OpenCode remains selectable under Settings › AI.
- **Extensions:** add commands with a text file, or write sandboxed WebAssembly plugins in Blood.
- **Command line:** script the launcher with `orlok ctl`, or connect an agent with `orlok mcp`.

> [!NOTE]
> User-facing CLI commands, paths (`~/.config/orlok`), `orlok://` deep links, MCP tools (`orlok_*`), and packaging are branded **Orlok**, with compatibility fallbacks for legacy `SWITCHBLADE_*` env vars, `switchblade_*` MCP aliases, `switchblade://` links, and `switchblade.toml` manifests. Internal Blood packages, namespaces, and C FFI symbols stay `switchblade` for easier upstream merges; see [docs/UPSTREAM-SYNC.md](docs/UPSTREAM-SYNC.md).

> [!WARNING]
> Uninstall normally moves apps to the Trash, but Homebrew removals are permanent. The optional Deep Clean runs Homebrew’s `--zap`, which can also delete data that isn’t on the list you reviewed.

## Roadmap

| Priority | Feature | Summary | Status |
| --- | --- | --- | --- |
| 1 | **Full Orlok rebrand and distribution** | Rename binary, packages, config paths (`~/.config/orlok`), and `orlok://` deep links; publish signed macOS, Linux, and Windows releases with one-line installers | In progress |
| 2 | **Pi as the AI engine** | Built-in [Pi](https://pi.dev/) integration with self-managed setup, OS keychain/keyring API keys, OAuth plan sign-in, Ollama/LM Studio discovery, chat history, and per-server MCP tool consent | Done |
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
./scripts/build-linux.sh   # builds .build/orlok
```

Linux needs glibc 2.38 or newer (`getconf GNU_LIBC_VERSION`). Start `.build/orlok --background`, then bind a shortcut to `.build/orlok` in your compositor. On GNOME, install `xclip` too: the clipboard history reads through it there.

**Windows 11 x64**, from Git Bash with LLVM, the MSVC Build Tools and the Windows SDK:

```sh
./scripts/install-toolchain.sh windows-x86_64
./scripts/build-windows.sh   # builds .build/win/orlok.exe
```

To contribute, read [AGENTS.md](AGENTS.md) and open a pull request against `dev`.

## Docs

- [Pi AI engine](docs/PI.md)
- [Deep links](docs/DEEP-LINKS.md)
- [Extensions](docs/EXTENSIONS.md)
- [WebAssembly plugins](docs/PLUGINS.md)
- [Moving from Raycast or Alfred](docs/MIGRATING-FROM-RAYCAST.md)
- [Syncing your settings](docs/SYNC.md)
- [Architecture](docs/ARCHITECTURE.md)
- [Upstream sync](docs/UPSTREAM-SYNC.md)
- [Website](website/README.md)

## Credits

- **[Switchblade](https://github.com/anomalyco/switchblade)** by Anomaly — Orlok builds on Switchblade's codebase, GPU UI runtime, and core feature foundation. Orlok is not affiliated with or endorsed by Anomaly.
- **[Blood](https://blood-lang.org)** — the systems programming language Orlok is written in.

## License

[MIT](LICENSE)
