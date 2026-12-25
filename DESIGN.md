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
│  Emoji   Kaomoji   Symbols   Snippets  │  4 persistent top tabs (bold accent active, no bar)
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

### 100% Blood + Modular C11 Architecture

- **In-memory Blood core (`src/`):**
  - `main.blood`, `bridge.blood`: Loads `data/emoji.json` (3,943 rendered emojis + 5,594 CLDR annotations), `data/windows_panels.json` (470 kaomojis + 1,273 symbols), `~/.config/emocon/config.json`, and `~/.cache/emocon/clip/index.json` **once** at startup; pumps GTK via `emocon_host_pump()` (0% idle CPU) and dispatches queued TSV commands directly against RAM state in < 0.2ms.
  - `clipboard.blood`: Content-addressed (FNV-1a 64-bit) disk-backed clipboard history for untruncated text & PNG images with bounded <= 122-byte RAM previews, 50 MB unpinned cache budget, pinning, 25-item Trash, orphan crash-recovery pruning, and live editor re-ID + working-copy cleanup.
  - `config.blood`, `catalog.blood`, `search.blood`, `layout.blood`: Config sanitization & atomic saves, FE0F-aware skin-tone resolution, case-insensitive / multi-word / fuzzy / frecency ranked search, density-aware column layout, and multi-monitor axis clamping.
  - `build_data.blood`, `verify_ui.blood`, `tests.blood`: Pure Blood catalog generator (`--build-data`), 22-check Xvfb UI/geometry verifier (`--verify-ui`), and 9 unit/protocol/0-tofu font test suites.
- **Modular C11 GTK4 host & platform backends (`c/`):**
  - `emocon_host.c`: Main grid, snippet/clipboard/image/trash cards, clipboard monitor (skipping password-manager concealed MIME types), debounced + mtime-checked editor file monitor, 3-step `Esc`, keyboard navigation, and Blood FFI loop.
  - `emocon_placement.c`: Multi-monitor GDK/X11/Mutter placement, `next_pos.json` handoff, and geometry persistence.
  - `emocon_draw.c`: All Cairo vector icons (gear, close, back arrow, chevrons, 6 emoji categories, pin/edit/view/save/trash/undo/redo, tone swatches, resize grip), hover-expanding overlay scrollbar, and Pango no-fallback unknown-glyph probe.
  - `emocon_sheet.c`: Docked slide-up right-click Action Sheet (Pin/Unpin, 6 one-off skin tones, custom search tags, snippet creator, metadata editor, save clipboard item as named snippet).
  - `emocon_settings.c`: Settings and integrated Shortcuts views (Appearance, Density, Accent, Placement, Behavior, Clipboard toggles, Default skin tone, `Super+.` / `Super+;` toggle + background mode, Export/Import backup, Clear recents/clipboard, Reset window).
  - `emocon_ibus.c` & `emocon_x11.c` (Linux), `emocon_platform_win32.c` (Windows), `emocon_platform_macos.c` (macOS): Cross-OS insertion, paste, focus handoff, and window hint backends.

## Focus, Positioning & Delivery Pipeline

1. **Non-focus-stealing clicking:** Runs on X11/XWayland (`GDK_BACKEND=x11`) with `_NET_WM_STATE_ABOVE` + `_NET_WM_STATE_STICKY`, `WM_HINTS.input=0`, `WM_TAKE_FOCUS` stripped, and `_NET_WM_USER_TIME=0`.
2. **Zero-clipboard atomic insertion (`c/emocon_ibus.c`):**
   - **Primary (GNOME Wayland, < 3ms):** Calls `Emocon.Bridge.InsertTextV2(text)` over a cached `GDBusConnection` → Mutter's `Clutter.InputMethod.commit(text)` inserts the full UTF-8 string atomically with zero engine switch.
   - **Fallback (XWayland / non-bridge):** In-process `IBusEngine` (`emocon-commit`) with `IBUS_ADDRESS` auto-discovered from `~/.config/ibus/bus/*-unix-$WAYLAND_DISPLAY`, cached previous engine, and 400ms warm keep-alive.
3. **Native clipboard paste for images & large (>2 KB) blobs:**
   - Copies the payload into `GdkClipboard` (suppressing self-reingest) and calls the dedicated D-Bus method `Emocon.Bridge.PasteClipboard()` on GNOME Wayland (Mutter virtual keyboard `Ctrl+V`), `SendInput` `Ctrl+V` on Windows, or `CGEvent` `Cmd+V` on macOS. On plain X11 without the Wayland bridge, briefly withdraws and remaps Emocon with `input=false` so keyboard focus returns directly to the target app for manual `Ctrl+V`.
4. **Authoritative multi-monitor placement (`c/emocon_placement.c` + `bridge_impl.js`):**
   - Computes target `(x, y)` for `Near cursor`, `Last position`, or `Always center`, writes `~/.config/emocon/next_pos.json`, and lets Mutter's `window.move_frame(false, x, y)` place the window across monitors without XWayland override.

## Planned for a Future Release

- **Rune GPU host (`rune` branch):** Bring the experimental Blood + Rune GPU frontend to full feature and `--verify-ui` parity with `main`.
- **GIF tab:** Optional live GIF search (Tenor/Klipy) with direct paste.

## Identity & Clean-Room Rules

| Property | Value |
|---|---|
| Display name | Emocon |
| Application / D-Bus ID | `io.github.reneromero08.Emocon` / `io.github.reneromero08.Emocon.Bridge` |
| GNOME extension UUID | `emocon-bridge@emocon` |
| Config / cache directories | `~/.config/emocon/`, `~/.cache/emocon/clip/` |
| Native binary | `./emocon-blood` |
| Assets | `assets/emocon.svg`, `assets/style.css` |

- Emoji dataset built via `./emocon-blood --build-data` from Unicode `data/emoji-test.txt` (Emoji 17.0) enriched with system CLDR English annotations (`/usr/share/ibus/dicts/emoji-en.dict`) and filtered with Pango no-fallback glyph verification for 0 tofu.
