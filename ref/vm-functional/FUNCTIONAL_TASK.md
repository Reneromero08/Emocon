# Emocon — Functional 1:1 Parity Task

You own all edits in the Emote repo (`/run/media/reneshizzle/860_1/CCC 2.0/AI/Emote`).
Make Emocon functionally match the live Windows 11 emoji panel (Windows build 10.0.26100.8521)
as measured in the headless VM. Keep the existing clean-room, system-font, light/dark palette
constraints. Do **not** launch any GUI window on the host display; test only under the existing
headless `/tmp/opencode` sandbox/`:98` setup or plain non-presented GTK tests. Do not run
`git commit`; leave the working tree ready for review. `make check` must pass at the end.

## Measured reference data (read these files)

These reference files are / will be copied into the repo read-only as
`ref/vm-functional/vm_windows_data.json` and `ref/vm-functional/emocon_reference_extra.json`
(use those paths inside the sandbox; `/tmp/opencode` is not visible inside the model sandbox).
`ref/`, `tools/check.sh`, `Makefile`, `.git` are read-only in the sandbox — do not try to edit
them; they are evaluator-owned. Copy data you need into writable `data/` using a script.

- `ref/vm-functional/vm_windows_data.json` — exact live Windows content extracted from the panel:
  - `kaomoji`: dict in order: `Classic Ascii Emoticons`, `Happy`, `Greeting`, `Acting cute`,
    `Sad`, `Angry`, `Surprised/Speechless` (each is an ordered list of strings).
  - `symbols`: includes `Recent` (the pristine 12 default symbols) plus 7 categories:
    `General punctuation`, `Currency symbols`, `Latin symbols`, `Geometric symbols`,
    `Math symbols`, `Supplemental symbols`, `Language symbols` (ordered lists).
- `ref/vm-functional/emocon_reference_extra.json` — measured defaults/orders/search cases:
  - `panel_size`: `[360, 400]` (the live panel is 360x400; old 404 was wrong, it included 4 px desktop)
  - `home_default_emoji_chars` (12), `emoji_recent_default_chars` (24)
  - `kaomoji_recent_default` (12 strings)
  - `symbols_recent_default` = use `symbols.Recent` from `vm_windows_data.json` (should match)
  - `emoji_category_order`, `kaomoji_category_order`, `symbols_category_order`
  - `search_cases`: exact result char lists for queries: `rocket`, `astronaut`, `shrug`, `pizza`,
    `smile`, `happy`, `heart`, `flag`, `zzzz` (and fallback for others).
- Existing pristine tab captures are in `ref/win11-emoji/tabs/` (360x400 panel crops are at
  `/tmp/opencode/refcrops` outside sandbox; not needed). The numbers below are authoritative; do not rely on vision.

Copy the needed data into the repo deterministically (e.g. `data/windows_panels.json`) and load it
from the app. Do not hand-edit `data/emoji.json`; adapt runtime filtering/search.

## Hard constraints to preserve

- Window content size exactly **360x400**, non-resizable, undecorated. Existing light/dark palette
  and `.dark` CSS class switching stay. Font family stays `Helvetica Neue UI Fix` / existing CSS.
- Clean-room: keep `tools/check.sh` clean-room check passing. In particular the lowercase word
  `smile` must not appear in Python source (`*.py`); keep any search keywords/query-case strings
  in JSON data files, not Python literals. No `mijorus`.
- `python3 emocon.py`, `--version`, `--query/-q`, `--auto-paste`, `--selftest` must keep working.
- Persistent files live under `~/.config/emocon/`. Tests in `tools/check.sh` should isolate config
  (e.g. temporary HOME/XDG dir) so they don't pollute real data.
- Remove the unconditional 30-second auto-quit timer in `emocon.py`. Panel closes on Esc, close X,
  or focus loss/click outside (existing focus notify), not on a timer while typing.

## Pages and navigation (major mismatch today)

Live panel has 6 top icons on the **home** page (relative panel coordinates):
- icon centers x = 36, 77, 117, 159, 199, 240, y = 58; icon boxes about 15x15 around y=51..65.
- Order/semantics: **HOME** (rounded-square heart/sticker), **EMOJI** (smiley circle), **GIF**
  (GIF box), **KAOMOJI** (`;-)`), **SYMBOLS** (`%`/`Δ+`), **CLIPBOARD** (clipboard).
- Active page has blue underline 16x3 px at y=76..78 centered under active icon.
- There is **no** separate “Text emoticons” tab. Delete that invented page/tab.
- Current wrong “Categories” action on the grid title button: live title-row buttons
  (`x=109..124` and `x=129..144`, `y=13..28`, next to “Emoji and more”) have no visible effect.
  Keep them as no-op icon buttons (no category-opening action).
