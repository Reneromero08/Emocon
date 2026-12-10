"""Ranked emoji matching over name and tags.

Ranking hierarchy (deterministic):
1. Exact match (name or tag == query)
2. Prefix match (name or tag starts with query)
3. Word-prefix match (any word in name or tags starts with query)
4. Substring match (name or tags contain query)

All comparisons are case-insensitive. Within each tier, results are sorted
by the emoji's dataset order to keep ordering deterministic.

Empty query: return the current category in dataset order.
"""
from typing import List


def rank_emojis(query: str, emojis: List[dict], category: str = "") -> List[dict]:
    """Return a ranked subset of emojis matching the query.

    Args:
        query: Search query (case-insensitive, trimmed).
        emojis: List of emoji dicts with 'name', 'tags', 'group', 'order'.
        category: If non-empty, filter to this group before ranking.
                  If empty and query is empty, show all in dataset order.

    Returns:
        Ranked list of emojis (highest rank first, ties broken by order).
    """
    query = query.strip().lower()

    # Filter by category if specified
    if category:
        emojis = [e for e in emojis if e["group"] == category]
    else:
        # No category filter: if query is empty, show all
        # (caller can choose to pass a category for "Recents" etc.)
        pass

    # Empty query: return category or all emojis in dataset order
    if not query:
        return sorted(emojis, key=lambda e: e["order"])

    # Score each emoji
    scored = []
    for e in emojis:
        rank = _match_rank(query, e)
        if rank is not None:
            scored.append((rank, e["order"], e))

    # Sort by (rank ascending, order ascending) for deterministic ordering
    scored.sort(key=lambda t: (t[0], t[1]))

    return [t[2] for t in scored]


def _match_rank(query: str, emoji: dict):
    """Compute the rank tier for this emoji against the query.

    Returns:
        0 = exact, 1 = prefix, 2 = word-prefix, 3 = substring, None = no match
    """
    name = emoji["name"].lower()
    tags = emoji.get("tags", [])

    # Exact match
    if name == query:
        return 0
    if query in tags:
        return 0

    # Prefix match
    if name.startswith(query):
        return 1
    for tag in tags:
        if tag.startswith(query):
            return 1

    # Word-prefix match
    name_words = name.split()
    for word in name_words:
        if word.startswith(query):
            return 2
    for tag in tags:
        # Tags may contain multi-word entries; split them
        tag_words = tag.split()
        for word in tag_words:
            if word.startswith(query):
                return 2

    # Substring match
    if query in name:
        return 3
    for tag in tags:
        if query in tag:
            return 3

    # No match
    return None
