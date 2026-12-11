"""Emote picker window — Win11-style tabbed emoji panel."""
import json
import os

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")

from gi.repository import Adw, Gdk, Gio, GLib, Gtk

from emote import config as emote_config
from emote.search import rank_emojis

DATA_PATH = os.path.join(os.path.dirname(os.path.dirname(__file__)), "data", "emoji.json")

RECENTS = "__recents__"
DEBOUNCE_MS = 100

# ---------------------------------------------------------------- tab definitions
# 6 tabs: Emoji, Kaomoji, Symbols, Clipboard, GIF, (category view is internal)
TAB_EMOJI = 0
TAB_KAOMOJI = 1
TAB_SYMBOLS = 2
TAB_CLIPBOARD = 3
TAB_GIF = 4

TAB_ICONS = [
    "face-smile-big-symbolic",   # Emoji
    "face-laugh-symbolic",       # Kaomoji
    "view-grid-symbolic",        # Symbols
    "edit-paste-symbolic",       # Clipboard
    "image-x-generic-symbolic",  # GIF
    "preferences-other-symbolic" # More (unused as tab, but kept for category view)
]

TAB_LABELS = ["Emoji", "Kaomoji", "Symbols", "Clipboard", "GIF", "More"]

# ---------------------------------------------------------------- category icon map
CATEGORY_ICON_MAP = {
    "Smileys & Emotion": "face-smile-big-symbolic",
    "People & Body": "face-laugh-symbolic",
    "Animals & Nature": "face-devilish-symbolic",
    "Food & Drink": "face-worried-symbolic",
    "Travel & Places": "view-grid-symbolic",
    "Activities": "media-playback-start-symbolic",
    "Objects": "edit-copy-symbolic",
    "Symbols": "dialog-information-symbolic",
    "Flags": "starred-symbolic",
    "Component": "face-smirk-symbolic",
}

# ---------------------------------------------------------------- subgroup display names
SUBGROUP_NAMES = {
    "face-smiling": "Smileys & Emotion",
    "face-affection": "Face Affection",
    "face-tongue": "Face Tongue",
    "face-hand": "Face Hand",
    "face-neutral-skeptical": "Neutral & Skeptical",
    "face-sleepy": "Sleepy",
    "face-unwell": "Unwell",
    "face-hat": "Face Hat",
    "face-glasses": "Face Glasses",
    "face-concerned": "Concerned",
    "face-negative": "Negative",
    "face-costume": "Costume",
    "cat-face": "Cat Face",
    "monkey-face": "Monkey Face",
    "heart": "Heart",
    "emotion": "Emotion",
    "person": "Person",
    "family": "Family",
    "person-gesture": "Person Gesture",
    "person-role": "Person Role",
    "person-fantasy": "Person Fantasy",
    "person-activity": "Person Activity",
    "person-resting": "Person Resting",
    "person-sport": "Person Sport",
    "person-symbol": "Person Symbol",
    "body-parts": "Body Parts",
    "gender": "Gender",
    "hair-style": "Hair Style",
    "skin-tone": "Skin Tone",
    "animal-mammal": "Animal Mammal",
    "animal-bird": "Animal Bird",
    "animal-reptile": "Animal Reptile",
    "animal-amphibian": "Animal Amphibian",
    "animal-bug": "Animal Bug",
    "animal-marine": "Animal Marine",
    "plant-flower": "Plant Flower",
    "plant-other": "Plant Other",
    "food-fruit": "Food Fruit",
    "food-vegetable": "Food Vegetable",
    "food-prepared": "Food Prepared",
    "food-asian": "Food Asian",
    "food-sweet": "Food Sweet",
    "drink": "Drink",
    "dishware": "Dishware",
    "place-building": "Place Building",
    "place-geographic": "Place Geographic",
    "place-religious": "Place Religious",
    "place-other": "Place Other",
    "place-map": "Place Map",
    "travel-airplane": "Travel Airplane",
    "travel-air": "Travel Air",
    "transport-ground": "Transport Ground",
    "transport-water": "Transport Water",
    "transport-air": "Transport Air",
    "hotel": "Hotel",
    "time": "Time",
    "event": "Event",
    "celebration": "Celebration",
    "award-medal": "Award Medal",
    "game": "Game",
    "art": "Art",
    "sport": "Sport",
    "music": "Music",
    "musical-instrument": "Musical Instrument",
    "computer": "Computer",
    "phone": "Phone",
    "office": "Office",
    "light & video": "Light & Video",
    "book-paper": "Book Paper",
    "paper": "Paper",
    "money": "Money",
    "mail": "Mail",
    "lock": "Lock",
    "tool": "Tool",
    "science": "Science",
    "medical": "Medical",
    "arrow": "Arrow",
    "math": "Math",
    "punctuation": "Punctuation",
    "currency": "Currency",
    "other-symbol": "Other Symbol",
    "geometric": "Geometric",
    "av-symbol": "AV Symbol",
    "keycap": "Keycap",
    "alphanum": "Alphanum",
    "warning": "Warning",
    "flag": "Flag",
    "country-flag": "Country Flag",
    "subdivision-flag": "Subdivision Flag",
    "zodiac": "Zodiac",
    "clothing": "Clothing",
    "other-object": "Other Object",
    "household": "Household",
    "sound": "Sound",
    "sky & weather": "Sky & Weather",
    "writing": "Writing",
    "arts & crafts": "Arts & Crafts",
    "transport-sign": "Transport Sign",
    "hand-fingers-closed": "Hand Fingers Closed",
    "hand-fingers-open": "Hand Fingers Open",
    "hand-fingers-partial": "Hand Fingers Partial",
    "hand-single-finger": "Hand Single Finger",
    "hands": "Hands",
    "hand-prop": "Hand Prop",
    "religion": "Religion",
}


