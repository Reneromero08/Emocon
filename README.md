# Emote

A focused emoji picker for Linux, built with GTK4 and libadwaita.

## Features

- **Search by name or tag**: ranked matching (exact > prefix > word-prefix > substring)
- **Category sidebar**: Recents + 9 official Unicode emoji groups
- **Keyboard navigation**: arrow keys, Enter to copy, Esc to hide
- **Recents tracking**: automatically remembers your last 30 used emojis
- **Flat visual design**: pure black background, no rounded corners, monochrome palette

## Installation

### From source

```bash
git clone <repository-url>
cd emote
python3 tools/build_emoji.py  # generates data/emoji.json
python3 emote.py
```

### CLI flags

```bash
python3 emote.py --version         # print version and exit
python3 emote.py --start-hidden    # launch without showing window
```

## Configuration

User config is stored at `~/.config/emote/config.json`:

```json
{
  "emoji_size": "medium",
  "auto_paste": false
}
```

Usage history is stored at `~/.config/emote/history.json` (most recent first, capped at 30 entries).

## Dataset

The emoji dataset is derived from the official Unicode emoji-test.txt file:

- **Source**: https://unicode.org/Public/emoji/18.0/emoji-test.txt
- **License**: Unicode License (see data/README.md)
- **Entries**: 3972 emoji (fully-qualified and component statuses only)
- **Categories**: 10 groups (People & Body, Symbols, Flags, etc.)

Run `python3 tools/build_emoji.py` to regenerate `data/emoji.json` from the source data.

## Design

Visual specification defined in DESIGN.md:

- **Window background**: `#000000` (pure black)
- **Corner radius**: 0 everywhere
- **Border**: 1px solid rgba(255,255,255,0.05) on window surface
- **Text**: light monochrome (`#e0e0e0`)
- **No drop shadows, no accent colors**

## Architecture

- `emote.py`: application entry point, CLI flag handling
- `emote/window.py`: GTK window with search, sidebar, and grid
- `emote/search.py`: ranked emoji matching algorithm
- `emote/config.py`: JSON-based config and history persistence
- `emote/style.css`: GTK CSS matching the visual spec

## Development

```bash
# Compile check
python3 -m py_compile emote.py emote/*.py

# Rebuild dataset
python3 tools/build_emoji.py

# Run verification suite
bash verify-emote.sh
```

## License

This project is a clean-room implementation. No code was copied from any upstream emoji picker.

## Running

```bash
python3 tools/build_emoji.py     # regenerate data/emoji.json from Unicode data
python3 emote.py                 # open the picker
python3 emote.py --query rocket  # open with a prefilled search
python3 emote.py --version
```

Keys: type to search, arrows to move, Enter to copy and close, Esc to close, Ctrl+Q to quit.

## Verification

```bash
./verify-emote.sh                # identity, history, hashes, clean-room grep
GDK_BACKEND=x11 python3 tools/verify_copy.py   # clipboard + history round trip
```
