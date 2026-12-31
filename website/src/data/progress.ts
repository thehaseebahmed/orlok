/**
 * What runs where on the Switchblade-based Orlok baseline, and what comes next.
 * Keep `next` feature titles in sync with README.md (checked by tests/site.spec.ts).
 */
export const states = {
  works: "works",
  testing: "testing",
  partly: "partly",
  untried: "untried",
} as const;
export type State = keyof typeof states;

export const systems = ["macOS", "Windows", "Linux X11", "Linux Wayland"] as const;

export const checked = "30 December 2026";

export const today: { feature: string; on: readonly [State, State, State, State] }[] = [
  { feature: "Find and open apps", on: ["works", "works", "works", "works"] },
  { feature: "Files, settings and commands", on: ["works", "works", "works", "works"] },
  { feature: "Calculator, units, dates, color", on: ["works", "works", "works", "works"] },
  { feature: "Clipboard history and Paste Deck", on: ["works", "works", "works", "partly"] },
  { feature: "Snippets, quicklinks and emoji", on: ["works", "works", "works", "works"] },
  { feature: "Window snapping, layouts and switcher", on: ["works", "works", "works", "partly"] },
  { feature: "Weather, translation, timers and calendar", on: ["works", "partly", "partly", "partly"] },
  { feature: "Storage analyzer and app uninstall", on: ["works", "untried", "untried", "untried"] },
  { feature: "WebAssembly plugins and extensions", on: ["works", "works", "works", "works"] },
  { feature: "CLI control socket and MCP server", on: ["works", "works", "works", "works"] },
  // On Linux it was driven against the real Pi with a stand-in model; never by hand on macOS or Windows (#4).
  { feature: "AI chat with Pi", on: ["untried", "untried", "partly", "partly"] },
];

/** Roadmap items, kept in sync with README.md. */
export const next: { feature: string; limit?: string }[] = [
  {
    feature: "Hyprland-style automatic tiling",
    limit: "it runs on macOS; scratchpad, glides, Windows, and native Hyprland and Sway are still to come",
  },
  {
    feature: "GNOME and KDE Wayland desktop bridge",
    limit: "GNOME Shell extension and KWin script for window management, tiling, paste-back and shortcuts",
  },
  {
    feature: "P2P clipboard and notification sync",
    limit: "serverless Tailscale sync, 6-digit HMAC pairing and the Android arm64 companion app",
  },
  {
    feature: "Local Markdown notes",
    limit: "Search Notes and Create Note over a plain folder",
  },
  {
    feature: "Non-Latin script search and polish",
    limit: "Cyrillic/kana transliteration, selected-text AI quick actions and extra visual styles",
  },
];
