"""Pre-indexed ranked search for emojis, kaomoji, and Unicode symbols."""
import json
import os
import re
import unicodedata
from typing import Dict, List, Optional, Tuple

SKIN_TONE_TOKENS = {"1F3FB", "1F3FC", "1F3FD", "1F3FE", "1F3FF"}
_KEYWORDS_PATH = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
    "data", "emoji_keywords.json",
)
_KEYWORDS_CACHE = None
_INDEX_CACHE: Dict[int, "_EmojiSearchIndex"] = {}
_SPLIT_RE = re.compile(r"[\s\-_/]+")


def _load_keywords():
    global _KEYWORDS_CACHE
    if _KEYWORDS_CACHE is None:
        try:
            with open(_KEYWORDS_PATH, encoding="utf-8") as f:
                data = json.load(f)
            _KEYWORDS_CACHE = data if isinstance(data, dict) else {}
        except (OSError, json.JSONDecodeError):
            _KEYWORDS_CACHE = {}
    return _KEYWORDS_CACHE


def is_tone_variant(entry: dict) -> bool:
    return bool(set(entry.get("hexcode", "").split()) & SKIN_TONE_TOKENS)


def base_emojis(emojis: List[dict]) -> List[dict]:
    """Return picker-visible base entries: no skin-tone variants or components."""
    out = []
    for e in emojis:
        if e.get("group") == "Component":
            continue
        if is_tone_variant(e):
            continue
        out.append(e)
    return out


class _EmojiSearchIndex:
    """Precomputed lowercase terms, words, and lookup maps for <2 ms search."""

    __slots__ = ("base", "by_chars", "records")

    def __init__(self, emojis: List[dict]):
        self.base = base_emojis(emojis)
        self.by_chars: Dict[str, dict] = {}
        keywords_map = _load_keywords()
        records: List[Tuple[dict, str, set, Tuple[str, ...], Tuple[str, ...], str]] = []
        for e in self.base:
            self.by_chars.setdefault(e["chars"], e)
            name = e["name"].lower()
            tags = [str(t).lower() for t in e.get("tags", [])]
            kws = [str(k).lower() for k in keywords_map.get(e["hexcode"], [])]
            exact_set = {name}
            exact_set.update(tags)
            exact_set.update(kws)
            terms = tuple([name] + tags + kws)
            words_set = set()
            for term in terms:
                for w in _SPLIT_RE.split(term):
                    w = w.strip(".,!?:;()[]{}\"'")
                    if w:
                        words_set.add(w)
            words = tuple(words_set)
            joined = " ".join(terms)
            records.append((e, name, exact_set, terms, words, joined))
        self.records = records

    def rank(self, query: str, category: str = "") -> List[dict]:
        query = query.strip().lower()
        if not query:
            items = self.base if not category else [e for e in self.base if e["group"] == category]
            return sorted(items, key=lambda e: e["order"])

        tokens = [t for t in query.split() if t]
        scored = []
        for e, _name, exact_set, terms, words, joined in self.records:
            if category and e["group"] != category:
                continue
            rank = _score_record(query, tokens, exact_set, terms, words, joined)
            if rank is not None:
                scored.append((rank, e["order"], e))
        scored.sort(key=lambda t: (t[0], t[1]))
        return [t[2] for t in scored]


def _score_record(
    query: str,
    tokens: List[str],
    exact_set: set,
    terms: Tuple[str, ...],
    words: Tuple[str, ...],
    joined: str,
) -> Optional[int]:
    if query in exact_set:
        return 0
    if any(term.startswith(query) for term in terms):
        return 1
    if not tokens:
        return 0
    if all(any(w == tok or w.startswith(tok) for w in words) for tok in tokens):
        return 2
    if all(any(tok in w for w in words) for tok in tokens):
        return 3
    if query in joined:
        return 4
    return None


def _get_index(emojis: List[dict]) -> _EmojiSearchIndex:
    key = id(emojis)
    idx = _INDEX_CACHE.get(key)
    if idx is None:
        if len(_INDEX_CACHE) > 4:
            _INDEX_CACHE.clear()
        idx = _EmojiSearchIndex(emojis)
        _INDEX_CACHE[key] = idx
    return idx


