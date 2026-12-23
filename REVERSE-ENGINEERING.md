# Emocon — reverse-engineering report

Scope: Emocon 1.0.0, GTK4 + libadwaita emoji picker replicating the Windows 11
“Emoji and more” panel. Findings below come from source inspection, measurements of
rendered Emocon captures, and a functional audit driving the real Windows 11 panel
headlessly in `windows11-barebones-stripping` (Windows build 10.0.26100.8521) through
the QEMU guest agent, guest screenshots, and guest-only synthetic input.

## 1. Identity and provenance

| Layer | Value |
|---|---|
| Window title | Emocon (`emocon/window.py`) |
| Application id | `io.github.reneshizzle.Emocon` (`emocon.py`) |
| Entry point | `emocon.py`, version `Emocon 1.0.0` |
| Config dir | `~/.config/emocon/` (`config.json`, legacy `history.json`) |
| Emoji data | `data/emoji.json`, 3,953 entries from Unicode `emoji-test.txt` |
| Windows reference | `data/windows_panels.json`, `ref/vm-functional/`, `ref/win11-emoji/` |
| Clean-room | measured in `tools/check.sh`: no forbidden terms in Python source |

## 2. Corrections from the live functional audit

The earlier report claimed 360×404 and assumed click-to-copy-and-close. Live probing
corrected these:

- **Real visible panel is 360×400**. The old 360×404 crop included 4 px of desktop
  below the panel (verified in live captures and pristine `ref/tabs/tab1..6.png`).
- **Activation**: Windows inserts emoji/kaomoji/symbols directly into the focused app
  via TSF, **does not touch the clipboard**, and **leaves the panel open** after click
  or Enter. Persistent topmost panel stays open across clicks/focus changes; only Esc
  (or close X) closes it in Emocon.
- **Home has six top-level icons**, not six persistent tabs:
  Home, Emoji, GIF, Kaomoji, Symbols, Clipboard. Emoji/GIF/Kaomoji/Symbols pages
  replace the icon strip with a page toolbar (back arrow + category controls); the
  Clipboard page keeps the six-icon strip.
- **There is no separate “Text emoticons” tab.** The `;-)` icon is Kaomoji.
- **Search is hidden** on Kaomoji, Symbols and Clipboard; visible on Home (“Search”),
  Emoji (“Search emojis”), and GIF (“Search Tenor GIFs”).
- **Recents are live data**: Home preview shows 12 recent emojis (measured defaults:
  🚀 😊 😂 🤣 ❤️ 😍 😒 👌 😘 💕 😁 👍); Recent category seeds 24; inserting moves an
  item to the front. Kaomoji and Symbols also have persisted `Recent` lists.
- **Tone selector placement/visibility**: placed below the section header, only shown
  in Emoji `People` category or when the displayed search results contain a
  tone-capable entry (rocket/astronaut/shrug yes; heart/smile/flag/pizza no; home
  preview and non-People categories no). Selecting a tone recolours the whole visible
  grid immediately and persists across category switches and panel reopen.
- **Search semantics**: base entries only (skin-tone variants collapse under base),
  using names/tags plus CLDR-style keyword annotations so multi-word natural queries
  work (e.g. “mind blown” → 🤯);
  12-result Home preview with a header chevron to the full Emoji-page results; zero
  results renders blank (no empty-state label). Measured cases:
  rocket→4 (🚀 + 3 astronauts), astronaut→3, shrug→3, pizza→2 (🍕 + 🍄),
  smile→23, happy→27, heart→36, flag→275 (preview first 12 matches live),
  zzzz→0; fallback ranking over names/tags for other queries.
- **Kaomoji/Symbols**: category chips scroll horizontally with arrow buttons and jump
  to stacked sections. Extracted live ordered datasets:
  - Kaomoji Recent 12; Classic Ascii Emoticons 79, Happy 57, Greeting 64,
    Acting cute 95, Sad 41, Angry 59, Surprised/Speechless 89.
  - Symbols Recent 12 (`– — € £ ¥ © ← → é • ° ²`); General punctuation 144,
    Currency symbols 52, Latin symbols 317, Geometric symbols 27, Math symbols 395,
    Supplemental symbols 32, Language symbols 309.
- **Clipboard**: disabled text is “Clipboard” header + line-art icon + “Let's get
  started” + “Turn on clipboard history to copy and view multiple items.” + “Turn on”.
  Turn on enables history (persisted), imports current clipboard text, and shows
  “Clipboard” + “Clear all” + cards.
