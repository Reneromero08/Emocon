# Data Provenance

- `emoji-test.txt` is the official Unicode Emoji 17.0 test file, downloaded from
  https://unicode.org/Public/emoji/latest/emoji-test.txt (Copyright © Unicode, Inc.,
  terms: https://www.unicode.org/copyright.html).
- `emoji.json` (generated via `./emocon-blood --build-data` / `make build-data`,
  implemented in pure Blood in `src/build_data.blood`) parses `emoji-test.txt`,
  enriches entries with official Unicode CLDR English annotations from
  `/usr/share/ibus/dicts/emoji-en.dict` (5,594 emoji forms), and filters glyphs
  through Pango no-fallback glyph probing (`emocon_host_count_unknown_glyphs`) so
  all **3,943 rendered emojis** display with 0 tofu.
- `windows_panels.json` contains category ordering, measured search-case defaults,
  **470 Kaomoji** across 7 categories, and **1,273 Symbols** with searchable names
  and tags.
- At runtime, Emocon compiles `emoji.json` + `windows_panels.json` into a
  self-invalidating, FNV-1a checksummed pure-Blood binary cache at
  `~/.cache/emocon/catalog-v2.bin` (`src/catalog.blood`) for fast cold starts.
