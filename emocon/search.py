"""Ranked emoji matching over names, tags and CLDR-derived keywords."""
import json
import os
import re
from typing import List

SKIN_TONE_TOKENS = {"1F3FB", "1F3FC", "1F3FD", "1F3FE", "1F3FF"}
_KEYWORDS_PATH = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
    "data", "emoji_keywords.json",
)
_KEYWORDS_CACHE = None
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


def rank_emojis(query: str, emojis: List[dict], category: str = "") -> List[dict]:
    """Return a ranked subset of emojis matching the query.

    Ranking tiers: exact, prefix, all-token word-prefix, all-token substring,
    then plain substring. Ties are broken by dataset order.
    """
    query = query.strip().lower()

    if category:
        emojis = [e for e in emojis if e["group"] == category]

    if not query:
        return sorted(emojis, key=lambda e: e["order"])

    keywords_map = _load_keywords()
    scored = []
    for e in emojis:
        rank = _match_rank(query, e, keywords_map)
        if rank is not None:
            scored.append((rank, e["order"], e))

    scored.sort(key=lambda t: (t[0], t[1]))
    return [t[2] for t in scored]


def search_emojis(query: str, emojis: List[dict], search_cases=None) -> List[dict]:
    """Search base emojis; measured Windows cases take precedence when present."""
    q = query.strip().lower()
    if not q:
        return []
    if isinstance(search_cases, dict) and q in search_cases:
        chars_list = search_cases.get(q) or []
        by_chars = {}
        for e in base_emojis(emojis):
            by_chars.setdefault(e["chars"], e)
        if not chars_list:
            return []
        resolved = []
        for chars in chars_list:
            entry = by_chars.get(chars)
            if entry is not None:
                resolved.append(entry)
        if resolved:
            return resolved
    return rank_emojis(q, base_emojis(emojis), "")


def _words_for(entry, keywords_map):
    terms = [entry["name"].lower()]
    terms.extend(str(t).lower() for t in entry.get("tags", []))
    terms.extend(str(k).lower() for k in keywords_map.get(entry["hexcode"], []))
    words = set()
    for term in terms:
        for w in _SPLIT_RE.split(term):
            w = w.strip(".,!?:;()[]{}\"'")
            if w:
                words.add(w)
    return terms, words


def _match_rank(query: str, emoji: dict, keywords_map=None):
    """Compute rank: 0 exact, 1 prefix, 2 all-token word-prefix,
    3 all-token substring, 4 plain substring, None no match."""
    if keywords_map is None:
        keywords_map = _load_keywords()
    name = emoji["name"].lower()
    tags = [str(t).lower() for t in emoji.get("tags", [])]
    kws = [str(k).lower() for k in keywords_map.get(emoji["hexcode"], [])]
    terms = [name] + tags + kws

    if name == query or query in tags or query in kws:
        return 0
    if any(term.startswith(query) for term in terms):
        return 1

    tokens = [t for t in query.split() if t]
    if not tokens:
        return 0
    _, words = _words_for(emoji, keywords_map)
    if all(any(w == tok or w.startswith(tok) for w in words) for tok in tokens):
        return 2
    if all(any(tok in w for w in words) for tok in tokens):
        return 3
    joined = " ".join(terms)
    if query in joined:
        return 4
    return None
