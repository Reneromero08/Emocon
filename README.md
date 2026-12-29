# <img src="assets/emocon.svg" width="32" align="absmiddle" alt="Emocon" /> Emocon

[![Latest Release](https://img.shields.io/github/v/release/Reneromero08/Emocon?color=C81E32&label=release)](https://github.com/Reneromero08/Emocon/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Linux%20%7C%20Windows-111111)](https://github.com/Reneromero08/Emocon/releases/latest)
[![Powered by Blood](https://img.shields.io/badge/core-Blood%200.0.25-8F1524)](https://github.com/anomalyco/blood)
[![License: MIT](https://img.shields.io/badge/license-MIT-444444)](LICENSE)

**Find it. Press Enter. Keep typing.**

A fast, lightweight **emoji, kaomoji, symbol, animated GIF, snippet, and clipboard picker** that inserts directly into your active app on supported desktops — without stealing your workflow or clobbering your clipboard.

<img width="1920" height="640" alt="tabs-overview-2" src="https://github.com/user-attachments/assets/6ecab2af-09cf-42f6-9486-34fdda752f2d" />

## Install in One Command

No compiler or build tools needed — grab the prebuilt release (`~1 MB` on Linux, self-contained `.zip` on Windows):

### Linux (Recommended — Ubuntu 24.04+, Fedora, Arch, Mint 22+, Pop!_OS 24.04+, Debian 13+)

**One-line install** *(zero `sudo`, SHA-256 verified, atomic versioned install into `~/.local/share/emocon-app`, sets up app icon, `Super+.` / `Super+V` & GNOME Shell bridge)*:

```bash
curl -fsSL https://raw.githubusercontent.com/Reneromero08/Emocon/main/install.sh -o /tmp/emocon-install.sh && bash /tmp/emocon-install.sh
```

**Or native `.deb` package** *(Ubuntu 24.04+ / Debian 13+ / Pop!_OS 24.04+ / Mint 22+ — `apt` installs exact runtime deps automatically)*:

```bash
curl -fsSLO https://github.com/Reneromero08/Emocon/releases/latest/download/emocon-linux-x86_64.deb
sudo apt install ./emocon-linux-x86_64.deb
emocon --setup
```

> **First launch on GNOME Wayland:** Press **`Super+.`** (or **`Super+V`** for Snips & Clipboard) right away — Emocon inserts directly via IBus (or falls back cleanly to clipboard copy with `Ctrl+V` if IBus isn't running). Log out and back in **once** so GNOME Shell activates the bundled sub-3ms bridge extension (enabling direct Wayland text insertion, automated image/GIF paste, and cross-monitor placement). Run **`emocon --doctor`** anytime to verify setup status.
>
> **Uninstall anytime:**
> - **Installer:** `~/.local/share/emocon-app/install.sh --uninstall` *(stops Emocon and removes app/launcher/shortcuts while keeping your saved Snips & GIF Vault; add `--purge` to delete user data too)*
> - **`.deb` package:** `emocon --quit; emocon --uninstall-user && sudo apt remove emocon` *(stops Emocon and cleans up your per-user shortcuts and GNOME bridge before removing the package)*

<details>
<summary><strong>Using KDE Plasma, Hyprland, Sway, or XFCE?</strong> (2-line shortcut setup)</summary>

Run the one-line installer above, then bind these two commands in your desktop/WM shortcut config:

- **Toggle Emocon (`Super+.`):** `~/.local/bin/emocon-toggle` *(or `/usr/bin/emocon-toggle` for `.deb`)*
- **Open Snips & Clipboard (`Super+V`):** `~/.local/bin/emocon-toggle --snips` *(or `/usr/bin/emocon-toggle --snips` for `.deb`)*

Example for **Hyprland** (`hyprland.conf`):
```ini
bind = SUPER, period, exec, ~/.local/bin/emocon-toggle
bind = SUPER, V, exec, ~/.local/bin/emocon-toggle --snips
```

<sub>On desktops without IBus or the GNOME Wayland bridge, Emocon automatically copies your selection to the clipboard and notifies you to press `Ctrl+V` instead of silently failing.</sub>

</details>

### Windows (`x86_64`)

Download the self-contained [**`emocon-windows-x86_64.zip`**](https://github.com/Reneromero08/Emocon/releases/latest/download/emocon-windows-x86_64.zip) (`~21 MB`, bundles all GTK4/Adwaita DLLs), unzip, and double-click **`emocon-blood.exe`** *(press **`Win+Shift+.`** to toggle)*.
<sub>Unsigned Windows builds may trigger Windows SmartScreen — click **More info → Run anyway** (or build from source below).</sub>

### macOS (`arm64`, experimental)

Experimental untested builds are attached to [**GitHub Releases**](https://github.com/Reneromero08/Emocon/releases/latest) on releases where the macOS runner succeeds (requires `brew install gtk4 libadwaita libsoup`).

## Highlights

- **Direct text insertion on supported desktops** — Inserts emojis, kaomojis, symbols, text snippets, and short clipboard items in one atomic commit (sub-3ms GNOME Wayland bridge commit, measured locally; IBus fallback on X11/XWayland; automatic clipboard-copy fallback when neither is running).
- **Returns you straight to your app** — Floats above your windows as a persistent panel so you can pick multiple items in a row while keeping your cursor where you're typing.
- **Search that actually works** — Includes up to **3,944 Unicode Emoji 17.0** entries (subject to local emoji font coverage) enriched with **5,594 CLDR English keywords and everyday slang** (`laugh`, `lmao`, `pray`, `dead`, `lit`, `sob`, `poop`, `100`, `tada`, etc.), case-insensitive uppercase names (`zzz`, `ok hand`), **fuzzy typo tolerance** (`frie` → 🔥, `shrg` → `¯\_(ツ)_/¯`), **frecency boosting** (pinned & recent items float to #1), **multi-word cross-tab unified search** (Emoji + Snips + Saved GIFs + Kaomoji + Symbols), and custom user tags.
- **Full keyboard flow** — Opens with the search bar focused and cell 0 selected: move with **`Ctrl+Arrows`** (or `Up`/`Down`), press **`Enter`** to insert & auto-close (enabled by default via **Close on Enter**, while mouse clicks keep Emocon open for multi-picking; **`Shift+Enter` / `Shift+Click`** inverts close on the fly), switch tabs with **`Ctrl+1..5`** / **`Ctrl+Tab`**, switch sub-menus or Settings tabs with **`Ctrl+Shift+←/→`**, undo/redo snippet, clipboard, and GIF deletes with **`Ctrl+Z` / `Ctrl+Y`**, and jump straight to the top-level **Shortcuts** tab in Settings with **`Ctrl+/`**.
- **Local-First Animated GIF Vault (Zero API Keys Required)** — Dedicated **`GIFs`** tab with a permanent personal `.gif` database (`~/.local/share/emocon/gifs/`), 2-column Pinterest-style masonry, and 0.0% idle CPU:
  - Add GIFs via **multi-file picker**, **drag-and-drop onto Emocon**, **direct `.gif` URL download** (bounded streaming `libsoup-3.0`), or **smart browser clipboard auto-capture** (captures raw `image/gif`, Chrome/Firefox **Copy Image** `<img src="...gif">` HTML, and copied direct `.gif` links without flattening to static PNG).
  - **Click / `Enter`** places true multi-frame animated GIFs (`GFile` + raw `image/gif` union) via native `PasteClipboard()` and **auto-restores your prior clipboard** afterwards; **drag any GIF tile** straight into Discord, Slack, Chrome, or Telegram for 100% zero-clipboard placement; or **Insert URL** for zero-upload embeds.
  - Custom categories, search tags, **Favorites/Pin**, 25-item **Trash** with `Ctrl+Z`/`Ctrl+Y` Undo/Redo, **Visible vs Hover-only** animation toggle, and optional **KLIPY / GIPHY** online search in Settings if you ever enter an API key.
- **Custom Snips, AI Prompts & Disk-Backed Clipboard History** — Dedicated **`Snips`** tab combining reusable text & image snippets (`AI Prompts`, `Code`, `Work`, `General`, `Saved`, `Images`) with a cross-platform **Clipboard** history:
  - Captures copied text (untruncated on disk, bounded to a 50 MB unpinned cache budget with <= 122-byte RAM previews) and copied **images** (PNG thumbnails + dimensions).
  - Password-manager hints (`x-kde-passwordManagerHint`, `application/x-nspasteboard-concealed`) are skipped automatically.
  - Short text clips (<= 2 KB) insert zero-clipboard; images and large blobs (>2 KB) paste natively via `PasteClipboard()` (Mutter virtual keyboard on GNOME Wayland, `SendInput` on Windows, `CGEvent` `Cmd+V` on macOS — zero `xdotool`).
  - Card footer icons to **Pin** (pinned snips always float to the top), **drag grip (`⋮⋮`)** to reorder cards or drop onto an assignable category chip (excluding `All`, `Clipboard`, and `Trash`), **Edit in your default text editor** (live-synced via `GFileMonitor` + content-addressed re-ID) / **Open image** (via Flatpak-safe XDG `OpenURI.OpenFile` portal), **Save as named snippet**, and **Move to Trash** (25-item Trash with Restore, Empty, and `Ctrl+Z`/`Ctrl+Y` Undo/Redo for adds, deletes, reorders, and category moves).
  - Optional **Clear clipboard on startup** toggle in Settings.
- **Full skin-tone support** — All **330/330** tone-capable emojis (including `FE0F` variants like ✍️, ✌️, ☝️) support all 6 skin tones globally or per-emoji (remembered automatically from the right-click Action Sheet).
- **Unified Emoji, Kaomoji, Symbols, GIFs & Snips** — Mixed **Pinned** and **Recently used** grid right on the front page, 470 kaomojis across 7 categories, 1,273 symbols, permanent local GIF Vault, and unlimited custom snippets.
- **Clean, tabbed Settings & Dark/Light UI** — Pure-black Dark Mode, pure-white Light Mode, or System theme, **Compact / Normal / Large** density-aware grid columns, **5 accent colors** (default Emocon logo crimson `#C81E32`), compact 4-tab Settings (**General · GIFs & Clips · System · Shortcuts**, lazy-built on first open), drag corner grip to resize with live reflow, and hover-expanding overlay scrollbar.
- **Multi-monitor smart placement** — Choose **Near cursor**, **Last position**, or **Always center** (remembers whichever monitor you closed it on).
- **Instant background toggle (`Super+.` / `Super+;` & `Super+V`)** — Optional **Keep running in background** mode sleeps at **0.00 wakeups/sec** and **0% idle CPU** (auto-trimming cached thumbnails and heap pages after 2s idle), resets the search bar and active tab back to default **Emoji** on close, activates cleanly over session D-Bus (with UID-scoped `SIGUSR1`/`SIGUSR2` fallback when no D-Bus session is present; warm wake measured at **~5.6–7.3ms**), and opens **Snips & Clipboard** directly via `Super+V` (enabled by default in **Settings → System**; GNOME's notification tray stays reachable on `Super+M`, and `Ctrl+Q` or `emocon --quit` fully quits).
- **Majority-Blood core + thin C11 host** — Built in **Blood** (`11,687 LOC`) and **C11 (GTK4/libadwaita)** (`10,373 LOC`) with a checksummed pure-Blood binary catalog cache (`catalog-v2.bin`), 32-bit ASCII bitmask Bloom-filtered search, progressive chunked grid rendering, and lazy 4-tab Settings (~279ms cold start, **~5.6–7.3ms** warm `SIGUSR1` wake, < 0.2ms search, 1.6 MB single binary including catalog builder, repo governance checker & UI verifier).

## Benchmarks

Measured locally on Linux (Xvfb `1920×2160`, `/proc/<pid>/smaps_rollup`, `/proc/<pid>/status`):

| Metric | Smile *(Python + GTK4 Flatpak, ref)* | Emocon **Blood + GTK4** (`main`) |
|---|---:|---:|
| **Cold start** *(to visible window, 7-run median)* | ~700–1,200 ms | **279–301 ms** |
| **Warm `SIGUSR1` wake** *(5-run avg / min)* | N/A | **7.3 ms** *(min **5.6 ms**)* |
| **Init RAM** *(Private Dirty)* | ~60–90 MB | **40.1 MB** |
| **After-tabs RAM** *(Private Dirty)* | ~60–90 MB | **56.3 MB** |
| **Background / hidden RAM & idle wakeups** *(after 2s trim)* | N/A *(exits on close)* | **50.6 MB** *(75.2 MB PSS)* · **0.00 wakeups/sec · 0.0% CPU** |
| **Linux binary size** | Flatpak runtime (~200+ MB) | **1.6 MB** *(single binary incl. catalog builder, repo checker & UI verifier)* |

> **Platform & Future UI Notes:**
> - **Linux (GNOME Wayland / X11):** Primary, daily-driven target (`main`).
> - **Windows (`x86_64`):** Compiled automatically in CI (`msys2` UCRT64 GTK4 + native Win32 `SendInput` backend); packaged as a pruned self-contained `.zip` on tagged releases.
> - **macOS (`arm64`):** **Experimental / untested on real Apple hardware** — compiled automatically in CI (Homebrew GTK4 + CoreGraphics `CGEvent` backend) without interactive hardware verification.
> - **Future native Blood GPU UI (`pkg/ui`):** Once Blood's built-in [`pkg/ui`](https://github.com/anomalyco/blood/tree/main/pkg/ui) adds Linux color emoji (`FT_LOAD_COLOR` / BGRA) and Linux `ui.desktop` portal/MIME clipboard support, Emocon plans to replace the C11 GTK4 host with a 100% Blood GPU frontend.

## Keyboard & Mouse Controls

| Input | Action |
|---|---|
| `Left-click` | Insert glyph/snippet/GIF atomically and keep Emocon open for multi-picking *(unless **Close after picking** is enabled)* |
| `Enter` | Insert selected item and auto-close Emocon *(default via **Close on Enter**)* |
| `Shift+Click` / `Shift+Enter` | Invert the close behavior on the fly *(e.g. `Shift+Enter` to stay open, `Shift+Click` to close)* |
| `Ctrl+Arrows` / `Up` `Down` | Move grid selection immediately on open (while keeping search bar focused) |
| `Ctrl+1..5` / `Ctrl+Tab` | Switch between **Emoji / Kaomoji / Symbols / GIFs / Snips** tabs |
| `Ctrl+Shift+←` / `→` | Switch emoji category, sub-menu chip, or Settings tab |
| `Ctrl+Shift+↑` / `↓` | Reorder the selected snip up or down within its group *(or drag its `⋮⋮` grip / drop onto a category chip / right-click `⤒ Top`)* |
| `Ctrl+Z` / `Ctrl+Y` | Undo / Redo snippet, clipboard, and GIF changes (adds, deletes, reorders, and category moves) on Snips / GIFs tabs |
| `Ctrl+/` | Jump directly to the **Shortcuts** tab in Settings (or close it) |
| `Right-click` | Open docked Action Sheet (Pin, per-emoji skin tone, tags, Snips `⤒ Top / ↑ Up / ↓ Down` & category editor, Online/Vault GIF save/copy/URL/open & metadata) |
| `Drag GIF tile / drop .gif` | Drag any GIF directly into target apps (zero clipboard); drop `.gif` files onto Emocon to import |
| `Scroll wheel on chip bar` | Horizontally scroll Kaomoji / Symbols / GIFs / Snips category chips |
| `Drag scrollbar` | Hover right edge to expand scrollbar; click to jump or drag 1:1 |
| `Drag corner grip` | Resize window with responsive column reflow |
| `Double-click grip` | Reset window size to `360×400` |
| `Esc` (unwinds layers) | Action Sheet → Shortcuts → Settings → **1st:** clear search → **2nd:** exit search → **3rd:** hide / close Emocon |
| `Super+.` / `Super+;` | Toggle Emocon open or hidden via `emocon-toggle` (D-Bus single-instance wake, `SIGUSR1` fallback) |
| `Super+V` | Open **Snips & Clipboard** directly (or toggle closed if already on Snips) via `emocon-toggle --snips` (enabled by default in **Settings → System**) |
| `Ctrl+Q` | Save window geometry and fully quit Emocon (even in background mode) |

### CLI Flags

```bash
emocon --snips                    # Launch directly on the Snips & Clipboard tab
emocon --page gifs                # Open directly on emoji|kaomoji|symbols|gifs|snippets
emocon --query laugh              # Launch with search prefilled
emocon --doctor                   # Check catalog, shortcuts, IBus & GNOME bridge health (--json supported)
emocon --quit                     # Gracefully stop a running background Emocon instance
emocon --setup                    # Install launcher, .desktop entry, shortcuts & GNOME bridge
emocon --uninstall-user           # Remove per-user launcher, shortcuts & GNOME bridge cleanly
emocon --version                  # Print version
emocon --help                     # Show all CLI options
```

## Configuration & Storage

User settings live in `~/.config/emocon/`, and disk-backed clipboard payloads live in `~/.cache/emocon/clip/`:

| Path | Contents |
|---|---|
| `~/.config/emocon/config.json` | `theme`, `density`, `accent`, `placement_mode`, `tone_index`, `recents_expanded`, `recent_limit`, `close_on_pick`, `close_on_enter`, `always_on_top`, `keep_in_background`, `snips_hotkey_enabled`, `snips_hotkey_synced`, `clipboard_enabled`, `clipboard_clear_on_startup`, `clipboard_auto_gif_url`, `clipboard_limit`, `window_x/y/w/h`, `pinned_items`, `custom_tags`, `emoji_tones`, `custom_kaomoji`, `text_snippets`, `snippet_trash`, `recent_items`, per-tab recents |
| `~/.config/emocon/integration.json` | Per-user shortcut, launcher, and GNOME bridge ownership record for safe `--uninstall-user` |
| `~/.config/emocon/next_pos.json` | Ephemeral `{x, y}` handoff for authoritative Mutter cross-monitor placement |
| `~/.cache/emocon/catalog-v2.bin` | Auto-invalidated, FNV-1a checksummed pure-Blood binary catalog cache (rebuilt automatically whenever `data/*.json` changes) |
| `~/.cache/emocon/clip/` | `index.json` + content-addressed `.txt`/`.png` ephemeral clipboard entries (50 MB unpinned cap) and ephemeral editor working copies (`edit/`, auto-pruned) |
| `~/.local/share/emocon/snippets/` | Durable saved image snippets (persists across cache cleanup) |
| `~/.local/share/emocon/gifs/` | Permanent **Local GIF Vault** (`index.json` + content-addressed `.gif` files, categories, tags, pins, 25-item Trash — never auto-evicted) |

See [PRIVACY.md](PRIVACY.md) for full data-flow, zero-telemetry, and network opt-in details.

## Architecture

```text
package.blood                  Blood package manifest (-O2 C11 FFI link)
src/                           100% Blood core, catalog builder, tests, and UI verifier
  main.blood                   CLI, one-time catalog/config/clip load, Blood-driven event loop
  bridge.blood                 Command dispatcher, undo/redo + session edit tracking, payload builders
  catalog.blood                Emoji 17.0 + Kaomoji + Symbols loader, FE0F-aware skin-tone maps, precomputed bitmask indices & binary cache (`catalog-v2.bin`)
  clipboard.blood              Disk-backed text/image clipboard store, 50 MB budget, Trash, orphan pruning
  gif.blood                    Local GIF Vault store, GIF87a/89a header parser, search, online TTL cache & KLIPY/GIPHY parsers
  search.blood                 32-bit ASCII bitmask Bloom-filtered ranked search (custom tags -> exact name -> CLDR tags -> multi-word -> fuzzy)
  layout.blood                 Density-aware column math, GIF masonry heights, mixed recents spans, multi-monitor placement policy
  config.blood                 JSON config, recents, pins, text/image snippets, GIF prefs, Trash, next_pos.json handoff, backup export/import
  system.blood                 Linux launcher (`emocon-toggle`), `.desktop`, GNOME `Super+.`/`Super+;` & `Super+V` keybindings & Shell bridge installer
  repo_check.blood             Pure-Blood static C safety, namespace/CSS hygiene, and Linux/Win32/macOS symbol parity checker (`--check-repo`)
  build_data.blood             Pure Blood catalog builder (`./emocon-blood --build-data`)
  verify_ui.blood              Pure Blood 46-check Xvfb geometry, live animated GIF, Snips reorder/undo, 4-tab Settings, centering, Enter-to-close, reset-to-Emoji, Esc, `SIGUSR1` & `SIGUSR2` (`Super+V`) verifier (`--verify-ui`)
  tests.blood                  23 Blood unit, protocol, binary-cache, bitmask-search, clipboard, GIF vault/cache, close-on-enter, Snips organization/undo, `Super+V` shortcut, XWayland IBus guard, onboarding path resolution, placement, system, repo-check & 3,943-emoji 0-tofu test suites
c/                             Modular C11 GTK4 / libadwaita host & cross-OS backends
  emocon_internal.h            Shared AppCtx & module prototypes
  emocon_host.c                Grid, GIF masonry, snippet/clip cards, clipboard capture, editor watcher, shortcuts, Blood loop
  emocon_gif.c                 EmoconGifPaintable (0% idle CPU), clipboard-preserving GIF paste, drag/drop, async libsoup-3.0
  emocon_placement.c           Multi-monitor GDK/X11/Mutter placement & geometry persistence
  emocon_draw.c                Cairo vector icons, tone swatches, grip, hover-expanding scrollbar, Pango 0-tofu FFI
  emocon_sheet.c               Right-click docked Action Sheet, snippet creator, & metadata editor
  emocon_settings.c            Settings & Shortcuts views + preference/backup/launcher handlers
  emocon_ibus.c                GNOME Wayland D-Bus bridge (`InsertTextV2`, `PasteClipboard`) + IBus fallback
  emocon_x11.c                 libX11 No-Input hints, window states, geometry, withdraw/remap
  emocon_platform_win32.c      Win32 `SendInput`, global `Win+Shift+.`, topmost/no-activate, paste backend
  emocon_platform_macos.c      macOS CoreGraphics `CGEvent` (20-UTF-16 chunked) & `Cmd+V` backend (experimental)
assets/
  emocon.svg                   Emocon vector logo
  style.css                    Pure-black Dark & pure-white Light themes, 5 accents, 3 densities (hot-reloaded)
gnome-extension/
  emocon-bridge@emocon/        Hot-reloadable GNOME Shell Wayland bridge (`extension.js` + `bridge_impl.js`)
data/
  emoji-test.txt               Unicode Emoji 18.0 source table (3,944 Emoji 17.0 rendered entries)
  cldr-emoji-en.tsv            Canonical Unicode CLDR English search annotations (5,594 keys)
  UNICODE-LICENSE.txt          Unicode License v3 copyright & permission notice
  windows_panels.json          Category ordering, Kaomoji (470) & Symbols (1,273) + search tags
.githooks/
  pre-commit                   5-gate governance hook (clang, pure-Blood --check-repo, 23 Blood tests, blood lint, 46-check Xvfb UI)
install.sh                     Zero-sudo SHA-256-verified Linux installer & uninstaller (offline tarball + online GitHub Releases)
```

## Build from Source & Development

### Build Requirements

- **Blood `0.0.25`** toolchain (`~/.blood/bin/blood`) + **Clang / lld**
- **GTK4** (`libgtk-4-dev`), **libadwaita** (`libadwaita-1-dev`), **IBus** (`libibus-1.0-dev`), **libsoup-3.0** (`libsoup-3.0-dev`), **libX11** (`libx11-dev`)
- **Noto Color Emoji** font (`fonts-noto-color-emoji` / `google-noto-emoji-color-fonts` / `noto-fonts-emoji`)

```bash
make build-data      # Compile ./emocon-blood (-O2) & generate data/emoji.json (required once on a fresh clone)
make run             # Launch Emocon (auto-builds catalog if missing)
bash ./install.sh --local  # Install your local build to ~/.local/share/emocon-app & configure shortcuts
make test            # Run `blood check` and all 23 `blood test` suites (incl. binary cache, bitmask search, GIF vault/cache, Snips organization, Super+V, onboarding paths, placement, repo-check & 3,943-emoji 0-tofu check)
make check-repo      # Build and run pure-Blood static C safety, hygiene & Linux/Win32/macOS C parity checks
make test-ui         # Build and run the 46-check Xvfb UI & geometry governance suite
make install-bridge  # Install & enable GNOME Shell bridge extension
make clean           # Prune legacy local .blood directory and binary
```

See [DESIGN.md](DESIGN.md) for visual tokens and delivery architecture, [PRIVACY.md](PRIVACY.md) for data-flow & privacy guarantees, and [UI_GOVERNANCE.md](UI_GOVERNANCE.md) for layout, palette, and pre-commit invariants.

## License

MIT
