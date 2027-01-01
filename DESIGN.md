# Emocon — Design & Architecture

## Visual System

Emocon uses a compact, resizable **360×400 px** (minimum `320×340 px`) undecorated floating panel aligned to a strict **14px** horizontal rail, with symmetric **Dark** and **Light** themes (plus live **System** tracking via `AdwStyleManager`), **3 densities** (`Compact`, `Normal`, `Large`), and **5 accents** (`Crimson` default, `Blue`, `Purple`, `Green`, `Amber`).

| Token | Dark Theme | Light Theme | Purpose |
|---|---|---|---|
| Panel background | `#000000` | `#ffffff` | Primary panel canvas |
| Panel outline | `1px solid #0d0d0d` | `1px solid #f2f2f2` | Subtle 5% border |
| Elevated surface | `#0d0d0d` / `#111111` | `#f0f0f0` / `#f2f2f2` | Search input, cards, settings panels, action sheet |
| Hover surface | `rgba(255, 255, 255, 0.09)` | `rgba(0, 0, 0, 0.06)` | Cell, tab, and button hover state |
| Default accent (Crimson) | `#C81E32` *(border `#8F1524`)* | `#C81E32` *(border `#8F1524`)* | Bold active tabs/chips, focus ring, selection border, scrollbar drag |
| Selection background | `rgba(255, 255, 255, 0.06)` | `rgba(0, 0, 0, 0.05)` | Neutral tile highlight (preserves emoji color fidelity) |
| Primary text | `#f5f5f5` | `#111111` | Title, glyphs, snippet titles |
| Secondary text | `#8c8c8c` | `#666666` | Inactive tabs, chips, metadata, placeholder |
| Panel / tile radius | `10px` / `8px` | `10px` / `8px` | Outer panel / uniform grid tiles & snippet/settings cards |

## Layout Structure

```text
┌────────────────────────────────────────┐
│ [logo] Emocon                    ⚙  ×  │  Draggable GtkWindowHandle + 16×16 Cairo icons
├────────────────────────────────────────┤
│  Emoji  Kaomoji  Symbols  GIFs  Snips  │  5 persistent top tabs (bold accent active, no bar)
├────────────────────────────────────────┤
│   ☺    👤    ★    ☕    🌐    ♡        │  6 uniform 16×16 Cairo icons (or scrollable chip bar)
├────────────────────────────────────────┤
│  🔍 Search emojis, kaomoji, symbols… ✕ │  20ms debounced search + dynamic clear icon
├────────────────────────────────────────┤
│  Pinned                                │  Optional pinned favorites (mixed)
│  Recently used               [Less ▴]  │  Density-aware mixed grid (1/2/3-col spans)
│  [ 😀 ][ 😂 ][ 🔥 ][ 👍 ][ ❤️ ][ 😍 ]  │
│  [  ¯\_(ツ)_/¯  ][ → ][ € ]            │
│  Smiley faces and animals              │  Regular emoji grid (in-place recents scroll lock)
│  😀  😃  😄  😁  😆  😅                │  38/46/54px cells + Noto Color Emoji
├────────────────────────────────────────┤
│  Ctrl+Arrows · Enter · Right-click /// │  1-line hover/status footer + corner resize grip
└────────────────────────────────────────┘
```

### Majority-Blood Core + Thin C11 GTK4/OS Host

- **In-memory Blood core (`src/`):**
  - `main.blood`, `bridge.blood`: Loads catalog via checksummed binary cache (`~/.cache/emocon/catalog-v2.bin`, auto-invalidated against `data/emoji.json` & `data/windows_panels.json`), `~/.config/emocon/config.json`, `~/.cache/emocon/clip/index.json`, and `~/.local/share/emocon/gifs/index.json` **once** at startup; pumps GTK via `emocon_host_pump()` (`0.00 wakeups/sec` when hidden) and dispatches queued TSV commands directly against RAM state in < 0.2ms.
  - `catalog.blood`, `search.blood`: FE0F-aware skin-tone maps, pure-Blood binary catalog cache (`catalog-v2.bin`, 8-byte word FNV-1a checksum), 32-bit ASCII bitmask Bloom filter + zero-allocation fuzzy / multi-word / frecency ranked search.
  - `gif.blood`, `clipboard.blood`: Local-first animated GIF Vault (`GIF87a`/`89a` header validation, categories, tags, 25-item Trash, 15-min bounded FIFO online search cache with generation guards, KLIPY/GIPHY parsers) and disk-backed text/image clipboard history (shared active and archive budget, <= 122-byte RAM previews, 25-item Trash, orphan recovery, live editor re-ID).
  - `config.blood`, `layout.blood`, `markdown.blood`, `system.blood`: Config sanitization & backup export/import, `next_pos.json` handoff, density-aware column & masonry math, multi-monitor window placement policy (`cursor`/`remember`/`center`), pure-Blood bounded O(n) Markdown-to-plain-text cleaner, and direct-argv Linux launcher / GNOME / KDE / Hyprland / Sway shortcut & Shell bridge installation.
  - `build_data.blood`, `repo_check.blood`, `verify_ui.blood`, `tests.blood`: Pure Blood catalog generator (`--build-data`), static C safety / hygiene / cross-OS symbol parity checker (`--check-repo`), isolated Xvfb UI/geometry/animation/reorder/shortcut verifier (`--verify-ui`), and the unit, protocol and font test suites.
