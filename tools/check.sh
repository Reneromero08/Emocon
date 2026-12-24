#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
PASS=0; FAIL=0
check() {
    local d="$1"; shift
    local out
    if out=$("$@" 2>&1); then
        PASS=$((PASS+1)); echo "✓ $d"
    else
        FAIL=$((FAIL+1)); echo "✗ $d"
        if [[ -n ${out:-} ]]; then printf '%s\n' "$out" | tail -12 | sed 's/^/    /'; fi
    fi
}
[[ ${DISPLAY:-} == :98 && -r /dsh-inner && -r /measure.py ]] || {
    exec "$HOME/.local/lib/dsh-harness/emocon-check" "$PWD" --project-check
}
export GDK_BACKEND=x11
unset PYTHONOPTIMIZE
export HOME="$(mktemp -d /tmp/emocon-check-home.XXXXXX)"
mkdir -p "$HOME"

# 1. Version
check "Version command works" timeout 5 python3 emocon.py --version

# 2. App launches + window appears at 360x400 + black bg with 5% light outline
capture_main_ok() {
    timeout 15 python3 emocon.py >/dev/null 2>&1 & P=$!
    local W=""
    for _ in $(seq 1 100); do
        W=$(xdotool search --onlyvisible --name "Emocon" 2>/dev/null | head -1 || true)
        [[ -n ${W:-} ]] && break
        sleep 0.1
    done
    sleep 0.7
    local G=""
    if [[ ${W:-} =~ ^[0-9]+$ ]]; then
        G=$(xdotool getwindowgeometry "$W" 2>/dev/null | grep -oP '\d+x\d+' | head -1 || true)
        import -window "$W" /tmp/emocon_main.png 2>/dev/null || true
    fi
    echo "geometry=$G"
    kill "$P" 2>/dev/null || true; wait "$P" 2>/dev/null || true
    [[ $G == "360x400" ]] && [[ -s /tmp/emocon_main.png ]]
}
check "App launches with 360x400 window" capture_main_ok

check "Panel has black background and subtle 5% outline" python3 -c '
from PIL import Image
im = Image.open("/tmp/emocon_main.png").convert("RGB")
w, h = im.size
assert (w, h) == (360, 400), f"size={(w, h)}"
# Check interior background pixel (e.g. near top-right title area, away from text/close btn)
bg = im.getpixel((260, 14))
assert max(bg) <= 10, f"expected black bg, got {bg}"
# Check 1px outline along top edge mid-point (x=180, y=0)
edge = im.getpixel((180, 0))
assert 5 <= max(edge) <= 35, f"expected ~5% light black outline, got {edge}"
print(f"bg={bg} outline={edge}")
'

# 3. Clean-room: no 'smile' or 'mijorus' identifiers in Python source
S=$(grep -rn "\bsmile\b" --include="*.py" . 2>/dev/null | grep -v "^[^:]*:[[:space:]]*#" | grep -v "face-smile" || true | wc -l)
M=$(grep -rn "\bmijorus\b" --include="*.py" . 2>/dev/null | grep -v "^[^:]*:[[:space:]]*#" || true | wc -l)
check "Clean-room: no 'smile' or 'mijorus' in Python source" test "$S" -eq 0 -a "$M" -eq 0

# 4. Functional parity & modular UI checks (headless GTK, isolated HOME per invocation)
cat > /tmp/emocon_func_check.py <<'PY'
import json, os, sys, tempfile, time
os.environ["HOME"] = tempfile.mkdtemp(prefix="emocon-func-home-")
os.environ.setdefault("GDK_BACKEND", "x11")
os.environ["EMOCON_DISABLE_UINPUT"] = "1"
ROOT = os.getcwd()
sys.path.insert(0, ROOT)
import gi
gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, GLib, Gtk

REF = os.path.join(ROOT, "ref", "vm-functional")
EXTRA = json.load(open(os.path.join(REF, "emocon_reference_extra.json"), encoding="utf-8"))
WDATA = json.load(open(os.path.join(REF, "vm_windows_data.json"), encoding="utf-8"))
EMOJI = json.load(open(os.path.join(ROOT, "data", "emoji.json"), encoding="utf-8"))


def pump(ms):
    end = time.time() + ms / 1000.0
    ctx = GLib.MainContext.default()
    while time.time() < end:
        while ctx.pending():
            ctx.iteration(False)
        time.sleep(0.005)


class TestApp(Adw.Application):
    def __init__(self):
        super().__init__(application_id="io.github.reneromero08.Emocon.FuncCheck")


