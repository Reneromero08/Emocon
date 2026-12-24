# Data provenance

- `emoji-test.txt` is the official Unicode emoji test file, downloaded from
  https://unicode.org/Public/emoji/latest/emoji-test.txt (Copyright © Unicode, Inc.,
  terms: https://www.unicode.org/copyright.html). It is parsed by
  `tools/build_emoji.py` — enriched with official CLDR English annotations from
  `/usr/share/ibus/dicts/emoji-en.dict` (5,594 emoji forms) — into `emoji.json`
  (3,963 entries, excluding raw `Component` modifiers).
- `emoji_keywords.json` contains search keywords/annotations merged from Unicode CLDR
  emoji annotations (`cldr-annotations-full/annotations/en/annotations.json`,
  https://github.com/unicode-org/cldr-json, Unicode License) keyed by base emoji
  hexcode. It enables natural multi-word queries such as “mind blown” → 🤯 in the
  fallback search. Measured Windows search-case priority lists live in
  `windows_panels.json`.
- `windows_panels.json` contains reference defaults, measured search cases, and
  Kaomoji/Symbols content extracted from the live Windows 11 panel in the local VM
  (see `ref/vm-functional/`).
