# Pi AI engine

Orlok uses [Pi](https://pi.dev/) as its default AI engine over Pi's `--mode rpc` strict-LF JSONL protocol. OpenCode remains available as an alternative backend under **Settings › AI › AI Engine**.

## Self-managed setup

Open **Settings › AI › Pi Setup** (or run `orlok ctl pi-setup install`). Orlok detects an existing managed install under its data directory or a system `pi` binary on `PATH`, without spawning probes during Settings rendering. When Pi is not installed, Orlok plans an install via:

- a managed `npm` prefix under Orlok's data directory,
- `bun`,
- the official installer script, or
- manual instructions when no installer is available.

All managed files respect `ORLOK_HOME` (and legacy `SWITCHBLADE_HOME`) for isolated dev/test profiles.

## API keys (OS keychain / keyring / DPAPI)

Open **Settings › AI › API Keys** (or run `orlok ctl pi-key ...`). Keys are passed to the platform secret store over **stdin** (never in `argv`), and only a `!command` pointer is written to `<agent_dir>/auth.json` (`0600`):

- **macOS:** Keychain (`security find-generic-password` / `security -i`).
- **Linux:** Freedesktop Secret Service (`secret-tool lookup` / `secret-tool store`), falling back to a `0600` private file under `secrets/` when `secret-tool` is unavailable.
- **Windows:** DPAPI (`ProtectedData::Protect` / `Unprotect` scoped to `CurrentUser`).

Plaintext API keys are never returned by `ctl`, UI snapshots, or logs.

## OAuth plan sign-in

Open **Settings › AI › Plan Sign-In (OAuth)** (or run `orlok ctl pi-oauth ...`) to inspect sign-in state and expiry for supported subscription providers (`anthropic`, `openai-codex`, `github-copilot`, `google-gemini-cli`, `radius`), trigger `/login <provider>`, or sign out without removing API key entries.

## Local models (Ollama & LM Studio)

Open **Settings › AI › Local Models** (or run `orlok ctl pi-local status|scan`). Discovery queries loopback endpoints only:

- Ollama: `http://127.0.0.1:11434/api/tags`
- LM Studio: `http://127.0.0.1:1234/v1/models`

Discovered models are merged into `<agent_dir>/models.json` under `providers.ollama` and `providers.lm-studio`, leaving unrelated providers untouched.

## Chat history (`⌘H`)

Press `⌘H` (or run the **Chat History** command) inside Chat to search, resume, or delete persistent Pi JSONL sessions (v1/v2/v3). Orlok scans its managed session directory plus `~/.pi/agent/sessions`, deduplicates by session ID, and sorts newest first.

## Per-server MCP tool consent

Open **Settings › AI › MCP Tool Consent** (or run `orlok ctl pi-mcp ...`). Orlok parses `mcp.json` (`mcpServers`), persists per-server rules (`ask`, `allow`, `deny`) in `overrides.tsv`, and syncs two `0600` files:

- `mcp-consent.json` — current policy table (defaults to `ask`).
- `orlok-mcp-consent.mjs` — dependency-free Pi extension loaded with `-e` that intercepts `mcp__<server>__<tool>` calls and **fails closed to `ask`** if `mcp-consent.json` is absent or unreadable.

During a live prompt, you can also pick **Always Allow `<server>`** or **Always Deny `<server>`** from Chat actions.

## Switching to OpenCode

Toggle **Settings › AI › AI Engine** between `Pi` and `OpenCode`, or run:

```sh
orlok ctl ai-engine opencode
orlok ctl ai-engine pi
```

**Settings › AI** and search show only the selected engine's settings. The other engine's saved values are kept, and its `orlok ctl` commands still work.

The `--settings-tab` flag accepts `ai`, `pi`, and `opencode`.

## CLI reference

All commands work both against a running daemon (`--socket <path>`) and offline against config files (respecting `ORLOK_HOME`):

```sh
orlok ctl ai-engine [pi|opencode]
orlok ctl pi-status
orlok ctl pi-setup [status|install]
orlok ctl pi-key list
orlok ctl pi-key set <provider> <key>
orlok ctl pi-key delete <provider>
orlok ctl pi-oauth list
orlok ctl pi-oauth login <provider>
orlok ctl pi-oauth logout <provider>
orlok ctl pi-local [status|scan]
orlok ctl pi-history list
orlok ctl pi-history delete <session-id>
orlok ctl pi-mcp list
orlok ctl pi-mcp set <server> <ask|allow|deny>
orlok ctl pi-mcp reset <server>
```
