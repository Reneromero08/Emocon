# <img src="assets/emocon.svg" width="32" align="absmiddle" alt="Emocon" /> Emocon

[![Latest Release](https://img.shields.io/github/v/release/Reneromero08/Emocon?color=C81E32&label=release)](https://github.com/Reneromero08/Emocon/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Linux%20%7C%20Windows-111111)](https://github.com/Reneromero08/Emocon/releases/latest)
[![Powered by Blood](https://img.shields.io/badge/core-Blood%200.0.25-8F1524)](https://github.com/anomalyco/blood)
[![License: MIT](https://img.shields.io/badge/license-MIT-444444)](LICENSE)

**Find it. Press Enter. Keep typing.**

**Your emoji, GIFs, snippets, and clipboard history in one keyboard shortcut.**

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

No compiler or build tools needed — grab a prebuilt release (`~1 MB` on Linux, self-contained `.zip` on Windows):

### Ubuntu / Debian / Mint (`.deb` package)

Downloads the `.deb`, verifies its SHA-256 checksum, installs system dependencies via `apt`, and sets up your per-user shortcuts and GNOME bridge:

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

<sub>Pass `--no-snips-shortcut` to `/usr/bin/emocon --setup` if you prefer to keep GNOME's default `Super+V` notification-tray shortcut (otherwise `Super+M` remains bound for GNOME notifications).</sub>

### Other Linux Desktops (Zero-`sudo` Portable Installer)

Downloads the release-matched installer to a private temporary file, verifies the release archive against `SHA256SUMS.txt`, and installs atomically into `~/.local/share/emocon-app`:

```bash
(
  tmp="$(mktemp)" &&
  trap 'rm -f "$tmp"' EXIT &&
  curl -fsSL https://github.com/Reneromero08/Emocon/releases/latest/download/install.sh -o "$tmp" &&
  bash "$tmp"
)
```

<sub>Pass `--no-snips-shortcut` to `bash "$tmp" --no-snips-shortcut` to keep GNOME's default `Super+V` notification-tray shortcut.</sub>

> **First launch on GNOME Wayland:** Emocon is usable right away — press **`Super+.`** (or **`Super+V`** for Snips & Clipboard), type `laugh`, and press Enter (inserts directly via IBus when available, or copies to clipboard for `Ctrl+V`). Log out and back in **once** so GNOME Shell activates the bundled target-aware bridge extension for direct Wayland typing and automated image/GIF paste. Run **`emocon --doctor`** anytime to inspect setup health (or **`emocon --doctor --fix --dry-run`** to preview safe repairs).
>
> **XWayland apps** such as Brave or Chrome in X11 mode can use IBus even when GNOME Wayland reports no global engine. Emocon looks for a registered engine matching the active XKB layout and variant so it can restore your input source after insertion.
>
> **Uninstall anytime** *(package removal and personal-data removal are separate)*:
> - **Portable installer:** `~/.local/share/emocon-app/install.sh --uninstall` *(keeps your Snips & GIF Vault; add `--purge` to remove Emocon-owned user data conservatively while preserving unrecognized files)*
> - **`.deb` package:** `/usr/bin/emocon --quit && /usr/bin/emocon --uninstall-user && sudo apt remove emocon`

<details>
<summary><strong>Using KDE Plasma, Hyprland, Sway, Arch/AUR, or Flatpak?</strong></summary>

- **KDE Plasma 6 / 5:** `emocon --setup` installs the launcher and registers **`Meta+.`** (Emocon) and **`Meta+V`** (Snips & Clipboard) automatically via `kwriteconfig6`/`kwriteconfig5` + `kglobalaccel` reload (tracked in `integration.json` and cleaned up on `--uninstall-user`).
- **Hyprland / Sway / River / Niri / Wayfire (wlroots Wayland):** Defaults to safe manual clipboard delivery (`Ctrl+V`) because Wayland isolates window focus from clients; also includes an opt-in native `libwayland-client` `zwp_virtual_keyboard_v1` backend (zero external tools — launch with `EMOCON_WAYLAND_VK_DIRECT=1` for direct typing and `Ctrl+V` paste). Run `emocon --setup` to install the launcher and print ready-to-paste bindings, or add them directly:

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

- **Arch Linux (AUR) & Flatpak packaging:** Maintained in [`packaging/aur/`](packaging/aur/) (`emocon-bin` `PKGBUILD` + `.SRCINFO`) and [`packaging/flatpak/`](packaging/flatpak/) (`io.github.reneromero08.Emocon.yml` + validated AppStream metainfo). Release checksums are stamped with `scripts/update-packaging.sh`.

<sub>Run `emocon --doctor` on any Linux desktop to verify whether GNOME bridge v2, Wayland virtual-keyboard, IBus, shortcuts, and login autostart are active.</sub>

</details>

### Windows (`x86_64` PowerShell Installer or Portable ZIP)

**One-command zero-admin installer (PowerShell):** Downloads `emocon-windows-x86_64.zip`, verifies its SHA-256 against `SHA256SUMS.txt`, installs to `%LOCALAPPDATA%\Programs\Emocon\app`, and creates a Start Menu shortcut:

```powershell
irm https://github.com/Reneromero08/Emocon/releases/latest/download/install.ps1 | iex
```

<sub>Or download `install.ps1` first to pass `-Autostart` (silent login startup), `-NoShortcut`, or `-Uninstall` (preserves `%APPDATA%\emocon` & `%LOCALAPPDATA%\emocon` unless `-Purge` is added).</sub>

**Portable ZIP / Winget:**
1. **Install:** Download [**`emocon-windows-x86_64.zip`**](https://github.com/Reneromero08/Emocon/releases/latest/download/emocon-windows-x86_64.zip) and verify its SHA-256 against [`SHA256SUMS.txt`](https://github.com/Reneromero08/Emocon/releases/latest/download/SHA256SUMS.txt). Extract the **entire folder** to a permanent location (keep `emocon-blood.exe`, the included DLLs, and `assets/` + `data/` together). Winget manifests are tracked in [`packaging/winget/`](packaging/winget/).
2. **Launch & Start on Login:** Open **Emocon** from the Start Menu or double-click **`emocon-blood.exe`**. Press **`Win+Shift+.`** to toggle Emocon while running, or enable **Settings → System → Start in background on login** (`--background`).
3. **Check setup:** Run `emocon-blood.exe --doctor` in PowerShell.
4. **Upgrade / Uninstall:** Re-run the PowerShell installer to upgrade in place, or run `& "$env:LOCALAPPDATA\Programs\Emocon\install.ps1" -Uninstall`. Your saved snippets, settings, and GIFs remain safely in `%APPDATA%\emocon\` and `%LOCALAPPDATA%\emocon\`.

<sub>Unsigned Windows builds may show Windows SmartScreen — verify the release SHA-256 checksum above (or build from source) before choosing **More info → Run anyway**.</sub>

### macOS (`arm64`, experimental)

Experimental builds are attached to [**GitHub Releases**](https://github.com/Reneromero08/Emocon/releases/latest) when the macOS CI runner completes (requires `brew install gtk4 libadwaita libsoup`). Because Apple Silicon delivery is not yet hardware-verified, Emocon defaults to explicit clipboard copy (`Cmd+V`) on macOS. Run `./emocon-blood --doctor` to inspect Accessibility permission (`AXIsProcessTrusted`), and launch with `EMOCON_MACOS_EXPERIMENTAL_DIRECT=1` after granting Accessibility access to test target-verified CoreGraphics direct insertion.

---

## Highlights

- **Direct text insertion on supported desktops** — Inserts emojis, kaomojis, symbols, text snippets, and short clipboard items atomically on target-verified backends (GNOME Wayland v2 bridge, IBus on X11/XWayland, Win32 `SendInput`, plus opt-in `EMOCON_WAYLAND_VK_DIRECT=1` on wlroots Wayland and `EMOCON_MACOS_EXPERIMENTAL_DIRECT=1` on macOS), and falls back cleanly to clipboard copy (`Ctrl+V` / `Cmd+V`) otherwise. Direct text insertion leaves your clipboard untouched; image/GIF paste and clipboard fallback temporarily use the clipboard (auto-restoring prior clipboard content when target-verified paste is enabled).
- **Search that actually works** — **3,944 Unicode Emoji 17.0** entries (subject to local emoji font coverage) enriched with **5,594 CLDR English annotation keys** and everyday slang (`laugh`, `lmao`, `pray`, `dead`, `lit`, `sob`, `poop`, `100`, `tada`), **fuzzy typo tolerance** (`frie` → 🔥, `shrg` → `¯\_(ツ)_/¯`), **frecency boosting**, **cross-tab unified search** (Emoji + Snips + Saved GIFs + Kaomoji + Symbols), and custom user tags.
- **Full keyboard flow** — Opens with search focused and cell 0 selected: move with **`Ctrl+Arrows`**, press **`Enter`** to insert & close (clicks stay open for multi-picking; **`Shift+Enter` / `Shift+Click`** inverts close), switch tabs with **`Ctrl+1..5`** / **`Ctrl+Tab`**, reorder snips with **`Ctrl+Shift+↑/↓`**, undo/redo with **`Ctrl+Z` / `Ctrl+Y`**, and view platform shortcuts with **`Ctrl+/`**.
- **Local-First Animated GIF Vault (Zero API Keys Required)** — Permanent local `.gif` library (`~/.local/share/emocon/gifs/`) with 2-column masonry and 0.0% idle CPU:
  - Add GIFs via **multi-file picker**, **drag-and-drop**, **direct `.gif` URL**, or browser clipboard capture.
  - **Click / `Enter`** pastes true multi-frame animated GIFs on target-verified backends (and restores your prior clipboard when enabled) or copies for `Ctrl+V`; **drag any GIF tile** directly into Discord, Slack, Chrome, or Telegram with zero clipboard use.
  - Optional per-provider **KLIPY / GIPHY** online search in Settings (keys isolated per provider; explicit **Save & enable**; Esc/Back discards unsaved drafts; stripped from backups).
- **Snips & Clipboard** — Save text and image snips, browse local clipboard history, and press **Space** with a card selected and no text input focused for Quick Look. Long or multiline text uses clipboard paste, with terminal-aware `Ctrl+Shift+V` on GNOME Wayland.
- **Full skin-tone support** — All **330/330** tone-capable emojis (including `FE0F` variants like ✍️, ✌️, ☝️) globally or per-emoji.
- **Safe by default** — Corrupt `config.json` opens in read-only recovery mode preserving original bytes; damaged GIF Vault or Clipboard indexes block destructive pruning and offer one-click local rebuilds; backups strip all API keys.

### Snips & Clipboard

- **Note / Snip Editor** — Write in a full-pane editor with one-click category pills, tags, a monospace toggle and live line and character counts. Right-click clipboard text and choose **Open as Note** or **Clean Note** to strip Markdown before saving. Press `Ctrl+S` to save or `Esc` to go back. When prompted, press `Esc` again to keep editing or choose **Discard** to leave. To create a category, select **+ New**, enter its name and press `Enter` or save the note.
- **Tabs** — Browse **All**, **Clipboard**, **Trash**, **Pinned**, **Archive**, **AI Prompts**, **Code**, **Work**, **Notes** and **General**. Use **+** to create a custom tab. Names must be under 128 UTF-8 bytes. All, Pinned, Clipboard, Archive and Trash are reserved in every capitalization. Right-click it to **Rename** or **Delete tab**. Deleting a tab moves its snips to General. Emocon remembers the last Snips tab except Trash. To always open All or Clipboard, change **Settings → GIFs & Clips → Snips default tab**.
- **Drag and drop** — Drop a snip on a category to move it, or a clipboard item to save it as a snip. Both accept **Pinned** and **Trash** as destinations. Drop an active clipboard item on **Archive** to set it aside. Manual archiving removes its pin.
- **Search and badges** — Combine words with `#tag`, `is:img`, `is:pinned`, `is:archived`, `is:url` or `is:code`. Cards show details such as **URL**, **Code**, line count, image dimensions and relative age.
- **Dynamic snippet templates** — Save `Hi {{name}}, here’s the update for {{date}} at {{time}} — {{clipboard}}`. Picking it prompts for the name, then fills in the local date, time and current clipboard text. Use up to 12 distinct field names. Names are case-insensitive and accept up to 48 ASCII letters, digits, spaces, hyphens or underscores. Inserted values stay literal. Expansion stops with an error above 1 MiB.
- **Private Copy** — With Emocon running, use `Super+Shift+C` on GNOME or `emocon --private-copy` on Linux. The GNOME Wayland bridge uses `Ctrl+Shift+C` in recognized terminals and `Ctrl+C` elsewhere. If Emocon says Private Copy is armed, copy manually within five seconds. For multiple copies, click **Pause** in the Snips bar once for ten minutes, again to pause indefinitely, and a third time to resume.
- **Clipboard Archive** — By default, unpinned clips move to Archive after 7 days or when the active count exceeds 50. They expire after 30 days in Archive. In **Settings → GIFs & Clips**, change either timer, choose 25, 50, 100, 250 or unlimited (∞) active items, and set a shared cache budget of 50, 100, 250 (default) or 500 MB, or 1 GB. The budget can evict clips earlier. See [clipboard retention](PRIVACY.md#clipboard-capture-and-retention).

---

<details>
<summary><strong>Keyboard &amp; Mouse Controls + CLI Flags</strong></summary>

| Input | Action |
|---|---|
| `Left-click` | Insert item and keep Emocon open for multi-picking *(unless **Close after picking** is enabled)* |
| `Enter` | Insert selected item and auto-close Emocon *(default via **Close on Enter**)* |
| `Shift+Click` / `Shift+Enter` | Invert the close behavior on the fly |
| `Alt+Click` / `Alt+Enter` | Paste Markdown-cleaned plain text on Clipboard items & Snippets *(inverts the Settings default)* |
| `Space` | Toggle Quick Look for a selected Snips card when no input has focus |
| `Ctrl+S` / `Esc` in editor | Save / go back with an unsaved-draft guard |
| `Super+Shift+C` | Private Copy on GNOME while Emocon is running |
| `Ctrl+Arrows` / `Up` `Down` | Move grid selection while keeping search focused |
| `Ctrl+1..5` / `Ctrl+Tab` | Switch between **Emoji / Kaomoji / Symbols / GIFs / Snips** |
| `Ctrl+Shift+←` / `→` | Switch category, sub-menu chip, or Settings tab |
| `Ctrl+Shift+↑` / `↓` | Reorder selected snip up or down within its group |
| `Ctrl+Z` / `Ctrl+Y` | Undo / Redo snippet, clipboard, and GIF changes |
| `Ctrl+/` | Jump straight to the **Shortcuts** tab in Settings |
| `Right-click` | Open docked Action Sheet (Pin, skin tone, tags, reorder, metadata, GIF actions) |
| Drag snip or clip | Move or save to a category, pin, or trash. Only clips can be archived |
| `Drag GIF / drop .gif` | Drag GIF straight into apps; drop `.gif` files onto Emocon to import |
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
<summary><strong>Benchmarks</strong> (measured locally on Linux Xvfb)</summary>

Measured locally on Linux (Xvfb `1920×2160`, `/proc/<pid>/smaps_rollup`, `/proc/<pid>/status`; results vary by desktop and hardware):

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
| `~/.cache/emocon/clip/` | Clipboard history and Archive (250 MB shared unpinned budget by default) & editor working copies |
| `~/.local/share/emocon/snippets/` | Durable saved image snippets |
| `~/.local/share/emocon/gifs/` | Permanent **Local GIF Vault** (`index.json` + `.gif` files) |

See [PRIVACY.md](PRIVACY.md) for full data-flow & zero-telemetry guarantees, [DESIGN.md](DESIGN.md) for visual tokens and delivery architecture, and [UI_GOVERNANCE.md](UI_GOVERNANCE.md) for layout and pre-commit invariants.

```text
package.blood                  Blood package manifest (-O2 C11 FFI link)
src/                           Blood core: main, bridge, catalog (3,944 Emoji 17.0), search, layout,
                               markdown, config, clipboard, template, snips_meta, gif, system, repo_check, build_data, verify_ui, tests
c/                             C11 GTK4 / libadwaita host & Linux / Win32 / macOS platform backends
assets/                        Vector logos (emocon.svg, emocon-symbolic.svg) & Dark/Light CSS themes
gnome-extension/               Hot-reloadable GNOME Shell Wayland bridge (v2 target-aware)
data/                          Unicode Emoji 18.0 table (3,944 rendered entries), CLDR EN (5,594 keys),
                               Kaomoji (470), Symbols (1,273), UNICODE-LICENSE.txt
install.sh                     Zero-sudo SHA-256-verified Linux installer & uninstaller
scripts/install.ps1            Zero-admin SHA-256-verified Windows PowerShell installer
scripts/build-deb.sh           Debian/Ubuntu .deb package builder
scripts/update-packaging.sh    Release checksum stamper for AUR, Winget & Flatpak
packaging/                     AUR (emocon-bin), Winget & Flatpak + AppStream manifests
```

</details>

<details>
<summary><strong>Build from Source &amp; Development</strong></summary>

Requirements: **Blood `0.0.25`** (`~/.blood/bin/blood`), Clang/lld, GTK4 (`libgtk-4-dev`), libadwaita (`libadwaita-1-dev`), IBus (`libibus-1.0-dev`), libsoup-3.0 (`libsoup-3.0-dev`), libwayland (`libwayland-dev`), libX11 (`libx11-dev`), Noto Color Emoji font. UI checks also need Xvfb, xdotool and ImageMagick. To keep screenshots, set `EMOCON_UI_SNAP_DIR` to an existing directory outside the test runtime.

```bash
make build-data            # Compile ./emocon-blood (-O2) & generate data/emoji.json
make run                   # Launch Emocon (auto-builds catalog if missing)
bash ./install.sh --local  # Install your local build to ~/.local/share/emocon-app
make test                  # Run `blood check` and all Blood unit, protocol & 3,944-emoji 0-tofu tests
make check-repo            # Run static C safety, hygiene & Linux/Win32/macOS C parity checks
make test-ui               # Run the isolated Xvfb UI and geometry checks
```

</details>

## License

MIT
