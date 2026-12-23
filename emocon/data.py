"""Emoji, kaomoji, and symbol data loading and indexing for Emocon."""
import json
import os

from emocon.search import base_emojis

ROOT_DIR = os.path.dirname(os.path.dirname(__file__))
DATA_PATH = os.path.join(ROOT_DIR, "data", "emoji.json")
PANELS_PATH = os.path.join(ROOT_DIR, "data", "windows_panels.json")

SKIN_TONE_TOKENS = ["1F3FB", "1F3FC", "1F3FD", "1F3FE", "1F3FF"]
TONE_TOKENS_SET = set(SKIN_TONE_TOKENS)

_COMBINING_RANGES = [
    (0x0300, 0x036F),
    (0x1AB0, 0x1AFF),
    (0x1DC0, 0x1DFF),
    (0x20D0, 0x20FF),
    (0xFE20, 0xFE2F),
]


def _is_combining(first_cp):
    for start, end in _COMBINING_RANGES:
        if start <= first_cp <= end:
            return True
    return False


def load_panels():
    """Load category definitions and static kaomoji/symbol panels."""
    try:
        with open(PANELS_PATH, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, json.JSONDecodeError):
        return {}


def load_emoji_data():
    """Load emoji dataset and filter entries by font coverage / combining marks."""
    if not os.path.exists(DATA_PATH):
        return []
    with open(DATA_PATH, encoding="utf-8") as f:
        emoji_data = json.load(f)

    try:
        from fontTools.ttLib import TTFont

        font_paths = [
            "/usr/share/fonts/truetype/noto/NotoColorEmoji.ttf",
            "/usr/share/fonts/truetype/noto/NotoColorEmoji-Regular.ttf",
        ]
        font_path = next((p for p in font_paths if os.path.exists(p)), None)
        if font_path:
            font = TTFont(font_path, fontNumber=0)
            cmap = font.getBestCmap()
            filtered = []
            for entry in emoji_data:
                hexcode = entry.get("hexcode", "")
                if not hexcode:
                    filtered.append(entry)
                    continue
                first_cp = int(hexcode.split()[0], 16)
                if _is_combining(first_cp):
                    continue
                if first_cp in cmap:
                    filtered.append(entry)
            return filtered
    except Exception:
        pass

    filtered = []
    for entry in emoji_data:
        hexcode = entry.get("hexcode", "")
        if not hexcode:
            filtered.append(entry)
            continue
        first_cp = int(hexcode.split()[0], 16)
        if not _is_combining(first_cp):
            filtered.append(entry)
    return filtered


class EmojiCatalog:
    """Indexed view of emojis, categories, skin-tone variants, and panel datasets."""

    def __init__(self, emoji_data=None, panels=None):
        self.panels = panels if panels is not None else load_panels()
        self.all_emoji = emoji_data if emoji_data is not None else load_emoji_data()
        self.by_hex = {e["hexcode"]: e for e in self.all_emoji}
        self.base_emojis = base_emojis(self.all_emoji)

        self.by_chars_base = {}
        for e in self.base_emojis:
            self.by_chars_base.setdefault(e["chars"], e)
        self.by_chars_all = {}
        for e in self.all_emoji:
            self.by_chars_all.setdefault(e["chars"], e)

        by_hex_nofe = {}
        for e in self.base_emojis:
            nofe = " ".join(t for t in e["hexcode"].split() if t != "FE0F")
            by_hex_nofe.setdefault(nofe, e)

        self.tone_variants = {}
        for e in self.all_emoji:
            toks = e["hexcode"].split()
            tones = [t for t in toks if t in TONE_TOKENS_SET]
            if not tones or len(set(tones)) != 1:
                continue
            tone_tok = tones[0]
            base_hex = " ".join(t for t in toks if t not in TONE_TOKENS_SET)
            base_entry = self.by_hex.get(base_hex)
            if base_entry is None:
                base_nofe = " ".join(
                    t for t in toks if t not in TONE_TOKENS_SET and t != "FE0F"
                )
                base_entry = by_hex_nofe.get(base_nofe)
            if base_entry is not None:
                idx = SKIN_TONE_TOKENS.index(tone_tok) + 1
                self.tone_variants.setdefault(base_entry["hexcode"], {})[idx] = e

        self.emoji_category_order = [
            name for name in self.panels.get("emoji_category_order", []) if name != "Recent"
        ]
        self.emoji_categories = self._build_emoji_categories()
        self.emoji_recent_default = self.resolve_chars_to_hex(
            self.panels.get("emoji_recent_default_chars", [])
        )

    def resolve_chars_to_hex(self, chars_list):
        out = []
        for c in chars_list:
            e = self.by_chars_base.get(c) or self.by_chars_all.get(c)
            if e is not None and e["hexcode"] not in out:
                out.append(e["hexcode"])
        return out

    def _build_emoji_categories(self):
        cats = {name: [] for name in self.emoji_category_order}
        for e in self.base_emojis:
            group = e.get("group", "")
            subgroup = e.get("subgroup", "")
            if group == "Smileys & Emotion" or (
                group == "Animals & Nature" and subgroup.startswith("animal-")
            ):
                cats.setdefault("Smiley faces and animals", []).append(e)
            elif group == "People & Body":
                cats.setdefault("People", []).append(e)
            elif group in ("Activities", "Objects"):
                cats.setdefault("Celebrations and objects", []).append(e)
            elif group == "Food & Drink" or (
                group == "Animals & Nature" and subgroup.startswith("plant-")
            ):
                cats.setdefault("Food and plants", []).append(e)
            elif group == "Travel & Places":
                cats.setdefault("Transportation and places", []).append(e)
            elif group in ("Symbols", "Flags"):
                cats.setdefault("Symbols", []).append(e)
        return cats

    def is_tone_capable(self, entry):
        if entry is None:
            return False
        return bool(self.tone_variants.get(entry["hexcode"]))

    def display_entry(self, entry, tone_index, apply_tone=True):
        if entry is None:
            return None
        if apply_tone and tone_index > 0:
            variants = self.tone_variants.get(entry["hexcode"])
            if variants and tone_index in variants:
                return variants[tone_index]
        return entry
