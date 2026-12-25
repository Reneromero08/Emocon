# Emocon GIF Menu — Architecture & Design (`feat/gif-menu`)

## 1. Local-First Personal GIF Database (Zero API Signup Required)

Google shut down the public Tenor API v2 on **June 30, 2026**, and both **KLIPY** and **GIPHY** require developer API keys. Emocon therefore treats GIFs as a **first-class, permanent local-first database** that works 100% out of the box with **zero API keys and zero network at cold start**:

| Storage / Source | Role | Location / Format | Auth & Limits |
|---|---|---|---|
| **Local GIF Vault** *(Primary)* | Permanent personal GIF library (never auto-evicted) | `~/.local/share/emocon/gifs/` (`index.json` + content-addressed FNV-1a `<id>.gif` files) | Zero signup, zero network, instant `< 1ms` offline search |
| **Multi-File Import & Drag-and-Drop** | Import any `.gif` from disk | `+ Add` sheet file picker or drop `.gif` files directly onto Emocon (`GtkDropTarget`) | Validates `GIF87a`/`GIF89a` header + <= 25 MB |
| **Direct `.gif` URL Download** | Save any web `.gif` into your vault | `+ Add` sheet -> paste `http(s)://...` URL (streaming `libsoup-3.0`, 25 MB cap) | Saves locally + remembers `source_url` for optional URL embeds |
| **Smart Browser & Clipboard Auto-Capture** | Auto-save copied GIFs from browsers & apps | Raw `image/gif` stream, browser `text/html` `<img src="...gif">`, or direct `.gif` URLs -> vault under `Clipboard` category | Streams <= 25 MB to disk; preserves animation (never flattened to static PNG) & auto-tags with active search query |
| **Optional Online Search (KLIPY v2 / GIPHY v1)** | Optional discovery tab | Enabled *only* if a user enters an API key in Settings -> GIFs | **Online** chip is hidden and zero HTTP calls occur when blank |

## 2. Animated File Placement Without Clobbering Your Clipboard

Naive `gdk_clipboard_set_texture()` flattens animated GIFs into a static first-frame PNG, and Wayland/X11/Win32/macOS have no OS-level "insert animated file at cursor" text protocol. Emocon solves this with three complementary delivery modes:

1. **Animated File Paste + Auto-Restore Clipboard *(Default)*:**
   - Places a **`GdkContentProvider` union** carrying BOTH `G_TYPE_FILE` (`text/uri-list` -> `file:///.../<id>.gif`) and raw `"image/gif"` bytes (`GBytes`) onto the clipboard.
   - Snapshots the user's prior text or image clipboard asynchronously beforehand, triggers native paste (`PasteClipboard()` via GNOME Wayland bridge, Win32 `SendInput`, or macOS `CGEvent`), and **automatically restores the prior clipboard after 450ms** when automated paste fired (deferring quit until restore completes, preserving the original snapshot across consecutive picks, and cancelling restore if the user copies something new externally; on plain X11 without auto-paste, leaves the GIF ready for manual `Ctrl+V`).
2. **Zero-Clipboard Drag-and-Drop (`GtkDragSource`):**
   - Drag any GIF tile directly into Discord, Slack, Chrome, Telegram, Signal, Gmail, or GitHub — 100% pure file placement without touching the clipboard at all.
3. **Optional Direct URL Insert (`InsertTextV2`):**
   - For GIFs downloaded from a URL (`source_url` recorded), users can switch default click action to **Insert URL** in Settings or click **Insert URL** in the right-click Action Sheet for zero-clipboard link embeds.

## 3. UI & Playback (360×400 Governance-Compliant, 0.0% Idle CPU)

- **5 Top Tabs:** `Emoji | Kaomoji | Symbols | GIFs | Snippets` (`Ctrl+1..5` / `Ctrl+Tab`), verified `<= 360×400` across Compact/Normal/Large densities and Dark/Light themes.
- **Category Chips:** `All | Favorites | [Trash] | [Online] | Reactions | Hype | Memes | Code | Custom` + any user-created categories (`Ctrl+Shift+←/→`).
- **2-Column Aspect-Preserving Masonry Grid:**
  - `src/layout.blood` computes responsive columns (2 at `360px`, 3–4 when wider) and clamps tile heights to `[64, 152]px` (`can-shrink = TRUE` so wide GIFs never stretch the window).
  - Compact per-tile footer bar with ellipsized title, **Pin/Favorite** star, and **Move to Trash** icon (25-item Trash with Restore, Empty, and `Ctrl+Z`/`Ctrl+Y` Undo/Redo).
  - Right-click Action Sheet: **Paste file**, **Insert URL** (when available), **Open** (Flatpak-safe XDG `OpenURI.OpenFile`), **★ Pin/Unpin**, **Trash**, plus editable **Title / Category / Search tags**.
- **`EmoconGifPaintable` (`c/emocon_gif.c`):**
  - Custom `GdkPaintable` wrapping `GdkPixbufAnimationIter` — decodes only the active frame on demand.
  - **True Lazy Load & Idle Unload:** Stores only file path & cached dimensions at view-build time; opens/decodes `GdkPixbufAnimation` only when entering the viewport and releases textures, iterator, and animation completely when scrolled offscreen, switching tabs, opening Settings/Shortcuts, or hiding Emocon in background mode (`SIGUSR1`) → **0.0% idle CPU & minimal RAM**.
  - Optional Settings switch: **Tile animation** (`Visible` vs `Hover only`).

## 4. Module Layout

- `src/gif.blood` — Permanent vault index (`index.json`, preserving saved files if missing/corrupt), pure-Blood `GIF87a`/`GIF89a` header & LE dimension parser, content-addressed dedup/tag merge, smart browser HTML/URL GIF extraction, 25-item Trash with active-file overflow guard, orphan pruning, ranked/fuzzy/frecency offline search, optional KLIPY v2 / GIPHY v1 URL builders & JSON parsers.
- `c/emocon_gif.c` — Lazy `EmoconGifPaintable`, bounded async streaming I/O, viewport/hover playback culling, `GdkContentProvider` union paste + safe async clipboard snapshot/restore, `GtkDragSource`/`GtkDropTarget`, keyboard-navigable online results, and lazy `libsoup-3.0` URL downloader.
- `src/bridge.blood`, `src/config.blood`, `src/layout.blood` — `GIF_*` & smart clipboard HTML/URL host protocol commands, unified Emoji-tab search including top 6 saved GIFs, GIF settings sanitization, masonry math.
- `src/tests.blood` & `src/verify_ui.blood` — Offline GIF parser/vault/recovery/browser-capture/trash/protocol/mock-JSON tests + Xvfb live multi-frame animated GIF pixel-diff verification, sheet, trash & Light+Large `360×400` geometry verification.
