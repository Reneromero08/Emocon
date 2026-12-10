#!/usr/bin/env python3
"""Parse data/emoji-test.txt into emote/data/emoji.json.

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

def main():
    if not os.path.exists(SRC):
        raise SystemExit(f"missing dataset: {SRC}")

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

            codepoints = m.group("codepoints").split()
            hexcode = " ".join(cp.upper() for cp in codepoints)
            chars = m.group("glyph")
            name = m.group("name").strip()
            # Names sometimes look like "waving hand: light skin tone" — keep the
            # full name as-is (it is the official CLDR short name), but split tags.
            tags = split_tags(name)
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

    print(f"wrote {len(out)} entries to {DST}")

if __name__ == "__main__":
    main()
