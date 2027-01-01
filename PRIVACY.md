# Emocon Privacy & Data Flow

Emocon runs offline by default. It has no telemetry, analytics or crash reporting. **Clipboard history is on by default** while Emocon runs, including in the background. Turn it off in **Settings → GIFs & Clips** to stop automatic capture across sessions. Existing history stays on disk until cleared or expired.

## Clipboard capture and retention

Emocon stores copied text and images locally. It skips clipboard offers marked `x-kde-passwordManagerHint` or `application/x-nspasteboard-concealed`. Some applications omit these hints. Use **Pause** before copying sensitive information if you want to avoid capturing any of several clipboard changes.

- **Pause** in the first Snips section header below search stops new capture, including automatic GIF capture. The first click pauses for ten minutes, the second pauses for the rest of the session and the third resumes.
- **Private Copy** on Linux requires a running Emocon instance. Press `Super+Shift+C` on GNOME or run `emocon --private-copy`. The GNOME Wayland bridge’s `CopySelection()` waits up to 350 ms for held modifiers to clear, checks the original window still has focus and sends `Ctrl+Shift+C` in recognized terminals or `Ctrl+C` elsewhere. If you see *Private copy armed*, use the app’s own Copy command within the five-second window.
- **What gets skipped** — The first clipboard offer with content within five seconds consumes the skip. Empty notifications and Emocon’s own suppressed clipboard writes or restores leave it armed. For the next 500 ms Emocon ignores all follow-up offers to cover repeated notifications. An unrelated clipboard change can consume the skip or fall inside that interval. The system clipboard, destination app and other clipboard managers can still access a private copy.
- **Raw GIFs** offered as `image/gif` go into the [GIF Vault](GIF_DESIGN.md) when capture is active. They survive clipboard clearing and Archive expiry. Automatic downloading of copied GIF URLs is a separate opt-in.

### Filing in Snips

The initial **Inbox** shows unfiled snips and active clips. **All** on the right also shows filed snips. These views share the same local data. Dragging a clip onto a category saves the text or image as a permanent snip before removing the history entry and retiring its cache file. This bypasses Archive and Trash. Saving through the sheet keeps the original clip. Clipboard clearing and expiry leave saved snips intact, even if you move them back to Inbox.

Undo restores the clip to local history before removing the snip. An image shared by other snips stays on disk. An interruption or failed disk sync can leave both copies. If the clipboard index cannot be synced, Emocon keeps the cache file and retries pending cleanup on a later successful index update.

### History limits

| Control in Settings → GIFs & Clips | Default | Other choices |
|---|---|---|
| Active clipboard limit | 50 unpinned items | 25, 100, 250 or unlimited (`∞`) |
| Auto-archive after | 7 days from capture | 1, 3, 14 or 30 days, or Off |
| Delete archive after | 30 days from archiving | 7, 14 or 90 days, or Off |
| Clipboard cache limit | 250 MiB | 50, 100 or 500 MiB, or 1 GiB |

Unpinned items move to Archive when they reach the age or count limit. Restoring from Archive or Trash, editing a clip or copying it again restarts its active age. Manually archiving a pinned clip removes its pin.

Active and archived payloads share the byte budget. Active clips take priority. The budget can evict items early even with unlimited count or timers off. Pins and Trash are outside the budget. Expiry and budget eviction bypass Trash.

**Settings → System → Clear unpinned history** and **Clear clipboard on startup** (off by default) clear unpinned active history. Both preserve pins, Archive and Trash. Deleting one archived clip moves it to Trash. **Empty archive** bypasses Trash. Clipboard, snippet and GIF Trash each hold up to 25 entries. A damaged index or failed file operation can delay removal. Check **Settings → System** for recovery options.

## Templates and delivery

`{{clipboard}}` reads current clipboard text when a template is used, even with history paused or disabled. Expansion happens locally. Clean paste (`SNIP_EXPAND_CLEAN`) protects placeholder names such as `{{first_name}}` while removing surrounding Markdown. Answers and clipboard text are inserted verbatim, without evaluating nested placeholders. No template service receives them.

The expanded text goes to the destination app or the system clipboard. Multiline text, tabbed text and text over 2,048 bytes use clipboard paste. Other clipboard managers may retain that text even if Emocon restores your previous clipboard.

## Where Data Is Stored

These are the usual paths. Linux uses `~/.config`, `~/.cache` and `~/.local/share` when their respective XDG variables are unset. Existing profiles can retain legacy locations.

| Data | Linux | Windows |
|---|---|---|
| Settings, pins, tags, text snips, snippet Trash and provider keys | `$XDG_CONFIG_HOME/emocon/config.json` | `%APPDATA%\emocon\config.json` |
| Per-user launcher, shortcut and bridge ownership records | `$XDG_CONFIG_HOME/emocon/integration.json` | N/A |
| Clipboard history, Archive, clipboard Trash and editor files | `$XDG_CACHE_HOME/emocon/clip/` | `%LOCALAPPDATA%\emocon\clip\` |
| Saved image snips | `$XDG_DATA_HOME/emocon/snippets/` | `%LOCALAPPDATA%\emocon\snippets\` |
| GIF Vault, metadata and source URLs | `$XDG_DATA_HOME/emocon/gifs/` | `%LOCALAPPDATA%\emocon\gifs\` |
| Catalog and online GIF caches | `$XDG_CACHE_HOME/emocon/catalog-v2.bin` and `gif-cache/` alongside it | `%LOCALAPPDATA%\emocon\catalog-v2.bin` and `gif-cache\` alongside it |

**Backups** include configuration, text snips and metadata. JSON export strips GIF API keys and disables login startup in the export. Import ignores keys in the backup and preserves keys and startup preferences from a valid local config. Clipboard history, saved image files and GIF files are separate from the JSON backup. On Windows, the local data directory contains both caches and permanent files.

## When Emocon Makes Network Requests

- **Direct GIF import** contacts the host of a URL you submit in **+ Add**. GIF downloads have a 25 MiB limit.
- **Auto-download copied .gif URLs** is off by default. Enabling it allows Emocon to contact the host of a copied GIF link or a GIF source found in browser clipboard HTML, including while Emocon is in the background.
- **Online GIF search** requires **Save & enable** with a provider key in **Settings → GIFs & Clips**. KLIPY and GIPHY keys are stored separately. Back or `Esc` discards unsaved drafts. With an active key, searches in the GIFs tab’s **All** or **Online** view can send query text to that provider. **Online** or an empty Vault in **All** can request featured or trending results. Loading thumbnails or files contacts the media hosts. Saved GIF metadata can include source URLs and search terms used as tags. Removing the active key disables that provider’s search.

## Uninstalling & Purging Data

To uninstall while keeping personal data, use the command for your installation.

- Portable Linux installer — `~/.local/share/emocon-app/install.sh --uninstall`
- Debian package — `/usr/bin/emocon --quit && /usr/bin/emocon --uninstall-user && sudo apt remove emocon`

Adding `--purge` to the portable uninstall command also removes verified Emocon configuration, cache, snippet and Vault files. Review the installer’s warnings for unrecognized files and recovery backups left behind. Recovery backups can contain settings, keys or history.