- Title row unchanged: “Emoji and more” x~16-99 y~15-26, close X top-right.

Page state machine:
1. **home** (default): 6-icon strip, search entry, Emoji section + Kaomoji section (below).
2. **emoji**: strip is replaced by a toolbar at same height (y 45..85):
   back arrow at x~23 (returns home), then 7 category buttons at x centers
   `75, 116, 157, 198, 239, 280, 321`, y=58:
   `Recent (clock), Smiley faces and animals, People, Celebrations and objects,
   Food and plants, Transportation and places, Symbols`; active underline under selected category
   (default `Recent` = clock icon, blue 16x3 at y76..78).
   Search entry visible below toolbar with placeholder **“Search emojis”** (same box x17..342,
   y96..127, 2px blue underline y126..127).
3. **gif**: toolbar: back arrow x~23, clock icon x~75 (inactive), GIF icon x~117 active
   (underline under GIF icon x108..123). Content: search entry placeholder **“Search Tenor GIFs”**
   at y96..127 with magnifier; warning triangle centered ~x179,y192..218; title **“You're offline.”**
   y~244..254; body **“Check your network and try again.”** y~264..274; button **“Reload page”**
   box x121..238,y290..320. Clicking Reload must actually rebuild/refresh the offline state
   (handler must not be `pass`; no crash). Back returns home.
4. **kaomoji**: toolbar: back arrow x~23, clock icon x~75 (active underline by default), then a
   horizontally scrollable chip strip (text chips e.g. `Classic Ascii Emoticons`, `Happy`, …) with
   small left/right scroll arrow buttons at x~58..73 / x~343..357 when overflow.
   **No search entry on this page.** Clicking clock scrolls to top; clicking a chip scrolls to that
   section and underlines the active chip (blue 16x3 at y76..78). Content is a vertically stacked
   list in order: `Recent` section (default 12 recent kaomoji), then each category section below:
   `Classic Ascii Emoticons`, `Happy`, `Greeting`, `Acting cute`, `Sad`, `Angry`,
   `Surprised/Speechless`. Section headers at left x~17, text y~108..121 when at top; 3-column grid
   of cells: cell fill `#FAFAFA`, 1px border `#C8C8C8`/gray, rounded ~3px, cell box ~107x30 px,
   x centers `69, 179, 290`, row top-to-bottom pitch 35px, first row y~136..165 (center ~151).
   Cell text centered (~13px). Clicking a cell copies/inserts its exact string, moves it to front
   of Recent, keeps the panel open; updates Recent section. Back returns home.
5. **symbols**: same toolbar structure as kaomoji (back arrow, clock active default, scrollable
   chips: `General punctuation`, `Currency symbols`, `Latin symbols`, `Geometric symbols`,
   `Math symbols`, `Supplemental symbols`, `Language symbols`), **no search entry**.
   Content stacked: `Recent` section (default 12 symbols from extracted `symbols.Recent`) then each
   category section. 6-column grid: cell box ~50x49 px, x centers `42, 97, 152, 207, 262, 318`,
   row pitch 55px, first row y~136..185 (center ~161); glyph centered ~22px. Clicking a cell
   copies/inserts glyph, moves to front of symbols Recent, keeps panel open. Back returns home.
6. **clipboard**: uses the **home 6-icon strip** with CLIPBOARD underlined (no back arrow);
   **no search entry**. Disabled state (default): centered line-art clipboard/smiley icon around
   y162..214, title **“Let's get started”** (~y238..250), body **“Turn on clipboard history to
   copy and view multiple items.”** wrapped 2 lines (~y258..280), button **“Turn on”** box
   x136..223,y304..332. Clicking Turn on sets `clipboard_history_enabled: true` in config, reads
   current clipboard text if non-empty into history, and shows enabled view:
   header **“Clipboard”** left (section-header style, y~108..121 area) and **“Clear all”** button
   at top right; cards for clipboard items (white rounded rect, border/shadow, text left, `…`
   menu button and pin glyph at right). Clicking card copies text to clipboard/keeps panel open;
   `Clear all` empties list; persist list (`clipboard_items`, most recent first, max ~25).
   While enabled, optionally poll clipboard every ~500 ms to append new unique text items.
   Pressing Turn on again after disabled or Clear all should render correct state.

## Home page content

- Search entry placeholder **“Search”**; width same x17..342,y96..127; primary magnifier icon,
  secondary clear × icon activates when text non-empty (clicking clears query and restores view).