def search_emojis(query: str, emojis: List[dict], search_cases=None, custom_tags=None) -> List[dict]:
    """Search base emojis; user custom tags rank first, then measured cases / indexed ranking."""
    q = query.strip().lower()
    if not q:
        return []
    idx = _get_index(emojis)

    # 1. Check user custom tags / aliases first so personal shortcuts always win
    custom_hits = []
    custom_seen = set()
    if isinstance(custom_tags, dict) and custom_tags:
        by_hex = {e["hexcode"]: e for e in idx.base}
        tokens = [t for t in q.split() if t]
        scored_custom = []
        for hexcode, tags in custom_tags.items():
            entry = by_hex.get(hexcode)
            if entry is None or not tags:
                continue
            tag_list = [str(t).strip().lower() for t in tags if str(t).strip()]
            if q in tag_list:
                r = 0
            elif any(t.startswith(q) for t in tag_list):
                r = 1
            elif tokens and all(any(tok in t for t in tag_list) for tok in tokens):
                r = 2
            else:
                continue
            scored_custom.append((r, entry["order"], entry))
        scored_custom.sort(key=lambda x: (x[0], x[1]))
        for _, _, entry in scored_custom:
            if entry["hexcode"] not in custom_seen:
                custom_seen.add(entry["hexcode"])
                custom_hits.append(entry)

    # 2. Measured cases or standard ranked results
    base_results = []
    if isinstance(search_cases, dict) and q in search_cases:
        chars_list = search_cases.get(q) or []
        for chars in chars_list:
            entry = idx.by_chars.get(chars)
            if entry is not None:
                base_results.append(entry)
    else:
        base_results = idx.rank(q, "")

    if not custom_hits:
        return base_results
    return custom_hits + [e for e in base_results if e["hexcode"] not in custom_seen]


_SYMBOL_INDEX_CACHE: Dict[int, List[Tuple[str, str, Tuple[str, ...]]]] = {}
_KAOMOJI_INDEX_CACHE: Dict[int, List[Tuple[str, str, Tuple[str, ...]]]] = {}

_KAOMOJI_CATEGORY_KEYWORDS = {
    "Classic Ascii Emoticons": ("ascii", "classic", "retro", "wink", "grin", "tongue", "emoticon"),
    "Happy": ("happy", "joy", "cheer", "excited", "laugh", "glad", "yay", "celebrate", "love"),
    "Greeting": ("greeting", "hello", "hi", "hey", "wave", "welcome", "bye", "morning", "hug"),
    "Acting cute": ("cute", "kawaii", "blush", "shy", "uwu", "cat", "bear", "heart", "sweet", "kiss"),
    "Sad": ("sad", "cry", "tears", "sorry", "upset", "depressed", "lonely", "sigh", "sob"),
    "Angry": ("angry", "mad", "rage", "fury", "annoyed", "grumpy", "flip", "table", "fight"),
    "Surprise/Speechless": ("surprise", "shock", "speechless", "shrug", "wow", "confused", "what", "omg", "lenny"),
}


def _symbol_name(text: str) -> str:
    parts = []
    for ch in text:
        name = unicodedata.name(ch, "")
        if name:
            parts.append(name.lower())
    return " ".join(parts)


def _get_symbol_index(panels: dict) -> List[Tuple[str, str, Tuple[str, ...]]]:
    key = id(panels)
    cached = _SYMBOL_INDEX_CACHE.get(key)
    if cached is not None:
        return cached
    order = panels.get("symbols_category_order", [])
    data = panels.get("symbols", {})
    seen = set()
    records = []
    for cat in order:
        if cat == "Recent":
            continue
        cat_l = cat.lower()
        for sym in data.get(cat, []):
            if sym in seen:
                continue
            seen.add(sym)
            uname = _symbol_name(sym)
            joined = f"{uname} {cat_l}".strip()
            words = tuple(w for w in _SPLIT_RE.split(joined) if w)
            records.append((sym, joined, words))
    if len(_SYMBOL_INDEX_CACHE) > 4:
        _SYMBOL_INDEX_CACHE.clear()
    _SYMBOL_INDEX_CACHE[key] = records
    return records


