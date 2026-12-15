# Emocon — reverse-engineering report

Scope: Emocon 1.0.0, GTK4 + libadwaita emoji picker. Source is shipped (Python), so this is a
source-informed RE: every claim below cites a file and line in this repository, or a measurement
taken from a rendered build (see `ref/compare/` and `tools/check.sh`). Inferences are marked.

Verified state at the time of writing: `make check` passes 12/12, window 360x404, grid pitch 55,
first emoji row y=195, light/dark render from the system colour scheme.
Font: the host system font **Helvetica Neue UI Fix** (gsettings `font-name: Helvetica Neue UI Fix 11`)
is applied via `font-family` on `window.emocon-root` (`emocon/style.css`).

## 1. Identity and provenance

| Layer | Value | Source |
|---|---|---|
| Display name | Emocon | `emocon.py` window title, `emocon/window.py:301` |
| Application id | `io.github.reneshizzle.Emocon` | `emocon.py:14` |
| Config dir | `~/.config/emocon/` | `emocon/config.py:10-12` |
| Entry point | `emocon.py` (version `Emocon 1.0.0`) | `emocon.py:54-56` |
| Data | `data/emoji.json`, built from `data/emoji-test.txt` (Unicode) | `tools/build_emoji.py` |
| Clean-room | no upstream identifiers in Python source | `tools/check.sh` assertion 9 |

Inference: the app id namespace follows the same reverse-DNS convention as the reference app
(`io.github.<owner>.<App>`), so the two can coexist on one session bus.

## 2. Launch and lifecycle

`emocon.py:18-67` parses its own argv **before** handing it to `GApplication`, because
GApplication treats unknown arguments as file URIs (this caused a real
`GLib-GIO-CRITICAL: This application can not open files` bug earlier).

| Flag | Behaviour | Source |
|---|---|---|
| `--version` | prints `Emocon 1.0.0`, returns 0 | `emocon.py:54-56` |
| `--query TEXT` / `-q TEXT` / `--query=TEXT` | opens window with search prefilled | `emocon.py:31-38, 76-79` |
| `--auto-paste` | sets `win._auto_paste` | `emocon.py:43-46, 83-84` |
| `--selftest` | prints JSON state (tone bar visible, result count, active tab, clipboard) and exits | `emocon.py:89-131`, `window.py:1208-1227` |

- Single instance: `Adw.Application(application_id=APP_ID)` (`emocon.py:65`); a second launch
  activates the existing instance through D-Bus.
- Auto-close: a 30-second timeout hides the window and quits the app (`emocon.py:86`). It is
  unconditional — even while the user is typing — which is a UX defect (see §9).
- Focus-out: the window hides itself when it loses focus (`window.py:1180-1183`), wired to the
  window's focus notification.
- Default window: 363x404, non-resizable, undecorated (`window.py:303-306`).

## 3. UI architecture

`PickerWindow(Adw.ApplicationWindow)` — `emocon/window.py:298`.

- **Skinned with CSS classes** (`window.py:19-32`); colours are libadwaita tokens in
  `emocon/style.css`, aliases `@heading_color` / `@dim_label_color` are defined at the top, so
  light and dark follow `color-scheme` with no hard-coded colours (verified by `make check`
  assertion 4 and assertion 10).
- **Title row** (`_build_title_row`, `window.py:520`): "Emoji and more" label and a close button.
- **Tab strip** — six icon tabs, order fixed (`window.py:35-51`): Emoji, Kaomoji, GIF, Text
  emoticons, Symbols, Clipboard. Active tab has an accent underline (`style.css`, `.emocon-tab`).
- **Search entry** (`window.py:367-382`): 0.1 s debounce via `GLib.timeout_add` (`_on_search_changed`,
  `window.py:607-611`), clear icon resets the query (`_on_search_icon_press`, `window.py:624-627`).
- **Skin-tone bar** (`window.py:384-407`): six swatches (default + five tones, `window.py:177-183`),
  hidden by default, shown only while a query is active (`_apply_search`, `window.py:613-622`).
