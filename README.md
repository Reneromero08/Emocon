# Emocon

A GTK4/libadwaita emoji picker replicating the Windows 11 emoji panel.

## Features

- **6 tabs**: Emoji, Kaomoji, GIF, Text emoticons, Symbols, Clipboard
- **3,972 emoji** from Unicode CLDR data
- **Category view** with circular category buttons and back navigation
- **Skin-tone picker** for emoji that support tone variations
- **Search** with exact/prefix/word-prefix/substring ranking
- **Clipboard history** tracking recently used emoji
- **Auto-paste** into the focused window (optional)
- **Light + dark mode** following system colour scheme via libadwaita tokens

## Usage

```bash
python3 emocon.py              # Launch the picker
python3 emocon.py --query rocket  # Search for "rocket" on launch
python3 emocon.py --version    # Print version
```

## Requirements

- Python 3.10+
- GTK4 + libadwaita 1
- `wtype` (optional, for auto-paste)

## Config

Configuration lives in `~/.config/emocon/`:
- `config.json` — user settings (emoji size, auto-paste)
- `history.json` — recently used emoji (up to 30)

## Development

Run `make check` before claiming done.

```bash
# Verify identity, defect fixes, clean-room compliance
bash verify-emocon.sh

# Capture dark + light screenshots on DISPLAY=:98
bash tools/capture-ui.sh
```

## Project Structure

```
emocon.py              Entry point
emocon/
  __init__.py
  window.py            Main picker window
  config.py            Config & history persistence
  search.py            Emoji search ranking
  style.css            Visual language (libadwaita tokens)
data/
  emoji.json           Emoji data (3,972 entries)
  emoji-test.txt       Unicode source
  README.md            Data documentation
tools/
  build_emoji.py       Build emoji.json from Unicode
  verify_copy.py       Verify copy/paste behaviour
  capture-ui.sh        Screenshot capture script
```

## License

MIT
