"""Ranked emoji matching over name and tags, plus measured search cases."""
from typing import List

SKIN_TONE_TOKENS = {"1F3FB", "1F3FC", "1F3FD", "1F3FE", "1F3FF"}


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

    Ranking hierarchy (deterministic): exact, prefix, word-prefix, substring;
    ties broken by dataset order.
    """
    query = query.strip().lower()

    if category:
        emojis = [e for e in emojis if e["group"] == category]

    if not query:
        return sorted(emojis, key=lambda e: e["order"])

    scored = []
    for e in emojis:
        rank = _match_rank(query, e)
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


def _match_rank(query: str, emoji: dict):
    """Compute the rank tier for this emoji against the query.

    Returns 0=exact, 1=prefix, 2=word-prefix, 3=substring, None=no match.
    """
    name = emoji["name"].lower()
    tags = emoji.get("tags", [])

    if name == query:
        return 0
    if query in tags:
        return 0

    if name.startswith(query):
        return 1
    for tag in tags:
        if tag.startswith(query):
            return 1

    for word in name.split():
        if word.startswith(query):
            return 2
    for tag in tags:
        for word in tag.split():
            if word.startswith(query):
                return 2

    if query in name:
        return 3
    for tag in tags:
        if query in tag:
            return 3

    return None