- **Modular C11 GTK4 host & platform backends (`c/`):**
  - `emocon_host.c`: Progressive chunked grid, GIF masonry, snippet/clipboard/image/trash cards, scaled & cached PNG thumbnails, clipboard monitor (skipping password-manager concealed MIME types), debounced editor monitor, 2s deferred background idle trim (`malloc_trim`), 3-step `Esc`, keyboard navigation, and Blood FFI loop.
  - `emocon_gif.c`: `EmoconGifPaintable` (0% idle CPU, early-wakeup timer slack), clipboard-preserving animated GIF paste, drag-out / drop-in, and bounded streaming `libsoup-3.0` fetches.
  - `emocon_placement.c`: GDK/X11 monitor/pointer queries, window positioning, and geometry persistence (delegating placement policy & `next_pos.json` to Blood).
  - `emocon_draw.c`: All Cairo vector icons, hover-expanding overlay scrollbar, and Pango no-fallback unknown-glyph probe.
  - `emocon_sheet.c`: Docked slide-up right-click Action Sheet (Pin/Unpin, 6 one-off skin tones, custom search tags, snippet/GIF creators, metadata editors, online GIF actions).
  - `emocon_settings.c`: Lazy-built 4-tab Settings view (**General · GIFs & Clips · System · Shortcuts** with 0 `gsettings` forks on normal interactions).
  - `emocon_ibus.c`, `emocon_x11.c` & `emocon_wayland_vk.c` (Linux), `emocon_platform_win32.c` (Windows), `emocon_platform_macos.c` (macOS): Cross-OS insertion, paste, focus handoff, and window hint backends.

## Snips, Clipboard & Host Protocol

`src/snips_meta.blood` separates free text, tags and `is:` filters and formats card metadata using URL and code heuristics, line counts, image dimensions and relative ages. `src/template.blood` scans the original snippet for built-ins and up to 12 distinct prompt names. Expansion copies values verbatim without rescanning them.

### Configuration and lifecycle

- `Config.custom_snip_categories` stores user tabs. When `snips_tabs_migrated` is false, sanitization maps `Prompts` to `AI Prompts` and `Saved` to `General` in active snips, snippet Trash and `snips_last_cat`, then sets the flag. Later custom tabs can reuse those names. The five virtual tab names are reserved case-insensitively. New category names must fit in the host’s 128-byte buffer including the terminator. `snips_default_tab` accepts `last` (default), `all` and `clipboard`. The host remembers the last non-Trash choice, initially `All`.
- `src/clipboard.blood` keeps `ClipIndex.items`, `ClipIndex.archive` and `ClipIndex.trash` in the same local index. Capture, edits and restores from both Archive and Trash set `created_at` to the current time in seconds and clear `archived_at`. Archiving stamps `archived_at`. Maintenance initializes missing timestamps on legacy entries.
- Startup, ingestion and policy changes apply the archive rules. Unpinned clips move to Archive after `clipboard_archive_days` (7) or on overflow beyond `clipboard_limit` (50). They expire after `clipboard_archive_delete_days` (30) in Archive. Zero disables the corresponding timer or count limit. `clipboard_max_bytes` (262144000 by default) applies across unpinned active and archived payloads, newest first within each list, active first. Expiry and budget eviction bypass Trash. The staged index records pending evictions before files are removed. If directory sync fails, keep both generations until the next durable write. Maintenance retries pending deletions. Fresh and rebuilt text clips cache a classification from the complete payload. Older records fall back to their previews.
- `private_copy_hotkey_enabled` defaults to true and `private_copy_hotkey_synced` to false. GNOME setup supports `--no-private-copy-shortcut`. On Linux, `src/main.blood` routes `--private-copy` to the running instance via D-Bus `Activate("private_copy")` and fails if none is available. The host arms a five-second skip for the next clipboard change before calling the GNOME bridge’s `CopySelection()`. The bridge waits up to 350 ms for held modifiers to clear, checks focus and sends `Ctrl+Shift+C` in recognized terminals or `Ctrl+C` elsewhere. The first content offer starts a 500 ms suppression window for duplicate offers. If dispatch fails, the skip remains armed for manual copy. Pause is independent session state.

### TSV commands in `src/bridge.blood`

