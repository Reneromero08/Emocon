# Emocon — Design & Architecture

## Visual System

Emocon uses a compact **360×400 px** undecorated, non-resizable floating panel with a pure black palette designed to sit unobtrusively over dark workspaces without harsh chrome.

| Token | Value | Purpose |
|---|---|---|
| Panel background | `#000000` | Primary panel canvas |
| Panel outline | `1px solid #0d0d0d` | Subtle 5% light-black border |
| Elevated surface | `#111111` / `#161616` | Search input, Kaomoji/Symbol cards, focused input |
| Hover surface | `rgba(255, 255, 255, 0.08)` | Cell, tab, and button hover state |
| Accent | `#4cc2ff` | Active tab/category indicator, search focus underline, click flash |
| Primary text | `#f5f5f5` / `#e8e8e8` | Title, active tabs, cell glyphs |
| Secondary text | `#9a9a9a` / `#b8b8b8` | Inactive tabs, category chips, placeholder |
| Panel radius | `10px` | Outer window and panel card |
| Bottom breathing room | `6px` panel + `8px` stack + `24px` scroll | Prevents bottom rows from clipping against the bottom border |

## Layout Structure

```text
┌────────────────────────────────────────┐
│ Emocon                              ×  │  Draggable Gtk.WindowHandle
├────────────────────────────────────────┤
│  ☺ Emoji    ;-) Kaomoji    %° Symbols  │  Persistent top navigation bar
├────────────────────────────────────────┤
│  ☺   👥   🎁   🍕   🚗   ♡             │  Per-tab inner category bar
├────────────────────────────────────────┤
│  🔍 Search emojis                      │  Click-to-focus search (Emoji tab)
├────────────────────────────────────────┤
│  Recently used               [Less ▴]  │  Auto-expanding recents (up to 48)
│  🚀  😊  😂  🤣  ❤️  😍                │
│  ────────────────────────────────────  │
│  Smiley faces and animals              │  Regular emoji grid (cached/cat)
│  😀  😃  😄  😁  😆  😅                │
│  ...                                   │  24px bottom scroll padding
└────────────────────────────────────────┘
```

### Page Modules (`emocon/pages/`)

- **`EmojiPage`** (`emoji_page.py`):
  - **Inner bar:** 6 category icons (`Smiley faces and animals`, `People`, `Celebrations and objects`, `Food and plants`, `Transportation and places`, `Symbols`).
  - **Unified front view:** On the default category, **Recently used** renders directly above **Smiley faces and animals**. Shows 6 starter defaults until the user inserts their first real emoji, then tracks up to **48** actually-used emojis and automatically expands (with a persisted `Less ▴` / `More (N) ▾` pill once >6).
  - **Skin-tone selector:** 6 circular swatches shown in `People` and in any search query returning tone-capable emojis. Updates visible cells in-place and maps all 330/330 tone-capable bases (including `FE0F`-normalized hands/people and two-person same-tone pairs).
  - **Live search:** Pre-indexed query engine (`emocon/search.py`, ~4 ms average, 45 ms debounce) matching names, CLDR keywords, and multi-word phrases.
- **`KaomojiPage`** (`kaomoji_page.py` via `TextGridPage`):
  - **Inner bar:** Horizontally scrollable category chips with mouse-wheel and arrow-button scrolling (`Recent`, `Classic Ascii Emoticons`, `Happy`, `Greeting`, `Acting cute`, `Sad`, `Angry`, `Surprise/Speechless`).
  - **Grid:** 3 columns (`104×30` cards), 484 entries, instant section jump-scroll.
- **`SymbolsPage`** (`symbols_page.py` via `TextGridPage`):
  - **Inner bar:** Horizontally scrollable category chips (`Recent`, `General punctuation`, `Currency symbols`, `Latin symbols`, `Geometric symbols`, `Math symbols`, `Supplemental symbols`, `Language symbols`).
  - **Grid:** 6 columns (`49×48` cards), 1,276 entries, instant section jump-scroll.

## Focus, Positioning & Delivery Pipeline

1. **Non-focus-stealing launch & clicking:**
   - Emocon runs on X11/Xwayland (`GDK_BACKEND=x11`) with `_NET_WM_STATE_ABOVE` + `_NET_WM_STATE_STICKY`.
   - Before mapping, `x11util.set_accept_input(xid, False)` sets `WM_HINTS.input=0`, strips `WM_TAKE_FOCUS` from `WM_PROTOCOLS`, and sets `_NET_WM_USER_TIME=0` so Mutter classifies the window as ICCCM *No Input*. Clicking any emoji/kaomoji/symbol never steals focus from the user's active Wayland or X11 app.
2. **Click-to-focus Search:**
   - A `Gtk.GestureClick` in `CAPTURE` phase on `search_entry` calls `set_accept_input(xid, True)` (deleting `_NET_WM_USER_TIME=0`), activates the window via `_NET_ACTIVE_WINDOW` + `XSetInputFocus`, and focuses the internal `Gtk.Text` delegate.
   - Selecting an item while searching briefly hides Emocon to return focus to the previous app, inserts the glyph, and re-shows Emocon in No-Input mode. Clicking outside Emocon automatically resets back to No-Input mode.
3. **Insertion pipeline (`emocon/delivery.py`):**
   - **Primary (GNOME Shell):** D-Bus `io.github.reneshizzle.Emocon.Bridge.InsertTextV2` (saves clipboard, pastes with `Ctrl+V` or `Ctrl+Shift+V` for terminals, restores original clipboard).
   - **Direct Wayland fallback:** Persistent `/dev/uinput` virtual keyboard typing Unicode codepoints via IBus `Ctrl+Shift+U` (no clipboard clobbering).
   - **X11 fallback:** Clipboard + `xdotool` (disabled when `WAYLAND_DISPLAY` is set to avoid GNOME Remote Desktop portal prompts).
4. **Window position memory:**
   - First launch opens near the mouse pointer, clamped within screen margins.
   - Dragging the panel saves `window_x` / `window_y` to `~/.config/emocon/config.json` once settled and on close; subsequent launches restore the saved coordinates.

## Planned for a Future Release

- **GIF tab:** Live GIF search (Tenor/Klipy) with direct paste/insert.
- **Clipboard History tab:** Background clipboard capture with pin, delete, and Clear all.

## Identity & Clean-Room Rules

| Property | Value |
|---|---|
| Display name | Emocon |
| Application ID | `io.github.reneshizzle.Emocon` |
| Config directory | `~/.config/emocon/` |
| Entry point | `emocon.py` |

- Zero third-party picker code, identifiers, assets, or namespaces in Python source (enforced by `make check`).
- Emoji dataset generated from Unicode `data/emoji-test.txt` + CLDR `data/emoji_keywords.json` (see `data/README.md`).
