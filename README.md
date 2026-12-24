# Emocon

A fast, native, non-focus-stealing **Blood + C11 GTK4/libadwaita** emoji, kaomoji, and symbol picker built for Linux (GNOME Shell Wayland and X11).

> **Branches:** `blood-rewrite` holds the native **Blood `0.0.21` + C11** binary (`./emocon-blood`, ~536 KB, ~300ms startup); `master` holds the original Python reference implementation (`emocon.py`).

## Highlights

- **Native Blood core + modular C11 GTK4 host** — Catalog loading, skin-tone mapping, CLDR keyword search, config persistence, backup/restore, and systemic 6-column grid layout run in compiled **Blood** (`src/*.blood`) with `Catalog` and `Config` cached in RAM for the entire session.
- **Ultra-fast zero-clipboard atomic insertion** — Never touches your clipboard. On GNOME Wayland, commits entire emojis, kaomojis, and symbols in **< 3ms** via `Emocon.Bridge.InsertTextV2` (`Clutter.InputMethod.commit`) over a cached D-Bus connection, with a warm in-process IBus engine (`emocon-commit`, zero logout required) for XWayland apps.
- **Non-focus-stealing floating panel** — Runs as an always-on-top, sticky, ICCCM No-Input window (`WM_HINTS.input=0`, `WM_TAKE_FOCUS` stripped) so clicking glyphs inserts directly into your active app without stealing focus or blinking.
- **Unicode Emoji 17.0 (2025) + 5,594 CLDR English keywords** — 3,963 fully-qualified emojis rendered with explicit `Noto Color Emoji` fallback (full Unicode 16/17 coverage including `🫍` orca), all **330/330** tone-capable bases across 6 skin tones, and full CLDR English annotations/slang (`laugh`, `lmao`, `pray`, `dead`, `lit`, `sob`, `poop`, `100`, `tada`, etc.).
- **Systemic UI & hover-expanding overlay scrollbar** — Unified **14px** horizontal rail, custom 16×16 monochrome Cairo vector icons for categories/chevrons/title controls, uniform `44px`-tall `8px`-radius mixed **Recents & Pinned** cards, and an interactive overlay scrollbar (3px pill at rest, expands to 6.5px on hover with click-to-jump and 1:1 drag, avoiding GTK4's `pixman_region32_init_rect` bug).
- **Multi-monitor aware placement** — Authoritative cross-monitor placement via Mutter's `window.move_frame` in the hot-reloadable GNOME Shell bridge (`emocon-bridge@reneshizzle`). Supports **Near cursor**, **Last position**, and **Always center** (remembering your last closed screen).
- **Right-click Action Sheet & custom snippets** — Right-click any glyph to Pin/Unpin, pick a one-off skin tone, or save custom search tags that rank #1; add/delete custom kaomojis/snippets via `+ Add` on the Kaomoji tab.
- **Resizable & Dark/Light/System themes** — Drag the corner grip to resize with live responsive column reflow (double-click grip to reset to `360×400`), pure-black `#000000` dark theme, pure-white `#ffffff` light mirror, or live `System` tracking.
- **Live hot-reload** — `emocon/style.css` hot-reloads in-place via `GFileMonitor`; `gnome-extension/emocon-bridge@reneshizzle/bridge_impl.js` hot-reloads live in GNOME Shell with zero logout.

## Quick Start

```bash
# Build & run the native Blood binary
make build-blood
./emocon-blood                            # Launch Emocon
./emocon-blood --query laugh              # Launch with search prefilled
./emocon-blood --version                  # Print version
./emocon-blood --selftest --query laugh   # Machine-readable search JSON
```

### Keyboard & Mouse Controls

| Input | Action |
|---|---|
| `Left-click` | Insert glyph atomically without stealing focus |
| `Right-click` | Open docked Action Sheet (Pin, one-off skin tone, custom tags, delete custom snippet) |
| `Scroll wheel on chip bar` | Horizontally scroll Kaomoji / Symbols category chips |
| `Drag scrollbar` | Hover right edge to expand scrollbar; click to jump or drag 1:1 |
| `Drag corner grip` | Resize window with responsive column reflow |
| `Double-click grip` | Reset window size to `360×400` |
| `Esc` (3-step) | Action Sheet / Settings → **1st:** clear search → **2nd:** exit search → **3rd:** close Emocon |
| `Ctrl+Q` | Save window geometry and quit cleanly |

## Requirements

- **Blood `0.0.21`** toolchain (`~/.blood/bin/blood`) + **Clang / lld** (for building `emocon-blood`)
- **GTK4** (`libgtk-4-dev`), **libadwaita** (`libadwaita-1-dev`), **IBus** (`libibus-1.0-dev`), **libX11** (`libx11-dev`)
- **Noto Color Emoji** font (for full Unicode Emoji 17.0 rendering)
- **Recommended on GNOME Wayland:** companion hot-reloadable extension `gnome-extension/emocon-bridge@reneshizzle` (installed to `~/.local/share/gnome-shell/extensions/emocon-bridge@reneshizzle/` for `< 3ms` `InsertTextV2`, `FocusLastWindow`, `GetPointerMonitor`, and cross-monitor `move_frame`).

## Configuration

User state is stored in `~/.config/emocon/`:

| File | Contents |
|---|---|
| `config.json` | `theme`, `placement_mode`, `tone_index`, `recents_expanded`, `recent_limit`, `close_on_pick`, `always_on_top`, `window_x/y/w/h`, `pinned_items`, `custom_tags`, `custom_kaomoji`, `recent_items`, `emoji_recent`, `kaomoji_recent`, `symbols_recent` |
| `next_pos.json` | Ephemeral `{x, y}` handoff for authoritative Mutter cross-monitor placement |

## Architecture

```text
package.blood                  Blood package manifest (-O2 C11 FFI link)
src/                           Native Blood core (in-memory cached state)
  main.blood                   CLI, one-time catalog/config load, Blood-driven event loop
  bridge.blood                 Command dispatcher & view/chips/info payload builders
  catalog.blood                Emoji 17.0 + Kaomoji + Symbols loader & skin-tone maps
  search.blood                 Ranked search (custom tags -> exact name -> CLDR tags -> tokens)
  layout.blood                 Responsive column math & 1/2/3-col mixed recents spans
  config.blood                 JSON config, recents, pins, snippets, backup export/import
  tests.blood                  Blood unit tests (`make test-blood`)
c/                             Modular C11 GTK4 / libadwaita / IBus / X11 host
  emocon_internal.h            Shared AppCtx & module prototypes
  emocon_host.c                Main grid, chip bar, 35ms debounced search, shortcuts, placement
  emocon_draw.c                Cairo vector icons, tone swatches, grip, hover-expanding scrollbar
  emocon_sheet.c               Right-click docked Action Sheet & custom snippet creator
  emocon_settings.c            Settings view & preference handlers
  emocon_ibus.c                Fast InsertTextV2 + cached D-Bus + warm IBus engine fallback
  emocon_x11.c                 libX11 No-Input hints, window states, geometry, withdraw/remap
emocon/
  style.css                    Pure-black dark theme & pure-white light theme (live hot-reloaded)
gnome-extension/
  emocon-bridge@reneshizzle/   Hot-reloadable GNOME Shell Wayland bridge (extension.js + bridge_impl.js)
data/
  emoji-test.txt               Unicode Emoji 17.0 source table
  windows_panels.json          Category ordering, Kaomoji (484) & Symbols (1,276) datasets
tools/
  build_emoji.py               Builds data/emoji.json from emoji-test.txt + system CLDR emoji-en.dict
  check.sh                     Headless verification suite
```

## Development & Verification

```bash
make test-blood   # Run `blood check` and `blood test`
make build-blood  # Compile native ./emocon-blood (-O2)
make build-data   # Rebuild data/emoji.json with CLDR English keywords
make check        # Run Python headless verification suite (on master)
```

See [DESIGN.md](DESIGN.md) for visual tokens, interaction details, and the future release roadmap (GIF search, Clipboard History, and global hotkey toggle).

## License

MIT
