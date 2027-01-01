# Emocon UI Governance & Verification Spec

Every UI change—on `main` (GTK4) and on any future native Blood `pkg/ui` frontend—must satisfy these hard invariants before committing.

## 1. Geometry & Layout Invariants
- **Default panel size:** `360×400` px. No tab, sub-menu, populated snippet/clipboard/image/trash card, settings card, or action sheet may expand the window width past `360px` or height past `400px` in Compact, Normal, or Large density.
- **Scrollbar gutter:** Every scrollable container using the overlay thin scrollbar **must** reserve at least `14px` of trailing margin (`margin-end`) so the thumb never overlaps text, pills, or keycap badges.
- **No font-glyph icons for geometric controls:** Arrows (`←`), close (`×`), chevrons (`‹`/`›`), gears, stars, pencils, bookmarks, trash cans, and undo/redo icons **must** be drawn as vector paths centered on `(w/2, h/2)` rather than Unicode text glyphs.

## 2. Visual & Palette Invariants
- **Active indicator:** Bold logo-crimson (`#C81E32`) text/icon (or user-selected accent), no blue underline bars, and zero stale `#0078d4` / `#0067b8` defaults in light mode.
- **Selection highlight:** Neutral background (`rgba(255,255,255,0.06)` dark / `rgba(0,0,0,0.05)` light) with darkened accent border (`#8F1524` for crimson) so emoji colors remain undistorted across all 5 accents in both dark and light modes.
- **Dark & Light parity:** Every new widget class must define both dark and `window.emocon-root.light` rules.

## 3. Keyboard, Clipboard & Platform Invariants
- Opens with search bar focused and item `0` selected.
- `Ctrl+Arrows` moves spatially across mixed-span recents and sections; `nav_cells` is rebuilt from live DOM order on every view or recents refresh.
- `Ctrl+Shift+Left/Right` switches sub-menus and selects the first cell in the target section; chip rebuilds preserve `active_cat`. `Ctrl+Shift+Up/Down` reorders the selected snip within its active category and pin group without mutating pins; snip and clipboard card drags use private in-process `EmoconSnipDrag` `GBoxed` values (never leaking titles or accepting spoofed external text drops).
- `Enter` / `Shift+Enter` inserts/pastes the selected cell (and safely no-ops on Trash cards); `Esc` unwinds sheet → Shortcuts → Settings → search text → search focus → hide, resetting the search bar and active tab to default **Emoji** on close. `Super+V` (`SIGUSR2` / `--snips`) wakes directly on Snips, switches to Snips if open on another tab, or toggles closed if already on Snips.
- **Zero-clipboard** for normal emoji/kaomoji/symbol/text-snippet and short clipboard insertion (with `emocon_ibus_has_pending()` guarding IBus engine restore so `Enter`-close never strands queued XWayland commits); native OS paste (Mutter virtual keyboard with terminal-aware `Ctrl+Shift+V` / opt-in wlroots `c/emocon_wayland_vk.c` / Win32 `SendInput` / opt-in macOS `CGEvent`, **zero `xdotool`**) for images, multiline text (`\n`/`\r`/`\t`), and >2 KB blobs.
- **Zero hardcoded external apps:** File opening uses XDG `OpenURI.OpenFile` portal with FD forwarding (Flatpak-safe) + `GtkFileLauncher` fallback.
- **Cross-OS C symbol parity:** Every symbol declared in `c/emocon_ibus.h` and `c/emocon_x11.h` must exist in Linux, Win32, and macOS backends.

### Snips interaction checks

Keep these views inside the default `360×400` panel at every density. Check long titles, unbroken text, large images and many categories in both themes.

