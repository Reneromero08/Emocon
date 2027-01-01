# Catalog sources and Unicode license

## Bundled inputs

- [emoji-test.txt](emoji-test.txt) is the Unicode Emoji **18.0** snapshot from the [Unicode emoji test data](https://unicode.org/Public/emoji/latest/emoji-test.txt). Builds read the checked-in file. The upstream `latest` URL can change.
- [cldr-emoji-en.tsv](cldr-emoji-en.tsv) supplies English CLDR descriptions and search annotations for **5,594 unique emoji keys**, extracted from `/usr/share/ibus/dicts/emoji-en.dict` in `ibus-data 1.5.34~rc2`. If the TSV is missing, unreadable or empty, the generator tries the local IBus dictionary.
- [windows_panels.json](windows_panels.json) defines ordering, recent defaults, search cases, **470 distinct kaomoji** and **1,274 distinct symbols** across seven categories each. The `symbol_names` table supplies search names for 1,273 symbols. The remaining currency symbol (`U+20C1`) is indexed by glyph and category.

Unicode data and annotations are copyright © Unicode, Inc. and distributed under the [Unicode License v3](UNICODE-LICENSE.txt).

## Generated catalog

Run `make build-data` from the repository root to build Emocon and regenerate `data/emoji.json`. With a current binary, `./emocon-blood --build-data` runs the same generator directly.

The generator in `src/build_data.blood` reads fully qualified emoji and components, checks each glyph through Pango with font fallback disabled and adds search annotations. The release workflow pins Noto Color Emoji v2.051 (Emoji **17.0** coverage). That font yields **3,944 entries** from the 18.0 input. Local counts depend on the installed font. The `emoji_font_zero_tofu` test checks every generated entry for missing glyphs.

At runtime, `src/catalog.blood` caches `emoji.json` and `windows_panels.json` in `$XDG_CACHE_HOME/emocon/catalog-v2.bin` (default `~/.cache/emocon/catalog-v2.bin` on Linux). It checks the input sizes and modification times as well as an FNV-1a checksum of the cache before reuse.
