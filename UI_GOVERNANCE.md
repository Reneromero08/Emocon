# Emocon UI Governance & Verification Spec

Apply these rules to the GTK4 picker and to any future frontend. The pre-commit hook runs the automated checks in section 4. The interaction checks below also cover cases for manual review.

## 1. Geometry & Layout Invariants
- **Default panel size** — Keep the default `360×400` px panel within those bounds in Compact, Normal and Large density, including populated lists, Settings, sheets and the editor. A user can resize the window.
- **GTK 4.14 sizing** — Keep both `GtkStack` homogeneity flags off. A hidden page must never dictate the visible page’s size. With an emoji fallback font, GTK can measure a digit at 136 px. The default eight-character entry request plus padding can force a width of 1,136 px even for an empty editor. Give expanding sheet and editor entries `width-chars=1`. This controls sizing without limiting input length.
- **Scrollable content** — In `add_scroll` set `propagate-natural-width=FALSE`, `min-content-width=0` and horizontal expansion. Use horizontal `GTK_POLICY_AUTOMATIC` for category pills and `GTK_POLICY_EXTERNAL` for the template list and wrapped editor and Quick Look bodies. Keep `GTK_WRAP_WORD_CHAR` so long tokens wrap. Ellipsize sheet and footer labels. Align template field labels, show full names in tooltips and avoid repeating them as entry placeholders.
- **Scrollbar gutter** — Reserve at least `14px` at the trailing edge of content under the thin overlay scrollbar so it cannot cover text, pills or keycaps.
- **Geometric controls** — Draw arrows, close, chevrons, gears, stars, pencils, bookmarks, trash cans and undo/redo icons as vector paths centered on `(w/2, h/2)`.

## 2. Visual & Palette Invariants
- **Active indicator** — Use bold logo-crimson (`#C81E32`) text/icon (or user-selected accent), no blue underline bars, and zero stale `#0078d4` / `#0067b8` defaults in light mode.
- **Selection highlight** — Use a neutral background (`rgba(255,255,255,0.06)` dark / `rgba(0,0,0,0.05)` light) with darkened accent border (`#8F1524` for crimson) so emoji colors remain undistorted across all 5 accents in both dark and light modes.
- **Dark & Light parity** — Every new widget class must define both dark and `window.emocon-root.light` rules.