def load_emoji_data():
    if not os.path.exists(DATA_PATH):
        return []
    with open(DATA_PATH, encoding="utf-8") as f:
        return json.load(f)


class PickerWindow(Adw.ApplicationWindow):
    def __init__(self, **kwargs):
        super().__init__(**kwargs)
        self.set_title("Emote")
        self.set_default_size(380, 480)
        self.add_css_class("emote-root")

        self.emoji_data = load_emoji_data()
        self.query = ""
        self.current_tab = TAB_EMOJI
        self.current_category = RECENTS
        self.category_drill = None  # (group, subgroup) when drilled into category view
        self.filtered = []
        self._debounce_id = None
        self._tone_selection = None  # currently selected tone index (0-4) or None
        self._tone_base_hex = None   # hexcode of the base emoji for tone selection

        self.categories = [RECENTS] + self._derive_categories()

        self._build_ui()
        self._refresh_content()

    # ---------------------------------------------------------------- build

    def _build_ui(self):
        clamp = Adw.Clamp()
        clamp.set_maximum_size(380)
        clamp.set_tightening_threshold(360)

        root = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        root.add_css_class("emote-panel")
        clamp.set_child(root)

        handle = Gtk.WindowHandle()
        handle.set_child(clamp)
        self.set_child(handle)

        # Title row
        title_row = self._build_title_row()
        root.append(title_row)

        # Tab strip
        self.tab_strip = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=0)
        self.tab_strip.add_css_class("emote-tabstrip")
        self.tab_buttons = []
        self.tab_indicators = []
        for i in range(5):
            btn = Gtk.ToggleButton()
            btn.add_css_class("emote-tab")
            btn.set_icon_name(TAB_ICONS[i])
            btn.set_tooltip_text(TAB_LABELS[i])
            btn.set_active(i == TAB_EMOJI)
            btn.connect("toggled", self._on_tab_toggled, i)
            self.tab_strip.append(btn)
            self.tab_buttons.append(btn)

            indicator = Gtk.Box()
            indicator.add_css_class("emote-tabindicator")
            indicator.set_visible(i == TAB_EMOJI)
            indicator.set_halign(Gtk.Align.CENTER)
            indicator.set_valign(Gtk.Align.END)
            self.tab_strip.append(indicator)
            self.tab_indicators.append(indicator)

        root.append(self.tab_strip)

        # Search entry
        self.search_entry = Gtk.Entry()
        self.search_entry.set_placeholder_text("Search emojis")
        self.search_entry.add_css_class("emote-search")
        self.search_entry.set_icon_from_icon_name(Gtk.EntryIconPosition.PRIMARY, "edit-find-symbolic")
        self.search_entry.set_icon_activatable(Gtk.EntryIconPosition.PRIMARY, False)
        self.search_entry.set_icon_activatable(Gtk.EntryIconPosition.SECONDARY, True)
        self.search_entry.connect("changed", self._on_search_changed)
        self.search_entry.connect("icon-press", self._on_search_icon_press)
        self.search_entry.set_width_chars(1)
        self.search_entry.set_hexpand(True)
        root.append(self.search_entry)

        # Content stack
        self.content_stack = Gtk.Stack()
        self.content_stack.set_vexpand(True)
        self.content_stack.set_transition_type(Gtk.StackTransitionType.NONE)
        root.append(self.content_stack)

        # Emoji tab content
        self.emoji_scroll = Gtk.ScrolledWindow()
        self.emoji_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.emoji_scroll.add_css_class("emote-scroll")
        self.content_stack.add_named(self.emoji_scroll, "emoji")

        self.emoji_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.emoji_scroll.set_child(self.emoji_box)

        # Kaomoji tab content
        self.kaomoji_scroll = Gtk.ScrolledWindow()
        self.kaomoji_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.kaomoji_scroll.add_css_class("emote-scroll")
        self.content_stack.add_named(self.kaomoji_scroll, "kaomoji")

        self.kaomoji_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.kaomoji_scroll.set_child(self.kaomoji_box)

        # Symbols tab content
        self.symbols_scroll = Gtk.ScrolledWindow()
        self.symbols_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.symbols_scroll.add_css_class("emote-scroll")
        self.content_stack.add_named(self.symbols_scroll, "symbols")

        self.symbols_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.symbols_scroll.set_child(self.symbols_box)

        # Clipboard tab content
        self.clipboard_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        self.clipboard_box.set_halign(Gtk.Align.CENTER)
        self.clipboard_box.set_valign(Gtk.Align.CENTER)
        self.content_stack.add_named(self.clipboard_box, "clipboard")

        clip_icon = Gtk.Label(label="📋")
        clip_icon.add_css_class("emote-empty-icon")
        self.clipboard_box.append(clip_icon)

        clip_title = Gtk.Label(label="Let's get started")
        clip_title.add_css_class("emote-empty-title")
        self.clipboard_box.append(clip_title)

        clip_body = Gtk.Label(label="Copy emoji from the Emoji tab and they'll appear here.")
        clip_body.add_css_class("emote-empty-body")
        clip_body.set_wrap(True)
        clip_body.set_max_width_chars(30)
        self.clipboard_box.append(clip_body)

        clip_btn = Gtk.Button(label="Turn on")
        clip_btn.add_css_class("emote-chip")
        clip_btn.connect("clicked", lambda _: None)
        self.clipboard_box.append(clip_btn)

        # GIF tab content
        self.gif_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        self.gif_box.set_halign(Gtk.Align.CENTER)
        self.gif_box.set_valign(Gtk.Align.CENTER)
        self.content_stack.add_named(self.gif_box, "gif")

        gif_icon = Gtk.Label(label="⚠️")
        gif_icon.add_css_class("emote-empty-icon-warning")
        self.gif_box.append(gif_icon)

        gif_title = Gtk.Label(label="GIFs are unavailable")
        gif_title.add_css_class("emote-empty-title")
        self.gif_box.append(gif_title)

        gif_body = Gtk.Label(label="Check your network connection and try again.")
        gif_body.add_css_class("emote-empty-body")
        gif_body.set_wrap(True)
        gif_body.set_max_width_chars(30)
        self.gif_box.append(gif_body)

        gif_btn = Gtk.Button(label="Reload page")
        gif_btn.add_css_class("emote-chip")
        gif_btn.connect("clicked", self._on_gif_reload)
        self.gif_box.append(gif_btn)

        # Category view (hidden by default)
        self.category_view = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        self.category_view.set_visible(False)
        self.content_stack.add_named(self.category_view, "category")

        # Back button row
        back_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        self.back_btn = Gtk.Button()
        self.back_btn.add_css_class("emote-back")
        self.back_btn.set_icon_name("go-previous-symbolic")
        self.back_btn.connect("clicked", self._on_back_clicked)
        back_row.append(self.back_btn)

        self.category_title = Gtk.Label(label="")
        self.category_title.add_css_class("emote-section")
        self.category_title.set_halign(Gtk.Align.START)
        back_row.append(self.category_title)
        self.category_view.append(back_row)

        self.category_scroll = Gtk.ScrolledWindow()
        self.category_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.category_scroll.add_css_class("emote-scroll")
        self.category_view.append(self.category_scroll)

        self.category_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.category_scroll.set_child(self.category_box)

        # Keyboard controller
        keys = Gtk.EventControllerKey.new()
        keys.connect("key-pressed", self._on_key_pressed)
        self.add_controller(keys)

        # Click-outside-to-close: hide when the window loses focus.
        self.connect("notify::has-focus", self._on_focus_notify)

    def _build_title_row(self):
        row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        row.set_margin_top(8)
        row.set_margin_bottom(4)
        row.set_margin_start(12)
        row.set_margin_end(12)

        title = Gtk.Label(label="Emoji and more")
        title.add_css_class("emote-title")
        title.set_hexpand(True)
        title.set_xalign(0)
        row.append(title)

        close_btn = Gtk.Button()
        close_btn.add_css_class("emote-titlebtn")
        close_btn.set_icon_name("window-close-symbolic")
        close_btn.connect("clicked", lambda _: self.hide())
        row.append(close_btn)

        return row

    # ------------------------------------------------------------ categories

    def _derive_categories(self):
        seen = []
        for e in self.emoji_data:
            g = e.get("group") or ""
            if g and g not in seen:
                seen.append(g)
        return seen

    def _get_subgroups(self, group):
        """Get ordered list of subgroups for a group."""
        seen = []
        for e in self.emoji_data:
            if e["group"] == group and e["subgroup"] not in seen:
                seen.append(e["subgroup"])
        return seen

    # --------------------------------------------------------------- tabs

    def _on_tab_toggled(self, btn, index):
        if not btn.get_active():
            return
        # Deactivate other tabs
        for i, b in enumerate(self.tab_buttons):
            if i != index:
                b.set_active(False)
                self.tab_indicators[i].set_visible(False)

        self.current_tab = index
        self.tab_indicators[index].set_visible(True)
        self._refresh_content()

    def _switch_to_tab(self, index):
        if 0 <= index < len(self.tab_buttons):
            self.tab_buttons[index].set_active(True)
            self._on_tab_toggled(self.tab_buttons[index], index)

    # --------------------------------------------------------------- search

    def _on_search_changed(self, _entry):
        if self._debounce_id:
            GLib.source_remove(self._debounce_id)
            self._debounce_id = None
        self._debounce_id = GLib.timeout_add(DEBOUNCE_MS, self._apply_search)

    def _apply_search(self):
        self._debounce_id = None
        self.query = self.search_entry.get_text()
        self._refresh_content()
        return False

    def _on_search_icon_press(self, _entry, icon_pos, _event):
        if icon_pos == Gtk.EntryIconPosition.SECONDARY:
            self.search_entry.set_text("")

    # --------------------------------------------------------------- content

    def _refresh_content(self):
        """Refresh the visible content based on current tab."""
        if self.current_tab == TAB_EMOJI:
            self.content_stack.set_visible_child_name("emoji")
            self._refresh_emoji_tab()
        elif self.current_tab == TAB_KAOMOJI:
            self.content_stack.set_visible_child_name("kaomoji")
            self._refresh_kaomoji_tab()
        elif self.current_tab == TAB_SYMBOLS:
            self.content_stack.set_visible_child_name("symbols")
            self._refresh_symbols_tab()
        elif self.current_tab == TAB_CLIPBOARD:
            self.content_stack.set_visible_child_name("clipboard")
        elif self.current_tab == TAB_GIF:
            self.content_stack.set_visible_child_name("gif")

    def _refresh_emoji_tab(self):
        """Refresh the emoji tab content."""
        # Clear existing content
        while True:
            child = self.emoji_box.get_first_child()
            if child is None:
                break
            self.emoji_box.remove(child)

        query = self.query.strip()

        if query:
            # Search results
            self.filtered = rank_emojis(query, self.emoji_data, "")
            self._add_emoji_grid(self.emoji_box, self.filtered)
        elif self.current_category == RECENTS:
            # Recents
            recents = emote_config.get_recent_emojis(self.emoji_data, limit=60)
            if recents:
                self._add_section_header(self.emoji_box, "Recents")
                self._add_emoji_grid(self.emoji_box, recents)
            else:
                self._add_empty_state(self.emoji_box, "No recents yet", "Emoji you use will appear here.")
        else:
            # Category view
            self._show_category_view()

    def _show_category_view(self):
        """Show the category drill-in view."""
        self.content_stack.set_visible_child_name("category")

        # Clear existing content
        while True:
            child = self.category_box.get_first_child()
            if child is None:
                break
            self.category_box.remove(child)

        if self.category_drill:
            # Drilled into a subgroup
            group, subgroup = self.category_drill
            self.category_title.set_text(SUBGROUP_NAMES.get(subgroup, subgroup.replace("-", " ").title()))
            self.back_btn.set_visible(True)

            filtered = [e for e in self.emoji_data if e["group"] == group and e["subgroup"] == subgroup]
            self._add_emoji_grid(self.category_box, filtered)
        else:
            # Show all categories
            self.category_title.set_text("All categories")
            self.back_btn.set_visible(False)

            # Category grid
            cat_grid = Gtk.FlowBox()
            cat_grid.set_selection_mode(Gtk.SelectionMode.NONE)
            cat_grid.set_max_children_per_line(5)
            cat_grid.set_min_children_per_line(3)
            cat_grid.set_homogeneous(True)
            cat_grid.set_column_spacing(8)
            cat_grid.set_row_spacing(8)

            for cat in self.categories[1:]:  # Skip RECENTS
                icon_name = CATEGORY_ICON_MAP.get(cat, "face-smile-symbolic")
                btn = Gtk.Button()
                btn.add_css_class("emote-cat")
                btn.set_icon_name(icon_name)
                btn.set_tooltip_text(cat)

                label = Gtk.Label(label=cat)
                label.add_css_class("emote-catlabel")
                label.set_wrap(True)
                label.set_max_width_chars(8)

                box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
                box.append(btn)
                box.append(label)
                box.connect("clicked", self._on_category_selected, cat)
                cat_grid.append(box)

            self.category_box.append(cat_grid)

    def _on_category_selected(self, _widget, category):
        self.current_category = category
        self.category_drill = None
        self._refresh_content()

    def _on_back_clicked(self, _widget):
        if self.category_drill:
            self.category_drill = None
        self.current_category = RECENTS
        self._refresh_content()

    def _add_emoji_grid(self, parent, emojis):
        """Add an emoji grid to the parent box."""
        if not emojis:
            self._add_empty_state(parent, "No results", "Try a different search term.")
            return

        # Check if any emoji has skin tone variants
        has_tones = any(
            any(e2["hexcode"].startswith(e["hexcode"] + " ") for e2 in self.emoji_data)
            for e in emojis[:10]  # Check first 10 for performance
        )

        if has_tones and self._tone_base_hex:
            # Show tone picker
            self._add_tone_picker(parent)

        grid = Gtk.FlowBox()
        grid.set_selection_mode(Gtk.SelectionMode.SINGLE)
        grid.set_max_children_per_line(6)
        grid.set_min_children_per_line(4)
        grid.set_homogeneous(True)
        grid.set_column_spacing(2)
        grid.set_row_spacing(2)
        grid.add_css_class("emote-grid")

        for e in emojis:
            btn = Gtk.Button(label=e["chars"])
            btn.add_css_class("emote-cell")
            btn.set_tooltip_text(e["name"])
            btn._emoji_data = e
            btn.connect("clicked", self._on_emoji_clicked, e)
            grid.append(btn)

        grid.connect("child-activated", self._on_flowbox_child_activated)
        parent.append(grid)

    def _add_tone_picker(self, parent):
        """Add skin tone picker row."""
        tone_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        tone_row.set_halign(Gtk.Align.CENTER)
        tone_row.set_margin_top(4)
        tone_row.set_margin_bottom(4)

        tone_codes = ["1F3FB", "1F3FC", "1F3FD", "1F3FE", "1F3FF"]
        tone_names = ["Light", "Medium-Light", "Medium", "Medium-Dark", "Dark"]

        for i, (code, name) in enumerate(zip(tone_codes, tone_names)):
            btn = Gtk.ToggleButton()
            btn.add_css_class("emote-tone")
            btn.set_tooltip_text(name)
            btn.set_active(i == self._tone_selection)

            # Create tone circle with emoji
            tone_emoji = self._get_tone_emoji(code)
            label = Gtk.Label(label=tone_emoji)
            btn.set_child(label)

            btn.connect("toggled", self._on_tone_toggled, i)
            tone_row.append(btn)

        parent.append(tone_row)

    def _get_tone_emoji(self, tone_code):
        """Get the emoji character for a tone code."""
        for e in self.emoji_data:
            if e["hexcode"] == tone_code:
                return e["chars"]
        return "?"

    def _on_tone_toggled(self, btn, index):
        if btn.get_active():
            self._tone_selection = index
            # Deselect other tones
            for child in btn.get_parent().get_children():
                if child != btn and hasattr(child, "set_active"):
                    child.set_active(False)
            # Apply tone to current emoji if applicable
            self._apply_tone_to_current()
        else:
            if self._tone_selection == index:
                self._tone_selection = None

    def _apply_tone_to_current(self):
        """Apply the selected tone to the current emoji selection."""
        # This would be implemented when tone selection is active
        pass

    def _add_section_header(self, parent, title, collapsible=False, content_box=None):
        """Add a section header row; optionally with a chevron that toggles content."""
        row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        row.set_margin_top(8)
        row.set_margin_bottom(4)

        label = Gtk.Label(label=title)
        label.add_css_class("emote-section")
        label.set_hexpand(True)
        label.set_xalign(0)
        row.append(label)

        if collapsible and content_box is not None:
            chevron = Gtk.Button()
            chevron.add_css_class("flat")
            chevron.set_icon_name("go-down-symbolic")
            chevron.set_valign(Gtk.Align.CENTER)
            chevron.connect("clicked", self._on_section_chevron, content_box)
            row.append(chevron)

        parent.append(row)
        return row

    def _on_section_chevron(self, button, content_box):
        """Toggle visibility of a collapsible section's content."""
        visible = content_box.get_visible()
        content_box.set_visible(not visible)
        icon = "go-up-symbolic" if visible else "go-down-symbolic"
        button.set_icon_name(icon)

    def _add_empty_state(self, parent, title, body):
        """Add an empty state message."""
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_halign(Gtk.Align.CENTER)
        box.set_valign(Gtk.Align.CENTER)
        box.set_vexpand(True)

        icon = Gtk.Label(label="🔍")
        icon.add_css_class("emote-empty-icon")
        box.append(icon)

        title_label = Gtk.Label(label=title)
        title_label.add_css_class("emote-empty-title")
        box.append(title_label)

        body_label = Gtk.Label(label=body)
        body_label.add_css_class("emote-empty-body")
        body_label.set_wrap(True)
        box.append(body_label)

        parent.append(box)

    def _refresh_kaomoji_tab(self):
        """Refresh the kaomoji tab content."""
        while True:
            child = self.kaomoji_box.get_first_child()
            if child is None:
                break
            self.kaomoji_box.remove(child)

        # Kaomoji categories (static data)
        kaomoji_categories = [
            ("Happy", ["( ͡° ͜ʖ ͡°)", "(•‿•)", "( ͡ᵔ ͜ʖ ͡ᵔ)", "(ᵔ◡◡ᵔ)", "(•̀ᴗ•́)و"]),
            ("Sad", ["(╯°□°）╯︵ ┻━┻", "(・_・)", "(¬_¬)", "(°⌣°)", "(•̩̩̩̩_ •̩̩̩̩)"]),
            ("Love", ["(♥‿♥)", "(❤_❤)", "(・o・)♡", "(♡˙︶˙♡)", "(~˘▾˘)~"]),
            ("Surprise", ["(o_O)", "(°□°)", "(⊙▽⊙)", "(°ロ°)", "(☉_☉)"]),
            ("Animals", ["(=^･ω･^=)", "<:3) ~", "(・(ᴗ・)・)", "(=ᵔᴥᵔ=)", "(•ω•)"]),
        ]

        # Add category chips
        chip_row = Gtk.FlowBox()
        chip_row.set_selection_mode(Gtk.SelectionMode.SINGLE)
        chip_row.set_max_children_per_line(3)
        chip_row.set_homogeneous(False)
        chip_row.set_column_spacing(4)
        chip_row.set_row_spacing(4)

        for cat_name, _ in kaomoji_categories:
            chip = Gtk.ToggleButton(label=cat_name)
            chip.add_css_class("emote-chip")
            chip.set_active(cat_name == "Happy")
            chip_row.append(chip)

        self.kaomoji_box.append(chip_row)

        # Add kaomoji grid
        grid = Gtk.FlowBox()
        grid.set_selection_mode(Gtk.SelectionMode.SINGLE)
        grid.set_max_children_per_line(3)
        grid.set_homogeneous(True)
        grid.set_column_spacing(4)
        grid.set_row_spacing(4)

        for _, items in kaomoji_categories:
            for item in items:
                btn = Gtk.Button(label=item)
                btn.add_css_class("emote-textcell")
                btn.connect("clicked", self._on_text_clicked, item)
                grid.append(btn)

        self.kaomoji_box.append(grid)

    def _refresh_symbols_tab(self):
        """Refresh the symbols tab content."""
        while True:
            child = self.symbols_box.get_first_child()
            if child is None:
                break
            self.symbols_box.remove(child)

        # Get symbol emojis from data
        symbol_emojis = [e for e in self.emoji_data if e["group"] == "Symbols"]

        # Add category chips
        chip_row = Gtk.FlowBox()
        chip_row.set_selection_mode(Gtk.SelectionMode.SINGLE)
        chip_row.set_max_children_per_line(3)
        chip_row.set_homogeneous(False)
        chip_row.set_column_spacing(4)
        chip_row.set_row_spacing(4)

        categories = sorted(set(e["subgroup"] for e in symbol_emojis))
        for cat in categories:
            chip = Gtk.ToggleButton(label=SUBGROUP_NAMES.get(cat, cat.replace("-", " ").title()))
            chip.add_css_class("emote-chip")
            chip.set_active(cat == categories[0] if categories else False)
            chip_row.append(chip)

        self.symbols_box.append(chip_row)

        # Add symbols grid
        grid = Gtk.FlowBox()
        grid.set_selection_mode(Gtk.SelectionMode.SINGLE)
        grid.set_max_children_per_line(6)
        grid.set_homogeneous(True)
        grid.set_column_spacing(2)
        grid.set_row_spacing(2)

        for e in symbol_emojis:
            btn = Gtk.Button(label=e["chars"])
            btn.add_css_class("emote-cell")
            btn.set_tooltip_text(e["name"])
            btn.connect("clicked", self._on_emoji_clicked, e)
            grid.append(btn)

        self.symbols_box.append(grid)

    # --------------------------------------------------------------- behaviour

    def _on_emoji_clicked(self, _widget, emoji_data):
        """Handle emoji click."""
        hexcode = emoji_data["hexcode"]
        chars = emoji_data["chars"]

        # Check if this emoji has tone variants
        tone_variants = [e for e in self.emoji_data if e["hexcode"].startswith(hexcode + " ")]
        if tone_variants and self._tone_selection is not None:
            # Use tone variant
            tone_hexcode = tone_variants[self._tone_selection]["hexcode"]
            tone_chars = tone_variants[self._tone_selection]["chars"]
            self.copy_and_hide(tone_hexcode, tone_chars)
        else:
            self.copy_and_hide(hexcode, chars)

    def _on_flowbox_child_activated(self, flowbox, child):
        """Handle flowbox child activation."""
        widget = child.get_child()
        if widget and hasattr(widget, "get_label"):
            # This is handled by the clicked signal
            pass

    def _on_text_clicked(self, _widget, text):
        """Handle text (kaomoji) click."""
        self.copy_and_hide("text", text)

    def _on_gif_reload(self, _widget):
        """Handle GIF reload button."""
        # Try to reload GIF content
        pass

    def _on_key_pressed(self, _controller, keyval, _keycode, state):
        if keyval == Gdk.KEY_Escape:
            self.hide()
            return True
        if keyval in (Gdk.KEY_q, Gdk.KEY_Q) and state & Gdk.ModifierType.CONTROL_MASK:
            self.get_application().quit()
            return True

        # Arrow key navigation within the current grid
        if keyval in (Gdk.KEY_Left, Gdk.KEY_Right, Gdk.KEY_Up, Gdk.KEY_Down):
            self._navigate_grid(keyval)
            return True

        # Enter to select currently focused emoji
        if keyval in (Gdk.KEY_Return, Gdk.KEY_KP_Enter):
            focused = self.get_focus()
            if focused and hasattr(focused, "_emoji_data"):
                e = focused._emoji_data
                self.copy_and_hide(e["hexcode"], e["chars"])
                return True

        return False

    def _navigate_grid(self, keyval):
        """Move focus between emoji cells using the arrow keys."""
        buttons = self._get_emoji_buttons()
        if not buttons:
            return

        current = self.get_focus()
        try:
            index = buttons.index(current)
        except ValueError:
            index = -1

        columns = 6
        if keyval == Gdk.KEY_Left:
            new_index = index - 1 if index > 0 else len(buttons) - 1
        elif keyval == Gdk.KEY_Right:
            new_index = (index + 1) % len(buttons)
        elif keyval == Gdk.KEY_Up:
            new_index = index - columns if index - columns >= 0 else index
        elif keyval == Gdk.KEY_Down:
            new_index = index + columns if index + columns < len(buttons) else index

        if 0 <= new_index < len(buttons):
            buttons[new_index].grab_focus()

    def _get_emoji_buttons(self):
        """Collect emoji cell buttons from the currently visible view, in order."""
        buttons = []
        view = self.content_stack.get_visible_child_name()
        if view == "emoji":
            self._collect_emoji_buttons(self.emoji_box, buttons)
        elif view == "category":
            self._collect_emoji_buttons(self.category_box, buttons)
        return buttons

    def _collect_emoji_buttons(self, widget, buttons):
        """Recursively collect widgets carrying _emoji_data."""
        if widget is None:
            return
        if hasattr(widget, "_emoji_data"):
            buttons.append(widget)
        child = widget.get_first_child()
        while child is not None:
            self._collect_emoji_buttons(child, buttons)
            child = child.get_next_sibling()

    def _on_focus_notify(self, _window, _param):
        """Hide the panel when it loses focus (click-outside-to-close)."""
        if not self.has_focus():
            self.hide()

    def focus_search(self):
        self.search_entry.grab_focus()

    def copy_and_hide(self, hexcode, chars):
        self.get_clipboard().set(chars)
        emote_config.record_usage(hexcode)
        if emote_config.load_config().get("auto_paste"):
            self._request_paste()
        self.hide()

    def _request_paste(self):
        """Ask the compositor to paste into the focused window."""
        try:
            import subprocess

            subprocess.Popen(
                ["wtype", "-M", "ctrl", "v", "-m", "ctrl"],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
        except OSError:
            pass