- Default (no query): 
  - `Emoji` section header at x~17,y~152..165 with right chevron button box around x~315..343
    (clicking chevron or its area opens the **emoji** page).
  - Emoji preview: 12 recent emojis in 2 rows x 6 cols using existing 55x55 cells and geometry
    (row glyph boxes ~y195..224 and y252..280; x centers 43,97,152,207,261,316). Default list =
    `home_default_emoji_chars`; after any emoji use, new item moves to front (recent list max 24,
    default seeded with `emoji_recent_default_chars`; home shows first 12 of that list).
    First cell has selection ring.
  - `Kaomoji` section header at ~y322..334 with chevron button; clicking opens **kaomoji** page.
    Preview grid 3 columns (same cell style as kaomoji page) showing Recent kaomoji (seeded with
    `kaomoji_recent_default`); content scrolls.
- Query non-empty on home:
  - Search is over **base emojis only** (exclude skin-tone variant entries whose hexcode contains
    any of `1F3FB 1F3FC 1F3FD 1F3FE 1F3FF`; exclude Component-only entries such as standalone skin
    tone/hair components). Show header `Emoji`; no Kaomoji section. Show chevron only if total results > 12.
  - Result list: if `query.lower()` is in reference `search_cases`, use that exact ordered char
    list (covers rocket=4, astronaut=3, shrug=3, pizza=2, smile=23, happy=27, heart=36, flag=275,
    zzzz=0; search_cases data must live in JSON, not Python string literals). Otherwise fallback
    to existing name/tag ranking on base emojis (case-insensitive exact/prefix/word-prefix/
    substring). E.g. query `x` should still return >12 results.
  - Preview shows at most 12 results (2 rows x6); if total > 12 show the header chevron button;
    clicking it opens the **emoji** page keeping the query and showing all results.
  - If 0 results: content area is completely blank (no header, no “No results” label/icon,
    no empty-state). Tone row hidden.
  - Search results grid has no visible selection ring initially; pressing Enter inserts/copies the
    first result and selection ring appears on it; arrow-key navigation selects visible cell(s).

## Emoji page content

- Query empty: header = selected category name (e.g. `Recent`, `Smiley faces and animals`, …)
  at x~17,y~152..165; grid of base emojis 6 columns (existing 55x55 cells/grid spacing).
- Category mapping from `data/emoji.json` base entries (exclude tone variants; exclude Component):
  - `Recent`: recent emoji history list (default 24 `emoji_recent_default_chars`; display up to 24
    in scrollable grid; after emoji use new item moves front/truncate 24; home shows first 12).
  - `Smiley faces and animals`: groups `Smileys & Emotion` + animal subgroups of `Animals & Nature`
    (subgroups starting `animal-`).
  - `People`: group `People & Body`.
  - `Celebrations and objects`: groups `Activities` + `Objects`.
  - `Food and plants`: group `Food & Drink` + plant subgroups of `Animals & Nature`
    (`plant-*`).
  - `Transportation and places`: group `Travel & Places`.
  - `Symbols`: groups `Symbols` + `Flags`.
  Preserve Unicode dataset order within each group (tone variants are grouped, not separate cells).
  First cell has selection ring.
- Query non-empty: same search behavior as home but **all** results shown (scrollable), header
  `Emoji`, no 12 cap / no chevron; clearing query returns to previously selected category view.
  Typing search in category view searches globally.
- Query survives home→Emoji via header chevron; back arrow returns home.

## Skin-tone selector

- Tone row is NOT a global bar between search and content. It sits inside the grid content,
  directly below the section header and above the grid, only when tone-capable results exist:
  - Emoji page `People` category always shows it; search results show it if any result is
    tone-capable (e.g. rocket/astronaut/shrug yes; smile/heart/pizza/flag no); home preview never
    shows it.
- 6 circular swatches; measured centers x = 34,75,116,157,198,238 and y center ~202
  (circle ~16px + selected 2px ring). Fill colors sampled from live light theme:
  `#FFC83D`, `#F7D7C4`, `#D8B094`, `#BB9167`, `#8E562E`, `#613D30`; selected swatch has 2px
  blue ring `#0067C0` (default index 0).
- Clicking swatch sets global `tone_index` 0..5, ring moves, and **all visible tone-capable emoji
  cells immediately re-render using the matching skin-tone variant**; selection persists across
  category switches, pages, and panel reopen (persist in config e.g. `tone_index`).
- Tone variants: map base hexcode to variant hexcode by removing/inserting the tone modifier
  token (`1F3FB`..`1F3FF`) in the hexcode token list; index 0 = base glyph, 1..5 = tones.
  Clicking/Enter on a tone-capable base emoji uses selected variant chars and records the variant
  in recent/history. Hover/tooltip optional.

## Activation / clipboard / keyboard

