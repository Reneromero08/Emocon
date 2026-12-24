"""User config and history persistence for Emocon.

Config: ~/.config/emocon/config.json
History: ~/.config/emocon/history.json (most-recent-first emoji usage, capped 30)
"""
import json
import os
import time

CONFIG_DIR = os.path.join(os.path.expanduser("~"), ".config", "emocon")
CONFIG_PATH = os.path.join(CONFIG_DIR, "config.json")
HISTORY_PATH = os.path.join(CONFIG_DIR, "history.json")

DEFAULT_CONFIG = {
    "auto_paste": False,
    "tone_index": 0,
    "recents_expanded": True,
    "recent_limit": 24,
    "theme": "dark",
    "placement_mode": "cursor",
    "close_on_pick": False,
    "always_on_top": True,
    "window_x": None,
    "window_y": None,
    "window_w": None,
    "window_h": None,
    "pinned_items": [],
    "custom_tags": {},
    "recent_items": [],
    "emoji_recent": [],
    "kaomoji_recent": [],
    "symbols_recent": [],
}

MAX_HISTORY = 48
MAX_RECENTS = 48
RECENT_LIMIT_CHOICES = (12, 24, 36, 48)
THEME_CHOICES = ("dark", "light", "system")


def _ensure_dir():
    os.makedirs(CONFIG_DIR, exist_ok=True)


def _defaults():
    out = {}
    for k, v in DEFAULT_CONFIG.items():
        out[k] = list(v) if isinstance(v, list) else v
    return out


def load_config():
    """Load user config, returning defaults if missing or invalid."""
    base = _defaults()
    if not os.path.exists(CONFIG_PATH):
        return base
    try:
        with open(CONFIG_PATH, encoding="utf-8") as f:
            data = json.load(f)
        if not isinstance(data, dict):
            return base
        base.update(data)
        # Keep list settings as lists
        for key in ("pinned_items", "recent_items", "emoji_recent", "kaomoji_recent", "symbols_recent"):
            if not isinstance(base.get(key), list):
                base[key] = []
        if not isinstance(base.get("custom_tags"), dict):
            base["custom_tags"] = {}
        else:
            clean_tags = {}
            for k, v in base["custom_tags"].items():
                if isinstance(k, str) and isinstance(v, list):
                    tags = [str(t).strip().lower() for t in v if str(t).strip()]
                    if tags:
                        clean_tags[k] = tags
            base["custom_tags"] = clean_tags
        base["recents_expanded"] = bool(base.get("recents_expanded", True))
        try:
            rl = int(base.get("recent_limit", 24))
        except (TypeError, ValueError):
            rl = 24
        base["recent_limit"] = rl if rl in RECENT_LIMIT_CHOICES else 24
        if base.get("theme") not in THEME_CHOICES:
            base["theme"] = "dark"
        if base.get("placement_mode") not in ("cursor", "remember", "center"):
            base["placement_mode"] = "cursor"
        base["close_on_pick"] = bool(base.get("close_on_pick", False))
        base["always_on_top"] = bool(base.get("always_on_top", True))
        for coord in ("window_x", "window_y"):
            val = base.get(coord)
            if val is not None:
                try:
                    base[coord] = int(val)
                except (TypeError, ValueError):
                    base[coord] = None
        for dim, lo, hi in (("window_w", 320, 1200), ("window_h", 320, 1000)):
            val = base.get(dim)
            if val is not None:
                try:
                    base[dim] = max(lo, min(hi, int(val)))
                except (TypeError, ValueError):
                    base[dim] = None
        try:
            ti = int(base.get("tone_index", 0))
        except (TypeError, ValueError):
            ti = 0
        base["tone_index"] = max(0, min(5, ti))
        return base
    except (json.JSONDecodeError, OSError):
        return base


def save_config(config):
    """Persist user config deterministically."""
    _ensure_dir()
    clean = _defaults()
    clean.update(config)
    with open(CONFIG_PATH, "w", encoding="utf-8") as f:
        json.dump(clean, f, indent=2, sort_keys=True, ensure_ascii=False)
        f.write("\n")


def update_config(**changes):
    """Merge changes into the current config and save."""
    cfg = load_config()
    cfg.update(changes)
    save_config(cfg)
    return cfg


def load_history():
    """Load recent emoji usage history (most recent first)."""
    if not os.path.exists(HISTORY_PATH):
        return []
    try:
        with open(HISTORY_PATH, encoding="utf-8") as f:
            data = json.load(f)
        if not isinstance(data, list):
            return []
        return data
    except (json.JSONDecodeError, OSError):
        return []


def record_usage(hexcode: str):
    """Record that an emoji with this hexcode was used."""
    history = load_history()
    history = [h for h in history if h.get("hexcode") != hexcode]
    history.insert(0, {"hexcode": hexcode, "timestamp": int(time.time())})
    history = history[:MAX_HISTORY]
    _ensure_dir()
    try:
        with open(HISTORY_PATH, "w", encoding="utf-8") as f:
            json.dump(history, f, indent=2, sort_keys=True, ensure_ascii=False)
            f.write("\n")
    except OSError:
        pass


def clear_history():
    """Remove persisted usage history file."""
    try:
        if os.path.exists(HISTORY_PATH):
            os.remove(HISTORY_PATH)
    except OSError:
        pass


def get_recent_emojis(emoji_data, limit=20):
    """Resolve history hexcodes against emoji data, most recent first."""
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
