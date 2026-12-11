#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
PASS=0; FAIL=0
check() { local d="$1"; shift; if "$@" >/dev/null 2>&1; then PASS=$((PASS+1)); echo "✓ $d"; else FAIL=$((FAIL+1)); echo "✗ $d"; fi; }
export DISPLAY=${DISPLAY:-:98}; export GDK_BACKEND=x11

# 1. Version
check "Version command works" timeout 5 python3 emocon.py --version

# 2. App launches + window appears
timeout 12 python3 -c "
import gi; gi.require_version('Gtk','4.0'); gi.require_version('Adw','1')
from gi.repository import Adw, GLib
from emocon.window import PickerWindow
import json
d=json.load(open('data/emoji.json'))
a=Adw.Application(application_id='io.github.reneshizzle.Emocon')
def on_activate(x):
    w=PickerWindow(application=x,emoji_data=d)
    w.present()
    GLib.timeout_add(4000,lambda:(x.quit(),False)[1])
a.connect('activate',on_activate)
a.run([])" >/dev/null 2>&1 & P=$!; sleep 3
if xdotool search --name "Emocon" >/dev/null 2>&1; then PASS=$((PASS+1)); echo "✓ App launches and window appears"; else FAIL=$((FAIL+1)); echo "✗ App launches and window appears"; fi
kill $P 2>/dev/null; wait $P 2>/dev/null || true

# 3. Geometry 363x404
timeout 12 python3 -c "
import gi; gi.require_version('Gtk','4.0'); gi.require_version('Adw','1')
from gi.repository import Adw, GLib
from emocon.window import PickerWindow
import json
d=json.load(open('data/emoji.json'))
a=Adw.Application(application_id='io.github.reneshizzle.Emocon')
def on_activate(x):
    w=PickerWindow(application=x,emoji_data=d)
    w.present()
    GLib.timeout_add(4000,lambda:(x.quit(),False)[1])
a.connect('activate',on_activate)
a.run([])" >/dev/null 2>&1 & P=$!; sleep 3
W=$(xdotool search --name "Emocon" 2>/dev/null|head -1)
G=$(xdotool getwindowgeometry "$W" 2>/dev/null|grep -oP '\d+x\d+'|head -1||echo "0x0")
check "Window geometry 363x404" test "$G" = "363x404"
kill $P 2>/dev/null; wait $P 2>/dev/null || true

# 4. Dark vs light differ
for s in dark light; do
ADW_DEBUG_COLOR_SCHEME=prefer-$s timeout 8 python3 -c "
import gi; gi.require_version('Gtk','4.0'); gi.require_version('Adw','1')
from gi.repository import Adw, GLib
from emocon.window import PickerWindow
import json
d=json.load(open('data/emoji.json'))
a=Adw.Application(application_id='io.github.reneshizzle.Emocon')
def on_activate(x):
    w=PickerWindow(application=x,emoji_data=d)
    w.present()
    GLib.timeout_add(4000,lambda:(x.quit(),False)[1])
a.connect('activate',on_activate)
a.run([])" >/dev/null 2>&1 & P=$!; sleep 3
import -window root /tmp/$s.png 2>/dev/null; kill $P 2>/dev/null; wait $P 2>/dev/null || true; done
D=$(identify -format "%[mean]" /tmp/dark.png 2>/dev/null|cut -d'(' -f1||echo 0)
L=$(identify -format "%[mean]" /tmp/light.png 2>/dev/null|cut -d'(' -f1||echo 0)
check "Dark vs light renders differ" python3 -c "exit(0 if abs($D-$L)>=0.2 else 1)"

# 5. Six tabs switch
timeout 10 python3 -c "
import gi; gi.require_version('Gtk','4.0'); gi.require_version('Adw','1')
from gi.repository import Adw, GLib
from emocon.window import PickerWindow
import json
d=json.load(open('data/emoji.json'))
a=Adw.Application(application_id='io.github.reneshizzle.Emocon')
def on_activate(x):
    w=PickerWindow(application=x,emoji_data=d)
    w.present()
    for n in ['emoji','kaomoji','gif','text','symbols','clipboard']:
        w.content_stack.set_visible_child_name(n)
        assert w.content_stack.get_visible_child_name()==n
    x.quit()
a.connect('activate',on_activate)
a.run([])" 2>/dev/null
check "All six tabs exist and switch" test $? -eq 0

# 6. Tone bar: visible on emoji, hidden on GIF
timeout 10 python3 -c "
import gi; gi.require_version('Gtk','4.0'); gi.require_version('Adw','1')
from gi.repository import Adw, GLib
from emocon.window import PickerWindow, TAB_GIF
import json
d=json.load(open('data/emoji.json'))
a=Adw.Application(application_id='io.github.reneshizzle.Emocon')
def on_activate(x):
    w=PickerWindow(application=x,emoji_data=d)
    w.present()
    assert w.tone_bar.get_visible()
    w._switch_to_tab(TAB_GIF)
    assert not w.tone_bar.get_visible()
    x.quit()
a.connect('activate',on_activate)
a.run([])" 2>/dev/null
check "Skin-tone row hidden on GIF, visible on Emoji" test $? -eq 0

# 7. --query rocket = 1 result
timeout 10 python3 emocon.py --selftest --query rocket 2>/dev/null|grep -q '"result_count": 1'
check "--query rocket yields exactly one result" test $? -eq 0

# 8. Clipboard round-trip
E=$(python3 -c "import json;print(json.load(open('data/emoji.json'))[0]['chars'])")
timeout 10 python3 -c "
import gi; gi.require_version('Gtk','4.0'); gi.require_version('Adw','1')
from gi.repository import Adw, GLib
from emocon.window import PickerWindow
import json
d=json.load(open('data/emoji.json'))
a=Adw.Application(application_id='io.github.reneshizzle.Emocon')
def on_activate(x):
    w=PickerWindow(application=x,emoji_data=d)
    w.present()
    def test():
        b=w._get_emoji_buttons()
        if not b: x.quit(); return False
        b[0].emit('clicked')
        def read():
            c=w.get_display().get_clipboard()
            def cb(cl,res):
                try: txt=cl.read_text_finish(res)
                except: txt=''
                print(txt,flush=True); x.quit()
            c.read_text_async(None,cb); return False
        GLib.timeout_add(500,read); return False
    GLib.timeout_add(1500,test)
a.connect('activate',on_activate)
a.run([])" 2>/dev/null >/tmp/c.txt
check "Clipboard round-trip matches first emoji" test "$(cat /tmp/c.txt 2>/dev/null||echo)" = "$E"

# 9. Clean-room: check Python source code only (not data files or icon names)
S=$(grep -rn "\bsmile\b" --include="*.py" . 2>/dev/null | grep -v "^[^:]*:[[:space:]]*#" | grep -v "face-smile" || true | wc -l)
M=$(grep -rn "\bmijorus\b" --include="*.py" . 2>/dev/null | grep -v "^[^:]*:[[:space:]]*#" || true | wc -l)
check "Clean-room: no 'smile' or 'mijorus' in Python source" test $S -eq 0 -a $M -eq 0

echo; echo "Results: $PASS passed, $FAIL failed"
exit $FAIL
