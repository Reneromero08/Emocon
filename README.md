# Emocon

A GTK4/libadwaita emoji picker replicating the Windows 11 “Emoji and more” panel,
reverse-engineered from a live Windows 11 build in the local VM (layout, palette,
pages, search cases, recents, tone behaviour, clipboard states, and extracted
Kaomoji/Symbols content).

## Features

- **360×400 undecorated persistent always-on-top panel** matching the measured live Windows
  panel. It uses the X11/Xwayland backend for always-on-top state, focus tracking and
  paste insertion; it stays open across emoji clicks and focus changes and closes on Esc
  (or the close button).
- **Six top-level icons**: Home, Emoji, GIF, Kaomoji, Symbols, Clipboard.
  - **Home**: search + recent Emoji preview (12) and recent Kaomoji preview.
  - **Emoji**: back arrow + 7 category buttons (Recent, Smiley faces and animals,
    People, Celebrations and objects, Food and plants, Transportation and places,
    Symbols), full scrollable grids, skin-tone selector in People and tone-capable
    search results.
  - **GIF**: back arrow, offline state and Reload page button, Tenor search field.
  - **Kaomoji**: back arrow + horizontally scrollable category chips, stacked
    `Recent` + seven category sections (extracted live: 484 kaomoji entries).
  - **Symbols**: back arrow + category chips, stacked `Recent` + seven categories
    (extracted live: 1,276 symbol entries).
  - **Clipboard**: persistent clipboard-history toggle; disabled empty state and
    enabled card view with Clear all; current clipboard imported when enabled.
- **Search** over base emoji entries (skin-tone variants collapsed under base) using
  names/tags plus CLDR-derived keywords (multi-word queries like “mind blown” → 🤯),
  measured Windows priority cases for common queries, preview capped at 12 with a
  chevron to the full Emoji-page results, blank content for zero results.
- **Skin tones** recolour the visible grid immediately and persist across category
  switches and panel reopen.
- **Recents** seeded from measured live defaults and updated on every use
  (emoji max 24; kaomoji/symbols recent lists persisted).
- **Keyboard**: arrows move the selection ring, Enter activates the focused/first
  cell, Esc hides, focus loss hides. No auto-quit timer.
- **Light + dark mode** following the system colour scheme, with the Windows
  palette (`#EEEEEE`, `#FAFAFA`, `#0067C0`, `#191919`, `#5B5B5B`; dark `#202020`,
  `#2B2B2B`, `#4CC2FF`, `#FFFFFF`, `#9E9E9E`).
- **Wayland-ready insertion**: the panel is non-focusable (`WM_HINTS.input=False`) so
  clicking emojis never steals keyboard focus from a native Wayland (or X11) writing
  app. Activation copies the glyph to the clipboard and injects Ctrl+V through a
  persistent `/dev/uinput` virtual keyboard, delivering to whichever app is focused.
  You can click multiple emojis in a row while the panel stays open. Clicking the
  search field temporarily focuses the panel, restores focus on paste, and supports
  typing search; `xdotool` remains as an X11 fallback.

## Usage

```bash
python3 emocon.py                 # Launch the picker
python3 emocon.py --query rocket  # Open with a search prefilled
python3 emocon.py --version       # Print version
python3 emocon.py --auto-paste    # Enable paste attempt for this run
python3 emocon.py --selftest --query rocket  # Machine-readable state JSON
```

## Requirements

- Python 3.10+
- GTK4 + libadwaita 1
- `wtype` (optional, for auto-paste)

## Config

Configuration lives in `~/.config/emocon/`:
- `config.json` — `auto_paste`, `tone_index`, `clipboard_history_enabled`,
  `clipboard_items`, `emoji_recent`, `kaomoji_recent`, `symbols_recent`.
- `history.json` — legacy recently-used emoji log (up to 30).

## Development

Run `make check` before claiming done. The checks run headless inside the sandbox
display, capture light/dark windows, run `measure.py` landmark checks, and exercise
pages, search cases, tone behaviour, recents, clipboard states and CLI selftest.

```bash
make check
```

## Project Structure

```
emocon.py              Entry point
emocon/
  __init__.py
  window.py            Picker window, pages, grids, search, tone, clipboard
  config.py            Config & history persistence
  search.py            Base filtering, ranking, measured cases hook
  style.css            Windows palette, geometry and component styles
data/
  emoji.json           Unicode emoji data (3,953 entries)
  emoji_keywords.json  CLDR-derived search keywords for base emojis
  emoji-test.txt       Unicode source
  windows_panels.json  Live-extracted defaults, search cases, Kaomoji/Symbols data
  README.md            Data provenance
ref/
  vm-functional/       Functional parity task spec + extracted live reference data
  win11-emoji/         Windows reference captures
  compare/             Side-by-side comparison captures
tools/
  build_emoji.py       Build emoji.json from Unicode
  check.sh             Evaluator-owned product checks (run by make check)
  capture-ui.sh        Screenshot capture helper
```

## License

MIT