## 3. Keyboard, Clipboard & Platform Invariants
- Opens with search bar focused and item `0` selected.
- `Ctrl+Arrows` moves spatially across mixed-span recents and sections. Rebuild `nav_cells` from live widget order after a view or recents refresh.
- `Ctrl+Shift+Left/Right` switches categories and preserves the active chip on rebuild. `Ctrl+Shift+Up/Down` and `Alt+Up/Down` reorder a snip within its visible pin group. In Inbox, follow the selected snip through a reorder and undo, leaving filed snips in their original slots. Use the private `EmoconSnipDrag` boxed type for card drags. Reject external plain-text drops on Snips chips.
- `Enter` picks the selection and `Shift+Enter` inverts the close preference. Trash cards cannot be inserted. `Esc` first dismisses a sheet, pending Snips read or Settings overlay. With a query, consecutive presses clear the text, release search focus and hide the picker. A normal reopen starts on Emoji. `Super+V` wakes on Snips, switches to Snips from another tab or toggles closed when already on Snips, subject to the draft guard.
- **Delivery** — Direct typing on supported backends leaves the clipboard alone. Keep `emocon_ibus_has_pending()` in the Enter-close path for asynchronous XWayland commits. Images, animated files and text containing CR, LF or a tab or exceeding 2,048 bytes use clipboard paste. Use the [native delivery paths](DESIGN.md#focus-and-delivery) or leave the item ready for manual paste.
- **File launch** — Use the XDG `OpenURI.OpenFile` portal with file descriptor forwarding and a `GtkFileLauncher` fallback on Linux. Avoid hardcoded external applications.
- **Cross-platform symbols** — Keep the public platform functions in `c/emocon_ibus.h` and `c/emocon_x11.h` available across Linux, Win32 and macOS.

### Snips interaction checks

Keep these views inside the default `360×400` panel at every density. Check long titles, unbroken text, large images and many categories in both themes.

- **Snips bar** — Keep the centered `22×22` **+** button fixed immediately to the right of the `>` chevron. Show it only on Snips. Between the chevrons, start with Inbox, Pinned, Clipboard, AI Prompts, Code, Work and Notes, followed by custom tabs and All. Show Archive when nonempty and Trash for deleted items or pending cleanup. Right-click a custom tab to rename or delete it. Keep the selected chip fully visible in the accent color while browsing, resizing, reopening and rebuilding. Selecting Inbox restores the left edge.
- **Section actions** — Place **Pause** in the first Snips section header below search, before Undo, Redo and **+ Add** when present. Verify the ten-minute countdown, indefinite pause and resume cycle across tab switches. Hide **Clear unpinned** on Pinned and filtered results.
- **Filing** — Check that Inbox contains only unfiled snips and active clips. Drag text and image clips to a category and verify one saved snip in All, no clip in Clipboard and no card in Inbox. Undo should restore the clip and remove the snip. Drag a snip back to Inbox to unfile it. Dropping a clip there changes nothing. Only active clips can be dragged to Archive.
- **Note / Snip Editor** — Focus the title for a new note and the body for an edit. Check that the Inbox pill saves General. Keep the category pills, tags, scrollable body, Monospace toggle, counts and Save reachable. Verify **Open as Note** and **Clean Note** on clipboard text. **+ New** must validate on `Enter` and on save, reuse an existing spelling and reject blank, reserved or oversized names. A rename collision or failed save must preserve the draft.
- **Unsaved changes** — Route editor keys before picker shortcuts. `Ctrl+S` saves. A changed draft must block leaving via `Esc`, tab switch, Settings or hide. Replace the header with **Discard** and **Keep** so the prompt fits. A second `Esc` keeps editing. Reverting the changes allows a clean exit.
- **Quick Look** — Unmodified `Space` opens the selected Snips card only outside text input. Preserve spaces in search, entries, templates and the editor. Wrap read-only text and shrink images. Check **Paste**, **Paste clean**, **Edit** on text snips and **Restore** on archived clips. `Space` or `Esc` dismisses the preview. Replacing it with another sheet must clear `sheet_is_quicklook`.
- **Fill template** — Focus the first distinct custom prompt. `Enter` advances or submits on the last field. **Insert** submits directly. Built-ins alone skip the form. Check that a thirteenth distinct custom field and output above 1 MiB produce errors. Clean paste must preserve names such as `{{_name_}}` and literal answers. Dismiss, hide or pick again during a clipboard read and verify that no stale result is delivered.
- **Private Copy** — A skipped copy must stay out of both history and automatic GIF capture, including repeated offers over the next 500 ms. Empty notifications and internal restores leave the one-shot armed. Verify terminal `Ctrl+Shift+C`, ordinary `Ctrl+C` and focus loss in the bridge mocks. Also check the five-second manual fallback.
- **Settings** — In **GIFs & Clips**, check **Active clipboard limit**, **Clipboard cache limit**, **Auto-archive after**, **Delete archive after** and **Snips default tab**. At `360×400` on GTK 4.14 and 4.22, Last, Inbox, All and Clip must fit on one row and reflect the saved setting. Last skips Trash. **System** exposes the GNOME **Private copy (Super+Shift+C)** switch. **Shortcuts** lists Private Copy, Quick Look and editor save.

## 4. Verification gates

Run `PATH="$HOME/.blood/bin:$PATH" bash .githooks/pre-commit` from the repository root.
1. Run Clang with `-fsyntax-only -Wall -Wextra -Wshadow -Wformat=2 -Werror=unused-function` on the Linux host sources.
2. `make check-repo` builds the binary and runs `--check-repo` for C safety, clipboard guards, namespace and asset checks, CSS rules and cross-platform symbol parity.
3. `make test` builds the catalog if missing, then runs `blood check` and `blood test`. Coverage includes template cleaning and limits, escaped TSV, category migration, archive retention and recovery, installer ownership, GIF handling, search, layout and a full-catalog Pango glyph check.
4. Check `blood lint` for unwired exports, shadowed parameters, needless clones, unmarked copies and clones in loops.
5. Run `make test-ui`. The verifier in `src/verify_ui.blood` checks positive dimensions up to `360×400` for general views and requires exactly `360×400` for the Snips editor, discard prompt, new category, Quick Look and template sheet. The chip checks also exercise `320×400` and `630×400` windows.

### Isolated Xvfb checks

The Makefile starts a dedicated Xvfb with `-displayfd` and TCP disabled. It checks the numeric display and live process, assigns a private `XDG_RUNTIME_DIR` and `TMPDIR`, forces X11, disables GTK accessibility and sets `EMOCON_NO_DELIVER=1`. It unsets the inherited Wayland, session D-Bus, IBus and input-method variables. `--verify-ui` checks that `DISPLAY` matches the runtime marker and that delivery is disabled before running xdotool. Test instances use a temporary home and XDG config, cache and data roots with GSettings and single-instance activation disabled.

- At `320×400`, `360×400` and `630×400`, an overflowing Compact row must show a single crimson label with space on both sides between the chevrons. Check Inbox, Pinned, Clipboard, AI Prompts, Code, Work, Notes, Images, All, Archive and Trash. Preserve the label’s accent pixels across resizing and scrolling. Anchor Inbox at the left edge and Trash at the right. Also check the selection after filing a clip, switching tabs, waking with `SIGUSR2` and cold starting with `--snips`.
- At each width, measure **+** before and after scrolling in both directions. Verify that the labels move while **+** keeps the same horizontal position and stays centered vertically beside the right chevron. Check that it creates a tab and disappears on Emoji, Kaomoji, Symbols and GIFs.
- `SnipsQuickLookLongLine` and `SnipsEditorLongLine` open a 400-character line of `W`s. Pixel checks require visible wrapped rows, so an empty or clipped view fails even at the right size. `SnipsAfterLongLine` checks the return to the picker.
- Other cases cover GIF animation, sheets and Trash, Inbox category selection, image filing and undo, Snips reorder and undo persistence, all four Snips default choices, all four Settings tabs, Light + Large, Back arrow centering, `Esc`, Enter-close and reopening via `SIGUSR1`, `SIGUSR2` and `--snips`.
- For screenshots, set `EMOCON_UI_SNAP_DIR` to an existing directory outside the test runtime before running `make test-ui`. The exit trap stops and waits for Xvfb and removes the entire runtime, including the temporary profile.

Linux CI also runs the wrapped IBus and C protocol tests with `G_DEBUG=fatal-warnings`, GNOME Shell 46/51 mocks and historical bridge checks through `v2.1.2`. These are separate from the five local gates.
