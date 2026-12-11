# Emote — design

## Visual spec (locked)

| Property | Value |
|---|---|
| Window background | `#000000` (pure black) |
| Corner radius | `0` everywhere (window, header bar, popovers, buttons) |
| Window outline | `1px solid rgba(255,255,255,0.05)` |
| Drop shadow | none |
| Palette | flat, monochrome, light text on black |

The 5% white hairline is the only border. It reads as dark gray against black.

## Identity

| Layer | Value |
|---|---|
| Display name | Emote |
| Application id | `io.github.reneshizzle.Emote` |
| Desktop id | `io.github.reneshizzle.Emote.desktop` |
| Config dir | `~/.config/emote/` |
| Entry point | `emote.py` |

## Clean-room rules

- No code, identifiers, function names, strings, assets or documentation copied from any
  existing picker.
- The upstream project name and its author namespace must not appear anywhere in this
  repository. The forbidden terms are defined in `verify-emote.sh`, which is the single
  source of truth and greps for them as whole words.
- Emoji data comes only from `data/emoji-test.txt` (Unicode, see `data/README.md`).
- Provenance is checkable: git history plus a clean `./verify-emote.sh` run.
