#!/usr/bin/env python3
"""Enrich data/windows_panels.json with searchable Unicode symbol names and kaomoji tags."""
import json
import os
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PATH = os.path.join(ROOT, "data", "windows_panels.json")

SYMBOL_ALIASES = {
    "—": "emdash long dash",
    "–": "endash short dash",
    "…": "dots ellipsis",
    "•": "dot bullet point",
    "·": "middle dot interpunct",
    "°": "deg temperature",
    "℃": "celsius temp",
    "℉": "fahrenheit temp",
    "™": "tm trademark",
    "©": "copy copyright",
    "®": "reg registered",
    "€": "eur euro",
    "£": "gbp pound sterling",
    "¥": "jpy cny yen yuan",
    "¢": "cent cents",
    "₹": "inr rupee",
    "₩": "krw won",
    "₽": "rub ruble",
    "₿": "btc bitcoin",
    "§": "section",
    "¶": "paragraph pilcrow",
    "±": "plusminus plus minus",
    "×": "multiply times cross",
    "÷": "divide division",
    "≠": "neq not equal",
    "≈": "approx approximately",
    "≤": "le lte less than equal",
    "≥": "ge gte greater than equal",
    "∞": "inf infinity forever",
    "√": "sqrt square root radical",
    "∑": "sum summation sigma",
    "∏": "prod product",
    "∫": "integral",
    "∂": "partial derivative",
    "∆": "delta triangle change",
    "∇": "nabla grad gradient",
    "µ": "micro mu",
    "μ": "micro mu",
    "Ω": "omega ohm",
    "ω": "omega",
    "π": "pi",
    "Π": "pi",
    "α": "alpha",
    "β": "beta",
    "γ": "gamma",
    "δ": "delta",
    "ε": "epsilon",
    "θ": "theta",
    "λ": "lambda",
    "σ": "sigma",
    "Σ": "sigma sum",
    "τ": "tau",
    "φ": "phi",
    "ψ": "psi",
    "→": "arrow right",
    "←": "arrow left",
    "↑": "arrow up",
    "↓": "arrow down",
    "↔": "arrow left right both",
    "⇒": "arrow implies right double",
    "⇐": "arrow left double",
    "⇔": "arrow iff double",
    "✓": "check checkmark tick yes ok",
    "✔": "check checkmark tick yes ok",
    "✕": "x cross cancel no",
    "✖": "x cross cancel no",
    "★": "star filled favorite",
    "☆": "star outline",
    "♥": "heart love",
    "♡": "heart love outline",
    "♠": "spade card",
    "♣": "club card",
    "♦": "diamond card",
    "♪": "music note eighth",
    "♫": "music notes beamed",
    "♀": "female woman venus",
    "♂": "male man mars",
    "½": "half 1/2",
    "⅓": "third 1/3",
    "¼": "quarter 1/4",
    "¾": "three quarters 3/4",
    "²": "squared 2 power",
    "³": "cubed 3 power",
}

CAT_KAO_TAGS = {
    "Classic Ascii Emoticons": "classic ascii emoticon retro",
    "Happy": "happy joy smile cheer glad excited yay",
    "Greeting": "greeting hello hi hey wave bye welcome",
    "Acting cute": "cute kawaii shy blush uwu adorable sweet",
    "Sad": "sad cry crying tears sorry upset lonely sigh",
    "Angry": "angry mad rage furious annoyed glare grr",
    "Surprised/Speechless": "surprised shock shocked speechless confused what huh wow blank",
}

