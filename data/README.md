# Data Provenance & Unicode License

- `emoji-test.txt` is the official Unicode Emoji **18.0** test file, downloaded from
  https://unicode.org/Public/emoji/latest/emoji-test.txt (Copyright © Unicode, Inc.,
  licensed under Unicode License v3 — see `data/UNICODE-LICENSE.txt`).
- `cldr-emoji-en.tsv` contains canonical Unicode CLDR English emoji descriptions and
  search annotations (5,594 unique emoji keys extracted from `ibus-data 1.5.34~rc2`'s
  `/usr/share/ibus/dicts/emoji-en.dict`, Unicode License v3 — see `data/UNICODE-LICENSE.txt`),
  so Linux LTS, Windows, and macOS source builds all receive identical, up-to-date CLDR
  search keywords.
- `emoji.json` (generated via `./emocon-blood --build-data` / `make build-data`,
  implemented in pure Blood in `src/build_data.blood`) parses `emoji-test.txt`,
  enriches entries with `data/cldr-emoji-en.tsv` (falling back to
  `/usr/share/ibus/dicts/emoji-en.dict` if absent), and filters glyphs
  through Pango no-fallback glyph probing (`emocon_host_count_unknown_glyphs`) so
  all **3,944 rendered Unicode Emoji 17.0 emojis** (against `NotoColorEmoji` v2.051,
  including `#️⃣`) display with 0 tofu.
- `windows_panels.json` contains category ordering, measured search-case defaults,
  **470 Kaomoji** across 7 categories, and **1,273 Symbols** with searchable names
  and tags.
- At runtime, Emocon compiles `emoji.json` + `windows_panels.json` into a
  self-invalidating, FNV-1a checksummed pure-Blood binary cache at
  `~/.cache/emocon/catalog-v2.bin` (`src/catalog.blood`) for fast cold starts.
