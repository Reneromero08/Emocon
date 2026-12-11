#!/usr/bin/env python3
"""Emote — a focused emoji picker for Linux."""
import os
import sys

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")

from gi.repository import Adw, Gdk, Gio, Gtk

__version__ = "0.1.0"

APP_ID = "io.github.reneshizzle.Emote"
CSS_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "emote", "style.css")


class EmoteApplication(Adw.Application):
    def __init__(self, start_hidden=False, query="", **kwargs):
        super().__init__(application_id=APP_ID, flags=Gio.ApplicationFlags.FLAGS_NONE, **kwargs)
        self.start_hidden = start_hidden
        self.query = query
        self.window = None

    def do_startup(self):
        Adw.Application.do_startup(self)
        self._load_css()
        self.set_accels_for_action("app.quit", ["<Control>q"])
        quit_action = Gio.SimpleAction.new("quit", None)
        quit_action.connect("activate", lambda *_: self.quit())
        self.add_action(quit_action)

    def do_activate(self):
        if self.window is None:
            from emote.window import PickerWindow

            self.window = PickerWindow(application=self)
        if not self.start_hidden:
            self.window.present()
            self.window.focus_search()
            if self.query:
                self.window.search_entry.set_text(self.query)
        self.start_hidden = False

    def _load_css(self):
        display = Gdk.Display.get_default()
        if display is None or not os.path.exists(CSS_PATH):
            return
        provider = Gtk.CssProvider()
        provider.load_from_path(CSS_PATH)
        Gtk.StyleContext.add_provider_for_display(
            display, provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
        )


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    if "--version" in argv:
        print(f"Emote {__version__}")
        return 0

    query = ""
    if "--query" in argv:
        i = argv.index("--query")
        if i + 1 < len(argv):
            query = argv[i + 1]

    app = EmoteApplication(start_hidden="--start-hidden" in argv, query=query)
    return app.run([sys.argv[0]])


if __name__ == "__main__":
    sys.exit(main())
