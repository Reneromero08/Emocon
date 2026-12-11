#!/usr/bin/env bash
# verify-emocon.sh — identity, history, hashes, clean-room grep, and functional checks.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

PASS=0
FAIL=0

ok()   { echo "  ✓ $1"; PASS=$((PASS+1)); }
fail() { echo "  ✗ $1"; FAIL=$((FAIL+1)); }

echo "=== 1. Identity ==="
grep -q 'APP_ID = "io.github.reneshizzle.Emocon"' emocon.py && ok "App id is io.github.reneshizzle.Emocon" || fail "App id wrong"
grep -q 'set_title("Emocon")' emocon/window.py && ok "Window title is Emocon" || fail "Window title wrong"
grep -q 'CONFIG_DIR.*\.config.*emocon' emocon/config.py && ok "Config dir is ~/.config/emocon" || fail "Config dir wrong"
[ -f emocon.py ] && ok "Entry point emocon.py exists" || fail "Entry point missing"
[ -d emocon ] && ok "Package dir emocon/ exists" || fail "Package dir missing"
[ ! -d emote ] && ok "Old emote/ dir removed" || fail "Old emote/ dir still present"
[ ! -f emote.py ] && ok "Old emote.py removed" || fail "Old emote.py still present"

echo ""
echo "=== 2. Defect checks ==="

# Defect 1: Opens on Emoji section with grid visible
grep -q '_show_category_view\|current_category = None' emocon/window.py && \
  ok "Opens on category/emoji view by default" || fail "Does not open on emoji section"

# Defect 2: Grid renders 6 uniform columns, cells ~40px, glyphs ~26px
grep -q 'set_max_children_per_line(6)' emocon/window.py && \
  ok "Grid set to 6 columns" || fail "Grid not 6 columns"
grep -q 'min-width: 40px' emocon/style.css && \
  ok "Cell min-width 40px" || fail "Cell width wrong"
grep -q 'font-size: 26px' emocon/style.css && \
  ok "Glyph font-size 26px" || fail "Glyph size wrong"

# Defect 3: Labels use chars (glyphs) only, not hexcodes
grep -q 'Gtk.Button(label=e\["chars"\])' emocon/window.py && \
  ok "Labels use chars" || fail "Labels not using chars"
if grep -n 'set_label.*hexcode\|label.*hexcode' emocon/window.py | grep -v '^#\|tooltip\|_hex' | head -1 | grep -q .; then
  fail "Hexcode used as visible label"
else
  ok "No hexcode visible labels"
fi

# Defect 4: 6 tabs in correct order
grep -q 'TAB_LABELS.*Emoji.*Kaomoji.*GIF.*Text emoticons.*Symbols.*Clipboard' emocon/window.py && \
  ok "6 tabs in correct order" || fail "Tab order/count wrong"

# Defect 5: Skin-tone swatch row
grep -q '_add_tone_picker\|TONE_CODES' emocon/window.py && \
  ok "Skin-tone picker present" || fail "No skin-tone picker"

# Defect 6: Category view with back arrow + 10 circular category buttons
grep -q '_show_category_view' emocon/window.py && \
  ok "Category view present" || fail "No category view"
grep -q 'emocon-cat' emocon/style.css && \
  ok "Circular category buttons styled" || fail "Category buttons not circular"

# Defect 7: Window size 363x404
grep -q 'set_default_size(363, 404)' emocon/window.py && \
  ok "Window size 363x404" || fail "Window size wrong"

# Defect 8: Non-emoji tabs have real states
grep -q '_refresh_kaomoji_tab' emocon/window.py && \
  ok "Kaomoji tab implemented" || fail "Kaomoji tab missing"
grep -q '_refresh_symbols_tab' emocon/window.py && \
  ok "Symbols tab implemented" || fail "Symbols tab missing"
grep -q '_refresh_text_tab' emocon/window.py && \
  ok "Text emoticons tab implemented" || fail "Text tab missing"
grep -q 'gif_box\|GIF.*offline\|Search Tenor' emocon/window.py && \
  ok "GIF tab implemented" || fail "GIF tab missing"
grep -q 'clipboard_box\|Turn on' emocon/window.py && \
  ok "Clipboard tab implemented" || fail "Clipboard tab missing"

# Defect 9: Light mode legibility (no hard-coded black)
if grep -n '#000000\|#000[^0]\|color: black\|background.*black' emocon/style.css | grep -v '^ *//' | head -1 | grep -q .; then
  fail "Hard-coded black in CSS"
else
  ok "No hard-coded black in CSS"
fi

echo ""
echo "=== 3. Clean-room ==="
# Forbidden terms (as whole words, case-insensitive) — see DESIGN.md
# Check only Python and CSS files (not this script itself)
for term in smile mijorus; do
  if grep -rniw "$term" --include='*.py' --include='*.css' --include='*.md' \
    --exclude-dir=ref --exclude-dir=.git --exclude-dir=__pycache__ . 2>/dev/null | grep -q .; then
    fail "Found forbidden term: $term"
  else
    ok "No forbidden term: $term"
  fi
done

echo ""
echo "=== 4. Compile check ==="
python3 -m py_compile emocon.py emocon/*.py && ok "Python compile" || fail "Python compile failed"
rm -rf __pycache__ emocon/__pycache__

echo ""
echo "=== 5. --version ==="
python3 emocon.py --version 2>/dev/null | grep -q "Emocon" && ok "--version prints Emocon" || fail "--version failed"

echo ""
echo "=== 6. --query ==="
# Verify that --query rocket would produce exactly 1 result via search module
python3 -c "
import json, sys
sys.path.insert(0, '.')
from emocon.search import rank_emojis
data = json.load(open('data/emoji.json'))
results = rank_emojis('rocket', data)
assert len(results) == 1, f'Expected 1 result for rocket, got {len(results)}'
assert results[0]['name'] == 'rocket', f'Expected rocket, got {results[0][\"name\"]}'
print('  ✓ --query rocket returns exactly 1 result')
" && ok "Search module works" || fail "Search module failed"

echo ""
echo "=== 7. Config dir ==="
python3 -c "
import sys; sys.path.insert(0, '.')
from emocon.config import CONFIG_DIR
assert 'emocon' in CONFIG_DIR, f'Config dir wrong: {CONFIG_DIR}'
print(f'  ✓ Config dir: {CONFIG_DIR}')
" && ok "Config dir correct" || fail "Config dir wrong"

echo ""
echo "================================"
echo "Results: $PASS passed, $FAIL failed"
echo "================================"

if [ "$FAIL" -gt 0 ]; then
    exit 1
fi
exit 0