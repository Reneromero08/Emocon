# Emocon — Design & Architecture

## Visual System

Emocon uses a compact, resizable **360×400 px** (minimum `320×340 px`) undecorated floating panel with symmetric **Dark** and **Light** themes (plus live **System** tracking via `Adw.StyleManager`).

| Token | Dark Theme | Light Theme | Purpose |
|---|---|---|---|
| Panel background | `#000000` | `#ffffff` | Primary panel canvas |
| Panel outline | `1px solid #0d0d0d` | `1px solid #f2f2f2` | Subtle 5% border |
| Elevated surface | `#0d0d0d` / `#111111` | `#f0f0f0` / `#f2f2f2` | Search input, tiles, settings cards, action sheet |
| Hover surface | `rgba(255, 255, 255, 0.09)` | `rgba(0, 0, 0, 0.06)` | Cell, tab, and button hover state |
| Accent | `#4cc2ff` | `#0078d4` | Active tab/category indicator, focus underline, click flash |
| Primary text | `#f5f5f5` | `#111111` | Title, active tabs, glyphs |
| Secondary text | `#9a9a9a` | `#666666` | Inactive tabs, chips, subtitles, placeholder |
| Panel radius | `10px` | `10px` | Outer window and panel card |

## Layout Structure

```text
┌────────────────────────────────────────┐
│ Emocon                           ⚙  ×  │  Draggable Gtk.WindowHandle + Settings/Close
├────────────────────────────────────────┤
│  ☺ Emoji    ;-) Kaomoji    %° Symbols  │  Persistent top navigation bar
├────────────────────────────────────────┤
│  ☺   👥   🎁   🍕   🚗   ♡             │  Per-tab inner category bar
├────────────────────────────────────────┤
│  🔍 Search emojis                      │  Click-to-focus cross-tab search
├────────────────────────────────────────┤
│  Pinned                                │  Optional pinned favorites (mixed)
│  Recently used               [Less ▴]  │  Systemic 6-col uniform-height mixed grid
│  [(ノω< °)ノ))☆.。] [(⊙_⊙)?]   😚      │  1/2/3-col spans, 44px uniform height
│  ────────────────────────────────────  │
│  Smiley faces and animals              │  Regular emoji grid (in-place recents update)
│  😀  😃  😄  😁  😆  😅                │
├────────────────────────────────────────┤
│  Right-click to pin, tag, or pick  /// │  1-line hover footer + corner resize grip
└────────────────────────────────────────┘
```

### Modular Pages & Components

- **`EmojiPage`** (`emocon/pages/emoji_page.py`):
  - **Unified front view:** **Pinned** (when non-empty) + **Recently used** (mixed emojis, kaomoji, symbols in a homogeneous 6-column `44px`-tall grid with 1/2/3-col spans based on visual width) directly above **Smiley faces and animals**.
  - **Scroll-locked updates:** Clicking an item swaps only the Recents section in-place without resetting scroll position.
  - **Cross-tab unified search:** Typing in Search on the front page ranks custom tags #1, then matching Emojis, followed by matching **Kaomoji** (including custom snippets) and **Symbols**.
  - **Skin tones:** All 330/330 tone-capable Emoji 17.0 bases supported in-place.
- **`KaomojiPage` & `SymbolsPage`** (`kaomoji_page.py`, `symbols_page.py` via `text_page.py`):
  - Scrollable category chip bars, live search, responsive column reflow on resize, and **`+ Add`** custom kaomoji/snippets with optional tags on Kaomoji.
- **`ActionSheet`** (`emocon/action_sheet.py`):
  - Docked bottom sheet (no X11 popups) for right-click Pin/Unpin, one-off 6-tone quick pick, custom search tags, and adding/deleting custom snippets.
- **`SettingsPage`** (`emocon/pages/settings_page.py`):
  - **Appearance** (`Dark | Light | System`), **Window placement** (`Near cursor`, `Last position`, `Always center`), **Behavior** (`Expand recently used`, `Recently used amount` `12|24|36|48`, `Close after picking`, `Keep on top`), **Default skin tone**, **Export/Import backup**, **Clear recents**, and **Reset window**.
- **`HotReloader`** (`emocon/hot_reload.py`):
  - Live in-place CSS reload on `style.css` edits and clean auto-restart on `.py` edits.

## Focus, Positioning & Delivery Pipeline

1. **Non-focus-stealing clicking:** Runs on X11/Xwayland (`GDK_BACKEND=x11`) with `_NET_WM_STATE_ABOVE` + `_NET_WM_STATE_STICKY`, `WM_HINTS.input=0`, `WM_TAKE_FOCUS` stripped, and `_NET_WM_USER_TIME=0`.
2. **Zero-clipboard, zero-logout atomic insertion (`emocon/delivery.py`):**
   - **Primary:** In-process `IBus.Engine` (`emocon/ibus_commit.py`, `emocon-commit`) resolving `IBUS_ADDRESS` from `~/.config/ibus/bus/*-unix-$WAYLAND_DISPLAY`, committing full UTF-8 strings atomically via `commit_text()` and restoring `xkb:us::eng`.
   - **Secondary (GNOME Shell):** Hot-reloadable D-Bus bridge `emocon-bridge@reneshizzle` (`extension.js` loader + `bridge_impl.js` dynamic import) providing `FocusLastWindow()`, `GetPointerMonitor()`, and `Clutter.InputMethod.commit()`.
   - **Fallback:** Persistent `/dev/uinput` virtual keyboard (`emocon/uinput_kbd.py`).
3. **Multi-monitor placement & resize (`emocon/placement.py`):**
   - Uses `Gdk.Display.get_monitors()` + bridge pointer/monitor query; persists `window_x/y/w/h` in `~/.config/emocon/config.json`; double-clicking the corner resize grip resets to `360×400`.

## Planned for a Future Release

- **GIF tab:** Live GIF search (Tenor/Klipy) with direct paste/insert.
- **Clipboard History tab:** Background clipboard capture with pin, delete, and Clear all.
- **Desktop launcher & global hotkey toggle:** Single-instance `Super+.` / `Super+;` toggle.

## Identity & Clean-Room Rules

| Property | Value |
|---|---|
| Display name | Emocon |
| Application ID | `io.github.reneshizzle.Emocon` |
| Config directory | `~/.config/emocon/` |
| Entry point | `emocon.py` |

- Zero third-party picker code, identifiers, assets, or namespaces in Python source (enforced by `make check`).
- Emoji dataset generated from Unicode `data/emoji-test.txt` + CLDR `data/emoji_keywords.json`.
