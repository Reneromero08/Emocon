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

- **In-memory Blood core (`src/`)**
  - `main.blood` and `bridge.blood` load the catalog, configuration, clipboard index and GIF Vault index. The main loop pumps GTK through `emocon_host_pump()` and dispatches queued TSV commands against in-memory state. Index recovery and mutations can recheck disk state.
  - `catalog.blood` and `search.blood` build skin-tone maps with and without FE0F, cache the catalog with an eight-byte checksum and rank results with ASCII bitmasks, fuzzy matching, multiword search and frecency.
  - `gif.blood` and `clipboard.blood` manage the [GIF Vault](GIF_DESIGN.md) and disk-backed text and image clips. They keep separate indexes and separate Trash lists of up to 25 entries each. Snippet Trash lives in the config and also holds up to 25 entries.
  - `config.blood` handles config sanitization and backups. `layout.blood` computes density-aware columns, masonry and placement. `markdown.blood` cleans plain text. `system.blood` manages launchers, desktop shortcuts and the GNOME Shell bridge.
  - `build_data.blood` generates the catalog. `repo_check.blood` checks C safety, repository hygiene and cross-platform symbol parity. `make test-ui` runs `verify_ui.blood` on isolated Xvfb with a private `XDG_RUNTIME_DIR` and `EMOCON_NO_DELIVER=1`. `tests.blood` covers unit, protocol and font behavior.
- **Modular C11 GTK4 host & platform backends (`c/`)**
  - `emocon_host.c`: Progressive chunked grid, GIF masonry, snippet/clipboard/image/trash cards, scaled & cached PNG thumbnails, clipboard monitor (skipping password-manager concealed MIME types), debounced editor monitor, 2s deferred background idle trim (`malloc_trim`), 3-step `Esc`, keyboard navigation, and Blood FFI loop.
  - `emocon_gif.c` handles viewport-based animation, animated file paste, asynchronous clipboard snapshots and restores, drag and drop and bounded streaming downloads with `libsoup-3.0`.
  - `emocon_placement.c`: GDK/X11 monitor/pointer queries, window positioning, and geometry persistence (delegating placement policy & `next_pos.json` to Blood).
  - `emocon_draw.c`: All Cairo vector icons, hover-expanding overlay scrollbar, and Pango no-fallback unknown-glyph probe.
  - `emocon_sheet.c` owns the docked action, Quick Look and template sheets and the full-pane note editor. The editor is a separate page of the main stack.
  - `emocon_settings.c` builds four Settings tabs on demand. **General**, **GIFs & Clips**, **System** and **Shortcuts** share the picker’s size constraints.
  - `emocon_ibus.c`, `emocon_x11.c` & `emocon_wayland_vk.c` (Linux), `emocon_platform_win32.c` (Windows), `emocon_platform_macos.c` (macOS): Cross-OS insertion, paste, focus handoff, and window hint backends.

## Snips, Clipboard & Host Protocol

`src/snips_meta.blood` separates free text and `#tag` terms from `is:img`, `is:pinned`, `is:archived`, `is:url` and `is:code`. Cards use URL and code heuristics, line counts, image dimensions and relative ages. New and rebuilt text clips cache a classification from the complete payload. Legacy entries can fall back to the preview.

### Configuration and lifecycle

