# Emocon Privacy & Data Flow

Emocon is designed to be **local-first, offline-capable, and zero-telemetry**.

## Summary

- **Zero telemetry, analytics, or crash reporting.** Emocon never phones home.
- **Zero background network requests by default.** Online GIF search is disabled unless you explicitly enter and save a KLIPY or GIPHY API key in **Settings → GIFs & Clips**, and automatic `.gif` URL downloading from the clipboard defaults to **Off** (`clipboard_auto_gif_url = false`).
- **Per-provider API key isolation.** KLIPY and GIPHY keys are stored separately; switching providers never sends one provider's API key to another provider, and unsaved drafts in Settings are discarded on Back or `Esc`.
- **Local-only clipboard history is enabled by default (`clipboard_enabled = true`).** While Emocon is running, copied text and images are cached locally under `$XDG_CACHE_HOME/emocon/clip/` (capped at 50 MB for unpinned items), and raw animated `.gif` files copied to the clipboard are saved permanently into your local GIF Vault (`gifs/`). You can disable clipboard monitoring with one click, dismiss or act on the first-visit Clipboard notice, or enable **Clear clipboard on startup** in **Settings → GIFs & Clips**.
- **Sensitive-content hints.** Clipboard capture checks two standard desktop password-manager MIME hints (`x-kde-passwordManagerHint` and `application/x-nspasteboard-concealed`) and skips copies carrying them. Because desktop environments do not provide a universal sensitive-content flag for every application, pause clipboard history or use **Clear unpinned history** if you copy secrets from apps that do not set those hints.
- **100% local storage.** All settings, snippets, clipboard history, and saved GIFs live on your machine under standard XDG / OS user directories.

## Where Data Is Stored

| Data | Linux Path | Windows Path | Retention / Control |
|---|---|---|---|
| Settings, pins, text snippets & Trash | `$XDG_CONFIG_HOME/emocon/config.json` *(default `~/.config/emocon/`)* | `%APPDATA%\emocon\config.json` | Kept locally; JSON backup export/import strips all API keys and backs up settings, pins, text snippets, and metadata *(raw saved image snippets in `snippets/` and GIF files in `gifs/` remain separate local files and are not embedded inside the JSON backup)* |
| Integration ownership manifest | `$XDG_CONFIG_HOME/emocon/integration.json` | N/A | Tracks only shortcuts/launchers/bridge Emocon created so `--uninstall-user` preserves customized user files |
| Ephemeral clipboard history (text & images) | `$XDG_CACHE_HOME/emocon/clip/` *(default `~/.cache/emocon/clip/`)* | `%LOCALAPPDATA%\emocon\clip\` | Unpinned cache capped at 50 MB; **Clear unpinned history** removes unpinned active entries while retaining pinned items and Trash (until **Empty** Trash) |
| Permanent saved image snippets | `$XDG_DATA_HOME/emocon/snippets/` *(default `~/.local/share/emocon/snippets/`)* | `%LOCALAPPDATA%\emocon\snippets\` | Durable user data (survives cache cleanup) |
| Local GIF Vault | `$XDG_DATA_HOME/emocon/gifs/` *(default `~/.local/share/emocon/gifs/`)* | `%LOCALAPPDATA%\emocon\gifs\` | Permanent local `.gif` library (never auto-evicted; raw copied `.gif` files are also saved here while clipboard history is on) |
| Binary catalog cache & online GIF thumb cache | `$XDG_CACHE_HOME/emocon/catalog-v2.bin` & `$XDG_CACHE_HOME/emocon/gif-cache/` | `%LOCALAPPDATA%\emocon\catalog-v2.bin` & `%LOCALAPPDATA%\emocon\gif-cache\` | Safe to delete; automatically rebuilt/pruned *(on Windows, do **not** delete the parent `%LOCALAPPDATA%\emocon\` folder — it also holds permanent `gifs\` and `snippets\`)* |

## When Emocon Makes Network Requests

Emocon only opens an outbound network connection when you explicitly opt in:

1. **You paste a `.gif` URL into `+ Add GIF`** in the GIFs tab (bounded streaming download <= 25 MB).
2. **You save a KLIPY or GIPHY API key** in **Settings → GIFs & Clips** (via explicit **Save & enable**). While a key is active for the selected provider, Emocon sends search queries (or trending requests when your GIF Vault is empty, on the **Online** chip, or during **All** searches) to that provider only. Removing the key returns immediately to 100% offline local Vault mode.
3. **You explicitly enable "Auto-download copied .gif URLs"** in **Settings → GIFs & Clips** (off by default).

## Uninstalling & Purging Data

- **Keep your Snips & GIFs:**
  - **Portable installer:** `~/.local/share/emocon-app/install.sh --uninstall`
  - **`.deb` package:** `/usr/bin/emocon --quit && /usr/bin/emocon --uninstall-user && sudo apt remove emocon`
- **Remove Emocon-owned user data too (`--purge`):**
  - `~/.local/share/emocon-app/install.sh --uninstall --purge`
  - `--purge` deletes Emocon-owned config, clipboard cache, snippets, and GIF Vault files conservatively and **preserves unrecognized user files** rather than blindly wiping directories. Any preserved paths are printed in the summary so you remain in full control.
