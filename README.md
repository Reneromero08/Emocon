# <img src="assets/emocon.svg" width="32" align="absmiddle" alt="Emocon" /> Emocon

[![Latest Release](https://img.shields.io/github/v/release/Reneromero08/Emocon?color=C81E32&label=release)](https://github.com/Reneromero08/Emocon/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Linux%20%7C%20Windows-111111)](https://github.com/Reneromero08/Emocon/releases/latest)
[![Powered by Blood](https://img.shields.io/badge/core-Blood%200.0.25-8F1524)](https://github.com/anomalyco/blood)
[![License: MIT](https://img.shields.io/badge/license-MIT-444444)](LICENSE)

**Find it. Press Enter. Keep typing.**

**Emocon 2.2.0 brings emoji, GIFs, snippets and clipboard history together behind one shortcut.**

Search across everything, press Enter, and get back to typing. Works offline. No account. No telemetry.

<img width="1920" height="640" alt="tabs-overview-2" src="https://github.com/user-attachments/assets/6ecab2af-09cf-42f6-9486-34fdda752f2d" />

| Platform | Recommended installation | Open Emocon |
|---|---|---|
| **Ubuntu / Debian / Mint** | Download `.deb` | `Super+.` on GNOME / `Meta+.` on KDE after setup |
| **Arch / Other Linux desktops** | One-command installer *(or AUR / Flatpak packaging)* | GNOME / KDE auto-setup, or Hyprland / Sway bind |
| **Windows (`x86_64`)** | PowerShell installer or portable ZIP *(or Winget manifest)* | `Win+Shift+.` while running |
| **macOS (`arm64`)** | Experimental builds | See compatibility notes below |

> **Try it in 10 seconds**
> Click inside a message, open Emocon, type `laugh`, then press **Enter**.
> If Emocon copies your selection instead of typing directly, press `Ctrl+V` (`Cmd+V` on macOS) to paste.

---

## Install

Get a [prebuilt release](https://github.com/Reneromero08/Emocon/releases/latest) for your platform. The download commands below follow the latest published release.

### Ubuntu / Debian / Mint (`.deb` package)

This command verifies the package checksum, installs dependencies with `apt` and runs per-user setup.

```bash
(
  tmp="$(mktemp -d)" &&
  trap 'rm -rf "$tmp"' EXIT &&
  cd "$tmp" &&
  curl -fsSLO https://github.com/Reneromero08/Emocon/releases/latest/download/emocon-linux-x86_64.deb &&
  curl -fsSLO https://github.com/Reneromero08/Emocon/releases/latest/download/SHA256SUMS.txt &&
  grep '  emocon-linux-x86_64.deb$' SHA256SUMS.txt | sha256sum -c - &&
  sudo apt install -y ./emocon-linux-x86_64.deb &&
  /usr/bin/emocon --setup
)
```

On GNOME, add `--no-snips-shortcut` to `/usr/bin/emocon --setup` to keep `Super+V` for notifications. Add `--no-private-copy-shortcut` to skip `Super+Shift+C`. You can change both bindings later in **Settings → System**.

### Other Linux Desktops (Zero-`sudo` Portable Installer)

The installer verifies the release archive against `SHA256SUMS.txt` and installs under `~/.local/share/emocon-app`.

```bash
(
  tmp="$(mktemp)" &&
  trap 'rm -f "$tmp"' EXIT &&
  curl -fsSL https://github.com/Reneromero08/Emocon/releases/latest/download/install.sh -o "$tmp" &&
  bash "$tmp"
)
```

<sub>Pass `--no-snips-shortcut` to `bash "$tmp" --no-snips-shortcut` to keep GNOME's default `Super+V` notification-tray shortcut.</sub>

> **On GNOME Wayland**, use `Super+.` to open Emocon or `Super+V` for Snips after setup. Log out and back in once to load the updated bridge for direct Wayland typing, automated image/GIF paste and Private Copy. Until then, IBus may handle typing, or Emocon may ask you to paste manually. Run `emocon --doctor` to check setup or `emocon --doctor --fix --dry-run` to preview repairs.
>
> **XWayland apps** such as Brave or Chrome in X11 mode can now use IBus when GNOME reports no global engine. Even with a single keyboard layout, Emocon checks for a registered engine matching the active XKB layout and variant before switching. If it cannot identify a safe restore target, it leaves the text on the clipboard for manual paste.
>
> **Uninstall anytime** *(package removal and personal-data removal are separate)*:
> - **Portable installer:** `~/.local/share/emocon-app/install.sh --uninstall` *(keeps your Snips & GIF Vault; add `--purge` to remove Emocon-owned user data conservatively while preserving unrecognized files)*
> - **`.deb` package:** `/usr/bin/emocon --quit && /usr/bin/emocon --uninstall-user && sudo apt remove emocon`

<details>
<summary><strong>Using KDE Plasma, Hyprland, Sway, Arch/AUR, or Flatpak?</strong></summary>

- **KDE Plasma 6 / 5:** `emocon --setup` installs the launcher and registers **`Meta+.`** (Emocon) and **`Meta+V`** (Snips & Clipboard) automatically via `kwriteconfig6`/`kwriteconfig5` + `kglobalaccel` reload (tracked in `integration.json` and cleaned up on `--uninstall-user`).
- **Other Wayland desktops** — If direct insertion is unavailable, use `Ctrl+V`. On compositors supporting `zwp_virtual_keyboard_v1`, launch with `EMOCON_WAYLAND_VK_DIRECT=1` to opt into virtual-keyboard typing and paste. For Hyprland and Sway, `emocon --setup` prints suggested bindings. The examples below use the portable launcher.

Example for **Hyprland** (`~/.config/hypr/hyprland.conf`):
```ini
bind = SUPER, period, exec, ~/.local/bin/emocon-toggle
bind = SUPER, V, exec, ~/.local/bin/emocon-toggle --snips
```

Example for **Sway** (`~/.config/sway/config`):
```ini
bindsym $mod+period exec ~/.local/bin/emocon-toggle
bindsym $mod+v exec ~/.local/bin/emocon-toggle --snips
```

- **Arch Linux (AUR) & Flatpak packaging:** Maintained in [`packaging/aur/`](https://github.com/Reneromero08/Emocon/tree/main/packaging/aur) (`emocon-bin` `PKGBUILD` + `.SRCINFO`) and [`packaging/flatpak/`](https://github.com/Reneromero08/Emocon/tree/main/packaging/flatpak) (`io.github.reneromero08.Emocon.yml` + validated AppStream metainfo). Release checksums are stamped with `scripts/update-packaging.sh`.

<sub>Run `emocon --doctor` on any Linux desktop to verify whether GNOME bridge v2, Wayland virtual-keyboard, IBus, shortcuts, and login autostart are active.</sub>

</details>

### Windows (`x86_64` PowerShell Installer or Portable ZIP)

**One-command zero-admin installer (PowerShell):** Downloads `emocon-windows-x86_64.zip`, verifies its SHA-256 against `SHA256SUMS.txt`, installs to `%LOCALAPPDATA%\Programs\Emocon\app`, and creates a Start Menu shortcut:

```powershell
irm https://github.com/Reneromero08/Emocon/releases/latest/download/install.ps1 | iex
```

<sub>Or download `install.ps1` first to pass `-Autostart` (silent login startup), `-NoShortcut`, or `-Uninstall` (preserves `%APPDATA%\emocon` & `%LOCALAPPDATA%\emocon` unless `-Purge` is added).</sub>

**Portable ZIP / Winget:**
1. **Install:** Download [**`emocon-windows-x86_64.zip`**](https://github.com/Reneromero08/Emocon/releases/latest/download/emocon-windows-x86_64.zip) and verify its SHA-256 against [`SHA256SUMS.txt`](https://github.com/Reneromero08/Emocon/releases/latest/download/SHA256SUMS.txt). Extract the **entire folder** to a permanent location (keep `emocon-blood.exe`, the included DLLs, and `assets/` + `data/` together). Winget manifests are tracked in [`packaging/winget/`](https://github.com/Reneromero08/Emocon/tree/main/packaging/winget).
2. **Launch & Start on Login:** Open **Emocon** from the Start Menu or double-click **`emocon-blood.exe`**. Press **`Win+Shift+.`** to toggle Emocon while running, or enable **Settings → System → Start in background on login** (`--background`).
3. **Check setup:** Run `emocon-blood.exe --doctor` in PowerShell.
4. **Upgrade / Uninstall:** Re-run the PowerShell installer to upgrade in place, or run `& "$env:LOCALAPPDATA\Programs\Emocon\install.ps1" -Uninstall`. Your saved snippets, settings, and GIFs remain safely in `%APPDATA%\emocon\` and `%LOCALAPPDATA%\emocon\`.

<sub>Unsigned Windows builds may show Windows SmartScreen — verify the release SHA-256 checksum above (or build from source) before choosing **More info → Run anyway**.</sub>

### macOS (`arm64`, experimental)

Experimental builds are attached to [**GitHub Releases**](https://github.com/Reneromero08/Emocon/releases/latest) when the macOS CI runner completes (requires `brew install gtk4 libadwaita libsoup`). Because Apple Silicon delivery is not yet hardware-verified, Emocon defaults to explicit clipboard copy (`Cmd+V`) on macOS. Run `./emocon-blood --doctor` to inspect Accessibility permission (`AXIsProcessTrusted`), and launch with `EMOCON_MACOS_EXPERIMENTAL_DIRECT=1` after granting Accessibility access to test target-verified CoreGraphics direct insertion.

---

## Highlights

- **Direct text insertion** — Short, single-line picks can go straight to the focused app through the GNOME Wayland bridge, IBus or Windows `SendInput`. The Wayland virtual keyboard and experimental macOS direct typing are opt-in. If Emocon cannot insert directly, it copies the selection for manual paste.
- **Unified search** — The Emoji tab searches emoji, snips, saved GIFs, kaomoji and symbols. Try `laugh`, `frie` (🔥) or `shrg` (`¯\_(ツ)_/¯`). The release catalog has 3,944 emoji and uses English search annotations from 5,594 CLDR keys. Search combines fuzzy matches, usage history and custom tags.
- **Keyboard controls** — Open the picker and type to search. Move with `Ctrl+Arrows` and press `Enter` to insert and close. Switch tabs with `Ctrl+1..5` or `Ctrl+Tab`. Reorder snips with `Ctrl+Shift+↑/↓` and see more shortcuts with `Ctrl+/`.
- **[Local GIF Vault](GIF_DESIGN.md)** — Browse a two-column grid at the default size, search saved GIFs offline and animate visible tiles or only the tile under the pointer.
  - Import files by picker or drop, paste a direct `.gif` URL, or capture raw `image/gif` copies with clipboard history enabled. Downloading copied URLs is a separate opt-in.
  - Click or press `Enter` to paste an animated file where supported. Otherwise paste manually. Drag a saved GIF to an app that accepts files to leave the clipboard untouched.
  - To search online, choose **KLIPY** or **GIPHY** and select **Save & enable** in Settings. Each provider has its own key. Back and `Esc` discard unsaved drafts. Exported settings omit the keys.
- **Snips & Clipboard** — Save text and images, browse local history and press **Space** on a selected card with no text input focused for Quick Look. Text containing line breaks or tabs, or exceeding 2,048 bytes, uses clipboard paste. The GNOME Wayland bridge sends `Ctrl+Shift+V` in recognized terminals.
- **Skin tones** — Set a global preference or override individual emoji. The release catalog has all five tones for 330 base emoji, including ✍️, ✌️ and ☝️.
- **Recovery** — If `config.json` is corrupt, Emocon opens in read-only recovery mode and preserves the original bytes. Damaged Vault or clipboard indexes block destructive pruning. Use **Settings → System** to rebuild an index.

### Snips & Clipboard

- **Note / Snip Editor** — Add a note or edit a saved text snip in place. For active clipboard text, choose **Open as Note** to keep the original text or **Clean Note** to strip Markdown. Select **+ New** to create a category, then press `Enter` or save the note. `Ctrl+S` saves. If you try to leave with unsaved changes, choose **Discard** to leave or press `Esc` to keep editing. Renaming a snip to an existing title leaves the draft open.
- **Inbox** opens first on a fresh install or an upgrade from v2.1.2. It shows unfiled snips and active clipboard items. Browse every saved snip and active clip in **All**. **Archive** appears when it has content. **Trash** appears for deleted items or pending file cleanup.
- **Browsing tabs** — Use the arrows or scroll over the category row to see more tabs. The selected tab stays visible in the accent color. Click another tab or use `Ctrl+Shift+←` / `→` to switch.
- **Filing** — Drag active clipboard text or an image onto **AI Prompts**, **Code**, **Work**, **Notes** or a custom tab. The clip becomes a permanent snip, keeps its star and leaves Clipboard and Inbox. Press `Ctrl+Z` to restore the original clip and remove the unchanged snip, or `Ctrl+Y` to file it again. To keep both copies, save from the clip’s sheet.
- **Unfiling** — Drag a saved snip to **Inbox** or choose **Inbox** in the editor or action sheet. Dropping a clip on Inbox does nothing.
- **Tabs** — Click **+** just to the right of `>` to create a Snips tab. The button stays in place as you scroll. Choose a distinct name under 128 UTF-8 bytes. **Inbox**, **Pinned**, **Clipboard**, **All**, **Archive** and **Trash** are reserved regardless of capitalization. Right-click a custom tab to rename or delete it. Deleting it returns its snips to Inbox. Older **Prompts** become **AI Prompts** and **Saved** becomes **General**, shown in Inbox. Choose **Last** (skips Trash), **Inbox**, **All** or **Clip** under **Settings → GIFs & Clips → Snips default tab**.
- **Other drops** — Use **Pinned** to star a snip or clip. When visible, **Trash** accepts both and **Archive** accepts active clips. Manual archiving removes the pin.
- **Search and badges** — Search from any tab covers saved snips, active clips and Archive. Combine words with `#tag`, `is:img`, `is:pinned`, `is:archived`, `is:url` or `is:code`. Cards show details such as **URL**, **Code**, line count, image dimensions and relative age.
- **Templates** — Save `Hi {{_name_}}, here’s the update for {{date}} at {{time}} — {{clipboard}}`. Picking it asks for `_name_` once. The local date, time and current clipboard text are built in. Names are trimmed, case-insensitive and accept up to 48 ASCII letters, digits, spaces, hyphens or underscores. Emocon reports an error if a template needs more than 12 distinct custom fields or expands beyond 1 MiB. Built-ins don’t count toward the 12.
- **Paste clean** — Clean paste strips Markdown from the template before filling in the answers. For `# **Hello** {{first_name}} {{last_name}}`, entering `**Sam**` and `Lee` produces `Hello **Sam** Lee`. Underscores in names survive, and answers containing Markdown or more `{{placeholders}}` stay literal.
- **Private Copy** — With Emocon running, use `Super+Shift+C` on GNOME or `emocon --private-copy` on Linux. The GNOME Wayland bridge sends `Ctrl+Shift+C` in recognized terminals or `Ctrl+C` elsewhere. If you see *Private copy armed*, copy manually within five seconds. Emocon skips the next clipboard offer with content and all follow-ups for 500 ms, including a second independent copy. Other clipboard managers can still see the copy.
- **Pause** — Find this button in the first section header below search, beside Undo, Redo and **+ Add** in Inbox. Click once to pause capture for ten minutes, again for the rest of the session and a third time to resume.
- **Clipboard Archive** — By default, unpinned clips move to Archive after 7 days or when more than 50 are active. They expire after 30 days in Archive. Copying the same item again brings it back from Archive or Trash. **Settings → GIFs & Clips** lets you change the active limit, switch off either timer and adjust the shared 250 MiB budget. The budget still applies with unlimited items or timers off. See [clipboard retention](PRIVACY.md#clipboard-capture-and-retention).

---

<details>
<summary><strong>Keyboard &amp; Mouse Controls + CLI Flags</strong></summary>

| Input | Action |
|---|---|
| `Left-click` | Insert item and keep Emocon open for multi-picking *(unless **Close after picking** is enabled)* |
| `Enter` | Insert selected item and auto-close Emocon *(default via **Close on Enter**)* |
| `Shift+Click` / `Shift+Enter` | Invert the close behavior on the fly |
| `Alt+Click` / `Alt+Enter` | Invert **Settings → GIFs & Clips → Strip Markdown on paste** for a text snip or clipboard item |
| `Space` | Toggle Quick Look for a selected Snips card when no input has focus |
| `Ctrl+S` / `Esc` in editor | Save / go back with an unsaved-draft guard |
| `Super+Shift+C` | Private Copy on GNOME while Emocon is running |
| `Ctrl+Arrows` / `Up` `Down` | Move grid selection while keeping search focused |
| `Ctrl+1..5` / `Ctrl+Tab` | Switch between **Emoji / Kaomoji / Symbols / GIFs / Snips** |
| `Ctrl+Shift+←` / `→` | Switch category, sub-menu chip, or Settings tab |
| `Ctrl+Shift+↑` / `↓` or `Alt+↑` / `↓` | Reorder the selected snip within its visible pin group |
| `Ctrl+Z` / `Ctrl+Y` | Undo or redo supported actions such as filing clips, reordering snips and moving items to Trash |
| `Ctrl+/` | Jump straight to the **Shortcuts** tab in Settings |
| `Right-click` | Open docked Action Sheet (Pin, skin tone, tags, reorder, metadata, GIF actions) |
| Drag snip or clip | File as a snip, pin or trash. Only clips can be archived |
| Drag or drop a GIF | Drag a saved file to a compatible app or drop `.gif` files onto Emocon to import |
| `Esc` | Unwinds Action Sheet → Settings → clear search → exit search → hide |
| `Super+.` / `Super+;` / `Super+V` | Toggle Emocon or jump to Snips & Clipboard on GNOME *(Windows: `Win+Shift+.`)* |
| `Ctrl+Q` | Save window geometry and fully quit Emocon |

```bash
emocon --snips                        # Open directly on Snips & Clipboard
emocon --private-copy                 # Ask running Linux instance to skip the next copy
emocon --page gifs                    # Open on emoji|kaomoji|symbols|gifs|snippets
emocon --query laugh                  # Launch with search prefilled
emocon --background                   # Start silently in background (for login autostart)
emocon --doctor [--json]              # Inspect catalog, storage, shortcuts & bridge health
emocon --doctor --fix [--dry-run]     # Safely repair missing owned launcher or stock GNOME bridge
emocon --setup [--no-snips-shortcut]  # Configure launcher, .desktop, shortcuts & GNOME bridge
emocon --setup --no-private-copy-shortcut  # Skip GNOME Super+Shift+C binding
emocon --uninstall-user               # Remove per-user shortcuts, launcher & GNOME bridge cleanly
emocon --quit                         # Gracefully stop a running background Emocon instance
emocon --version                      # Print version
```

</details>

<details>
<summary><strong>Historical Linux benchmarks</strong> (Xvfb)</summary>

These earlier local measurements used Xvfb at `1920×2160`, `/proc/<pid>/smaps_rollup` and `/proc/<pid>/status`. Performance and binary size vary by build, desktop and hardware.

| Metric | Smile *(Python + GTK4 Flatpak, ref)* | Emocon **Blood + GTK4** |
|---|---:|---:|
| **Cold start** *(to visible window, 7-run median)* | ~700–1,200 ms | **279–301 ms** |
| **Warm wake** *(5-run avg / min)* | N/A | **7.3 ms** *(min **5.6 ms**)* |
| **Init RAM** *(Private Dirty)* | ~60–90 MB | **40.1 MB** |
| **After-tabs RAM** *(Private Dirty)* | ~60–90 MB | **56.3 MB** |
| **Background / hidden RAM & idle wakeups** *(after 2s trim)* | N/A | **50.6 MB** · **0.00 wakeups/sec · 0.0% CPU** |
| **Linux binary size** | Flatpak runtime (~200+ MB) | **~1.6 MB** *(single binary)* |

</details>

<details>
<summary><strong>Configuration, Storage &amp; Architecture</strong></summary>

| Path (Linux) | Contents |
|---|---|
| `~/.config/emocon/config.json` | Settings, pins, custom tags, per-emoji tones, text snippets, Trash, isolated provider keys |
| `~/.config/emocon/integration.json` | Ownership digests for safe `--uninstall-user` and upgrades |
| `~/.cache/emocon/catalog-v2.bin` | Checksummed binary catalog cache (auto-rebuilt if `data/*.json` changes) |
| `~/.cache/emocon/clip/` | Clipboard history, Archive, Trash and editor working copies. Unpinned active and archived payloads share 250 MiB by default. |
| `~/.local/share/emocon/snippets/` | Durable saved image snippets |
| `~/.local/share/emocon/gifs/` | Permanent **Local GIF Vault** (`index.json` + `.gif` files) |

Read the [privacy guide](PRIVACY.md), [architecture and delivery notes](DESIGN.md), [UI verification spec](UI_GOVERNANCE.md) and [catalog sources and license](data/README.md).

```text
package.blood                  Blood package manifest (-O2 C11 FFI link)
src/                           Blood core, main, bridge, catalog, search, layout,
                               markdown, config, clipboard, template, snips_meta, gif, system, repo_check, build_data, verify_ui, tests
c/                             C11 GTK4 / libadwaita host & Linux / Win32 / macOS platform backends
assets/                        Vector logos (emocon.svg, emocon-symbolic.svg) & Dark/Light CSS themes
gnome-extension/               Hot-reloadable GNOME Shell Wayland bridge (v2 target-aware)
data/                          Unicode Emoji 18.0 table (3,944 rendered entries), CLDR EN (5,594 keys),
                               Kaomoji (470), Symbols (1,274), UNICODE-LICENSE.txt
install.sh                     Zero-sudo SHA-256-verified Linux installer & uninstaller
scripts/install.ps1            Zero-admin SHA-256-verified Windows PowerShell installer
scripts/build-deb.sh           Debian/Ubuntu .deb package builder
scripts/update-packaging.sh    Release checksum stamper for AUR, Winget & Flatpak
packaging/                     AUR (emocon-bin), Winget & Flatpak + AppStream manifests
```

</details>

<details>
<summary><strong>Build from Source &amp; Development</strong></summary>

Linux builds use **Blood `0.0.25`** (`~/.blood/bin/blood`), Clang/lld, pkg-config, GTK4 (`libgtk-4-dev`), libadwaita (`libadwaita-1-dev`), IBus (`libibus-1.0-dev`), libsoup (`libsoup-3.0-dev`), libpng (`libpng-dev`), libwayland (`libwayland-dev`), libX11 (`libx11-dev`) and Noto Color Emoji. UI checks also need Xvfb, xdotool and ImageMagick.

```bash
make build-data            # Compile ./emocon-blood (-O2) & generate data/emoji.json
make run                   # Launch Emocon (auto-builds catalog if missing)
bash ./install.sh --local  # Install your local build to ~/.local/share/emocon-app
make test                  # Run Blood checks, unit and protocol tests and the full-catalog glyph check
make check-repo            # Run static C safety, hygiene & Linux/Win32/macOS C parity checks
make test-ui               # Run isolated Xvfb geometry, animation and interaction checks
PATH="$HOME/.blood/bin:$PATH" bash .githooks/pre-commit  # Run all five local gates
```

`make test-ui` starts its own Xvfb display with a private `XDG_RUNTIME_DIR`, a temporary user profile and `EMOCON_NO_DELIVER=1`. It checks the Snips editor and Quick Look at exactly `360×400` with a 400-character unbroken line. It also checks 11 selections in an overflowing Snips row at `320×400`, `360×400` and `630×400`. Set `EMOCON_UI_SNAP_DIR` to an existing directory outside the temporary runtime to retain screenshots. The exit trap stops Xvfb and removes the runtime.

For `v2.2.0` the release workflow expects `./emocon-blood --version` to print `Emocon 2.2.0-blood`. After building the archives, it runs `scripts/update-packaging.sh` with the tag and `SHA256SUMS.txt` to stamp the AUR, Winget and Flatpak manifests. Download the stamped manifests from `emocon-packaging-manifests.tar.gz` on the release page.

</details>

## License

MIT
