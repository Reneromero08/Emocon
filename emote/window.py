"""Emote picker window: search entry, category sidebar, emoji grid."""
import json
import os

import gi

gi.require_version("Gtk", "4.0")

from gi.repository import Gdk, Gio, GLib, Gtk

from emote import config as emote_config
from emote.search import rank_emojis

DATA_PATH = os.path.join(os.path.dirname(os.path.dirname(__file__)), "data", "emoji.json")

RECENTS = "__recents__"
DEBOUNCE_MS = 100


def load_emoji_data():
    if not os.path.exists(DATA_PATH):
        return []
    with open(DATA_PATH, encoding="utf-8") as f:
        return json.load(f)


class PickerWindow(Gtk.ApplicationWindow):
    def __init__(self, **kwargs):
        super().__init__(**kwargs)
        self.set_title("Emote")
        self.set_default_size(720, 520)
        # No titlebar: the picker is a flat black rectangle with a hairline.
        self.set_decorated(False)
        self.add_css_class("emote-picker")

        self.emoji_data = load_emoji_data()
        self.query = ""
        self.selected_category = RECENTS
        self.filtered = []
        self._debounce_id = None

        self._build_ui()

        self.categories = [RECENTS] + self._derive_categories()
        self._populate_categories()
        initial = RECENTS if emote_config.load_history() else (
            self.categories[1] if len(self.categories) > 1 else ""
        )
        self.select_category(initial)
        if initial in self.categories:
            idx = self.categories.index(initial)
            self.category_listbox.select_row(
                self.category_listbox.get_row_at_index(idx)
            )
            if os.environ.get("EMOTE_DEBUG"):
                sel = self.category_listbox.get_selected_row()
                print(
                    f"DEBUG initial={initial!r} idx={idx} "
                    f"selected_row={sel.get_index() if sel else None} "
                    f"selected_category={self.selected_category!r}",
                    file=__import__("sys").stderr,
                )

    # ---------------------------------------------------------------- build

    def _build_ui(self):
        root = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL)
        root.add_css_class("emote-root")

        handle = Gtk.WindowHandle()
        handle.set_child(root)
        self.set_child(handle)

        sidebar = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        sidebar.add_css_class("emote-sidebar")
        sidebar.set_size_request(180, -1)
        root.append(sidebar)

        self.category_listbox = Gtk.ListBox()
        self.category_listbox.add_css_class("emote-categories")
        self.category_listbox.set_selection_mode(Gtk.SelectionMode.SINGLE)
        self.category_listbox.connect("row-selected", self._on_category_selected)
        sidebar.append(self.category_listbox)

        content = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        content.add_css_class("emote-content")
        content.set_hexpand(True)
        root.append(content)

        self.search_entry = Gtk.Entry()
        self.search_entry.set_placeholder_text("Search emoji")
        self.search_entry.add_css_class("emote-search")
        self.search_entry.connect("changed", self._on_search_changed)
        content.append(self.search_entry)

        scrolled = Gtk.ScrolledWindow()
        scrolled.set_vexpand(True)
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        content.append(scrolled)

        self.model = Gio.ListStore(item_type=Gtk.StringObject)
        factory = Gtk.SignalListItemFactory()
        factory.connect("setup", self._on_item_setup)
        factory.connect("bind", self._on_item_bind)

        self.grid = Gtk.GridView(
            model=Gtk.NoSelection(model=self.model), factory=factory
        )
        self.grid.add_css_class("emote-grid")
        self.grid.set_min_columns(6)
        self.grid.set_max_columns(10)
        self.grid.connect("activate", self._on_grid_activate)
        scrolled.set_child(self.grid)

        keys = Gtk.EventControllerKey.new()
        keys.connect("key-pressed", self._on_key_pressed)
        self.add_controller(keys)

    # ------------------------------------------------------------ categories

    def _derive_categories(self):
        seen = []
        for e in self.emoji_data:
            g = e.get("group") or ""
            if g and g not in seen:
                seen.append(g)
        return seen

    def _populate_categories(self):
        while True:
            row = self.category_listbox.get_row_at_index(0)
            if row is None:
                break
            self.category_listbox.remove(row)

        for cat in self.categories:
            label = Gtk.Label(label="Recents" if cat == RECENTS else cat)
            label.set_xalign(0)
            row = Gtk.ListBoxRow()
            row.set_child(label)
            self.category_listbox.append(row)

    def _on_category_selected(self, _listbox, row):
        if row is None:
            return
        index = row.get_index()
        if 0 <= index < len(self.categories):
            self.select_category(self.categories[index])

    def select_category(self, category):
        self.selected_category = category
        self._refresh_grid()

    # --------------------------------------------------------------- search

    def _on_search_changed(self, _entry):
        if self._debounce_id:
            GLib.source_remove(self._debounce_id)
            self._debounce_id = None
        self._debounce_id = GLib.timeout_add(DEBOUNCE_MS, self._apply_search)

    def _apply_search(self):
        self._debounce_id = None
        self.query = self.search_entry.get_text()
        self._refresh_grid()
        return False

    # ---------------------------------------------------------------- grid

    def _refresh_grid(self):
        query = self.query.strip()
        if query:
            # A query searches the whole set, not just the selected group.
            self.filtered = rank_emojis(query, self.emoji_data, "")
        elif self.selected_category == RECENTS:
            self.filtered = emote_config.get_recent_emojis(self.emoji_data, limit=60)
        else:
            self.filtered = rank_emojis("", self.emoji_data, self.selected_category)

        self.model.remove_all()
        for e in self.filtered:
            self.model.append(Gtk.StringObject.new(e["chars"]))

    def _on_item_setup(self, _factory, list_item):
        label = Gtk.Label()
        label.add_css_class("emote-emoji")
        list_item.set_child(label)

    def _on_item_bind(self, _factory, list_item):
        item = list_item.get_item()
        label = list_item.get_child()
        if item is not None and label is not None:
            label.set_text(item.get_string())

    def _on_grid_activate(self, _grid, position):
        if 0 <= position < len(self.filtered):
            e = self.filtered[position]
            self.copy_and_hide(e["hexcode"], e["chars"])

    # ------------------------------------------------------------ behaviour

    def _on_key_pressed(self, _controller, keyval, _keycode, state):
        if keyval == Gdk.KEY_Escape:
            self.hide()
            return True
        if keyval in (Gdk.KEY_q, Gdk.KEY_Q) and state & Gdk.ModifierType.CONTROL_MASK:
            self.get_application().quit()
            return True
        return False

    def focus_search(self):
        self.search_entry.grab_focus()

    def copy_and_hide(self, hexcode, chars):
        self.get_clipboard().set(chars)
        emote_config.record_usage(hexcode)
        if emote_config.load_config().get("auto_paste"):
            self._request_paste()
        self.hide()

    def _request_paste(self):
        """Ask the compositor to paste into the focused window.

        Best-effort: uses the RemoteDesktop portal key event when available.
        Fails silently; the emoji is already on the clipboard.
        """
        try:
            import subprocess

            subprocess.Popen(
                ["wtype", "-M", "ctrl", "v", "-m", "ctrl"],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
        except OSError:
            pass
