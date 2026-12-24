# <img src="assets/emocon.svg" width="32" align="absmiddle" alt="Emocon" /> Emocon

A fast, lightweight **emoji, kaomoji, and symbol picker for Linux** that types directly into whatever app you're using — without stealing focus, blinking, or touching your clipboard.

<img width="1150" height="400" alt="image" src="https://github.com/user-attachments/assets/94e84065-2bb3-4880-ad4e-5585de6bce6d" />


## Highlights

- **Types directly into your active app — zero clipboard** — Inserts entire emojis, kaomojis, and symbols in one instant atomic commit (< 3ms on GNOME Wayland) without overwriting your clipboard or requiring a logout.
- **Never steals focus** — Floats above your windows as a persistent panel so you can pick multiple emojis in a row while keeping your cursor right where you're typing.
- **Search that actually works** — Includes all **3,944 rendered Unicode Emoji 17.0** glyphs enriched with **5,594 CLDR English keywords and everyday slang** (`laugh`, `lmao`, `pray`, `dead`, `lit`, `sob`, `poop`, `100`, `tada`, etc.), **fuzzy typo tolerance** (`frie` → 🔥, `shrg` → `¯\_(ツ)_/¯`), **frecency boosting** (pinned & recent items float to #1), **cross-tab unified search** (Emoji + Snippets + Kaomoji + Symbols), and custom user tags.
- **Full keyboard flow** — Opens with the search bar focused and cell 0 selected: move with **`Ctrl+Arrows`** (or `Up`/`Down`), insert with **`Enter`** (`Shift+Enter` / `Shift+Click` to keep open or multi-pick), and switch tabs with **`Ctrl+1..4`** or **`Ctrl+Tab`**.
- **Custom Text Snippets & AI Prompts** — Dedicated **`Snippets`** tab with categories (`AI Prompts`, `Code`, `Work`, `General`), multi-line prompt editor (`+ Add Prompt`), tags, and zero-clipboard atomic insertion.
- **Full skin-tone support** — All **330/330** tone-capable emojis support all 6 skin tones globally or per-emoji (remembered automatically when picked from the right-click Action Sheet).
- **Unified Emoji, Kaomoji, Symbols & Snippets** — Mixed **Pinned** and **Recently used** grid right on the front page, 470 kaomojis across 7 categories, 1,273 symbols, and unlimited custom text snippets.
- **Clean, resizable Dark & Light UI** — Pure-black Dark Mode, pure-white Light Mode, or System theme, **Compact / Normal / Large** cell density, **5 accent colors** (default Emocon logo crimson `#C81E32`), drag corner grip to resize with live reflow, and hover-expanding overlay scrollbar.
- **Multi-monitor smart placement** — Choose **Near cursor**, **Last position**, or **Always center** (remembers whichever monitor you closed it on).
- **Instant background toggle (`Super+.` / `Super+;`)** — Optional **Keep running in background** mode stays resident in RAM at 0% idle CPU and toggles open/closed via `SIGUSR1` in **< 15ms** (with `Ctrl+Q` to fully quit).
- **Native speed** — Built in **Blood** and **C11 (GTK4/libadwaita)** with the entire catalog cached in RAM (~364ms cold start, **6.2ms** warm `SIGUSR1` wake, < 0.2ms search, 554 KB Linux binary).

## Benchmarks

Measured locally on Linux (Xvfb `1920×2160` + `/proc/<pid>/smaps_rollup`):

| Metric | Smile *(Python + GTK4 Flatpak, ref)* | Emocon **Blood + GTK4** (`main`) | Emocon **Blood + Rune** (`rune` branch, WIP) |
|---|---:|---:|---:|
| **Cold start** *(to visible window)* | ~700–1,200 ms | **363.8 ms** | **140.4 ms** *(2.6× faster)* |
| **Warm `SIGUSR1` wake** *(5-run avg)* | N/A | **6.2 ms** *(min 3.6 ms)* | *(WIP)* |
| **Visible RAM** *(Private Dirty / PSS / RSS)* | ~60–90 MB / — / ~120–160 MB | **47.5 MB** / **75.2 MB** / 183.3 MB | **30.2 MB** / **67.5 MB** / 155.9 MB *(default)* |
| **Background / hidden RAM & idle CPU** | N/A *(exits on close)* | **47.5 MB** / **75.3 MB** / 183.3 MB · **0.0% CPU** | *(WIP)* |
| **Linux binary size** | Flatpak runtime (~200+ MB) | **554 KB** *(0.26 MB gz)* | **37 MB** *(17.6 MB gz)* |

> **Platform & Branch Notes:**
> - **Linux (GNOME Wayland / X11):** Primary, daily-driven target (`main`).
> - **Windows (`x86_64`):** Compiled automatically in CI (`msys2` UCRT64 GTK4 + native Win32 `SendInput` zero-clipboard backend); packaged as a pruned self-contained `.zip` on tagged releases.
> - **macOS (`arm64`):** **Experimental / untested on real Apple hardware** — compiled automatically in CI (Homebrew GTK4 + CoreGraphics `CGEvent` backend) without interactive hardware verification.
> - **`rune` branch (WIP):** An experimental GPU-rendered **Blood + [Rune](https://github.com/anomalyco/rune)** UI host lives on the [`rune`](https://github.com/Reneromero08/Emocon/tree/rune) branch. It is still a work in progress and does not yet have full feature parity with `main`.

## Quick Start

```bash
make build                                # Compile native ./emocon-blood (-O2)
make run                                  # Build and launch Emocon
make install-bridge                       # Install companion GNOME Shell Wayland bridge
./emocon-blood --query laugh              # Launch with search prefilled
./emocon-blood --version                  # Print version
./emocon-blood --selftest --query laugh   # Machine-readable search JSON
```

### Keyboard & Mouse Controls

| Input | Action |
|---|---|
| `Left-click` / `Enter` | Insert selected glyph or snippet atomically without touching your clipboard |
| `Shift+Click` / `Shift+Enter` | Invert `Close on pick` on the fly (multi-pick in a row) |
| `Ctrl+Arrows` / `Up` `Down` | Move grid selection immediately on open (while keeping search bar focused) |
| `Ctrl+1..4` / `Ctrl+Tab` | Switch between **Emoji / Kaomoji / Symbols / Snippets** tabs |
| `Right-click` | Open docked Action Sheet (Pin, per-emoji remembered skin tone, custom tags, delete custom snippet) |
| `Scroll wheel on chip bar` | Horizontally scroll Kaomoji / Symbols category chips |
| `Drag scrollbar` | Hover right edge to expand scrollbar; click to jump or drag 1:1 |
| `Drag corner grip` | Resize window with responsive column reflow |
| `Double-click grip` | Reset window size to `360×400` |
| `Esc` (3-step) | Action Sheet / Settings → **1st:** clear search → **2nd:** exit search → **3rd:** hide / close Emocon |
| `Super+.` / `Super+;` | Toggle Emocon open or hidden via `emocon-toggle` (`SIGUSR1` instant show/hide when background mode is on) |
| `Ctrl+Q` | Save window geometry and fully quit Emocon (even in background mode) |

## Requirements

- **Blood `0.0.21`** toolchain (`~/.blood/bin/blood`) + **Clang / lld** (for building `emocon-blood`)
- **GTK4** (`libgtk-4-dev`), **libadwaita** (`libadwaita-1-dev`), **IBus** (`libibus-1.0-dev`), **libX11** (`libx11-dev`)
- **Noto Color Emoji** font (for full Unicode Emoji 17.0 rendering)
- **Recommended on GNOME Wayland:** companion hot-reloadable extension `gnome-extension/emocon-bridge@emocon` (installed to `~/.local/share/gnome-shell/extensions/emocon-bridge@emocon/` for `< 3ms` `InsertTextV2`, `FocusLastWindow`, `GetPointerMonitor`, and cross-monitor `move_frame`).

## Configuration

User state is stored in `~/.config/emocon/`:

| File | Contents |
|---|---|
| `config.json` | `theme`, `placement_mode`, `tone_index`, `recents_expanded`, `recent_limit`, `close_on_pick`, `always_on_top`, `keep_in_background`, `window_x/y/w/h`, `pinned_items`, `custom_tags`, `custom_kaomoji`, `recent_items`, `emoji_recent`, `kaomoji_recent`, `symbols_recent` |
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
  emocon_host.c                Main grid, chip bar, 35ms debounced search, shortcuts, Blood loop
  emocon_placement.c           Multi-monitor GDK/X11/Mutter placement & geometry persistence
  emocon_draw.c                Cairo vector icons, tone swatches, grip, hover-expanding scrollbar
  emocon_sheet.c               Right-click docked Action Sheet & custom snippet creator
  emocon_settings.c            Settings view & preference handlers
  emocon_ibus.c                Fast InsertTextV2 + cached D-Bus + warm IBus engine fallback
  emocon_x11.c                 libX11 No-Input hints, window states, geometry, withdraw/remap
assets/
  emocon.svg                   Emocon vector logo
  style.css                    Pure-black dark theme & pure-white light theme (live hot-reloaded)
gnome-extension/
  emocon-bridge@emocon/        Hot-reloadable GNOME Shell Wayland bridge (extension.js + bridge_impl.js)
data/
  emoji-test.txt               Unicode Emoji 17.0 source table
  windows_panels.json          Category ordering, Kaomoji (470) & Symbols (1,273) + search tags
tools/
  build_emoji.py               Builds data/emoji.json from emoji-test.txt + system CLDR emoji-en.dict
  enrich_panels.py             Populates Unicode names for symbols and search tags for kaomojis
  verify_fonts.py              Regression check verifying 0 tofu glyphs across all 3,944 emojis
```

## Development & Verification

```bash
make test            # Run `blood check` and `blood test`
make build           # Compile native ./emocon-blood (-O2)
make build-data      # Rebuild emoji.json & enriched symbol/kaomoji tags
make install-bridge  # Install & enable GNOME Shell bridge extension
make clean           # Prune local .blood build cache and binary
```

See [DESIGN.md](DESIGN.md) for visual tokens, interaction details, and the future release roadmap (GIF search, Clipboard History, and global hotkey toggle).

## License

MIT
