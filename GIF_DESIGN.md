# Emocon GIF Menu — Research & Architecture Spec (`feat/gif-menu`)

## 1. Provider Strategy (Post-Tenor-Shutdown 2026)

Google shut down the public Tenor API v2 on **June 30, 2026**. Emocon uses a clean, pluggable provider architecture in Blood (`src/gif.blood`) with three backends:

| Provider | Role | API / Storage | Auth & Limits |
|---|---|---|---|
| **KLIPY** (`api.klipy.com/v2`) | Primary online provider | Tenor v2 drop-in (`/v2/search`, `/v2/featured`, `/v2/categories`) returning `nanogif`, `tinygif`, `mediumgif`, `gif` with exact `dims: [w, h]` & byte `size` | Free Partner key (`100 req/hr` test -> unlimited production key); supports user-supplied key override in Settings + optional built-in app key |
| **GIPHY** (`api.giphy.com/v1/gifs`) | Optional secondary provider | `/search`, `/trending` | Free Beta key (`100 req/hr`) or Production key via Settings |
| **Local GIF Vault** (`~/.cache/emocon/gifs/local/`) | Always-on offline library | Permanent user-saved & imported `.gif` files + custom search tags (optional watched folder, e.g. `~/Pictures/GIFs`) | Zero network, zero API key, works offline immediately |

### Privacy & Cold-Start Invariant
- **Zero network requests at startup or on other tabs.** Network calls only fire when the user opens the **GIFs** tab (or explicitly enables online search).
- In-memory 5-minute TTL cache for Trending, Categories, and recent queries so tab switching is `< 1ms` and never burns API quota.

## 2. Smart Dual-Mode Delivery (Animated Everywhere)

Naive `gdk_clipboard_set_texture()` flattens animated GIFs into a static first-frame PNG. Emocon solves cross-app GIF pasting with two clean modes:

1. **Animated GIF File Paste (Default — works everywhere):**
   - Downloads/serves the cached `.gif` file from `~/.cache/emocon/gifs/full/<id>.gif`.
   - Sets a **`GdkContentProvider` union** carrying BOTH:
     - `G_TYPE_FILE` (`text/uri-list` -> `file:///.../<id>.gif`), and
     - Raw `"image/gif"` bytes (`GBytes`).
   - Triggers native OS paste via `emocon_bridge_paste_clipboard()` (dedicated GNOME Wayland D-Bus `PasteClipboard()`, Win32 `SendInput`, macOS `CGEvent` `Cmd+V`, or X11 withdraw+remap fallback).
   - Preserves true multi-frame animation in Discord, Slack, Telegram, Signal, WhatsApp Web, browsers, Gmail, Notion, and GitHub.
2. **Direct URL Insert (Zero-Upload Embed Mode):**
   - Inserts the direct CDN `.gif` URL via Emocon's zero-clipboard atomic text insertion (`emocon_deliver_text`) — instant inline unfurl in Discord/Slack/Matrix without hitting attachment upload caps.
3. **Configurable Default + One-Click Alternate:**
   - Settings toggle: **Default GIF action** (`Paste animated GIF` vs `Insert GIF URL`).
   - Right-click Action Sheet exposes **Paste GIF file**, **Insert GIF URL**, **Copy URL**, **★ Favorite / Pin**, **Save to Local Vault**, **Custom Tags**, and **Open in viewer**.
   - **Drag-and-drop (`GtkDragSource`):** Drag any GIF tile straight into Discord, Slack, Chrome, or Figma; drop `.gif` files onto Emocon to import into the Local Vault.

## 3. UI & Layout (360×400 Governance-Compliant)

- **5 Top Tabs:** `Emoji | Kaomoji | Symbols | GIFs | Snippets` (tightened tab padding verified `<= 360px` across Compact/Normal/Large densities and Dark/Light themes in `--verify-ui`).
- **Quick-Reaction Chip Bar:** `Trending | Favorites | Local | Laugh | Applause | Yes | No | Mind Blown | Facepalm | Popcorn | Heart | Sad` (wheel-scrollable + `Ctrl+Shift+←/→`).
- **True 2-Column Aspect-Preserving Masonry Grid:**
  - Computes column count from panel width in `src/layout.blood` (2 cols at 360px -> `~163px` per tile; 3–4 cols when resized wider).
  - Pre-allocates exact tile height from API `dims: [w, h]` (`clamp(col_w * h / w, 64, 180)`) with a subtle rounded shimmer placeholder so the grid has **zero layout shift** while thumbnails stream in.
  - Infinite-scroll pagination via KLIPY `next` cursor token when scrolling near the bottom.
  - Full keyboard flow: `Ctrl+Arrows` spatial navigation across masonry tiles, `Enter` to insert/paste, `Shift+Enter` to invert close-on-pick, `Right-click` for Action Sheet.

## 4. Silky-Smooth Playback with 0% Idle CPU & Tiny RAM

- **Async Networking (`libsoup-3.0`):** Already present on Linux (`libsoup-3.0-dev`), Windows MSYS2 (`mingw-w64-ucrt-x86_64-libsoup3`), and macOS Homebrew (`libsoup`). Integrates natively into GLib's `GMainContext` (HTTP/2 connection pooling, zero threads, instant `GCancellable` abort when query changes).
- **Custom Lightweight `EmoconGifPaintable` (`c/emocon_gif.c`):**
  - Implements `GdkPaintable` directly over `GdkPixbufAnimation` + `GdkPixbufAnimationIter` (zero GStreamer pipeline overhead; `gdk-pixbuf-2.0` is already linked on all 3 OSes).
  - Decodes only the active frame into a `GdkTexture` on demand and invalidates contents on frame delay (clamping malformed `0ms` delays to `100ms`).
  - **Strict Visibility & Idle Culling:**
    - Pauses and releases frame textures when scrolled outside the `GtkScrolledWindow` viewport, when switching away from the `GIFs` tab, or when Emocon hides in background mode (`SIGUSR1`) → **0.0% idle CPU**.
    - Optional Settings switch: **Animate GIFs** (`Visible` vs `Hover / Selected only`).
- **Bounded Disk Cache (`~/.cache/emocon/gifs/`):**
  - `thumbs/` (LRU-capped 50 MB for `nanogif`/`tinygif` previews)
  - `full/` (LRU-capped 50 MB for picked full-size `.gif` files)
  - `local/` (unbounded user-saved & imported GIFs, never auto-evicted)

## 5. Planned Module Layout

- `src/gif.blood` — Provider request URL builders (KLIPY v2 / GIPHY), JSON response parsers, in-memory TTL query cache, favorites/recents/local vault index, LRU disk cache eviction.
- `c/emocon_gif.c` — Async `libsoup-3.0` fetch queue with `GCancellable`, `EmoconGifPaintable` (`GdkPaintable`), viewport visibility culling, `GdkContentProvider` union (`GFile` + `image/gif`) paste + drag-and-drop.
- `src/bridge.blood`, `src/config.blood`, `src/layout.blood` — `GIF_*` host protocol commands, GIF settings (`gif_provider`, `gif_api_key`, `gif_paste_mode`, `gif_animate_mode`, `gif_content_filter`, `favorite_gifs`, `local_gifs`), masonry column math.
- `src/tests.blood` & `src/verify_ui.blood` — Offline mock-JSON parser/cache/LRU/favorites/local-vault tests + Xvfb `360×400` geometry/tab/masonry/sheet verification (with zero live internet required in CI!).