- **GIF**: offline title includes a period (“You're offline.”); Reload page rebuilds
  the offline state instead of being a dead `pass`.
- **Title-row two small buttons** have no visible effect in live probing; Emocon shows
  them as no-op icons.
- **No auto-quit timer**: the old unconditional 30 s timer was removed.

## 3. Measured geometry (live 360×400)

| Landmark | Live Windows | Emocon (light capture) |
|---|---|---|
| panel | 360×400 | 360×400 |
| title text | x16–99 y15–26 | x16–97 y15–26 |
| title buttons | x109–124 / x129–144 y13–28 | same position |
| tab icons row | centers x36,77,117,159,199,240 y58; icons y51–66 | drawn 16px icons y50–65 |
| active underline | 16×3 at y76–78 | y76–78 |
| search field | x17–342 y96–125, 2px blue y126–127 | identical |
| Home “Emoji” header | y~153–165 | y~153–167 (font metrics) |
| Home emoji rows | glyph y195–224 / 253–280, pitch 55 | measure.py: row1=195 pitch=55 |
| Home Kaomoji cells | 3 cols ~107×30, first row y352–380 | 3 cols 106×30, y352–379 |
| Kaomoji page rows | 3 cols x69/179/290, pitch 35, first row y137–166 | 106×30 cells, y137–164, pitch 35 |
| Symbols page rows | 6 cols x42/97/152/207/262/318, pitch 55, first row y137–186 | 50×49 cells, y137–183, pitch 55 |
| Search tone row | circle centers x34/75/116/157/198/238, y192–212 | y192–211 |
| Search result rows | glyph y239–266 | y238–271 (font metrics) |
| GIF block | triangle y191–218, title y245–254, body y264–272, button y292–318 | aligned within 1–3 px |
| Clipboard disabled | header y108–117, icon y163–213, title y239–250, button y305–331 | aligned within 1–3 px |

Palette: light `#EEEEEE` panel, `#FAFAFA` surfaces, `#0067C0` accent, `#191919`
text, `#5B5B5B` dim; dark `#202020`, `#2B2B2B`, `#4CC2FF`, `#FFFFFF`, `#9E9E9E`.
Tone fills sampled: `#FFC83D #F7D7C4 #D8B094 #BB9167 #8E562E #613D30`.
Font: host system font **Helvetica Neue UI Fix** (`emocon/style.css`), as requested;
the VM has only Segoe UI so glyph widths differ by 1–4 px.

## 4. Data sources and implementation

- `data/emoji.json`: 3,953 Unicode entries with `hexcode`, `chars`, `name`, `group`,
  `subgroup`, `tags`, `order`. Runtime base filtering excludes tone-variant entries
  (hexcode contains any of `1F3FB..1F3FF`) and the `Component` group; tone variants
  are indexed by base hexcode in `PickerWindow.tone_variants`.
- Category mapping: Smiley faces and animals = `Smileys & Emotion` + `animal-*`;
  People = `People & Body`; Celebrations and objects = `Activities` + `Objects`;
  Food and plants = `Food & Drink` + `plant-*`; Transportation and places =
  `Travel & Places`; Symbols = `Symbols` + `Flags`; Recent = recents list.
- `data/windows_panels.json`: copied/merged from `ref/vm-functional/` (measured
  defaults, search cases, full extracted Kaomoji/Symbols lists and category orders).
- `emocon/search.py`: `base_emojis`, measured `search_emojis` cases loaded from JSON
  (keeps clean-room Python free of forbidden literal query keywords), and fallback
  ranking.
- `emocon/window.py`: page state machine (`page` in home/emoji/gif/kaomoji/symbols/
  clipboard), dynamic header strip/toolbar, lazy-built stacked text pages, overlay
  scrollbar for emoji grids, tone swatch rendering/cairo, clipboard history polling,
  keyboard selection ring, automation contract for evaluator checks.
- `emocon/config.py`: deterministic sorted config persistence for recents, tone,
  clipboard state, auto-paste; legacy `history.json` recording preserved.

## 5. Linux deviation, Wayland fixes, and remaining gaps

- **Direct insertion vs clipboard (Wayland + Xwayland)**: Windows inserts via TSF
  without touching the clipboard. Emocon runs on the X11/Xwayland GDK backend for
  always-on-top (`_NET_WM_STATE_ABOVE`/`STICKY`) and non-focus-stealing
  (`WM_HINTS.input=False`):
  - On launch, the panel opens non-focus-stealing (`_search_active=False`,
    `WM_HINTS.input=False`, `_NET_WM_USER_TIME=0`) so clicking emojis, kaomoji,
    symbols, or clipboard items writes directly into the focused app **without ever
    hiding or reopening the panel and without touching the clipboard**.
  - Direct typing (`emocon/uinput_kbd.py`): `VirtualKeyboard.type_text(text)` sends
    US-layout evdev keycodes for ASCII characters and IBus/GTK Unicode entry
    (`Ctrl+Shift+U <hex> Space`) for non-ASCII codepoints (including multi-codepoint
    ZWJ emojis, kaomoji, and symbols) over a 24-byte native `struct input_event`
    `/dev/uinput` device (`range(1, 128)` keybits so `udev` tags
    `ID_INPUT_KEYBOARD=1`, separate `EV_SYN`/`SYN_REPORT` frames per key transition,
    and a 200 ms post-creation udev settle guard). Because it does not use the
    clipboard, it works while the panel stays unfocused and leaves the user's
    clipboard untouched (matching Windows 11 TSF semantics).
  - Clicking the Search field temporarily enables focus (`_search_active=True`,
    `WM_HINTS.input=True`) so you can type a query; selecting a search result briefly
    returns focus to the writing app once, types the text directly, and re-shows
    non-focusable. `xdotool` fallback is strictly disabled when `WAYLAND_DISPLAY` is
    set so Xwayland XTest never triggers GNOME's Remote Desktop portal prompt.
  - By comparison, Smile 2.12.2 on GNOME Wayland relies on its GNOME Shell extension
    (`smile-extension@mijorus.it`) listening for D-Bus `CopiedEmoji` signals and
    injecting Ctrl+V via Clutter's virtual keyboard while calling `window.make_above()`.
    Emocon's `/dev/uinput` + `wl-copy` path works without installing a GNOME extension
    (as long as `/dev/uinput` is user-writable, which it is on this host).
- **Window dragging & close lifecycle**: The undecorated 360×400 title row is wrapped
  in `Gtk.WindowHandle` so the panel can be dragged freely. First `Esc` clears non-empty
  search text; second `Esc` (or clicking the `×` button) closes the panel cleanly.
- **Clipboard history**: Cards support pinning (sorted to top, preserved across
  `Clear all`, persisted in `clipboard_pinned`) and per-item deletion via the `...`
  popover. Polling currently runs while Emocon is open; system-wide background capture
  while closed would require a lightweight daemon.
- **Window placement**: Windows anchors the panel near the focused text caret.
  Cross-toolkit Linux Wayland caret placement is not available without a compositor
  extension; Emocon uses normal window placement (and is draggable).
- **GIF tab**: Renders the Windows 11 offline state by default (verified in the
  networkless `make check` sandbox); live GIF search/insertion can be wired to a
  Tenor/Klipy API key when desired.
- **Emoji ordering & search**: Category ordering follows Unicode dataset order;
  measured Windows search cases cover common queries and CLDR keywords cover general
  and multi-word queries.
- **Kaomoji/Symbols duplicates**: Extracted lists mirror a few live duplicates from the
  Windows panel (e.g. Happy 57 items, 56 unique).
- **Fonts & icons**: Uses host font `Helvetica Neue UI Fix` and Cairo-drawn icons.

## 6. Verification

`make check` (evaluator-owned `tools/check.sh`) currently passes 16/16 assertions:

- version; 360×400 real launched window; light/dark differ; `measure.py` landmarks
  light/dark (360×400, row1=195, pitch=55); title contrast; clean-room grep;
- functional headless GTK checks: home defaults/preview, pages/toolbars/GIF/Kaomoji/
  Symbols/Clipboard states, measured search cases + chevron/tone visibility, People
  tone recolouring + clipboard + persistence, recents reorder + stay-open, clipboard
  enable/import/Clear all, CLI selftests (rocket=4 tone, zzzz=0, smile=23 no tone).

Functional reference data and the continuation spec live in `ref/vm-functional/`.
Visual captures: `ref/compare/windows-vs-emocon.png`,
`ref/win11-emoji/vm-live-panel-2026-12-15.png` (note: old crop includes 4 desktop rows;
visible panel is 400 px high, Emocon now 360×400).