def with_win(fn):
    import traceback
    app = TestApp()
    state = {}
    def activate(a):
        try:
            from emocon.window import PickerWindow
            w = PickerWindow(application=a, emoji_data=EMOJI)
            w.present()
            state["w"] = w
            pump(120)
            fn(w)
        except BaseException as exc:
            state["err"] = exc
            state["tb"] = traceback.format_exc()
        finally:
            a.quit()
    app.connect("activate", activate)
    app.run([])
    if "err" in state:
        print(state["tb"], file=sys.stderr)
        raise state["err"]
    return state.get("w")


def labels(root):
    res = []
    def walk(w):
        if isinstance(w, Gtk.Label):
            res.append(w.get_text())
        c = w.get_first_child()
        while c is not None:
            walk(c)
            c = c.get_next_sibling()
    walk(root)
    return res


def read_clip(w, timeout=1.2):
    out = {}
    cb = w.get_clipboard()
    def done(clip, res):
        try:
            out["t"] = clip.read_text_finish(res)
        except Exception as e:
            out["e"] = str(e)
    cb.read_text_async(None, done)
    end = time.time() + timeout
    ctx = GLib.MainContext.default()
    while "t" not in out and "e" not in out and time.time() < end:
        while ctx.pending():
            ctx.iteration(False)
        time.sleep(0.005)
    return out.get("t")


def emoji_labels(w):
    return [b.get_label() if hasattr(b, "get_label") else "" for b in w._get_emoji_buttons()]


def recent_labels(w):
    return [b.get_label() if hasattr(b, "get_label") else "" for b in w._get_recent_emoji_buttons()]


def st(w):
    return w.selftest_state()


def assert_eq(a, b, msg=""):
    if a != b:
        raise AssertionError(f"{msg}: {a!r} != {b!r}")


def test_unified_front():
    def run(w):
        assert_eq(w.page, "emoji", "default page is unified emoji")
        assert_eq(w.search_entry.get_placeholder_text(), "Search emojis", "placeholder")
        assert w.tab_strip.get_visible(), "persistent top bar visible"
        ls = labels(w)
        assert "Recently used" in ls, f"Recently used section present: {ls[:20]}"
        assert "Smiley faces and animals" in ls, f"Regular emojis section present: {ls[:20]}"
        # No kaomoji shortcut section on front page (Kaomoji only appears in top tab)
        assert w._get_kaomoji_buttons() == [], "no kaomoji cells on front page"
        rec = recent_labels(w)
        assert len(rec) == 6, f"starter recents row has 6 items, got {len(rec)}"
        assert len(emoji_labels(w)) > 30, "regular emojis rendered right below recents"
        assert not w.tone_bar.get_visible(), "tone bar hidden on default Smileys view"
    with_win(run)


def test_pages_and_persistent_topbar():
    def run(w):
        # Persistent top bar stays visible across all tabs; inner bar swaps underneath
        assert w.tab_strip.get_visible(), "top bar visible on emoji"
        assert w._current_inner_bar is w.emoji_page.toolbar, "emoji inner bar attached"

        w.show_emoji_category("People"); pump(150)
        assert_eq(w.emoji_category, "People", "category People")
        assert w.tone_bar.get_visible(), "People tone bar visible"
        assert len(w._get_emoji_buttons()) > 10, "People cells"

        w.show_emoji_category("Food and plants"); pump(150)
        assert not w.tone_bar.get_visible(), "non-People tone bar hidden"

        w.show_page("kaomoji"); pump(250)
        assert_eq(w.page, "kaomoji", "page kaomoji")
        assert w.tab_strip.get_visible(), "top bar stays visible on kaomoji"
        assert w._current_inner_bar is w.kaomoji_page.toolbar, "kaomoji inner bar attached"
        assert w.search_entry.get_visible(), "kaomoji search visible"
        assert_eq(w.search_entry.get_placeholder_text(), "Search kaomoji", "kaomoji search placeholder")
        kl = labels(w)
        assert "Recent" in kl and "Classic Ascii Emoticons" in kl and "Happy" in kl, "kaomoji labels"
        kb = [b.get_label() for b in w._get_kaomoji_buttons()]
        assert kb and kb[0] == EXTRA["kaomoji_recent_default"][0], f"kaomoji first {kb[:2]}"
        assert WDATA["kaomoji"]["Happy"][0] in kb, "happy cell rendered"

        w.show_page("symbols"); pump(250)
        assert_eq(w.page, "symbols", "page symbols")
        assert w.tab_strip.get_visible(), "top bar stays visible on symbols"
        assert w._current_inner_bar is w.symbols_page.toolbar, "symbols inner bar attached"
        assert w.search_entry.get_visible(), "symbols search visible"
        assert_eq(w.search_entry.get_placeholder_text(), "Search symbols", "symbols search placeholder")
        sl = labels(w)
        assert "Recent" in sl and "General punctuation" in sl, "symbols labels"
        sb = [b.get_label() for b in w._get_symbols_buttons()]
        assert sb and sb[0] == WDATA["symbols"]["Recent"][0], f"symbols first {sb[:2]}"
        assert WDATA["symbols"]["General punctuation"][0] in sb, "general punctuation cell rendered"

        w.show_page("emoji"); pump(120)
        assert_eq(w.page, "emoji", "back to emoji")
        assert w._current_inner_bar is w.emoji_page.toolbar, "emoji inner bar restored"
    with_win(run)