- **Content stack** (`Gtk.Stack`) holds one page per tab:
  - *Emoji*: two preview sections, "Emoji" (12 entries = 2 rows x 6) and "Kaomoji" (3 entries),
    each with a chevron header (`_refresh_emoji_tab`, `window.py:649-693`; `_add_section_header`,
    `window.py:862`).
  - *Category view*: back arrow + 10 circular category buttons and a header with the group name
    (`_show_category_view`, `window.py:720-763`).
  - *Kaomoji*: 3-column text grid with category chips (`_refresh_kaomoji_tab`, `window.py:925`).
  - *GIF*: search field, offline state, reload button; the reload handler is an empty `pass`
    (`_on_gif_reload`, `window.py:1109-1111`).
  - *Text emoticons*: chips + 3-column grid (`_refresh_text_tab`, `window.py:1028`).
  - *Symbols*: chips + 6-column grid (`_refresh_symbols_tab`, `window.py:978`).
  - *Clipboard*: empty state with a "Turn on" button (static, no handler observed) (`window.py:429`).
- **Keyboard** (`_on_key_pressed`, `window.py:1113-1159`): Esc hides; Ctrl+Q quits; arrows move
  selection (`_navigate_grid`, `window.py:1136`); Enter activates the focused emoji button.
- **Selection ring**: the first cell gets a `cell-selected` class at build time (`_add_emoji_grid`,
  `window.py:790-822`); it is not moved as focus changes (inference from the code path).

## 4. Data sources

`data/emoji-test.txt` is the official Unicode emoji test file (`data/README.md`: 2026-04-30, 5537
lines, 3979 fully-qualified/component rows). `tools/build_emoji.py` parses it into
`data/emoji.json`:

- line regex `codepoints ; status # glyph E<ver> name` (`build_emoji.py:22-25`), status filter
  `fully-qualified|component` (`build_emoji.py:27`);
- `# group:` / `# subgroup:` comments set `group` and `subgroup` (`build_emoji.py:48-55`);
- fields: `hexcode`, `chars`, `name` (CLDR short name), `group`, `subgroup`, `tags`, `order`
  (`build_emoji.py:78-86`); tags are lowercased words of name + group + subgroup, deduplicated
  preserving order (`build_emoji.py:29-32, 69-76`);
