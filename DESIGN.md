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
| Title row | Draggable `Gtk.WindowHandle` with “Emoji and more” title and close `×` button |
| Top strip (Home) | 4 icon buttons: Home (card-heart), Emoji, Kaomoji, Symbols; active 18×3 rounded accent pill indicator |
| Page toolbar (Emoji/Kaomoji/Symbols) | Back arrow + category icon buttons (Emoji) or horizontally scrollable category chips with mouse-wheel support (Kaomoji/Symbols) |
| Search field | Visible on Home (“Search”) and Emoji (“Search emojis”); hidden on Kaomoji/Symbols |
| Section header | 13px semibold label with optional borderless hover chevron button |
| Emoji grid | 6 columns, 55×55 cells with 8px radius, subtle rounded accent selection ring, tactile click flash |
| Skin-tone row | 6 swatches (24px hit area) in People category or tone-capable search results; updates visible grid in-place |
| Kaomoji page | 3-column cells 106×30, regular weight, 6px radius; stacked Recent + 7 categories |
| Symbols page | 6-column cells 50×49, regular weight, 6px radius; stacked Recent + 7 categories |

## Planned for a future release

- **GIF tab:** live GIF search (Tenor/Klipy) and direct paste/insert.
- **Clipboard History tab:** system-wide background clipboard capture daemon with pin, delete, and Clear all.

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