- Blood orders the Snips tabs as Inbox, Pinned, Clipboard, AI Prompts, Code, Work, Notes, custom and discovered categories, then All. Archive follows when nonempty. Trash appears for deleted items or pending file removals. Inbox joins unfiled snips (`General` or empty) with active clips. All includes every active snip and clip. Search includes Archive across tabs.
- The Snips bar reads `< [categories] > [+]`. GTK creates the `22×22` **+** button once after the right chevron, outside the expanding category strip. Its visibility follows the Snips strip. Rebuilding or scrolling the categories leaves the button in place.
- The strip reserves the selected button’s measured width on each GTK allocation. The chevrons and wheel move the other buttons in whole steps, keeping the selection visible in its accent color. Selecting Inbox restores the left edge. When the row overflows and the last tab is selected, GTK aligns the visible group to the right chevron, including after scrolling, resizing or rebuilding.
- The first section header below search holds **Pause** before the section actions. The header owns the button. A weak reference lets the session countdown update the current header as views change.
- `Config.custom_snip_categories` stores user tabs. The first sanitization maps `Prompts` to `AI Prompts` and `Saved` to `General` in active snips and snippet Trash. It removes the old names from the custom list and sets `snips_tabs_migrated` so users can reuse the names later. Category commands reserve Inbox, All, Pinned, Clipboard, Archive and Trash case-insensitively. Trimmed names must fit into 128 bytes including the terminator.
- `snips_default_tab` accepts `last` (default), `inbox`, `all` and `clipboard`. Last skips Trash and maps General to Inbox. Version 2.1.2 did not store a last tab. A missing tab or an implicit All with Last on first migration opens Inbox. An explicit All default and later selections of All survive restarts.
- `src/clipboard.blood` keeps `ClipIndex.items`, `archive`, `trash` and `pending_evictions` in `clip/index.json`. Copying a duplicate, even from Archive or Trash, promotes it to active history. Captures, edits and restores reset `created_at` and clear `archived_at`. Archiving sets `archived_at`. Maintenance initializes missing timestamps. A clock reading before the timestamp cannot age an item out.
- Startup, ingestion and policy changes apply retention. Unpinned items move to Archive after `clipboard_archive_days` (7) or on overflow beyond `clipboard_limit` (50). Expiry runs from archiving for `clipboard_archive_delete_days` (30). Zero disables the corresponding count or timer. `clipboard_max_bytes` defaults to 262,144,000 bytes (250 MiB). It covers unpinned active payloads first, then archived payloads in list order. Pins and Trash sit outside the budget. Expiry and budget eviction bypass Trash.
- `write_clip_index_staged` records pending evictions before payload removal. A failed directory sync leaves the files in place. A later durable write can retry the pending removals. Missing or damaged indexes and unexpected payloads require reconciliation before destructive pruning. Clearing active history preserves pins, Archive and Trash.
- On Linux, `--private-copy` requires a running instance. D-Bus `Activate("private_copy")` cancels pending capture reads and GIF clipboard restoration, then arms a five-second skip before calling `CopySelection()`. GNOME Shell waits up to 350 ms for the modifiers to clear, rechecks the original window and sends `Ctrl+Shift+C` in recognized terminals or `Ctrl+C` elsewhere. Failed dispatch leaves time for a manual copy. Empty offers and suppressed local writes leave the skip armed. The first offer with content consumes it and starts a fixed 500 ms window that also suppresses independent copies. Pause is separate session state.
- GNOME setup enables Private Copy by default unless configured otherwise or given `--no-private-copy-shortcut`. The dedicated slot records the command in `integration.json`. Setup and removal verify the name, binding and command to preserve customized shortcuts.
- Bridge upgrades compare `metadata.json`, `extension.js` and `bridge_impl.js` with recorded, current or known shipped digests. Blood checks the complete `length:fnv1a64` tuple. The portable installer checks per-file SHA-256 values for legacy bundles. Linux CI derives both from release tags through `v2.1.2` and checks one-byte mutations.

### TSV commands in `src/bridge.blood`

Escape tabs, carriage returns, newlines and backslashes within each text field. Split on TSV boundaries before unescaping. For template answers, split the decoded `name=value` at the first `=` so subsequent equals signs remain in the value.

| Command | Contract |
|---|---|
| `SNIP_GET_BODY`, `CLIP_GET_BODY` | Fetch snippet metadata and body by title, or clipboard text by ID with an optional Markdown-cleaning flag. |
| `SNIP_SAVE_INLINE` | Accept old title (empty for new), title, category, comma-separated tags and body. Reject a rename to another active title. New snippets get a unique suffix on collision. Publish the updated config only after persistence succeeds. |
| `SNIP_CAT_ADD`, `SNIP_CAT_RENAME`, `SNIP_CAT_DELETE` | Manage tabs. Rename and delete update active and trashed snips and the remembered tab. Delete reassigns to General and returns Inbox. |
| `SNIPS_SET_LAST_CAT`, `HOTKEY_SET_PRIVATE_COPY` | Persist the selected Snips tab or update the GNOME Private Copy binding. |
| `CLIP_SAVE_SNIP` | Accept ID, title, category, tags and optional move flag. Omitted or 0 keeps the clip. Drag sends 1 for active clips and carries the pin to the snip. Commit any managed PNG and config first, then publish the index with the cache filename in `pending_evictions`. Retire the file after commit, bypassing Archive and Trash. An interrupted move between commits can leave both copies. |
| `UNDO`, `REDO` for a filed clip | Rebuild the original cache entry from the unchanged snip and commit the restored index before removing the snip. Retire only unreferenced managed images. Skip a conflicting capture or edit. Redo checks the active row and repeats the move. |
| `RECAT_SNIP` | Accept title and category. The Inbox drop target and editor pill map to General. |
| `REORDER_SNIP`, `STEP_SNIP` | Drag sends source, destination, after flag and optional tab (defaults to All). Keyboard steps send title, tab and direction. Move only through visible slots within the same pin group. |
| `CLIP_ARCHIVE`, `ARCHIVE_RESTORE` | Move an active clip to Archive, clearing its pin, or return it to active history under the current limits. |
| `ARCHIVE_DELETE`, `ARCHIVE_EMPTY`, `CLIP_MAINTAIN` | Move one archived clip to Trash, purge the archive directly, or run retention checks. |
| `SNIP_TEMPLATE_CHECK` | Return `TEMPLATE_INFO` with built-in and clipboard flags and distinct custom names in first-use order. Return `TEMPLATE_ERR` before opening a form if there are more than 12 distinct custom fields. |
| `SNIP_EXPAND`, `SNIP_EXPAND_CLEAN` | Expand by title with host-supplied clipboard text, local date (`YYYY-MM-DD`), time (`HH:MM`) and answers. Return `SNIP_EXPANDED` with escaped text. If the body passed to the expander or the result exceeds 1 MiB, return `SNIP_EXPAND_ERR`. |

