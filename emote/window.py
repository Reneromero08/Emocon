"""Emote picker window: search entry, category sidebar, emoji grid."""
import json
import os
import gi

gi.require_version("Gtk", "4.0")

from gi.repository import Gtk, Gdk, GLib, Gio

from emote import config as emote_config
from emote.search import rank_emojis

DATA_PATH = os.path.join(os.path.dirname(os.path.dirname(__file__)), "data", "emoji.json")

# Recents pseudo-category
CATEGORY_RECENTS = "__recents__"

DEBOUNCE_MS = 100  # 0.1 s


def load_emoji_data():
    if not os.path.exists(DATA_PATH):
        return []
    with open(DATA_PATH, encoding="utf-8") as f:
        return json.load(f)


class PickerWindow(Gtk.ApplicationWindow):
    def __init__(self, **kwargs):
        super().__init__(**kwargs)
        self.set_title("Emote")
        self.set_default_size(640, 480)
        self.add_css_class("emote-picker")

        # Load data
        self.emoji_data = load_emoji_data()
        self.user_config = emote_config.load_config()

        # Current state
        self.query = ""
        self.selected_category = ""
        self.filtered_emojis = []
        self.debounce_timer_id = None

        # Build UI
        self._build_ui()

        # Initial population
        self.categories = self._derive_categories()
        self._populate_categories()
        self.select_category(self.categories[0] if self.categories else "")

    def _build_ui(self):
        # Root horizontal box: sidebar + content
        root = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL)
        self.set_child(root)

        # Sidebar: category list
        sidebar = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        sidebar.add_css_class("emote-sidebar")
        sidebar.set_size_request(160, -1)
        root.append(sidebar)

        self.category_listbox = Gtk.ListBox()
        self.category_listbox.set_selection_mode(Gtk.SelectionMode.SINGLE)
        self.category_listbox.connect("row-selected", self._on_category_selected)
        sidebar.append(self.category_listbox)

        # Content area: search + grid
        content = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        content.add_css_class("emote-content")
        content.set_hexpand(True)
        root.append(content)

        # Search entry at top
        self.search_entry = Gtk.Entry()
        self.search_entry.set_placeholder_text("Search emojis…")
        self.search_entry.set_hexpand(True)
        self.search_entry.connect("changed", self._on_search_changed)
        content.append(self.search_entry)

        # Emoji grid in scrolled window
        scrolled = Gtk.ScrolledWindow()
        scrolled.set_vexpand(True)
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        content.append(scrolled)

        # GridView
        self.grid = Gtk.GridView(factory=Gtk.SignalListItemFactory())
        self.grid.connect("bind", self._on_grid_bind)
        self.grid.set_max_columns(8)
        self.grid.set_min_columns(4)
        scrolled.set_child(self.grid)

        # Store for grid model
        self.grid_store = Gtk.ListStore(str)  # holds hexcodes
        self.grid.set_model(Gtk.GtkExpressionFilterNone())  # placeholder

        # Actually use a simpler model: Gio.ListStore
        self.emoji_model = Gio.ListStore(item_type=Gtk.StringObject)
        self.grid.set_model(self.emoji_model)

        # Keyboard handling
        key_controller = Gtk.EventControllerKey.new()
        key_controller.connect("key-pressed", self._on_key_pressed)
        self.add_controller(key_controller)

    def _derive_categories(self):
        """Extract unique categories from data, plus Recents at the front."""
        seen = []
        for e in self.emoji_data:
            g = e["group"]
            if g and g not in seen:
                seen.append(g)
        return [CATEGORY_RECENTS] + seen

    def _populate_categories(self):
        """Fill the category sidebar."""
        # Remove existing rows
        while True:
            row = self.category_listbox.get_row_at_index(0)
            if row is None:
                break
            self.category_listbox.remove(row)

        for cat in self.categories:
            if cat == CATEGORY_RECENTS:
                label_text = "Recents"
            else:
                label_text = cat

            label = Gtk.Label(label=label_text)
            label.set_xalign(0)
            row = Gtk.ListBoxRow()
            row.set_child(label)
            self.category_listbox.append(row)

    def select_category(self, category):
        """Switch to a category and refresh the grid."""
        self.selected_category = category
        self._refresh_grid()

    def _on_category_selected(self, listbox, row):
        if row is None:
            return
        index = row.get_index()
        if 0 <= index < len(self.categories):
            self.select_category(self.categories[index])

    def _on_search_changed(self, entry):
        # Debounce: cancel previous timer, start a new one
        if self.debounce_timer_id:
            GLib.source_remove(self.debounce_timer_id)
            self.debounce_timer_id = None

        self.debounce_timer_id = GLib.timeout_add(
            DEBOUNCE_MS, self._apply_search
        )

    def _apply_search(self):
        """Actually filter and repopulate the grid after debounce."""
        self.debounce_timer_id = None
        self.query = self.search_entry.get_text()
        self._refresh_grid()
        return False  # one-shot

    def _refresh_grid(self):
        """Filter emojis by query and category, update the grid."""
        if self.selected_category == CATEGORY_RECENTS:
            # Show recents
            recent = emote_config.get_recent_emojis(self.emoji_data, limit=50)
            self.filtered_emojis = recent
        else:
            # Ranked search within category
            self.filtered_emojis = rank_emojis(self.query, self.emoji_data, self.selected_category)

        # Update model
        self.emoji_model.remove_all()
        for e in self.filtered_emojis:
            item = Gtk.StringObject.new(e["chars"])
            self.emoji_model.append(item)

    def _on_grid_bind(self, factory, list_item):
        """Bind emoji chars to a label widget."""
        label = Gtk.Label()
        label.set_markup(f"<span size='x-large'>{list_item.get_item().get_string()}</span>")
        list_item.set_child(label)

    def _on_key_pressed(self, controller, keyval, keycode, state):
        """Handle keyboard navigation."""
        if keyval == Gdk.KEY_Escape:
            self.hide()
            return True
        # Arrow navigation is handled by GridView natively
        return False

    def focus_search(self):
        self.search_entry.grab_focus()

    def copy_and_hide(self, hexcode, chars):
        """Copy emoji to clipboard, record usage, hide window."""
        clipboard = self.get_clipboard()
        clipboard.set(chars)

        # Record usage for Recents
        emote_config.record_usage(hexcode)

        # Auto-paste if enabled (not implemented in this milestone)
        # if self.user_config.get("auto_paste"):
        #     # Trigger paste via portal or D-Bus
        #     pass

        self.hide()
