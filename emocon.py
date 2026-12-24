#!/usr/bin/env python3
"""Emocon entry point."""
import json
import os
import sys

if os.environ.get("DISPLAY"):
    os.environ["GDK_BACKEND"] = "x11"
    if os.environ.get("EGL_PLATFORM") == "wayland":
        os.environ.pop("EGL_PLATFORM", None)

APP_ID = "io.github.reneromero08.Emocon"
DATA_DIR = os.path.dirname(os.path.abspath(__file__))
CSS_PATH = os.path.join(DATA_DIR, "emocon", "style.css")


def _import_gtk():
    import gi
    gi.require_version("Gtk", "4.0")
    gi.require_version("Adw", "1")
    from gi.repository import Adw, GLib, Gtk
    return Adw, GLib, Gtk

def main():
    # Parse our own args BEFORE passing to GApplication, which treats
    # unknown args as file URIs.  Strip --version/--query/-q/--auto-paste
    # from the argv we hand to app.run().
    known_args = []
    query_value = None
    want_version = False
    want_auto_paste = False
    want_selftest = False

    i = 1
    while i < len(sys.argv):
        a = sys.argv[i]
        if a in ("--query", "-q") and i + 1 < len(sys.argv):
            query_value = sys.argv[i + 1]
            i += 2
            continue
        if a.startswith("--query="):
            query_value = a.split("=", 1)[1]
            i += 1
            continue
        if a == "--version":
            want_version = True
            i += 1
            continue
        if a == "--auto-paste":
            want_auto_paste = True
            i += 1
            continue
        if a == "--selftest":
            want_selftest = True
            i += 1
            continue
        known_args.append(a)
        i += 1

    if want_version:
        print("Emocon 1.0.0")
        return 0

    data_path = os.path.join(DATA_DIR, "data", "emoji.json")
    with open(data_path, encoding="utf-8") as f:
        emoji_data = json.load(f)

    if want_selftest:
        os.environ["EMOCON_SELFTEST"] = "1"
        return _selftest(emoji_data, query_value)

    Adw, _GLib, _Gtk = _import_gtk()
    app = Adw.Application(application_id=APP_ID)
    app.connect("activate", lambda a: _on_activate(a, emoji_data, query_value, want_auto_paste))
    return app.run(known_args)


def _on_activate(app, emoji_data, query_value, auto_paste):
    from emocon.window import PickerWindow

    win = getattr(app, "picker_window", None)
    if win is None:
        from emocon import x11util
        active = x11util.get_active_window()
        win = PickerWindow(application=app, emoji_data=emoji_data)
        if active:
            win._last_target_xid = active
        app.picker_window = win
    else:
        from emocon import x11util
        active = x11util.get_active_window()
        if active and active != win._xid:
            win._last_target_xid = active
    win._search_active = bool(query_value)
    from emocon import x11util
    if win._search_active:
        if win._xid:
            x11util.set_accept_input(win._xid, True)
            x11util.set_window_states(win._xid, above=True, sticky=True)
        win.present()
        win.search_entry.set_text(query_value)
        win._on_search_changed(win.search_entry)
        win.focus_search()
    else:
        win.realize()
        xid = win._get_x11_xid()
        if xid:
            win._xid = xid
            x11util.set_accept_input(xid, False)
            win._apply_pre_map_position()
        win.set_visible(True)
        if win._xid:
            x11util.set_window_states(win._xid, above=win._always_on_top, sticky=True)

    if auto_paste:
        win._auto_paste = True


def _selftest(emoji_data, query_value):
    """Hidden selftest mode — print machine-readable JSON state and exit."""
    Adw, _GLib, _Gtk = _import_gtk()

    app = Adw.Application(application_id=APP_ID)
    app.connect("activate", lambda a: _selftest_activate(a, emoji_data, query_value))
    return app.run([])


def _selftest_activate(app, emoji_data, query_value):
    _Adw, GLib, _Gtk = _import_gtk()
    from emocon.window import PickerWindow

    win = PickerWindow(application=app, emoji_data=emoji_data)
    win.present()

    if query_value:
        win.search_entry.set_text(query_value)
        win._on_search_changed(win.search_entry)

    # Let the window realize and process events
    while GLib.MainContext.default().pending():
        GLib.MainContext.default().iteration(False)

    # Small delay to let layout settle
    for _ in range(50):
        GLib.MainContext.default().iteration(False)
        GLib.usleep(10000)  # 10ms

    # Test clipboard round-trip: click first emoji cell if on emoji tab
    if win.current_tab == 0:
        buttons = win._get_emoji_buttons()
        if buttons:
            buttons[0].emit("clicked")
            # Let clipboard settle
            for _ in range(20):
                GLib.MainContext.default().iteration(False)
                GLib.usleep(10000)

    state = win.selftest_state()
    print(json.dumps(state))
    win.destroy()
    app.quit()


if __name__ == "__main__":
    main()
