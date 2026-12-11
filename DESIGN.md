# Emocon — design

## Visual language

Emocon follows the desktop's system colour scheme (light or dark) using
libadwaita's standard colour tokens. Nothing is hard-coded to a scheme.

| Property | Value |
|---|---|
| Window background | `@window_bg_color` |
| View background | `@view_bg_color` |
| Card background | `@card_bg_color` |
| Accent (active tab underline, selection ring, skin-tone ring) | `@accent_color` |
| Heading text | `@heading_color` |
| Dim/secondary text | `@dim_label_color` |
| Corner radius | 8–10px (card, search, buttons) |
| Window outline | 1px `alpha(@dim_label_color, 0.25)` |
| Drop shadow | none (compositor handles it) |
| Palette | follows system light/dark via libadwaita tokens |

The panel is ~363×404 px at 100% scale. The title row reads "Emoji and
more" with a grid toggle and close button. The tab strip has 6 icon-only
tabs; the active tab gets a 2–3px accent-blue underline ~16px wide.

## Structure

| Part | Detail |
|---|---|
| Title row | "Emoji and more", grid toggle, close X at far right |
| Tab strip | 6 icon-only tabs, active tab underlined in accent |
| Search | full-width minus ~12px margins, height ~34, radius 8, leading magnifier, placeholder "Search emojis", trailing × when text present |
| Section header | label + right chevron button that expands the section |
| Emoji grid | 6 columns, cell ~40px, glyph ~26px, selection ring on focused cell |
| Skin tones | row of 6 circles ~22px, 8px gaps, first ringed in accent when selected |
| Category view | back arrow, 10 circular category icons, category name header |
| Kaomoji tab | category chips, "Recent" block, 3-column text grid |
| Symbols tab | category chips, "Recent" block, 6-column glyph grid |
| Clipboard tab | centred empty state: icon, "Let's get started", body text, "Turn on" button |
| GIF tab | search field "Search Tenor GIFs", offline state: warning icon, "You're offline.", "Reload page" button |

## Behaviour

- Typing filters immediately (debounced 100 ms).
- Arrow keys move selection within the active grid.
- Enter inserts (copies to clipboard) and closes.
- Esc closes.
- Clicking outside closes.
- Section chevrons expand the section.
- Skin-tone swatch recolours the selected glyph.

## Identity

| Layer | Value |
|---|---|
| Display name | Emocon |
| Application id | `io.github.reneshizzle.Emocon` |
| Desktop id | `io.github.reneshizzle.Emocon.desktop` |
| Config dir | `~/.config/emocon/` |
| Entry point | `emocon.py` |

## Clean-room rules

- No code, identifiers, function names, strings, assets or documentation copied from any
  existing picker.
- The upstream project name and its author namespace must not appear anywhere in this
  repository. The forbidden terms are defined in `verify-emocon.sh`, which is the single
  source of truth and greps for them as whole words.
- Emoji data comes only from `data/emoji-test.txt` (Unicode, see `data/README.md`).
- Provenance is checkable: git history plus a clean `./verify-emocon.sh` run.