"""Pre-indexed ranked emoji matching over names, tags and CLDR-derived keywords."""
import json
import os
import re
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


def rank_emojis(query: str, emojis: List[dict], category: str = "") -> List[dict]:
    """Return a ranked subset of emojis matching the query."""
    return _get_index(emojis).rank(query, category=category)


def search_emojis(query: str, emojis: List[dict], search_cases=None) -> List[dict]:
    """Search base emojis; measured Windows cases take precedence when present."""
    q = query.strip().lower()
    if not q:
        return []
    idx = _get_index(emojis)
    if isinstance(search_cases, dict) and q in search_cases:
        chars_list = search_cases.get(q) or []
        if not chars_list:
            return []
        resolved = []
        for chars in chars_list:
            entry = idx.by_chars.get(chars)
            if entry is not None:
                resolved.append(entry)
        if resolved:
            return resolved
    return idx.rank(q, "")