def search_symbols(query: str, panels: dict) -> List[str]:
    """Search symbols by Unicode name, category, or literal glyph."""
    q = query.strip().lower()
    if not q:
        return []
    tokens = [t for t in q.split() if t]
    scored = []
    for idx, (sym, joined, words) in enumerate(_get_symbol_index(panels)):
        if q == sym.lower():
            rank = 0
        elif all(any(w == tok for w in words) for tok in tokens):
            rank = 1
        elif all(any(w.startswith(tok) for w in words) for tok in tokens):
            rank = 2
        elif all(tok in joined for tok in tokens) or q in sym.lower():
            rank = 3
        else:
            continue
        scored.append((rank, idx, sym))
    scored.sort(key=lambda t: (t[0], t[1]))
    return [t[2] for t in scored]


def _kaomoji_extra_tags(text: str) -> str:
    tags = []
    if "┻" in text or "┳" in text or "︵" in text:
        tags.append("table flip")
    if "ツ" in text or "¯" in text:
        tags.append("shrug")
    if " ͡°" in text or "ʖ" in text:
        tags.append("lenny")
    if "♥" in text or "♡" in text or "❤" in text:
        tags.append("heart love")
    if "☆" in text or "★" in text or "✧" in text:
        tags.append("star sparkle")
    if "ω" in text:
        tags.append("cat uwu")
    if "T" in text or "ಥ" in text or "╥" in text or "；" in text:
        tags.append("cry tears")
    return " ".join(tags)


def _get_kaomoji_index(panels: dict) -> List[Tuple[str, str, Tuple[str, ...]]]:
    key = id(panels)
    cached = _KAOMOJI_INDEX_CACHE.get(key)
    if cached is not None:
        return cached
    order = panels.get("kaomoji_category_order", [])
    data = panels.get("kaomoji", {})
    seen = set()
    records = []
    for cat in order:
        if cat == "Recent":
            continue
        cat_l = cat.lower()
        cat_kws = " ".join(_KAOMOJI_CATEGORY_KEYWORDS.get(cat, ()))
        for item in data.get(cat, []):
            if item in seen:
                continue
            seen.add(item)
            extra = _kaomoji_extra_tags(item)
            joined = f"{cat_l} {cat_kws} {extra}".strip()
            words = tuple(w for w in _SPLIT_RE.split(joined) if w)
            records.append((item, joined, words))
    if len(_KAOMOJI_INDEX_CACHE) > 4:
        _KAOMOJI_INDEX_CACHE.clear()
    _KAOMOJI_INDEX_CACHE[key] = records
    return records


def search_kaomoji(query: str, panels: dict, custom_kaomoji=None) -> List[str]:
    """Search kaomoji by custom snippets/tags, category, mood keywords, or literal substring."""
    q = query.strip().lower()
    if not q:
        return []
    tokens = [t for t in q.split() if t]

    custom_hits = []
    seen = set()
    if isinstance(custom_kaomoji, list):
        scored_custom = []
        for idx, entry in enumerate(custom_kaomoji):
            if isinstance(entry, str):
                txt, tags = entry, []
            elif isinstance(entry, dict):
                txt = str(entry.get("text", "")).strip()
                tags = [str(t).strip().lower() for t in entry.get("tags", []) if str(t).strip()]
            else:
                continue
            if not txt:
                continue
            txt_l = txt.lower()
            if q in txt_l or q in tags:
                r = 0
            elif any(t.startswith(q) for t in tags):
                r = 1
            elif tokens and all(any(tok in t for t in tags) or tok in txt_l for tok in tokens):
                r = 2
            else:
                continue
            scored_custom.append((r, idx, txt))
        scored_custom.sort(key=lambda t: (t[0], t[1]))
        for _, _, txt in scored_custom:
            if txt not in seen:
                seen.add(txt)
                custom_hits.append(txt)

    scored = []
    for idx, (item, joined, words) in enumerate(_get_kaomoji_index(panels)):
        if item in seen:
            continue
        item_l = item.lower()
        if q in item_l:
            rank = 0
        elif all(any(w == tok for w in words) for tok in tokens):
            rank = 1
        elif all(any(w.startswith(tok) for w in words) for tok in tokens):
            rank = 2
        elif all(tok in joined for tok in tokens):
            rank = 3
        else:
            continue
        scored.append((rank, idx, item))
    scored.sort(key=lambda t: (t[0], t[1]))
    return custom_hits + [t[2] for t in scored]