def test_search():
    cases = EXTRA["search_cases"]
    def run(w):
        for q in ["rocket", "astronaut", "shrug", "pizza", "smile", "happy", "heart", "flag", "zzzz"]:
            w.search_entry.set_text(q)
            pump(250)
            assert_eq(w.query, q, f"query {q}")
            exp = cases[q]
            got = emoji_labels(w)
            assert_eq(got, exp, f"search {q} full results")
            s = st(w)
            assert_eq(s["result_count"], len(exp), f"search {q} count")
            if len(exp) == 0:
                assert_eq(got, [], f"search {q} blank")
            assert_eq(w.tone_bar.get_visible(), q in ("rocket", "astronaut", "shrug", "heart"), f"tone bar {q}")
        w.search_entry.set_text("mind blown"); pump(250)
        assert_eq(emoji_labels(w), ["🤯"], "multi-word keyword search")
        assert_eq(st(w)["result_count"], 1, "mind blown count")
        assert not w.tone_bar.get_visible(), "mind blown no tone bar"
        w.search_entry.set_text(""); pump(250)
        assert len(recent_labels(w)) == 6, "clear restores unified recents + emojis"

        # Kaomoji live search
        w.show_page("kaomoji"); pump(150)
        w.search_entry.set_text("happy"); pump(200)
        kres = [b.get_label() for b in w._get_kaomoji_buttons()]
        assert len(kres) > 5, f"kaomoji happy search returned {len(kres)}"
        w.search_entry.set_text("shrug"); pump(200)
        assert any("ツ" in x or "¯" in x for x in [b.get_label() for b in w._get_kaomoji_buttons()]), "shrug kaomoji found"
        # Verify clear icon handler works with GTK4 2-arg signature
        w._on_search_icon_press(w.search_entry, Gtk.EntryIconPosition.SECONDARY)
        pump(150)
        assert_eq(w.search_entry.get_text(), "", "clear icon clears search")

        # Symbols live search (Unicode names)
        w.show_page("symbols"); pump(150)
        w.search_entry.set_text("euro"); pump(200)
        sres = [b.get_label() for b in w._get_symbols_buttons()]
        assert "€" in sres, f"euro symbol not found in {sres[:10]}"
        w.search_entry.set_text("arrow"); pump(200)
        sres2 = [b.get_label() for b in w._get_symbols_buttons()]
        assert "→" in sres2 and "←" in sres2, f"arrows not found in {sres2[:10]}"
    with_win(run)


def variant_of(base, tone_token):
    parts = base["hexcode"].split()
    for e in EMOJI:
        toks = e["hexcode"].split()
        if tone_token in toks and [t for t in toks if t != tone_token] == parts:
            return e["chars"]
    return None


def test_tone():
    def run(w):
        w.show_emoji_category("People"); pump(150)
        btn = w._get_emoji_buttons()[0]
        orig = btn.get_label()
        entry = next((e for e in EMOJI if e["chars"] == orig and "1F3FB" not in e["hexcode"].split()), None)
        assert entry is not None, "first People cell not a base entry: " + repr(orig)
        exp = variant_of(entry, "1F3FB")
        assert exp, "expected tone variant exists for first People cell"
        w.set_tone(1); pump(150)
        assert_eq(w.tone_index, 1, "tone_index")
        assert w.tone_bar.get_visible(), "People tone bar visible after tone"
        assert_eq(emoji_labels(w)[0], exp, "grid recolored to light tone")
        import subprocess as _sp
        calls = []
        orig_popen = _sp.Popen
        def fake_popen(args, **kw):
            calls.append(args)
            return object()
        _sp.Popen = fake_popen
        try:
            w._get_emoji_buttons()[0].emit("clicked"); pump(650)
        finally:
            _sp.Popen = orig_popen
        assert_eq(read_clip(w), exp, "click copies tone variant")
        assert w.get_visible(), "panel stays open/persistent"
        assert calls and "ctrl+v" in str(calls[0]), f"paste command {calls}"
        w.show_emoji_category("Food and plants"); pump(150)
        assert not w.tone_bar.get_visible(), "tone hidden in Food"
        w.show_emoji_category("People"); pump(150)
        assert_eq(emoji_labels(w)[0], exp, "tone persists across category switch")
        # Verify FE0F-normalized (✌️) and 2-person same-tone (🧑‍🤝‍🧑) variants work across all 5 tones
        for base_ch in ("✌️", "🖐️", "🧑‍🤝‍🧑"):
            be = w.catalog.by_chars_base.get(base_ch)
            assert be is not None, f"missing base {base_ch}"
            vmap = w.catalog.tone_variants.get(be["hexcode"], {})
            assert len(vmap) == 5, f"{base_ch} missing tones: {vmap}"
    with_win(run)


