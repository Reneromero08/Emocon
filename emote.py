#!/usr/bin/env python3
"""Emote — a focused emoji picker for Linux.

Entry point: parse CLI flags, create the Gtk.Application, run.
"""
import os
import sys
import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")

from gi.repository import Adw, Gio, Gtk

__version__ = "0.1.0"


class EmoteApplication(Adw.Application):
    def __init__(self, **kwargs):
        super().__init__(
            application_id="io.github.reneshizzle.Emote",
            flags=Gio.ApplicationFlags.FLAGS_NONE,
            **kwargs
        )
        self.start_hidden = False
        self.window = None

    def do_startup(self):
        Adw.Application.do_startup(self)

        # Handle --version early (before window creation)
        if "--version" in sys.argv:
            print(f"Emote {__version__}")
            self.quit()
            return

        # Load stylesheet
        self.load_css()

        # Create main window
        from emote.window import PickerWindow
        self.window = PickerWindow(application=self)

        # Check for --start-hidden
        if "--start-hidden" in sys.argv:
            self.start_hidden = True

        # Keyboard shortcuts
        self.set_accels_for_action("app.quit", ["<Control>q"])

    def do_activate(self):
        if self.window is None:
            from emote.window import PickerWindow
            self.window = PickerWindow(application=self)
            self.load_css()

        if not self.start_hidden:
            self.window.present()
            self.window.focus_search()

    def load_css(self):
        css_path = os.path.join(os.path.dirname(__file__), "emote", "style.css")
        if os.path.exists(css_path):
            css_provider = Gtk.CssProvider()
            css_provider.load_from_path(css_path)
            if self.window:
                display = self.window.get_display()
                if display:
                    Gtk.StyleContext.add_provider_for_display(
                        display,
                        css_provider,
                        Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
                    )

    def do_shutdown(self):
        Adw.Application.do_shutdown(self)


def main(argv=None):
    if argv is None:
        argv = sys.argv[1:]

    app = EmoteApplication()
    return app.run(argv)


if __name__ == "__main__":
    sys.exit(main())