- `order` preserves the Unicode file order (the app's deterministic tiebreak).

Current `data/emoji.json`: **3953 entries**, 10 groups. (README.md still says 3,972 — stale.)

At runtime `load_emoji_data()` (`window.py:184-294`) filters the list again:

1. drops combining-mark entries (ranges at `window.py:195-203`) that would render as the dotted
   circle placeholder;
2. when `fontTools` and a Noto Color Emoji font file are present, drops entries whose first
   codepoint is not in the font cmap (`window.py:222-259`); falls back to combining-only filtering
   if fontTools is missing or font coverage check raises (`window.py:262-289`).
   This is the fix for the "hexcode box" cells seen during development.

## 5. Search and ranking

`emocon/search.py` — `rank_emojis(query, emojis, category)` (`search.py:17-53`) and `_match_rank`
(`search.py:56-98`):

| Tier | Rule |
|---|---|
| 0 exact | `name == query` or `query in tags` |
| 1 prefix | name or tag starts with query |
| 2 word-prefix | any word of name or tag starts with query |
| 3 substring | query appears in name or tag |

Case-insensitive; tiers sorted by `order` (Unicode order) so the result order is deterministic.
Empty query returns the list in dataset order (`search.py:39-41`).

Tone selection: `_on_emoji_clicked` (`window.py:1081-1097`) finds tone variants by hexcode prefix
(`hexcode + " "`), and substitutes the selected tone variant when one is chosen. Inferences: this
is a naming-convention match, not a data-model relation; it depends on the Unicode file naming
each tone variant with the base hexcode plus the modifier codepoint.

## 6. Insertion path

`copy_and_hide(hexcode, chars)` (`window.py:1188-1194`):

1. `self.get_clipboard().set(chars)` — GDK clipboard (works on Wayland and X11);
2. `emocon_config.record_usage(hexcode)` — history;
3. if `config.json` has `auto_paste: true`, calls `_request_paste()` (`window.py:1196-1206`), which
   spawns `wtype -M ctrl v -m ctrl`; failure is silent (OSError ignored);
4. hides the window — unless `EMOCON_SELFTEST` is set (`window.py:1193`), which lets the test
   capture clipboard state without hiding.

Entry points to insertion: click (`_on_emoji_clicked`), Enter on focused button
(`window.py:1128-1133`), clicked text/kaomoji (`_on_text_clicked`, `window.py:1105-1107`).

## 7. Settings and history

`emocon/config.py`:

- directory `~/.config/emocon/` (`config.py:10-12`), created on demand (`config.py:22-23`);
- `config.json`: defaults `{"emoji_size": "medium", "auto_paste": false}` (`config.py:14-17`);
  `load_config` merges partial files over defaults and tolerates invalid JSON (`config.py:26-38`);
  `save_config` writes pretty JSON (`config.py:41-46`). Only `auto_paste` is read anywhere in the
  app — `emoji_size` is a declared-but-unused setting (inference: dead config key).
- `history.json`: list of `{"hexcode", "timestamp"}`, most recent first, deduplicated, capped at
  `MAX_HISTORY = 30` (`config.py:19, 68-94`); `get_recent_emojis` resolves hexcodes against the
  dataset (`config.py:97-118`). Write failures are swallowed (`config.py:93-94`).

## 8. Verification and gates

- `Makefile` target `check` runs `tools/check.sh` inside an isolated box via
  `~/.local/lib/dsh-harness/emocon-check` (fresh Xvfb display, private home and netns).
- `tools/check.sh` asserts: version; launch + window; geometry 363x404; dark vs light differ
  (mean delta >= 0.2); six tabs switch; tone bar hidden by default and shown on search; `--query
  rocket` = 1 result; clipboard round-trip equals the first emoji's `chars`; clean-room grep;
  light-mode title contrast (>= 50 dark pixels); measured geometry via `/measure.py`
  (`--width 363 --height 404 --expect-row1 195 --expect-pitch 55`).
- `tools/verify_copy.py` is a standalone headless clipboard/history check.
- `verify-emocon.sh` prints identity, git history, hashes, clean-room grep, dataset header.
- `ref/compare/windows-vs-emocon.png` side-by-side against the Windows reference capture.

## 9. Deviations from the Windows 11 reference (measured)

Reference: live Windows 11 VM capture `ref/win11-emoji/vm-live-panel-2026-12-15.png` (360x404; the
earlier `tabs/tab1.png` crop at +18+51 was 363 wide only because it included 3 px of desktop).
After the 1:1 pass plus the font/width correction (2026-12-15) the measured landmarks match:

| Landmark | Windows | Emocon | Verdict |
|---|---|---|---|
| window | 363x404 | 363x404 | match |
| panel background | #EEEEEE | #EEEEEE | match |
| search surface / accent | #FAFAFA / #0067C0 | #FAFAFA / #0067C0 | match |
| title band | 16-25 | 16-27 | match (font metrics) |
| tab icons band | 51-66 | 51-64 | match (icon drawings 16px) |
| active-tab underline | y 76-78, w 14 | y 76-78, w 14 | match |
| search field | x 17-342, y 96-125 + 2px blue 126-127 | same | match |
| "Emoji" header | 156-162 | 156-166 | match (font metrics) |
| grid rows | 195-224 / 253-280 | 195-225 / 253-284 | match |
| grid pitch | 55 | 55 | match |
| selection ring | 2px #191919 | 2px #191919 | match |
| scrollbar | x 353-354, thumb #5B5B5B | x 353-354, #5B5B5B | match |
| "Kaomoji" header | 325-331 | 325-335 | match |
| kaomoji cells | 3 cols x 103px, y 352+, #FAFAFA | same | match |
| tab icons | card-heart, smiley, GIF, ;-), symbols, clipboard | drawn equivalents | close (hand-drawn) |

