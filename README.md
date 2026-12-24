# Emocon

A fast, modular, non-focus-stealing **GTK4 + libadwaita** emoji, kaomoji, and symbol picker built for Linux (GNOME Shell Wayland and X11).

## Highlights

- **Zero-clipboard atomic insertion** — Commits entire emojis, kaomojis, and symbols in one single atomic event via an in-process IBus engine (`emocon-commit`) with zero clipboard usage and zero logout required, backed by a hot-reloadable GNOME Shell Wayland bridge (`emocon-bridge@reneshizzle`) and `/dev/uinput` fallback.
- **Non-focus-stealing floating panel** — Opens as a persistent, always-on-top, ICCCM No-Input window (`WM_HINTS.input=0`, `WM_TAKE_FOCUS` stripped) so picking glyphs inserts directly into your active app without closing or stealing focus.
- **Unicode Emoji 17.0 (2025) & complete skin-tone support** — 3,953 emoji entries (1,914 base emojis) filtered by local `NotoColorEmoji` coverage, with all **330/330** tone-capable bases (including `FE0F`-normalized hands/people and two-person pairs) supporting all 6 skin tones in-place.
- **Unified front page with systemic Recents & Pinned grid** — Opens on **Emoji** with **Pinned** favorites and mixed **Recently used** (emojis, kaomojis, and symbols) in a uniform-height 6-column grid above the regular emoji grid.
- **Right-click Action Sheet & hover footer** — Right-click any glyph to pin/unpin, pick a one-off skin tone, or add custom search tags/aliases that rank #1 in search; hover any item for instant metadata in the 1-line footer.
- **Resizable & responsive** — Drag the corner grip to resize (with responsive column reflow across all tabs), or double-click the grip to reset to `360×400`.
- **Dark, Light, and System themes** — Pure-black `#000000` dark theme with `#0d0d0d` outline, pure-white `#ffffff` light mirror with soft-gray surfaces, or live `System` tracking via `Adw.StyleManager`.
- **In-panel Settings** — Appearance (`Dark | Light | System`), Window placement (`Near cursor`, `Last position`, `Always center`), `Expand recently used`, `Recently used amount` (`12 | 24 | 36 | 48`), `Close after picking`, `Keep on top`, `Default skin tone`, `Clear recents`, and `Reset window`.
- **Live hot-reload** — CSS edits reload in-place without blinking; Python edits cleanly re-exec in-place; `emocon-bridge`'s `bridge_impl.js` hot-reloads via cache-busted dynamic ES module import.

## Quick Start

```bash
python3 emocon.py                            # Launch Emocon
python3 emocon.py --query rocket             # Launch with search prefilled
python3 emocon.py --version                  # Print version
python3 emocon.py --selftest --query rocket  # Machine-readable state JSON
```

### Keyboard & Mouse Controls

| Input | Action |
|---|---|
| `Arrow keys` | Move selection ring across the grid |
| `Enter` | Insert the selected glyph |
| `Right-click` | Open in-panel Action Sheet (Pin, one-off skin tone, custom tags) |
| `Drag corner grip` | Resize window with responsive column reflow |
| `Double-click grip` | Reset window size to default `360×400` |
| `Esc` | Dismiss Action Sheet / Settings / clear search / close panel |
| `Ctrl+Q` | Quit cleanly (saving window position) |

## Requirements

- **Python** 3.10+
- **GTK4** (`Gtk 4.0`) + **libadwaita** (`Adw 1`) + **IBus** (`IBus 1.0`) + PyGObject (`gi`)
- **Noto Color Emoji** font (for full Emoji 17.0 rendering)
- **Optional:**
  - Companion GNOME Shell extension `gnome-extension/emocon-bridge@reneshizzle` (for in-compositor `FocusLastWindow`, pointer/monitor placement, and Wayland `text-input-v3` commit)
  - User write access to `/dev/uinput` (direct typing fallback)

## Configuration

User state is stored in `~/.config/emocon/`:

| File | Contents |
|---|---|
| `config.json` | `theme`, `placement_mode`, `tone_index`, `recents_expanded`, `recent_limit`, `close_on_pick`, `always_on_top`, `window_x/y/w/h`, `pinned_items`, `custom_tags`, `recent_items`, `emoji_recent`, `kaomoji_recent`, `symbols_recent` |
| `history.json` | Timestamped emoji usage log (up to 48 entries) |

## Architecture

```text
emocon.py                      CLI entry point (lazy GTK imports)
emocon/
  window.py                    PickerWindow shell: top bar, search focus, resize, themes, delivery
  data.py                      EmojiCatalog: dataset loading, font filtering, categories, skin tones
  search.py                    Pre-indexed emoji, kaomoji, and symbol search + custom tags
  action_sheet.py              Docked right-click sheet (Pin, one-off skin tones, custom tags)
  widgets.py                   Shared GTK4 builders (tabs, section headers, grids, chip bars, swatches)
  icons.py                     Cairo-drawn vector icons, swatches, gear, and close button
  delivery.py                  Zero-clipboard insertion controller (IBus -> GNOME bridge -> uinput)
  ibus_commit.py               In-process IBus.Engine for zero-logout atomic UTF-8 commit
  uinput_kbd.py                Persistent Linux /dev/uinput virtual keyboard fallback
  x11util.py                   ctypes libX11 helpers (No-Input hints, move/resize, withdraw/remap)
  hot_reload.py                Live CSS in-place reload and Python auto-restart watcher
  config.py                    JSON config and history persistence
  style.css                    Pure-black dark theme and pure-white light theme styles
  pages/
    emoji_page.py              Unified Emoji tab: Pinned, systemic mixed Recents, category grid
    text_page.py               Shared sectioned text-grid base with scrollable category chips
    kaomoji_page.py            Kaomoji tab (484 entries across 7 categories)
    symbols_page.py            Symbols tab (1,276 entries across 7 categories)
    settings_page.py           In-panel Settings view
gnome-extension/
  emocon-bridge@reneshizzle/   Hot-reloadable GNOME Shell 50 companion bridge (extension.js + bridge_impl.js)
data/
  emoji-test.txt               Unicode Emoji 17.0 source table
  emoji_keywords.json          CLDR-derived search keywords
  windows_panels.json          Category ordering, Kaomoji & Symbols datasets, starter defaults
  README.md                    Data provenance
tools/
  build_emoji.py               Regenerate data/emoji.json from Unicode source
  check.sh                     Headless verification suite (run via `make check`)
ref/vm-functional/             Functional test fixtures used by tools/check.sh
```

## Development & Verification

```bash
make check        # Run full headless test suite (geometry, pixels, clean-room, UI, search, tones, recents)
make build-data   # Rebuild data/emoji.json from data/emoji-test.txt + data/emoji_keywords.json
```

See [DESIGN.md](DESIGN.md) for visual tokens, interaction details, and the future release roadmap (GIF search and Clipboard History).

## License

MIT