### Templates and asynchronous picks

The scanner in `src/template.blood` trims names and accepts 1–48 ASCII letters, digits, spaces, hyphens or underscores. Lookup ignores ASCII case. `{{date}}`, `{{time}}` and `{{clipboard}}` are built in and do not consume prompt slots. Invalid or nested candidates remain literal during expansion.

`SNIP_EXPAND_CLEAN` protects underscores and spaces in valid names, escaping literal ampersands first. It cleans the Markdown as one document so formatting can span fields, restores the names and then substitutes once. Both `Hi {{_name_}}` and `# **Hello** {{first_name}} {{last_name}}` use the original prompt names. Answers and clipboard text bypass Markdown cleaning and placeholder scanning.

The host caps the escaped expansion command at 1 MiB, including the title and field names. It reads clipboard text asynchronously only for templates that request it. A replacement pick, dismissal or hide invalidates the pending request. The callback finishes the read, checks cancellation before using the owner, then checks the picker generation and visible view. This prevents a late answer from reaching a reopened picker. See the [GTK sizing and interaction checks](UI_GOVERNANCE.md).

## Focus and delivery

1. **Focus on Linux** — When running under X11 or XWayland, the host uses window manager hints to support picking without taking keyboard focus. Search and editable fields can request typing focus.
2. **Direct text insertion**
   - On GNOME Wayland, `InsertTextForTarget(text, targetToken)` verifies the intended window. A native Wayland client can receive a single Mutter input-method commit. A verified XWayland client can fall back to IBus. Emocon stops automatic insertion if it loses the target, encounters a legacy bridge or gets an ambiguous reply.
   - The in-process `emocon-commit` IBus engine schedules restoration after 200 ms. Queued work expires after 1.5 s. `emocon_ibus_has_pending()` prevents Enter-close from interrupting the handoff, and an overlapping restore can force manual paste.
   - Only a “No global engine” response invokes `resolve_no_global_engine_fallback()`. A single GNOME source takes precedence over stale selection data. For multiple sources the most recent configured source or an explicit current index must identify the active one. An IBus source supplies the engine ID directly. An XKB source must match a registered layout and variant. Only absent sources permit a single `XKB_DEFAULT_LAYOUT` and optional `XKB_DEFAULT_VARIANT`. An unresolved restore engine blocks the switch.
3. **Clipboard paste**
   - Images, GIF files and text containing CR, LF or a tab, or exceeding 2,048 bytes, use the clipboard. The host suppresses capture of its own writes. `PasteClipboardForTarget()` sends `Ctrl+V` on GNOME or `Ctrl+Shift+V` in recognized terminals. Windows uses `SendInput`. Supported Wayland virtual keyboards and macOS CoreGraphics are opt-in. Manual paste remains available when automatic delivery fails.
4. **Multi-monitor placement**
   - Computes target `(x, y)` for `Near cursor`, `Last position`, or `Always center`, writes `$XDG_CONFIG_HOME/emocon/next_pos.json`, and lets Mutter's `window.move_frame(false, x, y)` place the window across monitors without XWayland override.

## Planned for a Future Release

- **Native Blood GPU host (`pkg/ui`):** Replace the C11 GTK4/Cairo host with Blood's built-in `pkg/ui` (`WindowKind.FloatingPanel`, `pkg/image`, `pkg/http`/`pkg/tls`) once Blood adds Linux color emoji rendering (`FT_LOAD_COLOR` / BGRA) and Linux `ui.desktop` portal/MIME clipboard support.

## Identity & Clean-Room Rules

| Property | Value |
|---|---|
| Display name | Emocon |
| Application ID | `io.github.reneromero08.Emocon` |
| Session D-Bus names | `io.github.reneromero08.Emocon.Instance` and `io.github.reneromero08.Emocon.Bridge` |
| GNOME extension UUID | `emocon-bridge@emocon` |
| Config / cache directories | `~/.config/emocon/`, `~/.cache/emocon/clip/` |
| Native binary | `./emocon-blood` |
| Assets | `assets/emocon.svg`, `assets/emocon-symbolic.svg`, `assets/style.css` |

- [Catalog generation](data/README.md) uses the bundled Unicode Emoji 18.0 input and English CLDR annotations. Release builds pin Noto Color Emoji v2.051 and use Pango to filter unsupported glyphs, yielding 3,944 entries.