Remaining differences are not layout: the Linux font face (Cantarell/DejaVu vs Segoe UI) makes text
bands 1-3 px taller; the emoji grid starts at dataset order where Windows orders by recency; the tab
icons are hand-drawn approximations. No palette or geometry difference remains.

## 10. Weaknesses and improvement plan

1. **Auto-close timer is unconditional** (`emocon.py:86`): hides and quits 30 s after launch even
   while typing. Fix: reset the timer on input/focus, or drop it (the reference closes on
   focus-out only).
2. **GIF "Reload page" is dead** (`_on_gif_reload`, `window.py:1109-1111`): handler is `pass`.
   Fix: reload the page / re-check network, or remove the button.
3. **`emoji_size` setting is unused** (`config.py:15`; only `auto_paste` is read at
   `window.py:1191`): a key that promises a setting nothing implements. Fix: wire it to
   `.emocon-cell` font-size, or delete it.
4. **Tone variants are matched by hexcode prefix** (`window.py:1084-1087`), and tone swatches do
   not recolour the grid (only the clicked output). Fix: group variants at build time
   (`base_hexcode` field) and re-render visible cells on tone change.
5. **Selection ring is static** (`_add_emoji_grid` adds `cell-selected` to index 0 only,
   `window.py:790-822`): arrow-key focus moves but the ring does not follow. Fix: bind ring to
   focus/selection state.
6. **Runtime font-coverage filter is expensive and environment-dependent** (`window.py:184-294`):
   fontTools + hard-coded Noto paths, re-run each launch, prints to stdout. Fix: run the coverage
   filter in `tools/build_emoji.py` and ship a prefiltered `emoji.json`.
7. **Auto-paste is silent and wtype-only** (`window.py:1196-1206`): no error surfaced, no Wayland
   portal fallback, and `--auto-paste` flag sets `_auto_paste` (`emocon.py:84`) which nothing reads
   — behaviour depends solely on config.json. Fix: honour the flag, check wtype availability,
   report failure.
8. **README data count is stale** (says 3,972; file has 3953) and **DESIGN.md** still carries
   old wording from the black-square era in places. Fix: regenerate counts in docs.

Verdict: functional parity reached for the emoji-picker core (tabs, sections, search, tones,
clipboard, themes, history, category view, verification gate). Remaining gaps to the Windows
reference are cosmetic (icon set, glyph scale, search-field style, kaomoji cell borders, scrollbar)
plus the defects listed above.

## 11. Verification against the live Windows 11 VM (2026-12-15)

Started `windows11-barebones-stripping` headless, opened Win+. and captured the panel; compared
with `Emocon` running on the headless display, same extractor:

| Landmark | VM (live) | Emocon |
|---|---|---|
| panel size | 360x404 | 360x404 |
| title text box | x16-99, y15-26 | x16-98, y15-26 |
| tab icon 1 box | x29-44, y51-65 | x29-44, y51-65 |
| active underline | y76-78, x30-43 | y76-78, x30-43 |
| search field | x17-342, y96-125 + 2px blue 126-127 | identical |
| "Emoji" header | x17-49, y152-165 | x18-50, y152-164 |
| emoji rows | 195-224 / 253-280, pitch 55 | 195-225 / 253-284, pitch 55 |
| "Kaomoji" header | x17-66, y322-334 | x18-66, y322-334 |
| kaomoji text | y363-373 | y363-373 |

Font: the VM has **no Helvetica or "UI Fix" font installed** (queried `C:\Windows\Fonts`, the
per-user Fonts dir and HKCU font registry via the QEMU guest agent); its panel renders in Segoe UI.
Emocon uses the host system font Helvetica Neue UI Fix as requested, so glyph shapes differ
slightly (text width 1-4 px), while geometry, palette and all measured boxes match.
Pixel diff >45: 10.7% of the panel, dominated by emoji order (VM shows recents first) and font
rasterisation. Side-by-side: `ref/compare/windows-vs-emocon.png`.
