# Emocon Privacy & Data Flow

Emocon is designed to be **local-first, offline-capable, and zero-telemetry**.

## Summary

- **Zero telemetry, analytics, or crash reporting.** Emocon never phones home.
- **Zero background network requests by default.** Online GIF search is disabled unless you explicitly enter and save a KLIPY or GIPHY API key in **Settings → GIFs & Clips**, and automatic `.gif` URL downloading from the clipboard defaults to **Off** (`clipboard_auto_gif_url = false`).
- **Per-provider API key isolation.** KLIPY and GIPHY keys are stored separately; switching providers never sends one provider's API key to another provider, and unsaved drafts in Settings are discarded on Back or `Esc`.
- **Local-only clipboard history is enabled by default (`clipboard_enabled = true`).** While Emocon is running, copied text and images are cached locally under `$XDG_CACHE_HOME/emocon/clip/`, and raw animated `.gif` files copied to the clipboard are saved permanently into your local GIF Vault (`gifs/`). You can disable clipboard monitoring with one click, dismiss or act on the first-visit Clipboard notice, or enable **Clear clipboard on startup** in **Settings → GIFs & Clips**.
- **Sensitive-content hints.** Clipboard capture checks two standard desktop password-manager MIME hints (`x-kde-passwordManagerHint` and `application/x-nspasteboard-concealed`) and skips copies carrying them. Because desktop environments do not provide a universal sensitive-content flag for every application, pause clipboard history or use **Clear unpinned history** if you copy secrets from apps that do not set those hints.
- **100% local storage.** All settings, snippets, clipboard history, and saved GIFs live on your machine under standard XDG / OS user directories.

## Clipboard capture and retention

- **Private Copy** (`Super+Shift+C` on GNOME or `emocon --private-copy` on Linux) asks the running instance to skip the next clipboard offer with content within five seconds. Empty notifications and Emocon’s own clipboard restores leave it armed. Emocon ignores follow-up offers for 500 ms to cover repeated notifications. A separate copy during that interval will also be skipped. The GNOME Wayland bridge waits briefly for shortcut keys to be released and checks that focus stays on the original window. It sends `Ctrl+Shift+C` in recognized terminals and `Ctrl+C` elsewhere. If it cannot send the shortcut, use the app’s copy command within that window. Another clipboard change can consume the skip. The system clipboard and other clipboard managers still have access to the copy.
- **Pause** in the Snips bar cycles through ten minutes, indefinite pause for this session, then resume. Pausing stops new capture, including automatic GIF capture. It leaves existing history intact. For a persistent change, turn off **Clipboard history** in **Settings → GIFs & Clips**.
- **Archive** stays on this device. By default, unpinned clips move there after 7 days or when more than 50 are active. Expiry runs from the date of archiving (30 days by default). Restoring from Archive or Trash, editing a clip, or copying it again restarts its active age. Manually archiving a pinned clip unpins it.
- **Settings → GIFs & Clips** lets you change the active limit, turn either timer off and set the shared unpinned cache budget from 50 MB to 1 GB (default 250 MB). Active clips take priority over archived clips. The budget can remove either early, even with unlimited items or timers off. Automatic eviction bypasses Trash. Pins and Trash are outside this budget.
- **Local template expansion** reads current clipboard text for `{{clipboard}}` even if capture is paused. Emocon substitutes that text and answers to prompts such as `{{var}}` verbatim in a single pass. It never evaluates placeholders inside those values or sends them to a template service. The expanded text goes to the selected destination or the system clipboard on copy fallback.

## Where Data Is Stored

| Data | Linux Path | Windows Path | Retention / Control |
|---|---|---|---|
| Settings, pins, text snippets & Trash | `$XDG_CONFIG_HOME/emocon/config.json` *(default `~/.config/emocon/`)* | `%APPDATA%\emocon\config.json` | Kept locally; JSON backup export/import strips all API keys and backs up settings, pins, text snippets, and metadata *(raw saved image snippets in `snippets/` and GIF files in `gifs/` remain separate local files and are not embedded inside the JSON backup)* |
| Integration ownership manifest | `$XDG_CONFIG_HOME/emocon/integration.json` | N/A | Tracks only shortcuts/launchers/bridge Emocon created so `--uninstall-user` preserves customized user files |
| Clipboard history, Archive & Trash (text and images) | `$XDG_CACHE_HOME/emocon/clip/` *(default `~/.cache/emocon/clip/`)* | `%LOCALAPPDATA%\emocon\clip\` | **System → Clear unpinned history** keeps pins, Archive and Trash. Deleting one archived clip moves it to Trash. **Empty archive** removes archived clips directly. |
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
