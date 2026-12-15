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

# 2. App launches + window appears at 360x400
launch_geometry_ok() {
    timeout 15 python3 emocon.py >/dev/null 2>&1 & P=$!
    local W=""
    for _ in $(seq 1 100); do
        W=$(xdotool search --onlyvisible --name "Emocon" 2>/dev/null | head -1 || true)
        [[ -n ${W:-} ]] && break
        sleep 0.1
    done
    sleep 0.5
    local G=""
    if [[ ${W:-} =~ ^[0-9]+$ ]]; then
        G=$(xdotool getwindowgeometry "$W" 2>/dev/null | grep -oP '\d+x\d+' | head -1 || true)
    fi
    echo "geometry=$G"
    kill "$P" 2>/dev/null || true; wait "$P" 2>/dev/null || true
    [[ $G == "360x400" ]]
}
check "App launches with 360x400 window" launch_geometry_ok

# 3. Light + dark captures, theme check, measure.py landmarks
capture_theme() {
    local s="$1"
    gsettings set org.gnome.desktop.interface color-scheme "prefer-$s" >/dev/null 2>&1 || true
    timeout 10 python3 emocon.py >/dev/null 2>&1 & P=$!
    local W=""
    for _ in $(seq 1 80); do
        W=$(xdotool search --onlyvisible --name "Emocon" 2>/dev/null | head -1 || true)
        [[ -n ${W:-} ]] && break
        sleep 0.1
    done
    [[ ${W:-} =~ ^[0-9]+$ ]] || { kill "$P" 2>/dev/null || true; return 2; }
    sleep 1
    import -window "$W" "/tmp/$s.png" 2>/dev/null
    kill "$P" 2>/dev/null || true; wait "$P" 2>/dev/null || true
}
capture_theme dark
capture_theme light
D=$(identify -format "%[mean]" /tmp/dark.png 2>/dev/null | cut -d'(' -f1 || echo 0)
L=$(identify -format "%[mean]" /tmp/light.png 2>/dev/null | cut -d'(' -f1 || echo 0)
check "Dark vs light renders differ" python3 -c "exit(0 if abs($D-$L)>=0.2 else 1)"
check "Light capture measured (360x400 row1=195 pitch=55)" timeout 10 python3 -I -B /measure.py /tmp/light.png --brief --width 360 --height 400 --expect-row1 195 --expect-pitch 55 --theme light
check "Dark capture measured (360x400 row1=195 pitch=55)" timeout 10 python3 -I -B /measure.py /tmp/dark.png --brief --width 360 --height 400 --expect-row1 195 --expect-pitch 55 --theme dark

# 4. Light title band contrast
convert /tmp/light.png -crop 191x21+10+10 /tmp/title_band.png 2>/dev/null
DARK_PIXELS=$(convert /tmp/title_band.png -threshold 35% -negate -format "%[fx:mean*w*h]" info: 2>/dev/null || echo 0)
DARK_INT=${DARK_PIXELS%.*}
check "Light mode title band has >=50 dark pixels" test "$DARK_INT" -ge 50

# 5. Clean-room: no 'smile' or 'mijorus' identifiers in Python source
S=$(grep -rn "\bsmile\b" --include="*.py" . 2>/dev/null | grep -v "^[^:]*:[[:space:]]*#" | grep -v "face-smile" || true | wc -l)
M=$(grep -rn "\bmijorus\b" --include="*.py" . 2>/dev/null | grep -v "^[^:]*:[[:space:]]*#" || true | wc -l)
check "Clean-room: no 'smile' or 'mijorus' in Python source" test "$S" -eq 0 -a "$M" -eq 0

# 6. Functional parity checks (headless GTK, isolated HOME per invocation)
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
        super().__init__(application_id="io.github.reneshizzle.Emocon.FuncCheck")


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


def find_button(root, text):
    def walk(w):
        if isinstance(w, Gtk.Button):
            if text in labels(w):
                return w
        c = w.get_first_child()
        while c is not None:
            r = walk(c)
            if r is not None:
                return r
            c = c.get_next_sibling()
        return None
    return walk(root)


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


def st(w):
    return w.selftest_state()


def assert_eq(a, b, msg=""):
    if a != b:
        raise AssertionError(f"{msg}: {a!r} != {b!r}")


def test_home():
    def run(w):
        assert_eq(w.page, "home", "page")
        assert_eq(w.search_entry.get_placeholder_text(), "Search", "placeholder")
        got = emoji_labels(w)
        assert_eq(got, EXTRA["home_default_emoji_chars"], "home default emojis")
        ls = labels(w)
        assert "Emoji" in ls and "Kaomoji" in ls, "home section headers"
        assert "Text emoticons" not in ls, "fake Text tab gone"
        kb = [b.get_label() for b in w._get_kaomoji_buttons()]
        assert len(kb) >= 3 and kb[0] == EXTRA["kaomoji_recent_default"][0], f"kaomoji preview {kb[:3]}"
        assert not w.tone_bar.get_visible(), "home tone bar hidden"
    with_win(run)


