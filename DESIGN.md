# Emocon — design

## Visual language

Emocon replicates the Windows 11 “Emoji and more” panel using the measured Windows
palette, switched by the `.dark` class driven by `Adw.StyleManager.dark`. The panel
font is the host system font **Helvetica Neue UI Fix** (as requested; the VM panel
itself renders in Segoe UI).

| Property | Light | Dark |
|---|---|---|
| Panel background | `#EEEEEE` | `#202020` |
| Field / cell / button surface | `#FAFAFA` | `#2B2B2B` |
| Accent (underline, tone ring, selection) | `#0067C0` | `#4CC2FF` |
| Primary text | `#191919` | `#FFFFFF` |
| Secondary text | `#5B5B5B` | `#9E9E9E` |
| Card / panel radius | 8px | 8px |

The visible panel is **360×400 px**, undecorated, non-resizable.

## Structure

| Part | Detail |
|---|---|
| Title row | “Emoji and more”, two no-op small icon buttons, close X at far right |
| Top strip (Home / Clipboard) | 6 icon buttons: Home (card-heart), Emoji, GIF, Kaomoji, Symbols, Clipboard; active 16×3 accent underline at y76–78 |
| Page toolbar (Emoji/GIF/Kaomoji/Symbols) | Back arrow, clock/Recent or GIF icon, and page-specific category buttons/chips |
| Search field | x17–342, y96–125 with 2px accent underline y126–127; visible on Home (“Search”), Emoji (“Search emojis”) and GIF (“Search Tenor GIFs”); hidden on Kaomoji/Symbols/Clipboard |
| Section header | x17, margin top 10px, label 14px, optional right chevron button (Home sections and search preview) |
| Emoji grid | 6 columns, 55×55 cells, x centers 43/97/152/207/261/316; row pitch 55px; first cell 2px selection ring |
| Skin-tone row | 6 swatches (22px) centered x34/75/116/157/198/238 at y~202; blue 2px ring on selected; colors `#FFC83D #F7D7C4 #D8B094 #BB9167 #8E562E #613D30`; shown only in People category or tone-capable search results |
| Kaomoji page | 3-column cells 106×30, x centers 69/179/290, row pitch 35px; stacked Recent + 7 categories (79/57/64/95/41/59/89 entries) |
| Symbols page | 6-column cells 50×49, x centers 42/97/152/207/262/318, row pitch 55px; stacked Recent + 7 categories (144/52/317/27/395/32/309 entries) |
| GIF page | Warning triangle, “You're offline.”, “Check your network and try again.”, outlined Reload page button |
| Clipboard page | Header “Clipboard”; disabled centered line-art icon + “Let's get started” + body + outlined “Turn on”; enabled Clear all + clipboard item cards |

## Behaviour

- Home defaults to 12 recent emojis (seeded with measured defaults); Recent category
  seeds 24; using an emoji moves it to the front and persists.
- Search debounced 100ms; matches base entries only; measured Windows cases for
  rocket/astronaut/shrug/pizza/smile/happy/heart/flag/zzzz; fallback ranking uses
  exact/prefix/word-prefix/substring over names/tags. Home preview caps at 12 and
  shows a chevron to the full filtered Emoji page; zero results renders blank content.
- Tone selection recolours all visible tone-capable cells immediately and persists.
- The panel is persistent and always-on-top (`GDK_BACKEND=x11` / Xwayland,
  `_NET_WM_STATE_ABOVE` + `_NET_WM_STATE_STICKY`). It does not close on emoji clicks or
  focus loss; only Esc (or the close button) hides it.
- Panel window has WM_HINTS input=False, so clicks on emojis do not steal keyboard
  focus from the user's native Wayland or X11 writing app. Activation copies to the
  GTK clipboard and sends Ctrl+V via a persistent uinput virtual keyboard to the
  focused app; the panel stays visible and multiple emojis can be inserted. Clicking
  the search field temporarily enables/activates panel focus (typing search works);
  selecting a result hides the panel just long enough to return focus, pastes, then
  shows it again non-focusable. Recents update and persist.
- Arrow keys move the selection ring; Enter activates focused/first cell; Esc hides and
  exits; closing X hides. No 30-second auto-quit timer and no focus-loss auto-hide.
- Kaomoji/Symbols chips scroll horizontally with arrow buttons and jump/underline the
  corresponding stacked section.
- Clipboard Turn on enables history, imports current clipboard text, shows cards and
  Clear all; state persists in config.

## Identity

| Layer | Value |
|---|---|
| Display name | Emocon |
| Application id | `io.github.reneshizzle.Emocon` |
| Config dir | `~/.config/emocon/` |
| Entry point | `emocon.py` |

## Clean-room rules

- No code, identifiers, function names, strings, assets or documentation copied from any
  existing picker.
- The upstream project name and its author namespace must not appear in Python source.
- Emoji data comes from `data/emoji-test.txt` (Unicode, see `data/README.md`); Windows
  functional reference data was measured locally from the live Windows VM and stored in
  `data/windows_panels.json` / `ref/vm-functional/`.
- Provenance is checkable via git history and `make check`.
