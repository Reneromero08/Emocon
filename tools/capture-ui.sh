#!/bin/bash
# Capture Emocon screenshots in dark and light mode on DISPLAY=:98
set -e

cd "$(dirname "$0")/.."
export DISPLAY=:98
export XDG_RUNTIME_DIR=/tmp/runtime-$(id -u)
mkdir -p "$XDG_RUNTIME_DIR" tmp/screenshots

# Ensure Xvfb is running
if ! xdpyinfo >/dev/null 2>&1; then
    echo "Starting Xvfb on :98..."
    Xvfb :98 -screen 0 1280x1024x24 &
    sleep 2
fi

# Launch app in background
python3 -c "
import gi, sys, os, json
gi.require_version('Gtk', '4.0')
gi.require_version('Adw', '1')
from gi.repository import Adw, Gtk, GLib

sys.path.insert(0, '.')

with open('./data/emoji.json', encoding='utf-8') as f:
    emoji_data = json.load(f)

app = Adw.Application(application_id='io.github.reneshizzle.Emocon')

def on_activate(a):
    from emocon.window import PickerWindow
    win = PickerWindow(application=a, emoji_data=emoji_data)
    win.present()
    win.search_entry.set_text('rocket')
    win._on_search_changed(win.search_entry)

app.connect('activate', on_activate)
app.run(['test'])
" 2>/dev/null &
APP_PID=$!

# Wait for window to appear
sleep 4
WIN_ID=$(xdotool search --name "Emocon" 2>/dev/null | head -1)
if [ -z "$WIN_ID" ]; then
    echo "ERROR: Window not found"
    kill $APP_PID 2>/dev/null || true
    exit 1
fi

echo "Window found: $WIN_ID"
xdotool windowactivate "$WIN_ID" 2>/dev/null || true
sleep 1

# Get geometry
GEOM=$(xdotool getwindowgeometry "$WIN_ID" 2>/dev/null)
WX=$(echo "$GEOM" | grep -oP 'Position: \K[0-9]+' || echo "0")
WY=$(echo "$GEOM" | grep -oP 'Position: [0-9]+,\K[0-9]+' || echo "0")
WW=$(echo "$GEOM" | grep -oP 'Geometry: \K[0-9]+' || echo "363")
WH=$(echo "$GEOM" | grep -oP 'Geometry: [0-9]+x\K[0-9]+' || echo "404")

# Dark mode
gsettings set org.gnome.desktop.interface color-scheme prefer-dark 2>/dev/null || true
sleep 0.5
import -window root -crop "${WW}x${WH}+${WX}+${WY}" tmp/screenshots/dark-rocket.png 2>/dev/null || import -window root tmp/screenshots/dark-rocket.png
echo "Dark mode screenshot: tmp/screenshots/dark-rocket.png"

# Light mode
gsettings set org.gnome.desktop.interface color-scheme default 2>/dev/null || true
sleep 0.5
import -window root -crop "${WW}x${WH}+${WX}+${WY}" tmp/screenshots/light-rocket.png 2>/dev/null || import -window root tmp/screenshots/light-rocket.png
echo "Light mode screenshot: tmp/screenshots/light-rocket.png"

# Cleanup
kill $APP_PID 2>/dev/null || true
wait $APP_PID 2>/dev/null || true

echo "Done."