- **Snips bar** — Keep the **+** chip available to create tabs and the **Pause** pill visible on Snips. Verify the ten-minute countdown, indefinite pause and resume cycle. Right-click a custom tab to rename or delete it. Keep Archive and Trash available even when empty. Both active clips and snips can be pinned, trashed or dropped on categories. Category drops save clips as snips and move existing snips. Only active clips can be dragged to Archive.
- **Note / Snip Editor** — Use the full-pane `"editor"` child of `ctx->stack`. Keep the title, category pills, tags, scrollable body, Monospace toggle, live line and character counts and Save reachable. Check **Open as Note** and **Clean Note** on clipboard text. Route editor keys before picker shortcuts. `Ctrl+S` saves, and a failed save preserves the draft. With changes, `Esc` reveals **Discard** and **Keep**. A second `Esc` keeps editing.
- **Quick Look** — Outside search, `Space` previews the selected Snips card in a docked sheet. Wrap read-only text and shrink images to fit. Verify **Paste** and **Paste clean** for text and **Restore** for archived clips. `Space` or `Esc` dismisses the preview.
- **Fill template** — Show a scrollable sheet with one entry per distinct prompt (up to 12). Focus the first entry. `Enter` advances and inserts on the last field. **Insert** submits directly. Built-ins alone require no form.
- **Settings** — In **GIFs & Clips**, check **Active clipboard limit**, **Clipboard cache limit**, **Auto-archive after**, **Delete archive after** and **Snips default tab** (Last, All, Clip). Last skips Trash. **System** exposes the GNOME **Private copy (Super+Shift+C)** switch. **Shortcuts** lists Private Copy, Quick Look and editor save.

## 4. Mandatory Pre-Commit & CI Verification Gate (`.githooks/pre-commit`)
1. Strict C check: `clang -fsyntax-only -Wall -Wextra -Wshadow -Wformat=2 -Werror=unused-function` across all Linux C host files.
2. Pure-Blood repo governance (`make check-repo` → `./emocon-blood --check-repo`): enforces zero `xdotool`/`xclip`/`xsel`/`wl-copy`/`wl-paste` or hardcoded external apps in `c/`, zero raw `fopen()` outside `c/emocon_ibus.c`, guarded `gdk_clipboard_set_*`, zero unguarded `emocon_ibus_restore_sync()` in `c/emocon_host.c`, API key non-exposure, canonical namespace/UUID, zero `*.py` files, clean CSS palette & full-bleed GIF cards, and Linux/Win32/macOS C symbol parity.
3. `make test` (`blood check` + `blood test` — **40 suites** covering layout/placement, catalog/FE0F/binary cache/bitmask search, symbols/kaomoji, fuzzy/frecency/snippets, config sanitization/corruption/backup, disk-backed clipboard budget/unpin/trash/orphan-recovery, GIF vault/online TTL cache/header validation/unlisted-payload reconciliation, bounded O(n) Markdown-to-plain-text cleaning & clean-paste protocol, Snips organization/pinned-first reorder/recat/undo, `Super+V` & KDE/Hyprland/Sway shortcut sync, XWayland Enter-close IBus queue safety, onboarding path resolution, Windows/Linux installers & ownership guards, repo governance rules, full host protocol end-to-end, adversarial queries/TSV invariants, and 3,944-emoji Pango 0-tofu check).
4. `blood lint` clean of unwired exports, shadowed params, needless clones, unmarked `Copy` structs, and `clone_in_loop` allocations (also enforced in Linux CI).
5. `make test-ui` (`./emocon-blood --verify-ui` in Xvfb, 100% Blood): **46 checks** covering `<= 360×400` across Emoji, Kaomoji, Symbols, GIFs (incl. live animated pixel-diff verification, Vault/Trash/Sheet), Snips (All, Clipboard, Trash, Sheets, live `Ctrl+Shift+Down` reorder + `Ctrl+Z` undo persistence), all 4 Settings tabs (General, GIFs & Clips, System, Shortcuts + `Ctrl+/`), Light+Large mode across tabs; pixel-verifies Back arrow centering (`<= 1.5px`); verifies 3-stage `Esc`, `Enter`-close + reset-to-Emoji, `SIGUSR1` hide/re-show, and `SIGUSR2` (`Super+V`) / `--snips` cold-start.
6. **Visual screenshot review:** Inspect screenshots of every modified view before declaring done.
7. **Future Blood `pkg/ui` parity rule:** Any future native Blood `pkg/ui` frontend cannot replace the GTK4 host on `main` until it passes the same `--verify-ui` geometry, color-emoji 0-tofu, animated GIF, centering, keyboard, and screenshot parity checks against this spec.