def test_pages():
    def run(w):
        w.show_page("emoji"); pump(120)
        assert_eq(w.page, "emoji", "page emoji")
        assert_eq(w.search_entry.get_placeholder_text(), "Search emojis", "emoji placeholder")
        assert_eq(w.emoji_category, "Recent", "default category")
        assert_eq(emoji_labels(w)[0], EXTRA["home_default_emoji_chars"][0], "Recent first")
        assert not w.tone_bar.get_visible(), "Recent tone bar hidden"
        w.show_emoji_category("People"); pump(150)
        assert_eq(w.emoji_category, "People", "category People")
        assert w.tone_bar.get_visible(), "People tone bar visible"
        assert len(w._get_emoji_buttons()) > 10, "People cells"
        w.show_emoji_category("Smiley faces and animals"); pump(150)
        assert not w.tone_bar.get_visible(), "non-People tone bar hidden"
        w.show_page("gif"); pump(150)
        assert_eq(w.page, "gif", "page gif")
        assert_eq(w.search_entry.get_placeholder_text(), "Search Tenor GIFs", "gif placeholder")
        gl = labels(w)
        assert "You're offline." in gl and "Reload page" in gl, f"gif offline labels {gl[:10]}"
        b = find_button(w, "Reload page")
        assert b is not None, "Reload button"
        b.emit("clicked"); pump(120)
        assert w.page == "gif", "still gif after reload"
        w.show_page("kaomoji"); pump(250)
        assert_eq(w.page, "kaomoji", "page kaomoji")
        assert not w.search_entry.get_visible(), "kaomoji search hidden"
        kl = labels(w)
        assert "Recent" in kl and "Classic Ascii Emoticons" in kl and "Happy" in kl, "kaomoji labels"
        kb = [b.get_label() for b in w._get_kaomoji_buttons()]
        assert kb and kb[0] == EXTRA["kaomoji_recent_default"][0], f"kaomoji first {kb[:2]}"
        happy_first = WDATA["kaomoji"]["Happy"][0]
        assert happy_first in kb, "happy cell rendered"
        w.show_page("symbols"); pump(250)
        assert_eq(w.page, "symbols", "page symbols")
        assert not w.search_entry.get_visible(), "symbols search hidden"
        sl = labels(w)
        assert "Recent" in sl and "General punctuation" in sl, "symbols labels"
        sb = [b.get_label() for b in w._get_symbols_buttons()]
        assert sb and sb[0] == WDATA["symbols"]["Recent"][0], f"symbols first {sb[:2]}"
        gp_first = WDATA["symbols"]["General punctuation"][0]
        assert gp_first in sb, "general punctuation cell rendered"
        w.show_page("clipboard"); pump(150)
        assert_eq(w.page, "clipboard", "page clipboard")
        assert not w.search_entry.get_visible(), "clipboard search hidden"
        cl = labels(w)
        assert "Let's get started" in cl and "Turn on" in cl, f"clipboard disabled labels {cl[:12]}"
        clb = find_button(w, "Turn on")
        assert clb is not None, "Turn on button"
        clb.emit("clicked"); pump(300)
        cl2 = labels(w)
        assert "Clipboard" in cl2 and "Clear all" in cl2, f"clipboard enabled labels {cl2[:12]}"
        from emocon import config as cfg
        assert cfg.load_config().get("clipboard_history_enabled") is True, "clipboard enabled persisted"
        w.show_page("home"); pump(120)
        assert_eq(w.page, "home", "back home")
    with_win(run)


