#!/usr/bin/env python3
"""Parse data/emoji-test.txt into data/emoji.json.

Input:  Official Unicode emoji test data (emoji-test.txt), one emoji per line.
        Lines starting with "# group:" / "# subgroup:" set the current category.
        Data lines: <codepoints> ; <status> # <glyph> E<version> <name>
Output: JSON list of objects:
        {hexcode, chars, name, group, subgroup, tags, order}
        Only status "fully-qualified" or "component" rows are included.
        Rows with no parseable name are skipped.
"""
import json
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = os.path.join(ROOT, "data", "emoji-test.txt")
DST = os.path.join(ROOT, "data", "emoji.json")

# codepoints; status # glyph E<ver> name
LINE_RE = re.compile(
    r"^(?P<codepoints>[0-9A-F ]+?)\s*;\s*(?P<status>fully-qualified|component)"
    r"\s*#\s*(?P<glyph>\S+)\s+E\d+\.\d+\s+(?P<name>.+?)\s*$"
)

STATUS_KEEP = {"fully-qualified", "component"}

def split_tags(text: str):
    # Derive search tags from words, lowercased, punctuation stripped.
    words = re.findall(r"[a-z0-9']+", text.lower())
    return [w for w in words if len(w) > 1]

def load_cldr_annotations():
    """Load official Unicode CLDR English annotations from system IBus dict if present."""
    dict_path = "/usr/share/ibus/dicts/emoji-en.dict"
    ann = {}
    if not os.path.exists(dict_path):
        return ann
    try:
        import gi
        gi.require_version("IBus", "1.0")
        from gi.repository import IBus
        for it in IBus.EmojiData.load(dict_path):
            em = it.get_emoji()
            if not em:
                continue
            words = []
            desc = it.get_description() or ""
            if desc:
                words.extend(split_tags(desc))
            for a in (it.get_annotations() or []):
                a = a.strip().lower()
                if a:
                    words.append(a)
                    words.extend(split_tags(a))
            # Index both with and without FE0F so lookups always hit
            ann[em] = words
            stripped = em.replace("\ufe0f", "")
            if stripped not in ann:
                ann[stripped] = words
    except Exception as e:
        print(f"note: skipping IBus CLDR dict ({e})")
    return ann

def load_noto_cmap():
    """Return set of supported codepoints in system NotoColorEmoji.ttf, or None."""
    font_path = "/usr/share/fonts/truetype/noto/NotoColorEmoji.ttf"
    if not os.path.exists(font_path):
        return None
    try:
        from fontTools.ttLib import TTFont
        return set(TTFont(font_path).getBestCmap().keys())
    except Exception:
        return None


def main():
    if not os.path.exists(SRC):
        raise SystemExit(f"missing dataset: {SRC}")

    cldr_ann = load_cldr_annotations()
    if cldr_ann:
        print(f"loaded CLDR annotations for {len(cldr_ann)} emoji forms")
    noto_cmap = load_noto_cmap()
    skipped_tofu = 0

    group = ""
    subgroup = ""
    out = []
    order = 0

    with open(SRC, encoding="utf-8") as f:
        for raw in f:
            line = raw.rstrip("\n")
            if not line.strip():
                continue
            if line.startswith("#"):
                stripped = line.lstrip("#").strip()
                if stripped.startswith("group:"):
                    group = stripped[len("group:"):].strip()
                    subgroup = ""
                elif stripped.startswith("subgroup:"):
                    subgroup = stripped[len("subgroup:"):].strip()
                continue

            m = LINE_RE.match(line)
            if not m:
                continue
            if m.group("status") not in STATUS_KEEP:
                continue
            if group == "Component":
                continue

            codepoints = m.group("codepoints").split()
            if noto_cmap is not None:
                if any(int(cp, 16) not in noto_cmap for cp in codepoints if cp.upper() not in ("FE0F", "200D")):
                    skipped_tofu += 1
                    continue
            hexcode = " ".join(cp.upper() for cp in codepoints)
            chars = m.group("glyph")
            name = m.group("name").strip()
            tags = split_tags(name)
            extra = cldr_ann.get(chars) or cldr_ann.get(chars.replace("\ufe0f", ""))
            if extra:
                tags += extra
            if group:
                tags += split_tags(group)
            if subgroup:
                tags += split_tags(subgroup)
            # Deduplicate while preserving order.
            seen = set()
            tags = [t for t in tags if not (t in seen or seen.add(t))]

            out.append({
                "hexcode": hexcode,
                "chars": chars,
                "name": name,
                "group": group,
                "subgroup": subgroup,
                "tags": tags,
                "order": order,
            })
            order += 1

    os.makedirs(os.path.dirname(DST), exist_ok=True)
    with open(DST, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=1)
        f.write("\n")

    print(f"wrote {len(out)} entries to {DST} (filtered {skipped_tofu} unsupported font glyphs)")

if __name__ == "__main__":
    main()
