"""User config and history persistence for Emote.

Config: ~/.config/emocon/config.json
History: ~/.config/emocon/history.json (most-recent-first, capped at 30)
"""
import json
import os
import time

CONFIG_DIR = os.path.join(os.path.expanduser("~"), ".config", "emocon")
CONFIG_PATH = os.path.join(CONFIG_DIR, "config.json")
HISTORY_PATH = os.path.join(CONFIG_DIR, "history.json")

DEFAULT_CONFIG = {
    "emoji_size": "medium",
    "auto_paste": False,
}

MAX_HISTORY = 30


def _ensure_dir():
    os.makedirs(CONFIG_DIR, exist_ok=True)


def load_config():
    """Load user config, returning defaults if missing or invalid."""
    if not os.path.exists(CONFIG_PATH):
        return dict(DEFAULT_CONFIG)
    try:
        with open(CONFIG_PATH, encoding="utf-8") as f:
            data = json.load(f)
        # Merge with defaults to handle partial files
        merged = dict(DEFAULT_CONFIG)
        merged.update(data)
        return merged
    except (json.JSONDecodeError, OSError):
        return dict(DEFAULT_CONFIG)


def save_config(config):
    """Persist user config."""
    _ensure_dir()
    with open(CONFIG_PATH, "w", encoding="utf-8") as f:
        json.dump(config, f, indent=2)
        f.write("\n")


def load_history():
    """Load recent emoji usage history.

    Returns list of dicts: {"hexcode": str, "timestamp": int}
    Most recent first.
    """
    if not os.path.exists(HISTORY_PATH):
        return []
    try:
        with open(HISTORY_PATH, encoding="utf-8") as f:
            data = json.load(f)
        # Validate shape
        if not isinstance(data, list):
            return []
        return data
    except (json.JSONDecodeError, OSError):
        return []


def record_usage(hexcode: str):
    """Record that an emoji with this hexcode was used.

    Moves the entry to the front (or creates it), and evicts the oldest
    entries to keep history capped at MAX_HISTORY.
    """
    history = load_history()

    # Remove any existing entry for this hexcode
    history = [h for h in history if h.get("hexcode") != hexcode]

    # Prepend new entry
    history.insert(0, {
        "hexcode": hexcode,
        "timestamp": int(time.time()),
    })

    # Cap at MAX_HISTORY
    history = history[:MAX_HISTORY]

    _ensure_dir()
    try:
        with open(HISTORY_PATH, "w", encoding="utf-8") as f:
            json.dump(history, f, indent=2)
            f.write("\n")
    except OSError:
        pass  # Read-only filesystem or permission denied


def get_recent_emojis(emoji_data, limit=20):
    """Resolve history hexcodes against emoji data, most recent first.

    Args:
        emoji_data: List of emoji dicts (each has 'hexcode', 'chars', etc.)
        limit: Maximum number of emojis to return.

    Returns:
        List of emoji dicts (same shape as emoji_data entries), most recent first.
    """
    history = load_history()
    by_hex = {e["hexcode"]: e for e in emoji_data}

    result = []
    for h in history:
        hexcode = h.get("hexcode")
        if hexcode in by_hex:
            result.append(by_hex[hexcode])
            if len(result) >= limit:
                break

    return result