KAO_PATTERNS = [
    (("¯", "ツ"), "shrug dunno idk whatever"),
    (("┻", "︵", "┳"), "table flip tableflip rage throw"),
    (("ʖ",), "lenny smirk perv"),
    (("ಠ",), "disapprove disapproval glare stare judge"),
    (("♡", "♥", "❤", "ε", "3"), "love heart kiss"),
    (("☆", "★", "✧", "✦", "✨", "｡"), "star sparkle magic shine"),
    (("♪", "♫", "♬"), "music sing song dance"),
    (("ω", "ᴥ"), "cat kitty bear animal uwu owo cute"),
    (("///", "⁄⁄⁄", "〃"), "blush shy embarrassed"),
    (("T_T", "ToT", "T-T", "ಥ", "╥", "ㅠ", ";_;", ":'(", ":'-", "Q_Q", "｡ﾟ"), "cry crying tears sob sad"),
    ((":-)", ":)", ":D", ":-D", "^_^", "^-^", "^^", "◡", "▽", "∇"), "smile happy grin laugh"),
    ((";-)", ";)", "眨", "^_-", "☆"), "wink"),
    ((":-P", ":P", ":-p", ":p", ";-P", "😝", "😛"), "tongue blep silly playful"),
    (("XD", "xD", "≧", "＞"), "laugh lol xd haha"),
    ((":-(", ":(", ":'(", "︵", "∩", "へ"), "frown sad unhappy"),
    ((":-O", ":O", ":-o", "O_O", "o_o", "⊙", "°Д°", "ﾟдﾟ"), "shock surprised omg wow"),
    (("?", "？"), "confused question huh what"),
    (("zzz", "Zzz", "-_-", "￣", "ー"), "sleep tired bored meh blank"),
    (("8-)", "B-)", "■"), "cool sunglasses shades"),
    (("ノ", "╯", "っ", "づ"), "hug reach wave cheer"),
    (("o/", "\\o", "/"), "wave hi bye cheer"),
    (("m(_ _)m", "(_ _)", "🙇"), "bow sorry please thanks"),
    (("凸",), "middle finger flip off"),
    (("ง", "و", "💪", "ง •̀_•́"), "fight flex strong determined"),
    (("•̀", "｀", "╬", "益"), "angry mad furious"),
]


def build_symbol_name(sym: str) -> str:
    parts = []
    for ch in sym:
        nm = unicodedata.name(ch, "").lower()
        if nm:
            parts.append(nm)
    base = " ".join(parts)
    alias = SYMBOL_ALIASES.get(sym, "")
    if alias:
        return f"{base} {alias}".strip() if base else alias
    return base


def build_kaomoji_tags(kao: str, cats: list) -> str:
    tokens = []
    for c in cats:
        t = CAT_KAO_TAGS.get(c, c.lower())
        tokens.append(t)
    for needles, tags in KAO_PATTERNS:
        if any(n in kao for n in needles):
            tokens.append(tags)
    seen = set()
    words = []
    for chunk in tokens:
        for w in chunk.lower().split():
            if w not in seen:
                seen.add(w)
                words.append(w)
    return " ".join(words)


def main():
    with open(PATH, encoding="utf-8") as f:
        data = json.load(f)

    # 1. Symbol names
    symbol_names = {}
    all_syms = list(data.get("symbols_recent_default", []))
    for items in data.get("symbols", {}).values():
        all_syms.extend(items)
    for sym in all_syms:
        if sym not in symbol_names:
            nm = build_symbol_name(sym)
            if nm:
                symbol_names[sym] = nm

    # 2. Kaomoji tags
    kao_cats = {}
    for cname, items in data.get("kaomoji", {}).items():
        for k in items:
            kao_cats.setdefault(k, []).append(cname)
    for k in data.get("kaomoji_recent_default", []):
        kao_cats.setdefault(k, [])

    kaomoji_tags = {}
    for k, cats in kao_cats.items():
        kaomoji_tags[k] = build_kaomoji_tags(k, cats)

    data["symbol_names"] = symbol_names
    data["kaomoji_tags"] = kaomoji_tags

    with open(PATH, "w", encoding="utf-8") as f:
        json.dump(data, f, ensure_ascii=False, indent=2)
        f.write("\n")

    print(f"enriched {len(symbol_names)} symbols and {len(kaomoji_tags)} kaomojis in {PATH}")


if __name__ == "__main__":
    main()
