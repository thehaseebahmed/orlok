# Automatic tiling (macOS)

Orlok can arrange your windows side by side and keep them in numbered workspaces, in the manner of
Hyprland. It is off until you turn it on.

Tiling works on the Mac's own windows through the Accessibility permission. System Integrity
Protection stays on, and macOS Spaces are left alone: Orlok's workspaces live inside the Space you
are in.

## On and off

Open Orlok and run **Toggle Automatic Tiling**. The first time, macOS asks you to allow Orlok:

- **macOS 27.2 and older**: System Settings › Privacy & Security › Accessibility, and turn on Orlok.
- **macOS 27.3 and newer**: System Settings › Privacy & Security › System & App Protection Override,
  click **+**, choose Orlok, then **Bypass System Protections**. Allowing single apps isn't enough,
  because Orlok then can't see the other windows.

Run the command again to turn tiling off. Every window goes back to where it was before. The same
happens when you quit Orlok, and a small helper process does it if Orlok crashes or is force quit.

Your arrangement stays: turn tiling on again, or start Orlok again, and every window that is still open
gets its workspace, place and size back. It is kept in `~/.local/share/orlok/tiling-arrangement.tsv`
until you log out of the Mac. Locking the screen doesn't change it either.

## Keys

Every key works with ⌥ (Option) held.

| Keys | What they do |
| --- | --- |
| ⌥ H J K L | Go to the window on the left, below, above or on the right, or to the display there |
| ⌥⇧ H J K L | Swap with the window on that side, or move to the display there |
| ⌥ 1 to 9 | Go to a workspace |
| ⌥⇧ 1 to 9 | Take the window to a workspace |
| ⌥ − and = | Make the window smaller or larger |
| ⌥ F | Fill the display with the window, or put it back |
| ⌥ V | Let the window float over the others, or tile it again |
| ⌥ P | Pin the window: it stays in place on every workspace. Again to let go of it, and it is tiled as before |

⌥ with an arrow still goes through text by word. The characters that ⌥ types with the keys above are
gone while tiling is on, such as € or # on some keyboard layouts. If you need them, set another `mod`
in the rules, such as `"ctrl+alt"`; then the arrows work like H J K L too.

If you use Orlok's Hyperkey (Settings › Hotkeys), `mod = "ctrl+alt+cmd"` puts every tiling key behind
Caps Lock.

With the mouse, drag a window's edge to resize it and its neighbour, or drop a window on another to
swap them.

The menu bar shows the workspaces that have windows, and the one you are on, which is filled in. One
that shows on another display has an outline. Click a number to go there.

## The border

The window with the focus has a border in the accent colour you chose in Settings. It goes away while
you drag a window, and while something that isn't tiled has the focus. Set another width with
`border` in the rules, or `border = 0` for none.

macOS doesn't tell how round the corners of another app's window are, so with some apps the corners of
the border don't match exactly.

## Which windows are tiled

Dialogs, palettes and windows with a fixed size float. Picture-in-picture players and other windows
that stay on top by themselves are left alone, so they are there on every workspace. Pin any other
window, such as a player that a browser opened in a window of its own, with ⌥ P. macOS doesn't let
an app keep another app's window on top, so Orlok brings pinned windows forward again each time you
go to another window.

## Rules

Run **Edit Tiling Rules** to open `~/.config/orlok/tiling.toml`. Save it and switch to another window
to apply it.

```toml
workspaces = 9
gap = 8
border = 3
mod = "alt"

[groups]
browsers = ["Safari", "Google Chrome"]

[apps]
1 = ["@browsers"]
2 = ["Terminal", "com.microsoft.VSCode"]
float = ["Calculator"]
sticky = ["Zoom"]
tile = ["Some App"]
```

Apps go by their name or bundle id. An app with a workspace opens there, and you go along with it.

## When something is off

- A window floats that should be tiled, or the other way round: add its app to `tile` or `float`.
- A shortcut does nothing: another app may hold it. Set another `mod`.
- A sliver of a window shows in a lower corner of the display: that is a window of a hidden
  workspace. macOS doesn't let an app move a window out of view completely.
- Mission Control and ⌘Tab show the windows of hidden workspaces too. Choose one there and its
  workspace comes up.
