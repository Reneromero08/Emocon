#!/usr/bin/env python3
"""Emocon entry point."""
import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")

from gi.repository import Adw, Gtk, GLib
import argparse
import os
import sys
import json

APP_ID = "io.github.reneshizzle.Emocon"
DATA_DIR = os.path.dirname(os.path.abspath(__file__))
CSS_PATH = os.path.join(DATA_DIR, "emocon", "style.css")

def main():
    # Parse our own args BEFORE passing to GApplication, which treats
    # unknown args as file URIs.  Strip --version/--query/-q/--auto-paste
    # from the argv we hand to app.run().
    known_args = []
    query_value = None
    want_version = False
    want_auto_paste = False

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
        known_args.append(a)
        i += 1

    if want_version:
        print("Emocon 1.0.0")
        return 0

    data_path = os.path.join(DATA_DIR, "data", "emoji.json")
    with open(data_path, encoding="utf-8") as f:
        emoji_data = json.load(f)

    app = Adw.Application(application_id=APP_ID)
    app.connect("activate", lambda a: _on_activate(a, emoji_data, query_value, want_auto_paste))
    return app.run(known_args)


def _on_activate(app, emoji_data, query_value, auto_paste):
    from emocon.window import PickerWindow

    win = PickerWindow(application=app, emoji_data=emoji_data)
    win.present()

    if query_value:
        win.search_entry.set_text(query_value)
        win._on_search_changed(win.search_entry)
        win.focus_search()
    else:
        win.focus_search()

    if auto_paste:
        win._auto_paste = True

    GLib.timeout_add_seconds(30, lambda: (win.hide() or app.quit(), False)[1])


if __name__ == "__main__":
    main()