| Command | Contract |
|---|---|
| `SNIP_GET_BODY`, `CLIP_GET_BODY` | Fetch snippet metadata and body by title, or clipboard text by ID with an optional Markdown-cleaning flag. |
| `SNIP_SAVE_INLINE` | Accept old title (empty for new), title, category, comma-separated tags and body. Reject a rename to another active title. New snippets get a unique suffix on collision. Publish the updated config only after persistence succeeds. |
| `SNIP_CAT_ADD`, `SNIP_CAT_RENAME`, `SNIP_CAT_DELETE` | Manage tabs. Rename and delete update active and trashed snips and the remembered tab. Delete reassigns to General. |
| `SNIPS_SET_LAST_CAT`, `HOTKEY_SET_PRIVATE_COPY` | Persist the selected Snips tab or update the GNOME Private Copy binding. |
| `CLIP_ARCHIVE`, `ARCHIVE_RESTORE` | Move an active clip to Archive, clearing its pin, or return it to active history under the current limits. |
| `ARCHIVE_DELETE`, `ARCHIVE_EMPTY`, `CLIP_MAINTAIN` | Move one archived clip to Trash, purge the archive directly, or run retention checks. |
| `SNIP_TEMPLATE_CHECK`, `SNIP_EXPAND`, `SNIP_EXPAND_CLEAN` | Report built-ins, clipboard need and prompt names. Expand by title using host-supplied clipboard text, local date (`YYYY-MM-DD`), time (`HH:MM`) and `name=value` fields. The clean form strips Markdown before substitution. Split fields at the first equals sign. Reject over 12 distinct prompts or 1 MiB of output. |

## Focus, Positioning & Delivery Pipeline

1. **Non-focus-stealing clicking:** Runs on X11/XWayland (`GDK_BACKEND=x11`) with `_NET_WM_STATE_ABOVE` + `_NET_WM_STATE_STICKY`, `WM_HINTS.input=0`, `WM_TAKE_FOCUS` stripped, and `_NET_WM_USER_TIME=0`.
2. **Zero-clipboard atomic insertion (`c/emocon_ibus.c`):**
   - **Primary (GNOME Wayland, < 3ms):** Calls `Emocon.Bridge.InsertTextV2(text)` over a cached `GDBusConnection` → Mutter's `Clutter.InputMethod.commit(text)` inserts the full UTF-8 string atomically with zero engine switch.
   - **Fallback (XWayland / non-bridge):** In-process `IBusEngine` (`emocon-commit`) with `IBUS_ADDRESS` auto-discovered from `~/.config/ibus/bus/*-unix-$WAYLAND_DISPLAY`, cached previous engine, 200ms engine restore / 1.5s stale-queue expiry, and `emocon_ibus_has_pending()` drain guard so `Enter`-close hides Emocon before committing and never aborts pending async commits.
   - **GNOME Wayland with no global IBus engine:** For XWayland clients, `resolve_no_global_engine_fallback()` uses the active GNOME IBus source or matches the XKB layout and variant against registered engines for restoration. When GNOME sources are absent, it checks for a single `XKB_DEFAULT_LAYOUT` and corresponding `XKB_DEFAULT_VARIANT`.
3. **Native clipboard paste for images, multiline text & large (>2 KB) blobs:**
   - Copies the payload into `GdkClipboard` (suppressing self-reingest; optionally stripped to clean plain text via `src/markdown.blood` on `Alt+Enter`/`Alt+Click` or when enabled in Settings) and calls the dedicated D-Bus method `Emocon.Bridge.PasteClipboardForTarget()` on GNOME Wayland (Mutter virtual keyboard `Ctrl+V`, or `Ctrl+Shift+V` when a terminal window is focused), `SendInput` `Ctrl+V` on Windows, or `CGEvent` `Cmd+V` on macOS (experimental opt-in). On non-bridge desktops, briefly withdraws and remaps Emocon with `input=false` so keyboard focus returns directly to the target app for manual `Ctrl+V`.
4. **Authoritative multi-monitor placement (`c/emocon_placement.c` + `bridge_impl.js`):**
   - Computes target `(x, y)` for `Near cursor`, `Last position`, or `Always center`, writes `~/.config/emocon/next_pos.json`, and lets Mutter's `window.move_frame(false, x, y)` place the window across monitors without XWayland override.

## Planned for a Future Release

- **Native Blood GPU host (`pkg/ui`):** Replace the C11 GTK4/Cairo host with Blood's built-in `pkg/ui` (`WindowKind.FloatingPanel`, `pkg/image`, `pkg/http`/`pkg/tls`) once Blood adds Linux color emoji rendering (`FT_LOAD_COLOR` / BGRA) and Linux `ui.desktop` portal/MIME clipboard support.

## Identity & Clean-Room Rules

| Property | Value |
|---|---|
| Display name | Emocon |
| Application / D-Bus ID | `io.github.reneromero08.Emocon` / `io.github.reneromero08.Emocon.Bridge` |
| GNOME extension UUID | `emocon-bridge@emocon` |
| Config / cache directories | `~/.config/emocon/`, `~/.cache/emocon/clip/` |
| Native binary | `./emocon-blood` |
| Assets | `assets/emocon.svg`, `assets/emocon-symbolic.svg`, `assets/style.css` |

- Emoji dataset built via `./emocon-blood --build-data` from Unicode `data/emoji-test.txt` (Emoji 17.0) enriched with system CLDR English annotations (`/usr/share/ibus/dicts/emoji-en.dict`) and filtered with Pango no-fallback glyph verification for 0 tofu.
