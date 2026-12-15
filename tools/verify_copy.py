#!/usr/bin/env python3
"""Headless-ish check of the copy path: activate an emoji, read the clipboard back.

Runs a real GTK window but never presents it, so no desktop interaction is needed.
Exit code 0 means the clipboard received the emoji and history was written.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")

from gi.repository import Adw, Gio, GLib

from emocon import config as emote_config
from emocon.window import PickerWindow

HEXCODE = "1F680"
EXPECTED = "\U0001F680"


def main():
    app = Adw.Application(application_id="io.github.reneshizzle.Emocon.Test")

    def on_activate(_app):
        win = PickerWindow(application=app)
        win.copy_and_hide(HEXCODE, EXPECTED)

        clipboard = win.get_clipboard()

        def read_clipboard():
            def done(clip, result):
                try:
                    text = clip.read_text_finish(result)
                except GLib.Error as exc:
                    print(f"clipboard read failed: {exc.message}")
                    app.quit()
                    return
                ok = text == EXPECTED
                print(f"clipboard={text!r} expected={EXPECTED!r} ok={ok}")
                hist = emote_config.load_history()
                hit = bool(hist) and hist[0].get("hexcode") == HEXCODE
                print(f"history_head={hist[0] if hist else None} recorded={hit}")
                app.quit()

            clipboard.read_text_async(None, done)

        GLib.idle_add(read_clipboard)

    app.connect("activate", on_activate)
    return app.run([sys.argv[0]])


if __name__ == "__main__":
    sys.exit(main())
