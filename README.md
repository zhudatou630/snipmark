# Snipmark

A Snipaste-style screenshot tool for Omarchy and Hyprland. Freeze the desktop, select a window, monitor or region, then copy, save or pin it. Selections can span displays with different scales.

![Snipmark annotating sample test output with an arrow, numbered notes and a redaction](snipmark.png)

## Install

On an up-to-date **Omarchy x86_64** machine, install or update from the [latest release](https://github.com/zhudatou630/snipmark/releases/latest):

```sh
(
  set -e
  tmp=$(mktemp -d)
  trap 'rm -rf "$tmp"' EXIT
  cd "$tmp"
  url=https://github.com/zhudatou630/snipmark/releases/latest/download
  curl -fsSLO "$url/snipmark-x86_64"
  curl -fsSLO "$url/SHA256SUMS"
  sha256sum -c SHA256SUMS
  install -Dm755 snipmark-x86_64 "$HOME/.local/bin/snipmark"
)
```

Close any existing pins to use the new version. Make sure `~/.local/bin` is on `PATH`.

<details>
<summary>Dependencies and building from source</summary>

Runtime packages: `qt6-base`, `qt6-declarative`, `qt6-wayland`, `layer-shell-qt`, `wayland`, `grim`, `wl-clipboard` and `libnotify`. Run the following from the repository root to build locally:

```sh
sudo pacman -S --needed cmake gcc pkgconf qt6-base qt6-declarative qt6-wayland layer-shell-qt wayland wayland-protocols grim wl-clipboard libnotify
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$HOME/.local" -DBUILD_TESTING=OFF
cmake --build build -j
cmake --install build
```

</details>

## Usage

Run `snipmark` or `snipmark --delay 5` (0–60 seconds). To bind both commands, add these lines to `~/.config/hypr/bindings.lua`:

```lua
o.bind("CTRL + ALT + A", "Snipmark", "snipmark")
o.bind("CTRL + ALT + SHIFT + A", "Snipmark after 5 seconds", "snipmark --delay 5")
```

To skip the overlay fade-in, add `hl.layer_rule({ match = { namespace = "^snipmark$" }, no_anim = true, animation = "none" })` to `~/.config/hypr/hyprland.lua`.

## Shortcuts

Click to select a window or monitor, or drag to select a region. Before selecting or while dragging the selection to move or resize it, press `C` to copy the magnified pixel's `#RRGGBB` color and exit.

| Key | Action |
| --- | --- |
| `V` `R` `E` `A` | Select, rectangle, ellipse, arrow |
| `D` `T` `G` `B` | Pen, text, solid redaction, numbered marker |
| `Q` | Open color and size controls |
| Wheel / `[` `]` | Adjust stroke width, text size or marker radius |
| `A` again | Cycle open, filled, double-headed and plain lines |
| `Delete` | Remove the selected annotation |
| `Z` / `X` | Undo / redo |
| `C` / `Enter` / double-click | Copy selection |
| `S` / `P` | Save PNG / pin to desktop |
| `L` | Start a scrolling capture before adding annotations |
| Right-click | Finish a line, deselect a mark, clear an empty selection or exit before selecting |
| `Esc` / capture shortcut | Close the overlay |

**Scrolling capture:** Select the scrolling content on one unrotated monitor, leaving room beside it for the preview. Press `L` or click **Scroll**. Wait for the preview, then scroll up, down, left or right inside the selection. The first matched movement locks the direction. To change direction, click **×** and start again. Keep at least a third of each view in common. If the preview stops growing, scroll back slowly until the images overlap again. Avoid video, large blank areas and repeating patterns.

Click **×** to return to the frozen selection. Press `C` / `Enter` to copy, `S` to save, `P` to pin or `Esc` to exit. Oversized pins fit the monitor without changing the original pixels.

Press **Edit** (`E`) to finish scrolling and annotate the image. Scroll to pan, hold `Shift` to scroll sideways, or drag with the middle button. `Ctrl` + wheel zooms around the pointer. Use `[` / `]` to resize tools. Copy, save and pin always use the full image, including marks outside the current view.

The live region passes mouse input to the app underneath. Capture stops at 32,767 pixels on either edge or 67,108,864 pixels. Live capture requires Wayland's `ext-image-copy-capture-v1` protocol.

<details>
<summary>Editing and alternate shortcuts</summary>

- Drag a mark to move it. Drag handles to resize a shape or move arrow points. Pick a color to recolor the selected mark.
- In select mode, drag the selection or resize its edges. Arrow keys expand one edge by 1 px; hold `Shift` to shrink it.
- With the arrow tool, click to add bends. Right-click or double-click to finish.
- In text mode, `Enter` commits, `Shift+Enter` adds a line and `Alt` commits and restores the previous tool.
- `Ctrl+C`, `Ctrl+S`, `Ctrl+T`, `Ctrl+Z` and `Ctrl+Y` also copy, save, pin, undo and redo. `Ctrl+Shift+Z` also redoes.

</details>

**Saved images** go to `$OMARCHY_SCREENSHOT_DIR` or your Pictures directory. **Pins** stay in memory and hide during captures. Drag to move, scroll to zoom, hover to copy or click × to close. Closing the last pin ends the idle process.

## Optional bar widget

Install the binary first, then run `omarchy plugin add https://github.com/zhudatou630/snipmark --enable`. Left-click to capture or right-click for a five-second delay. If `snipmark` isn't on `PATH`, set the plugin's `command` to its absolute path.

To uninstall, remove the widget with `omarchy plugin remove zhudatou630.snipmark` and delete `~/.local/bin/snipmark`. Preferences live in `~/.config/snipmark/`.

## Development

```sh
cmake -S . -B build-test -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-test -j
ctest --test-dir build-test --output-on-failure
```

The capture integration test uses headless Sway and skips if Sway is not installed.

## Credits and license

Based on Andy Stewart's [omarchy-screenshot](https://github.com/manateelazycat/omarchy-screenshot). Licensed under [GPL-3.0-only](LICENSE).
