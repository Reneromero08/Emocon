# Emocon GIF Vault

## Storage and import

The GIFs tab searches the local Vault without an account, API key or network connection. On Linux the Vault defaults to `~/.local/share/emocon/gifs/`. It holds `index.json` and content-addressed `<id>.gif` files. The [privacy guide](PRIVACY.md#where-data-is-stored) lists the other storage locations.

| Source | Behavior |
|---|---|
| Local files | Choose one or more files in **+ Add** or drop a file list onto the picker. |
| Direct URL | Paste a direct HTTP or HTTPS GIF URL in **+ Add**. Emocon downloads it with libsoup and records the source URL for later insertion. |
| Raw clipboard GIF | With clipboard history enabled, an `image/gif` offer takes priority over a flattened image. Emocon imports the animation into the Vault under **Clipboard**. |
| Browser image or copied link | **Auto-download copied .gif URLs** is off by default. Enabling it allows downloads from direct links or image sources in clipboard HTML. A browser image can fall back to a static clipboard entry if the GIF cannot be imported. |
| Online results | **Save** and **Save & Pin** import the file. **Copy Link** and **Insert URL** use the link. |

Vault ingestion in `src/gif.blood` checks the `GIF87a` or `GIF89a` signature, nonzero dimensions and a 25 MiB file limit. A duplicate can update metadata and merge tags. A damaged index blocks destructive pruning. Unlisted payloads trigger reconciliation so the rebuild can retain existing metadata.

### Relationship to Snips

- **Pause** and **Private Copy** apply before automatic GIF capture. Private Copy skips the next offer with content within five seconds and suppresses follow-ups for 500 ms. Empty notifications and Emocon’s own suppressed writes leave the skip armed.
- Saved GIFs, including those captured from the clipboard, stay in the Vault independently of the active clipboard limit, Archive timers and shared clipboard byte budget. Clearing unpinned clipboard history leaves them in place.
- GIF Trash holds up to 25 entries and supports restore and empty actions. The Vault guards against removing active payloads when Trash overflows.

## Delivery

**Paste file** is the default. The GTK host in `c/emocon_gif.c` offers a `GFile` and, when readable, raw `image/gif` bytes through a `GdkContentProvider` union. The receiving app decides which format it accepts. The **Copy** action leaves the file on the clipboard for manual paste.

**Preserve clipboard on GIF paste** defaults to on. Emocon can snapshot prior text or an image texture before automated paste. After a successful paste to a verified target it schedules restoration after 450 ms. The timer checks that Emocon still owns the clipboard. A new external copy or Private Copy cancels pending restoration. Consecutive picks can reuse the original snapshot, and request and picker generations prevent stale callbacks from delivering an old selection. When automatic paste fails, the GIF remains available for manual paste.

**Drag out** uses a GTK drag source to offer a saved file to applications that accept file drops, leaving the clipboard unchanged. **Insert URL** in Settings or **URL** on a saved GIF with a source link uses the [text delivery path](DESIGN.md#focus-and-delivery), including its manual fallback.

## Browsing and playback

- **All** and **Favorites** precede the category chips. **Trash** appears for trashed files or pending evictions. **Online** appears with an active provider key. Built-in categories are Reactions, Hype, Memes, Code and Custom.
- The layout code in `src/layout.blood` allocates two masonry columns at 360 px and more at larger widths. It derives tile height from the aspect ratio and clamps it to 64–152 px. Shrinkable pictures keep wide files inside the panel.
- Tiles offer pin and Trash controls. The footer shows details on hover or keyboard focus. Right-click a saved GIF to paste, copy, open, edit its title, category or tags, or use its source URL.
- `EmoconGifPaintable` loads animation data on demand. Playback follows **Tile animation** (**Visible** or **Hover only**). Offscreen tiles can release their textures, iterators and animations. Hiding the picker, switching tabs or opening Settings stops grid playback.

## Optional online search

Choose KLIPY or GIPHY in **Settings → GIFs & Clips**, enter the provider’s key and select **Save & enable**. Unsaved drafts are discarded when leaving the tab. Only the active provider supplies results. Searches in **All** and **Online** can include online matches. An empty query can request featured or trending results on **Online** or in an empty **All** view. Unified Emoji search uses saved GIFs.

`src/bridge.blood` and `src/gif.blood` build paginated KLIPY v2 or GIPHY v1 requests. The in-memory result cache holds up to 64 entries for 15 minutes. Generation checks reject stale results. The separate disk thumbnail cache has pruning limits of 120 files and 64 MiB. Neither limit applies to saved GIFs.

## Verification

`make test` covers GIF parsing, deduplication, recovery, Trash, browser URL extraction, provider response fixtures and cache expiry. [The isolated UI checks](UI_GOVERNANCE.md#isolated-xvfb-checks) use local animated fixtures, compare pixels across frames and check the grid, action sheet, Trash and Light + Large layout. `EMOCON_NO_DELIVER=1` disables real paste during these checks.
