# Emocon

A fast, modular, non-focus-stealing **GTK4 + libadwaita** emoji, kaomoji, and symbol picker built for Linux (Wayland / GNOME Shell and X11).

## Highlights

- **Direct typing without stealing focus** — Opens as a persistent, always-on-top, ICCCM No-Input panel (`WM_HINTS.input=0`, `WM_TAKE_FOCUS` stripped) so clicking emojis types directly into your active app without closing or losing focus. Supports both the companion GNOME Shell bridge (`emocon-bridge@reneshizzle`) and a persistent `/dev/uinput` virtual keyboard (`Ctrl+Shift+U` Unicode input).
- **Unicode Emoji 17.0 (2025) & complete skin-tone support** — 3,953 emoji entries (1,914 base emojis) filtered by local `NotoColorEmoji` coverage, with all **330/330** tone-capable bases (including `FE0F`-normalized hands/people like `✌️`, `🖐️`, `✍️` and two-person same-tone pairs like `🧑‍🤝‍🧑`, `👩‍❤️‍👨`) supporting all 6 skin tones in-place.
- **Unified Emoji front page with expanding Recents** — Opens directly on **Emoji** with your **Recently used** row(s) right above the regular emoji grid. Tracks up to 48 actually-used emojis and automatically expands as you use more, with a `Less ▴` / `More (N) ▾` toggle pill.
- **Persistent top navigation bar** — **Emoji** | **Kaomoji** | **Symbols** stay pinned at the top while each tab's inner category bar swaps directly underneath.
- **Click-to-focus search** — Clicking the search bar temporarily activates keyboard focus for live pre-indexed search (including CLDR multi-word keywords like `"mind blown"` → 🤯), then automatically returns to non-focus-stealing mode when you pick a result or click outside.
- **Remembers window position** — Draggable via the title bar; remembers its last dragged position in `~/.config/emocon/config.json` (clamped to screen bounds) and opens near the cursor on first run.
- **Sleek black UI** — `#000000` background with a subtle 5% light-black `#0d0d0d` outline and generous bottom padding.

## Quick Start

```bash
python3 emocon.py                            # Launch Emocon
python3 emocon.py --query rocket             # Launch with search prefilled
python3 emocon.py --version                  # Print version
python3 emocon.py --selftest --query rocket  # Machine-readable state JSON
```

### Keyboard Controls

| Key | Action |
|---|---|
| `Arrow keys` | Move selection ring across the grid |
| `Enter` | Insert the selected glyph |
| `Esc` | Clear active search text, or close the panel |
| `Ctrl+Q` | Quit immediately |

## Requirements

- **Python** 3.10+
- **GTK4** (`Gtk 4.0`) + **libadwaita** (`Adw 1`) + PyGObject (`gi`)
- **Noto Color Emoji** font (for full Emoji 17.0 rendering)
- **Optional (Wayland direct typing):**
  - User write access to `/dev/uinput` (for direct IBus Unicode typing), and/or
  - Companion GNOME Shell extension `gnome-extension/emocon-bridge@reneshizzle` (for universal clipboard-preserving insertion across Electron, Chromium, GTK, and terminal apps).

## Configuration

User state is stored in `~/.config/emocon/`:

| File | Contents |
|---|---|
| `config.json` | `tone_index`, `recents_expanded`, `window_x`, `window_y`, `emoji_recent` (up to 48), `kaomoji_recent` (up to 24), `symbols_recent` (up to 24) |
| `history.json` | Timestamped emoji usage log (up to 48 entries) |

## Architecture

```text
emocon.py                      CLI entry point (lazy GTK imports)
emocon/
  window.py                    PickerWindow shell: top bar, search focus, X11/Wayland, delivery
  data.py                      EmojiCatalog: dataset loading, font filtering, categories, skin tones
  search.py                    Pre-indexed emoji search engine + CLDR keyword matching
  widgets.py                   Shared GTK4 builders (top tabs, section headers, grids, chip bars, swatches)
  icons.py                     Cairo-drawn vector icons, swatches, and close button
  delivery.py                  Insertion controller (GNOME Shell bridge → uinput → X11 fallback)
  uinput_kbd.py                Persistent Linux /dev/uinput virtual keyboard (IBus Unicode + Ctrl+V)
  x11util.py                   ctypes libX11 helpers (No-Input hints, activation, move/position/pointer)
  config.py                    JSON config and history persistence
  style.css                    Black theme (#000000 bg, #0d0d0d outline) and component styles
  pages/
    emoji_page.py              Unified Emoji tab: expanding Recents + category toolbar + skin-tone bar
    text_page.py               Shared sectioned text-grid base with scrollable category chips
    kaomoji_page.py            Kaomoji tab (484 entries across 7 categories)
    symbols_page.py            Symbols tab (1,276 entries across 7 categories)
gnome-extension/
  emocon-bridge@reneshizzle/   GNOME Shell 50 companion D-Bus extension (InsertTextV2)
data/
  emoji-test.txt               Unicode Emoji 17.0 source table
  emoji_keywords.json          CLDR-derived search keywords
  windows_panels.json          Category ordering, Kaomoji & Symbols datasets, starter defaults
  README.md                    Data provenance
tools/
  build_emoji.py               Regenerate data/emoji.json from Unicode source
  check.sh                     Headless verification suite (run via `make check`)
  capture-ui.sh                Headless UI screenshot helper
ref/                           Reference captures and functional test fixtures
```

## Development & Verification

```bash
make check        # Run full headless test suite (geometry, pixels, clean-room, UI, search, tones, recents)
make build-data   # Rebuild data/emoji.json from data/emoji-test.txt + data/emoji_keywords.json
```

See [DESIGN.md](DESIGN.md) for visual tokens, interaction details, and the future release roadmap (GIF search and Clipboard History).

## License

MIT
