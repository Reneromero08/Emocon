# Emocon Privacy & Data Flow

Emocon is designed to be **local-first, offline-capable, and zero-telemetry**.

## Summary

- **Zero telemetry, analytics, or crash reporting.** Emocon never phones home.
- **Zero background network requests by default.** Online GIF search is disabled unless you explicitly enter a KLIPY or GIPHY API key in **Settings → GIFs & Clips**, and automatic `.gif` URL downloading from the clipboard defaults to **Off** (`clipboard_auto_gif_url = false`).
- **Local-only clipboard history is enabled by default (`clipboard_enabled = true`).** While Emocon is running, copied text, images, and raw animated `.gif` files are cached locally under `$XDG_CACHE_HOME/emocon/clip/` (capped at 50 MB for unpinned items; raw animated GIFs saved to your GIF Vault are stored permanently under `gifs/`). You can disable clipboard monitoring with one click or enable **Clear clipboard on startup** in **Settings → GIFs & Clips**.
- **Password-manager protection.** Clipboard copies marked with `x-kde-passwordManagerHint` or `application/x-nspasteboard-concealed` are skipped automatically.
- **100% local storage.** All settings, snippets, clipboard history, and saved GIFs live on your machine under standard XDG / OS user directories.

## Where Data Is Stored

| Data | Linux Path | Windows Path | Retention / Control |
|---|---|---|---|
| Settings, pins, text snippets & Trash | `$XDG_CONFIG_HOME/emocon/config.json` *(default `~/.config/emocon/`)* | `%APPDATA%\emocon\config.json` | Kept locally; export/import backup in Settings (API keys are automatically stripped from backups) |
| Integration ownership manifest | `$XDG_CONFIG_HOME/emocon/integration.json` | N/A | Tracks only shortcuts/launchers Emocon created so `--uninstall-user` never clobbers unrelated user preferences |
| Ephemeral clipboard history (text & images) | `$XDG_CACHE_HOME/emocon/clip/` *(default `~/.cache/emocon/clip/`)* | `%LOCALAPPDATA%\emocon\clip\` | Unpinned cache capped at 50 MB; toggle off or enable **Clear clipboard on startup** in Settings |
| Permanent saved image snippets | `$XDG_DATA_HOME/emocon/snippets/` *(default `~/.local/share/emocon/snippets/`)* | `%LOCALAPPDATA%\emocon\snippets\` | Durable user data (survives cache cleanup) |
| Local GIF Vault | `$XDG_DATA_HOME/emocon/gifs/` *(default `~/.local/share/emocon/gifs/`)* | `%LOCALAPPDATA%\emocon\gifs\` | Permanent local `.gif` library (never auto-evicted) |
| Binary catalog cache & online GIF thumb cache | `$XDG_CACHE_HOME/emocon/catalog-v2.bin` & `$XDG_CACHE_HOME/emocon/gif-cache/` | `%LOCALAPPDATA%\emocon\catalog-v2.bin` & `%LOCALAPPDATA%\emocon\gif-cache\` | Safe to delete; automatically rebuilt/pruned *(on Windows, do **not** delete the parent `%LOCALAPPDATA%\emocon\` folder — it also holds permanent `gifs\` and `snippets\`)* |

## When Emocon Makes Network Requests

Emocon only opens an outbound network connection when you explicitly opt in:

1. **You paste a `.gif` URL into `+ Add GIF`** in the GIFs tab (bounded streaming download <= 25 MB).
2. **You enter a KLIPY or GIPHY API key** in **Settings → GIFs & Clips** and search the **Online** chip (sends only your search query and API key to the selected provider).
3. **You explicitly enable "Auto-download copied .gif URLs"** in **Settings → GIFs & Clips** (off by default).

## Uninstalling & Purging Data

- **Keep your Snips & GIFs:** `~/.local/share/emocon-app/install.sh --uninstall` (or `emocon --quit && emocon --uninstall-user && sudo apt remove emocon` for `.deb`).
- **Delete everything (including config, clipboard history, Snips & GIF Vault):** `~/.local/share/emocon-app/install.sh --uninstall --purge`.