def test_search():
    cases = EXTRA["search_cases"]
    def run(w):
        for q in ["rocket", "astronaut", "shrug", "pizza", "smile", "happy", "heart", "flag", "zzzz"]:
            w.search_entry.set_text(q)
            pump(320)
            assert_eq(w.query, q, f"query {q}")
            exp = cases[q]
            got = emoji_labels(w)
            assert_eq(got, exp[:12] if len(exp) > 12 else exp, f"search {q} preview")
            s = st(w)
            assert_eq(s["result_count"], len(exp), f"search {q} count")
            if len(exp) == 0:
                assert_eq(got, [], f"search {q} blank")
                assert "No results" not in labels(w), "no empty-state label"
            assert_eq(bool(s.get("chevron_visible")), len(exp) > 12, f"chevron {q}")
            assert_eq(w.tone_bar.get_visible(), q in ("rocket", "astronaut", "shrug"), f"tone bar {q}")
            if q == "smile":
                w.show_page("emoji"); pump(200)
                assert_eq(w.page, "emoji", "emoji page with query")
                assert_eq(w.query, "smile", "query preserved")
                assert_eq(emoji_labels(w), exp, "full results on emoji page")
                w.show_page("home"); pump(150)
        w.search_entry.set_text("mind blown"); pump(320)
        assert_eq(emoji_labels(w), ["🤯"], "multi-word keyword search")
        assert_eq(st(w)["result_count"], 1, "mind blown count")
        assert not w.tone_bar.get_visible(), "mind blown no tone bar"
        w.search_entry.set_text(""); pump(320)
        assert_eq(emoji_labels(w), EXTRA["home_default_emoji_chars"], "clear restores home")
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
        base = {}
        w.show_page("emoji"); pump(100)
        w.show_emoji_category("People"); pump(150)
        btn = w._get_emoji_buttons()[0]
        # find matching base entry from current glyph
        orig = btn.get_label()
        entry = next((e for e in EMOJI if e["chars"] == orig and "1F3FB" not in e["hexcode"].split()), None)
        if entry is None:
            # maybe category order differs; derive by searching any tone-capable entry present
            raise AssertionError("first People cell not a base entry: " + repr(orig))
        exp = variant_of(entry, "1F3FB")
        assert exp, "expected tone variant exists for first People cell"
        w.set_tone(1); pump(150)
        assert_eq(w.tone_index, 1, "tone_index")
        assert w.tone_bar.get_visible(), "People tone bar visible after tone"
        labs = emoji_labels(w)
        assert_eq(labs[0], exp, "grid recolored to light tone")
        import subprocess as _sp
        calls = []
        orig = _sp.Popen
        def fake_popen(args, **kw):
            calls.append(args)
            return object()
        _sp.Popen = fake_popen
        try:
            btn2 = w._get_emoji_buttons()[0]
            btn2.emit("clicked"); pump(650)
        finally:
            _sp.Popen = orig
        assert_eq(read_clip(w), exp, "click copies tone variant")
        assert w.get_visible(), "panel stays open/persistent"
        assert calls and "ctrl+v" in str(calls[0]), f"paste command {calls}"
        w.show_emoji_category("Food and plants"); pump(150)
        assert not w.tone_bar.get_visible(), "tone hidden in Food"
        w.show_emoji_category("People"); pump(200)
        assert_eq(emoji_labels(w)[0], exp, "tone persists across category switch")
        assert_eq(st(w).get("tone_index"), 1, "selftest tone index")
    with_win(run)


def test_recents():
    def run(w):
        w.show_page("home"); pump(150)
        target = "😍"
        import subprocess as _sp
        calls = []
        orig = _sp.Popen
        def fake_popen(args, **kw):
            calls.append(args)
            return object()
        _sp.Popen = fake_popen
        try:
            b = next(x for x in w._get_emoji_buttons() if x.get_label() == target)
            b.emit("clicked"); pump(650)
        finally:
            _sp.Popen = orig
        assert_eq(read_clip(w), target, "copied emoji")
        assert w.get_visible(), "panel stays open after emoji click"
        assert calls and "ctrl+v" in str(calls[0]), f"paste command {calls}"
        got = emoji_labels(w)
        assert_eq(got[0], target, "recent moved to front")
        exp = [target] + [c for c in EXTRA["home_default_emoji_chars"] if c != target]
        assert_eq(got, exp[:12], "home recents order")
        from emocon import config as cfg
        hist = cfg.load_history()
        assert hist and hist[0].get("hexcode"), "history recorded"
    with_win(run)


def test_clipboard():
    def run(w):
        w.show_page("clipboard"); pump(150)
        w.get_clipboard().set("hello-clip-test"); pump(150)
        b = find_button(w, "Turn on")
        assert b is not None, "Turn on button"
        b.emit("clicked"); pump(500)
        ls = labels(w)
        assert "Clipboard" in ls and "Clear all" in ls, "enabled view labels"
        assert "hello-clip-test" in ls, f"current clipboard item shown: {ls[:20]}"
        ca = find_button(w, "Clear all")
        assert ca is not None, "Clear all button"
        ca.emit("clicked"); pump(250)
        assert "hello-clip-test" not in labels(w), "clear all empties items"
    with_win(run)


def test_cli_selftest():
    import subprocess
    for q, n in [("rocket", 4), ("astronaut", 3), ("pizza", 2), ("zzzz", 0), ("smile", len(EXTRA["search_cases"]["smile"]))]:
        r = subprocess.run([sys.executable, "emocon.py", "--selftest", "--query", q],
                           cwd=ROOT, capture_output=True, text=True, timeout=12)
        assert r.returncode == 0, f"selftest {q} rc={r.returncode} err={r.stderr[-200:]}"
        stt = json.loads(r.stdout.strip().splitlines()[-1])
        assert_eq(stt.get("result_count"), n, f"selftest {q} count")
        assert_eq(stt.get("tone_bar_visible"), q in ("rocket", "astronaut", "shrug"), f"selftest {q} tone")


TESTS = {
    "home": test_home,
    "pages": test_pages,
    "search": test_search,
    "tone": test_tone,
    "recents": test_recents,
    "clipboard": test_clipboard,
    "cli": test_cli_selftest,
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

for t in home pages search tone recents clipboard; do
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