def test_expanding_recents():
    def run(w):
        # Click 8 distinct emojis from the regular Smileys grid and verify Recents expands to show all 8!
        import subprocess as _sp
        orig_popen = _sp.Popen
        _sp.Popen = lambda args, **kw: object()
        try:
            regular = w._get_emoji_buttons()[6:14]
            picked = [b.get_label() for b in regular]
            assert len(picked) == 8, f"expected 8 regular emojis, got {len(picked)}"
            for ch in picked:
                btn = next(b for b in w._get_emoji_buttons() if b.get_label() == ch)
                btn.emit("clicked")
                pump(80)
            pump(200)
        finally:
            _sp.Popen = orig_popen

        rec = recent_labels(w)
        assert_eq(rec, list(reversed(picked)), "recents expanded to all 8 actually-used emojis")
        ls = labels(w)
        assert any("Less" in s for s in ls), f"collapse toggle visible when >6 recents: {ls[:15]}"

        # Collapse to 1 row (6) and re-expand to 8
        w.toggle_recents_expanded(); pump(100)
        assert_eq(len(recent_labels(w)), 6, "collapsed recents shows 1 row of 6")
        assert any("More (8)" in s for s in labels(w)), "More (8) pill shown when collapsed"

        w.toggle_recents_expanded(); pump(100)
        assert_eq(len(recent_labels(w)), 8, "re-expanded recents shows all 8")

        # Click a kaomoji and a symbol -> both appear in unified Recently used on front page!
        _sp.Popen = lambda args, **kw: object()
        try:
            w.show_page("kaomoji"); pump(150)
            kao = w._get_kaomoji_buttons()[0].get_label()
            w._get_kaomoji_buttons()[0].emit("clicked"); pump(150)
            w.show_page("symbols"); pump(150)
            sym = w._get_symbols_buttons()[0].get_label()
            w._get_symbols_buttons()[0].emit("clicked"); pump(150)
        finally:
            _sp.Popen = orig_popen

        w.show_page("emoji"); pump(150)
        rec_mixed = recent_labels(w)
        assert rec_mixed[0] == sym, f"recent symbol at front: {rec_mixed[:4]}"
        assert rec_mixed[1] == kao, f"recent kaomoji second: {rec_mixed[:4]}"
    with_win(run)


TESTS = {
    "unified_front": test_unified_front,
    "pages": test_pages_and_persistent_topbar,
    "search": test_search,
    "tone": test_tone,
    "expanding_recents": test_expanding_recents,
}
if __name__ == "__main__":
    test = sys.argv[1]
    try:
        TESTS[test]()
        print("ok", test)
    except Exception as e:
        import traceback
        traceback.print_exc()
        print("FAIL", test, e, file=sys.stderr)
        sys.exit(1)
PY

for t in unified_front pages search tone expanding_recents; do
    check "Functional: $t" timeout 25 python3 /tmp/emocon_func_check.py "$t"
done

cli_case() {
    local q="$1" cnt="$2" tone="$3" out
    out=$(HOME=$(mktemp -d /tmp/emocon-cli-home.XXXXXX) timeout 12 python3 emocon.py --selftest --query "$q" 2>/dev/null | tail -1)
    python3 -c 'import json,sys; d=json.loads(sys.argv[1]); assert d.get("result_count")==int(sys.argv[2]), d; assert bool(d.get("tone_bar_visible"))==(sys.argv[3]=="1"), d' "$out" "$cnt" "$tone"
}
check "CLI selftest rocket => 4 + tone bar" cli_case rocket 4 1
check "CLI selftest zzzz => 0" cli_case zzzz 0 0
check "CLI selftest smile => 23 + hidden tone bar" cli_case smile 23 0

echo "Results: $PASS passed, $FAIL failed"
exit "$FAIL"
