#!/usr/bin/env python3
"""Verify that every emoji in data/emoji.json renders with zero unknown/tofu glyphs in Pango."""
import json
import os
import sys

import cairo
import gi

gi.require_version("Pango", "1.0")
gi.require_version("PangoCairo", "1.0")
from gi.repository import Pango, PangoCairo

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATH = os.path.join(ROOT, "data", "emoji.json")


def main():
    with open(PATH, encoding="utf-8") as f:
        entries = json.load(f)
    surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, 64, 64)
    cr = cairo.Context(surf)
    layout = PangoCairo.create_layout(cr)
    layout.set_font_description(Pango.FontDescription.from_string("Noto Color Emoji 24"))
    bad = []
    for e in entries:
        layout.set_text(e["chars"], -1)
        if layout.get_unknown_glyphs_count() > 0:
            bad.append((e["hexcode"], e["name"]))
    if bad:
        print(f"FAIL: {len(bad)} unrenderable tofu glyphs in data/emoji.json: {bad[:5]}", file=sys.stderr)
        raise SystemExit(1)
    print(f"ok: verified {len(entries)} emojis render with 0 tofu glyphs")


if __name__ == "__main__":
    main()
