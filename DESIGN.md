# Emocon — Design & Architecture

## Visual System

Emocon uses a compact, resizable **360×400 px** (minimum `320×340 px`) undecorated floating panel aligned to a strict **14px** horizontal rail, with symmetric **Dark** and **Light** themes (plus live **System** tracking via `AdwStyleManager`).

| Token | Dark Theme | Light Theme | Purpose |
|---|---|---|---|
| Panel background | `#000000` | `#ffffff` | Primary panel canvas |
| Panel outline | `1px solid #0d0d0d` | `1px solid #f2f2f2` | Subtle 5% border |
| Elevated surface | `#0d0d0d` / `#111111` | `#f0f0f0` / `#f2f2f2` | Search input, tiles, settings cards, action sheet |
| Hover surface | `rgba(255, 255, 255, 0.09)` | `rgba(0, 0, 0, 0.06)` | Cell, tab, and button hover state |
| Accent | `#4cc2ff` | `#0078d4` | Active tab/category underline, focus ring, scrollbar drag, click flash |
| Primary text | `#f5f5f5` | `#111111` | Title, active tabs, glyphs |
| Secondary text | `#8c8c8c` | `#666666` | Inactive tabs, chips, subtitles, placeholder |
| Panel / tile radius | `10px` / `8px` | `10px` / `8px` | Outer panel / uniform grid tiles & 32px settings buttons |

## Layout Structure

```text
┌────────────────────────────────────────┐
│ Emocon                           ⚙  ×  │  Draggable GtkWindowHandle + 16×16 Cairo icons
├────────────────────────────────────────┤
│     Emoji       Kaomoji      Symbols   │  Persistent top nav (GtkOverlay centered + 2px bar)
├────────────────────────────────────────┤
│   ☺    👤    ★    ☕    🌐    ♡        │  6 uniform 16×16 Cairo category icons (or chip bar)
├────────────────────────────────────────┤
│  🔍 Search emojis, kaomoji, symbols  ✕ │  35ms debounced search + dynamic clear icon
├────────────────────────────────────────┤
│  Pinned                                │  Optional pinned favorites (mixed)
│  Recently used               [Less ▴]  │  Uniform 44px-tall 8px-radius 6-col mixed cards
│  [ 😀 ][ 😂 ][ 🔥 ][ 👍 ][ ❤️ ][ 😍 ]  │  1/2/3-col spans based on visual width
│  [  ¯\_(ツ)_/¯  ][ → ][ € ]            │
│  Smiley faces and animals              │  Regular emoji grid (in-place recents scroll lock)
│  😀  😃  😄  😁  😆  😅                │  46×46 cells + Noto Color Emoji fallback
├────────────────────────────────────────┤
│  Right-click for tones, tags & pin /// │  1-line hover footer + corner resize grip
└────────────────────────────────────────┘
```

### Blood + Modular C11 Architecture

- **In-memory Blood event loop (`src/main.blood`, `src/bridge.blood`):**
  - Loads `data/emoji.json` (3,963 emojis + 5,594 CLDR annotations), `data/windows_panels.json` (484 kaomojis + 1,276 symbols), and `~/.config/emocon/config.json` **once** at startup.
  - Pumps GTK via `emocon_host_pump()` (`g_main_context_iteration`, 0% idle CPU) and dispatches queued UI commands (`VIEW`, `RECENTS`, `CHIPS`, `INFO`, `RECENT`, `PIN`, `SET`, `TAGS`, `ADD`, `DEL`, `EXPORT`, `IMPORT`) directly against RAM state in < 0.2ms.
- **Modular C11 GTK4 host (`c/`):**
  - `emocon_host.c`: Main grid, scroll-locked in-place Recents updates, wheel-scrollable chip bar, 35ms debounced search, 3-step `Esc` (`clear search → exit search → close`), and Blood loop hooks.
  - `emocon_placement.c`: Multi-monitor GDK/X11/Mutter placement, `next_pos.json` handoff, and geometry persistence.
  - `emocon_draw.c`: All Cairo vector icons (title gear/close, chevrons, 6 emoji categories, tone swatches, resize grip) and the interactive hover-expanding overlay scrollbar (3px pill at rest → 6.5px on hover/drag inside a 12px hit strip, replacing GTK4's native scrollbar to avoid `pixman_region32_init_rect` warnings).
  - `emocon_sheet.c`: Docked slide-up right-click Action Sheet (Pin/Unpin, 6 one-off skin tones, custom search tags, custom snippet add/delete).
  - `emocon_settings.c`: Unified 32px-button Settings view (Appearance, Window placement, Behavior toggles & recent limit, Default skin tone, Export/Import backup, Clear recents, Reset window).
  - `emocon_ibus.c` & `emocon_x11.c`: Delivery and X11 No-Input hints.

## Focus, Positioning & Delivery Pipeline

1. **Non-focus-stealing clicking:** Runs on X11/XWayland (`GDK_BACKEND=x11`) with `_NET_WM_STATE_ABOVE` + `_NET_WM_STATE_STICKY`, `WM_HINTS.input=0`, `WM_TAKE_FOCUS` stripped, and `_NET_WM_USER_TIME=0`.
2. **Zero-clipboard, zero-logout atomic insertion (`c/emocon_ibus.c`):**
   - **Primary (GNOME Wayland, < 3ms):** Calls `Emocon.Bridge.InsertTextV2(text)` over a cached `GDBusConnection` → Mutter's `Clutter.InputMethod.commit(text)` inserts the full UTF-8 string atomically with zero engine switch.
   - **Fallback (XWayland / non-bridge):** In-process `IBusEngine` (`emocon-commit`) with `IBUS_ADDRESS` auto-discovered from `~/.config/ibus/bus/*-unix-$WAYLAND_DISPLAY`, cached previous engine, and 400ms warm keep-alive for rapid multi-picks.
3. **Authoritative multi-monitor placement (`c/emocon_host.c` + `bridge_impl.js`):**
   - Computes target `(x, y)` for `Near cursor`, `Last position`, or `Always center` (prioritizing the last closed screen via `gdk_display_get_monitors()`), writes `~/.config/emocon/next_pos.json`, and lets Mutter's `window.move_frame(false, x, y)` place the window across monitors without XWayland override.

## Planned for a Future Release

- **GIF tab:** Live GIF search (Tenor/Klipy) with direct insert.
- **Clipboard History tab:** Background clipboard capture with pin, delete, and Clear all.
- **Desktop launcher & global hotkey toggle:** Single-instance `Super+.` / `Super+;` toggle.

## Identity & Clean-Room Rules

| Property | Value |
|---|---|
| Display name | Emocon |
| Config directory | `~/.config/emocon/` |
| Native binary | `./emocon-blood` |
| Assets | `assets/emocon.svg`, `assets/style.css` |

- Emoji dataset built from Unicode `data/emoji-test.txt` (Emoji 17.0) enriched with system CLDR English annotations (`/usr/share/ibus/dicts/emoji-en.dict`).