- Clicking a cell (emoji/kaomoji/symbol) or pressing Enter on focused cell:
  - copies the text to the GTK clipboard (Linux delivery mechanism; documented deviation from
    Windows TSF insertion), records history/recent, updates recents UI, **does not hide the panel**
    (Windows panel stays open so multiple items can be inserted).
  - if config `auto_paste` is true OR `--auto-paste` flag was passed (flag must actually be honored,
    not dead like today's `win._auto_paste`), call `wtype -M ctrl v -m ctrl` when available, with
    failure handled silently/safely. `emoji_size` config key: either wire to cell font scaling or
    remove cleanly (don't leave a dead setting).
- Selection ring: 2px dark border (use existing `cell-selected` style) moves with keyboard focus;
  arrows Left/Right/Up/Down navigate visible grid row-major, wrap within that grid (like Windows),
  auto-scroll focused cell into view; Enter activates focused cell; tooltip text = emoji name for
  emoji cells (and cell text for kaomoji/symbols).
- Search entry focus: typing works; Down moves focus to first result selecting it; Enter activates
  first/focused result; Esc hides window; clicking outside/focus loss hides window; close X hides;
  Ctrl+Q may quit app. No timer auto-close.
- `copy_and_hide` may remain for compatibility but new click/Enter activation must keep open.

## Layout / visual details to preserve or fix

- Window 360x400 exact; existing light/dark colors: light `#EEEEEE` bg, `#FAFAFA` cells/fields,
  `#0067C0` accent, `#191919` text, `#5B5B5B` dim; dark `#202020` bg, `#2B2B2B`, `#4CC2FF`,
  `#FFFFFF`, `#9E9E9E`. Keep existing CSS palette/font; add classes as needed for toolbar/chips/
  cells/clipboard. Set icon buttons glyphs to live-like: use cairo drawings or symbolic icons.
- Top strip icons and toolbar icons as described; active underline blue 16x3 at y76..78.
- Kaomoji/Symbols pages hide search entry and use section headers at y~108; GIF/Emoji pages show
  their search entries at y96..127 with header y~152. Title row stays same.
- Keep thin 2px overlay scrollbar where applicable; scrollable content clipped cleanly.
- Update `README.md` (count 3,972 -> 3,953; describe real features), `DESIGN.md` wording if stale,
  and `REVERSE-ENGINEERING.md` only if needed; docs should not claim old fake tabs/text.

## Automation contract (for evaluator tests)

Keep `PickerWindow` importable from `emocon.window` with constructor
`PickerWindow(application=None, emoji_data=None)` and expose:
- `self.page`: str in `home|emoji|gif|kaomoji|symbols|clipboard`
- `self.show_page(name)` switching pages exactly like the live top strip/back arrows; switching
  between home and emoji preserves the current search query (clicking `show_page('emoji')` while
  a home search is active shows full results)
- `self.emoji_category`: str current emoji category (e.g. `Recent`); `self.show_emoji_category(name)`
- `self.select_kaomoji_chip(name)` / `self.select_symbols_chip(name)` to jump/select a chip
  (clicking chip behavior; `Recent` selects clock/top)
- `self.query`, `self.search_entry` (Gtk.Entry), `self.tone_bar` (Gtk.Widget), `self.tone_index`
  (0..5); keep `_apply_search()` debounce target; implement `set_tone(index)` that selects a
  tone swatch (same effect as clicking it: updates ring, grid glyphs, config)
- `self._get_emoji_buttons()` -> list of visible emoji cell widgets in order, each with
  `_emoji_data` dict; `self._get_kaomoji_buttons()` / `._get_symbols_buttons()` ->
  visible cell widgets in order with `get_label()` returning exact cell text
- `self.selftest_state()` JSON keys at least: `page`, `active_tab` (6-icon index where applicable),
  `category`, `query`, `result_count`, `tone_bar_visible`, `tone_index`, `clipboard`,
  `chevron_visible` (search preview chevron)
- Activation methods may be called via `button.emit("clicked")`; clicking/Enter keeps window
  visible, copies to clipboard, records recent, updates UI.
- `emocon.py --selftest --query Q` prints the same JSON; `--selftest` should not hide window.

## Product tests / CI (evaluator-owned, read-only)

`tools/check.sh` and `ref/` are mounted read-only for you in the sandbox; the evaluator updates
them. Do not edit them. They will assert the new truth (360x400, new page semantics, search cases,
tone behavior, clipboard texts, recents, clean-room, no fake Text tab). Make the app satisfy the
spec above and ensure `make check` is green if the evaluator-provided checks are present; if an
evaluator assertion still encodes old behavior, report it in your summary rather than trying to
bypass. Keep old `--version`, `--query`, clipboard round-trip, light/dark contrast working.

## What “done” looks like

All above implemented in Emote repo, `make check` green, no syntax/import errors, no runtime GTK
errors on launch, clean git diff (no stray temp files), README/docs consistent. Leave a concise
summary of changed files and any compromises. Do not commit.
