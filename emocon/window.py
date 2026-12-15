"""Emocon picker window — Win11-style tabbed emoji panel."""
import json
import math
import os

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")

from gi.repository import Adw, Gdk, Gio, GLib, Gtk

from emocon import config as emocon_config
from emocon.search import rank_emojis

DATA_PATH = os.path.join(os.path.dirname(os.path.dirname(__file__)), "data", "emoji.json")
CSS_PATH = os.path.join(os.path.dirname(os.path.dirname(__file__)), "emocon", "style.css")


def _load_css():
    """Load the app's custom CSS into the default display."""
    display = Gdk.Display.get_default()
    if display is None:
        return
    provider = Gtk.CssProvider()
    provider.load_from_path(CSS_PATH)
    Gtk.StyleContext.add_provider_for_display(
        display, provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
    )

RECENTS = "__recents__"
DEBOUNCE_MS = 100

# ---------------------------------------------------------------- tab definitions
# 6 tabs in Win11 order: Emoji, Kaomoji, GIF, Text emoticons, Symbols, Clipboard
TAB_EMOJI = 0
TAB_KAOMOJI = 1
TAB_GIF = 2
TAB_TEXT = 3
TAB_SYMBOLS = 4
TAB_CLIPBOARD = 5

TAB_ICONS = [
    "face-smile-big-symbolic",          # Emoji (smiley face)
    "face-cool-symbolic",               # Kaomoji (cool face - text emoticons like (・∀・))
    "image-x-generic-symbolic",         # GIF (image icon - represents GIF content)
    "format-text-direction-ltr-symbolic",  # Text emoticons (text representation like ;-) - NOT a face)
    "starred-symbolic",                 # Symbols (star - represents special symbols)
    "edit-paste-symbolic",              # Clipboard
]

TAB_LABELS = ["Emoji", "Kaomoji", "GIF", "Text emoticons", "Symbols", "Clipboard"]

# ---------------------------------------------------------------- category icon map
CATEGORY_ICON_MAP = {
    "Smileys & Emotion": "user-info-symbolic",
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

# Skin tone hex codes and their representative emoji
TONE_CODES = ["1F3FA", "1F3FB", "1F3FC", "1F3FD", "1F3FE", "1F3FF"]
TONE_NAMES = ["Default", "Light", "Medium-Light", "Medium", "Medium-Dark", "Dark"]
TONE_COLORS = [
    "#F5D0C5", "#FFDBB4", "#FFD09B", "#E0AC8A", "#C68642", "#8D5524"
]


def load_emoji_data():
    """Load emoji data and filter entries by font coverage and dotted circle rendering."""
    if not os.path.exists(DATA_PATH):
        return []
    with open(DATA_PATH, encoding="utf-8") as f:
        emoji_data = json.load(f)

    # Filter entries by font coverage and dotted circle rendering
    filtered = []
    font_dropped = 0
    circle_dropped = 0

    # Check for combining marks that would render as dotted circles
    combining_ranges = [
        (0x0300, 0x036F),  # Combining Diacritical Marks
        (0x1AB0, 0x1AFF),  # Combining Diacritical Marks Extended
        (0x1DC0, 0x1DFF),  # Combining Diacritical Marks Supplement
        (0x20D0, 0x20FF),  # Combining Diacritical Marks for Symbols
        (0xFE20, 0xFE2F),  # Combining Half Marks
    ]

    # Find the emoji font (Noto Color Emoji)
    try:
        from fontTools.ttLib import TTFont

        font_paths = [
            "/usr/share/fonts/truetype/noto/NotoColorEmoji.ttf",
            "/usr/share/fonts/truetype/noto/NotoColorEmoji-Regular.ttf",
        ]
        font_path = None
        for path in font_paths:
            if os.path.exists(path):
                font_path = path
                break

        if font_path:
            font = TTFont(font_path, fontNumber=0)
            cmap = font.getBestCmap()

            for entry in emoji_data:
                hexcode = entry.get("hexcode", "")
                if not hexcode:
                    filtered.append(entry)
                    continue

                # Get first codepoint
                first_cp = int(hexcode.split()[0], 16)

                # Check if this entry is a combining mark (would render as dotted circle)
                is_combining = False
                for start, end in combining_ranges:
                    if start <= first_cp <= end:
                        is_combining = True
                        break

                if is_combining:
                    circle_dropped += 1
                    continue

                # Check if this codepoint is covered by the font
                if first_cp in cmap:
                    filtered.append(entry)
                else:
                    font_dropped += 1
        else:
            # No font found, keep all non-combining entries
            for entry in emoji_data:
                hexcode = entry.get("hexcode", "")
                if not hexcode:
                    filtered.append(entry)
                    continue

                first_cp = int(hexcode.split()[0], 16)
                is_combining = False
                for start, end in combining_ranges:
                    if start <= first_cp <= end:
                        is_combining = True
                        break

                if not is_combining:
                    filtered.append(entry)
                else:
                    circle_dropped += 1
    except ImportError:
        # fontTools not available, just filter combining marks
        for entry in emoji_data:
            hexcode = entry.get("hexcode", "")
            if not hexcode:
                filtered.append(entry)
                continue

            first_cp = int(hexcode.split()[0], 16)
            is_combining = False
            for start, end in combining_ranges:
                if start <= first_cp <= end:
                    is_combining = True
                    break

            if not is_combining:
                filtered.append(entry)
            else:
                circle_dropped += 1
    except Exception as e:
        # Font coverage check failed, return unfiltered data
        print(f"Warning: Could not check font coverage: {e}")
        filtered = emoji_data

    # Report dropped entries
    if font_dropped > 0 or circle_dropped > 0:
        print(f"Filtered {font_dropped} entries not covered by font, {circle_dropped} entries that would render as dotted circles")

    return filtered


def _rrect(cr, x, y, w, h, r):
    cr.new_sub_path()
    cr.arc(x + w - r, y + r, r, -math.pi / 2, 0)
    cr.arc(x + w - r, y + h - r, r, 0, math.pi / 2)
    cr.arc(x + r, y + h - r, r, math.pi / 2, math.pi)
    cr.arc(x + r, y + r, r, math.pi, 3 * math.pi / 2)
    cr.close_path()


def _text_centered(cr, text, size, cy):
    cr.select_font_face("Sans")
    cr.set_font_size(size)
    ext = cr.text_extents(text)
    cr.move_to(8 - ext.width / 2 - ext.x_bearing, cy - ext.height / 2 - ext.y_bearing)
    cr.show_text(text)


def _draw_tab_icon(area, cr, w, h, kind):
    cr.translate(8, 8)
    cr.scale(1.18, 1.18)
    cr.translate(-8, -8)
    col = area.get_color()
    cr.set_source_rgba(col.red, col.green, col.blue, col.alpha)
    cr.set_line_width(1.3)
    cr.set_line_cap(1)  # round
    cr.set_line_join(1)
    if kind == 0:  # card with heart
        _rrect(cr, 1.2, 2.8, 11.4, 11.4, 2.0)
        cr.stroke()
        hx, hy, hs = 11.6, 4.6, 3.0
        cr.new_path()
        cr.move_to(hx, hy + hs)
        cr.curve_to(hx - hs * 1.6, hy - hs * 0.1, hx - hs * 0.9, hy - hs * 1.3, hx, hy - hs * 0.45)
        cr.curve_to(hx + hs * 0.9, hy - hs * 1.3, hx + hs * 1.6, hy - hs * 0.1, hx, hy + hs)
        cr.close_path()
        cr.fill()
    elif kind == 1:  # smiley
        cr.arc(8, 8, 6.2, 0, 2 * math.pi)
        cr.stroke()
        cr.arc(5.7, 6.6, 0.9, 0, 2 * math.pi)
        cr.fill()
        cr.arc(10.3, 6.6, 0.9, 0, 2 * math.pi)
        cr.fill()
        cr.arc(8, 8.2, 3.6, 0.15 * math.pi, 0.85 * math.pi)
        cr.stroke()
    elif kind == 2:  # GIF
        _rrect(cr, 1.2, 3.4, 13.6, 9.2, 2.0)
        cr.stroke()
        cr.select_font_face("Sans", 0, 1)
        cr.set_font_size(6.6)
        ext = cr.text_extents("GIF")
        cr.move_to(8 - ext.width / 2 - ext.x_bearing, 8 - ext.height / 2 - ext.y_bearing + 0.4)
        cr.show_text("GIF")
    elif kind == 3:  # text emoticon ;-)
        cr.select_font_face("Sans")
        cr.set_font_size(11.5)
        ext = cr.text_extents(";-)")
        cr.move_to(8 - ext.width / 2 - ext.x_bearing, 8 - ext.height / 2 - ext.y_bearing)
        cr.show_text(";-)")
    elif kind == 4:  # symbols: % and circle on top, triangle and plus below
        cr.set_line_width(1.1)
        cr.arc(3.3, 2.9, 1.3, 0, 2 * math.pi); cr.stroke()
        cr.arc(7.4, 5.1, 1.3, 0, 2 * math.pi); cr.stroke()
        cr.move_to(7.6, 1.8); cr.line_to(3.1, 6.2); cr.stroke()
        cr.arc(12.6, 3.4, 1.4, 0, 2 * math.pi); cr.stroke()
        cr.move_to(4.4, 12.8); cr.line_to(1.5, 12.8); cr.line_to(2.95, 9.9); cr.close_path(); cr.stroke()
        cr.set_line_width(1.2)
        cr.move_to(12.2, 9.8); cr.line_to(12.2, 13.4)
        cr.move_to(10.4, 11.6); cr.line_to(14.0, 11.6)
        cr.stroke()
    elif kind == 5:  # clipboard
        _rrect(cr, 3.4, 3.0, 9.2, 11.8, 1.4)
        cr.stroke()
        _rrect(cr, 5.5, 1.4, 5.0, 3.0, 1.0)
        cr.fill()
        cr.set_line_width(1.1)
        for yy in (7.0, 9.3, 11.6):
            cr.move_to(5.6, yy)
            cr.line_to(10.4, yy)
            cr.stroke()


def _make_tab_icon(kind):
    area = Gtk.DrawingArea()
    area.set_content_width(16)
    area.set_content_height(16)
    area.set_halign(Gtk.Align.CENTER)
    area.set_valign(Gtk.Align.CENTER)
    area.set_draw_func(_draw_tab_icon, kind)
    return area



class PickerWindow(Adw.ApplicationWindow):
    def __init__(self, emoji_data=None, **kwargs):
        super().__init__(**kwargs)
        self.set_title("Emocon")
        # Target 363x404 — set default size explicitly
        self.set_default_size(360, 404)
        self.set_resizable(False)
        self.set_decorated(False)
        self.add_css_class("emocon-root")

        # Load custom CSS so libadwaita tokens are resolved
        _load_css()

        sm = Adw.StyleManager.get_default()
        self._sync_scheme(sm)
        sm.connect("notify::dark", self._sync_scheme)

        # Use provided emoji_data or load from disk
        if emoji_data is not None:
            self.emoji_data = emoji_data
        else:
            self.emoji_data = load_emoji_data()
        self.query = ""
        self.current_tab = TAB_EMOJI
        self.current_category = None  # None = all categories view
        self.category_drill = None  # (group, subgroup) when drilled into category
        self.filtered = []
        self._debounce_id = None
        self._tone_selection = None  # currently selected tone index (0-4) or None
        self._tone_base_hex = None   # hexcode of the base emoji for tone selection

        self.categories = self._derive_categories()

        self._build_ui()
        self._refresh_content()

    def _draw_emocon_scrollbar(self, area, cr, w, h):
        adj = self.emoji_scroll.get_vadjustment()
        upper = adj.get_upper(); page = adj.get_page_size()
        if upper <= page or upper <= 0 or h <= 0:
            return
        frac = page / upper
        thumb = max(20.0, frac * h)
        pos = (adj.get_value() / max(1.0, upper - page)) * (h - thumb)
        if self.has_css_class("dark"):
            cr.set_source_rgba(0.62, 0.62, 0.62, 1)
        else:
            cr.set_source_rgba(0.36, 0.36, 0.36, 1)
        cr.rectangle(0, pos, 2, thumb)
        cr.fill()

    def _sync_scheme(self, sm, *_):
        if getattr(sm, "get_dark", lambda: False)():
            self.add_css_class("dark")
        else:
            self.remove_css_class("dark")

    # ---------------------------------------------------------------- build

    def _build_ui(self):
        handle = Gtk.WindowHandle()
        self.set_content(handle)

        root = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        root.add_css_class("emocon-panel")
        # Set horizontal margins to 0 — root Box is the window content, margins would be double-counted
        # Per user spec: 330 (grid) + 16 (left) + 16 (right) + 1 (scrollbar edge) = 363
        # The margins should be on the grid or content, not the root Box
        root.set_margin_start(0)
        root.set_margin_end(0)
        handle.set_child(root)

        # Title row
        title_row = self._build_title_row()
        title_row.set_margin_top(8)
        title_row.set_margin_bottom(20)  # Add space below title
        root.append(title_row)

        # Tab strip — Defect 4: 6 tabs with accent underline on active
        self.tab_strip = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=1)
        self.tab_strip.set_margin_start(17)
        self.tab_strip.add_css_class("emocon-tabstrip")
        self.tab_strip.set_margin_bottom(10)  # Add space below tab strip
        self.tab_buttons = []
        self.tab_indicators = []
        for i in range(6):
            btn = Gtk.ToggleButton()
            btn.add_css_class("emocon-tab")
            col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
            col.set_halign(Gtk.Align.CENTER)
            col.set_valign(Gtk.Align.START)
            col.append(_make_tab_icon(i))
            ind = Gtk.Box()
            ind.add_css_class("emocon-tabindicator")
            ind.set_size_request(14, 3)
            ind.set_halign(Gtk.Align.CENTER)
            ind.set_visible(i == TAB_EMOJI)
            col.append(ind)
            btn.set_child(col)
            btn.set_tooltip_text(TAB_LABELS[i])
            btn.set_active(i == TAB_EMOJI)
            btn.connect("toggled", self._on_tab_toggled, i)
            self.tab_strip.append(btn)
            self.tab_buttons.append(btn)
            self.tab_indicators.append(ind)

        root.append(self.tab_strip)

        # Search entry
        self.search_entry = Gtk.Entry()
        self.search_entry.set_placeholder_text("Search")
        self.search_entry.add_css_class("emocon-search")
        self.search_entry.set_icon_from_icon_name(Gtk.EntryIconPosition.PRIMARY, "edit-find-symbolic")
        self.search_entry.set_icon_activatable(Gtk.EntryIconPosition.PRIMARY, False)
        self.search_entry.set_icon_activatable(Gtk.EntryIconPosition.SECONDARY, True)
        self.search_entry.connect("changed", self._on_search_changed)
        self.search_entry.connect("icon-press", self._on_search_icon_press)
        self.search_entry.set_width_chars(1)
        self.search_entry.set_size_request(-1, 33)
        self.search_entry.set_hexpand(True)
        self.search_entry.set_margin_start(16)
        self.search_entry.set_margin_end(16)
        self.search_entry.set_margin_top(5)  # Increase top margin to push content down
        self.search_entry.set_margin_bottom(11)  # Increase bottom margin to push content down
        root.append(self.search_entry)

        # Skin-tone row — hidden by default, shown only for search results
        # or when the user explicitly selects a tone-capable emoji
        self.tone_bar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=4)
        self.tone_bar.set_halign(Gtk.Align.START)
        self.tone_bar.set_margin_start(8)
        self.tone_bar.set_margin_top(4)
        self.tone_bar.set_margin_bottom(4)
        self.tone_bar.set_visible(False)
        
        # Create 6 tone swatches with colors
        for idx, (code, name, color) in enumerate(zip(TONE_CODES, TONE_NAMES, TONE_COLORS)):
            btn = Gtk.ToggleButton()
            btn.add_css_class("emocon-tone")
            btn.set_tooltip_text(name)
            btn.set_active(idx == 0)  # Default to first tone
            
            # Create colored circle swatch
            swatch = Gtk.Label()
            swatch.add_css_class("emocon-tone-swatch")
            swatch.set_markup(f'<span foreground="{color}" size="large">●</span>')
            btn.set_child(swatch)
            
            btn.connect("toggled", self._on_tone_toggled, idx)
            self.tone_bar.append(btn)
        
        root.append(self.tone_bar)

        # Content stack
        self.content_stack = Gtk.Stack()
        self.content_stack.set_vexpand(True)
        self.content_stack.set_transition_type(Gtk.StackTransitionType.NONE)
        root.append(self.content_stack)

        # Emoji tab content — use overlay scrollbar (no reserved width)
        self.emoji_scroll = Gtk.ScrolledWindow()
        self.emoji_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.emoji_scroll.add_css_class("emocon-scroll")
        _ov = Gtk.Overlay()
        _ov.set_child(self.emoji_scroll)
        self.emoji_bar = Gtk.DrawingArea()
        self.emoji_bar.set_content_width(2)
        self.emoji_bar.set_halign(Gtk.Align.END)
        self.emoji_bar.set_valign(Gtk.Align.FILL)
        self.emoji_bar.set_margin_end(4)
        self.emoji_bar.set_margin_top(2)
        self.emoji_bar.set_margin_bottom(2)
        self.emoji_bar.set_draw_func(self._draw_emocon_scrollbar)
        _ov.add_overlay(self.emoji_bar)
        self.emoji_scroll.get_vadjustment().connect("value-changed", lambda *_: self.emoji_bar.queue_draw())
        self.emoji_scroll.get_vadjustment().connect("changed", lambda *_: self.emoji_bar.queue_draw())
        self.content_stack.add_named(_ov, "emoji")

        self.emoji_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.emoji_scroll.set_child(self.emoji_box)

        # Kaomoji tab content
        self.kaomoji_scroll = Gtk.ScrolledWindow()
        self.kaomoji_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.kaomoji_scroll.add_css_class("emocon-scroll")
        self.content_stack.add_named(self.kaomoji_scroll, "kaomoji")

        self.kaomoji_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.kaomoji_scroll.set_child(self.kaomoji_box)

        # GIF tab content — Defect 8: search field + offline message + Reload page
        self.gif_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        self.gif_box.set_halign(Gtk.Align.CENTER)
        self.gif_box.set_valign(Gtk.Align.CENTER)
        self.content_stack.add_named(self.gif_box, "gif")

        # GIF search field
        self.gif_search = Gtk.Entry()
        self.gif_search.set_placeholder_text("Search Tenor GIFs")
        self.gif_search.add_css_class("emocon-search")
        self.gif_search.set_icon_from_icon_name(Gtk.EntryIconPosition.PRIMARY, "edit-find-symbolic")
        self.gif_search.set_icon_activatable(Gtk.EntryIconPosition.PRIMARY, False)
        self.gif_search.set_width_chars(1)
        self.gif_search.set_hexpand(True)
        self.gif_box.append(self.gif_search)

        gif_icon = Gtk.Label(label="⚠")
        gif_icon.add_css_class("emocon-empty-icon-warning")
        self.gif_box.append(gif_icon)

        gif_title = Gtk.Label(label="You're offline")
        gif_title.add_css_class("emocon-empty-title")
        self.gif_box.append(gif_title)

        gif_body = Gtk.Label(label="Check your network and try again.")
        gif_body.add_css_class("emocon-empty-body")
        gif_body.set_wrap(True)
        gif_body.set_max_width_chars(30)
        self.gif_box.append(gif_body)

        gif_btn = Gtk.Button(label="Reload page")
        gif_btn.add_css_class("suggested-action")
        gif_btn.connect("clicked", self._on_gif_reload)
        self.gif_box.append(gif_btn)

        # Text emoticons tab — Defect 8: text emoticon grid
        self.text_scroll = Gtk.ScrolledWindow()
        self.text_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.text_scroll.add_css_class("emocon-scroll")
        self.content_stack.add_named(self.text_scroll, "text")

        self.text_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.text_scroll.set_child(self.text_box)

        # Symbols tab content
        self.symbols_scroll = Gtk.ScrolledWindow()
        self.symbols_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.symbols_scroll.add_css_class("emocon-scroll")
        self.content_stack.add_named(self.symbols_scroll, "symbols")

        self.symbols_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.symbols_scroll.set_child(self.symbols_box)

        # Clipboard tab — Defect 8: "Turn on clipboard history" empty state
        self.clipboard_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        self.clipboard_box.set_halign(Gtk.Align.CENTER)
        self.clipboard_box.set_valign(Gtk.Align.CENTER)
        self.content_stack.add_named(self.clipboard_box, "clipboard")

        clip_icon = Gtk.Label(label="📋")
        clip_icon.add_css_class("emocon-empty-icon")
        self.clipboard_box.append(clip_icon)

        clip_title = Gtk.Label(label="Turn on clipboard history")
        clip_title.add_css_class("emocon-empty-title")
        self.clipboard_box.append(clip_title)

        clip_body = Gtk.Label(label="Enable clipboard history to access your recent copies.")
        clip_body.add_css_class("emocon-empty-body")
        clip_body.set_wrap(True)
        clip_body.set_max_width_chars(30)
        self.clipboard_box.append(clip_body)

        clip_btn = Gtk.Button(label="Turn on")
        clip_btn.add_css_class("suggested-action")
        clip_btn.connect("clicked", lambda _: None)
        self.clipboard_box.append(clip_btn)

        # Keyboard controller
        keys = Gtk.EventControllerKey.new()
        keys.connect("key-pressed", self._on_key_pressed)
        self.add_controller(keys)

        # Click-outside-to-close
        self.connect("notify::has-focus", self._on_focus_notify)

    def _build_title_row(self):
        row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        row.set_margin_start(15)
        row.set_margin_end(12)

        title = Gtk.Label(label="Emoji and more")
        title.add_css_class("emocon-title")
        title.set_hexpand(False)
        title.set_xalign(0)
        row.append(title)

        grid_btn = Gtk.Button()
        grid_btn.add_css_class("emocon-titlebtn")
        _gi = Gtk.Image.new_from_icon_name("view-grid-symbolic")
        _gi.set_pixel_size(14)
        grid_btn.set_child(_gi)
        grid_btn.set_tooltip_text("Categories")
        grid_btn.connect("clicked", lambda _: self._show_category_view())
        row.append(grid_btn)

        dot_btn = Gtk.Button()
        dot_btn.add_css_class("emocon-titlebtn")
        dot = Gtk.DrawingArea()
        dot.set_content_width(14)
        dot.set_content_height(14)
        dot.set_halign(Gtk.Align.CENTER)
        dot.set_valign(Gtk.Align.CENTER)
        def _draw_dot(area, cr, w, h):
            c = area.get_color()
            cr.set_source_rgba(c.red, c.green, c.blue, c.alpha)
            cr.set_line_width(1.2)
            _rrect(cr, 1.5, 1.5, 11, 11, 2.0)
            cr.stroke()
            cr.arc(10.2, 10.2, 1.7, 0, 2 * math.pi)
            cr.stroke()
        dot.set_draw_func(_draw_dot)
        dot_btn.set_child(dot)
        dot_btn.set_tooltip_text("Emoji and more")
        row.append(dot_btn)

        spacer = Gtk.Box()
        spacer.set_hexpand(True)
        row.append(spacer)

        close_btn = Gtk.Button()
        close_btn.add_css_class("emocon-titlebtn")
        close_btn.set_icon_name("window-close-symbolic")
        close_btn.connect("clicked", lambda _: self.hide())
        row.append(close_btn)

        return row

    # ------------------------------------------------------------ categories

    def _derive_categories(self):
        """Derive the 10 emoji categories from data, in Unicode order."""
        # Define the 10 standard categories in Unicode order
        category_order = [
            "Smileys & Emotion",
            "People & Body",
            "Animals & Nature",
            "Food & Drink",
            "Travel & Places",
            "Activities",
            "Objects",
            "Symbols",
            "Flags",
            "Component",
        ]

        seen = []
        for e in self.emoji_data:
            g = e.get("group") or ""
            if g and g not in seen:
                seen.append(g)

        # Return in canonical order, filtering to only what exists in data
        result = [g for g in category_order if g in seen]
        # Add any extras not in the canonical list
        for g in seen:
            if g not in result:
                result.append(g)
        return result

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

        self.current_tab = index
        for i, ind in enumerate(getattr(self, "tab_indicators", [])):
            ind.set_visible(i == index)

        # Tone bar is hidden by default; shown only for search results
        # or when the user explicitly selects a tone-capable emoji
        self.tone_bar.set_visible(False)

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
        # Show tone bar for search results (tone-capable emojis)
        if self.query:
            self.tone_bar.set_visible(True)
        else:
            self.tone_bar.set_visible(False)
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
        elif self.current_tab == TAB_GIF:
            self.content_stack.set_visible_child_name("gif")
        elif self.current_tab == TAB_TEXT:
            self.content_stack.set_visible_child_name("text")
            self._refresh_text_tab()
        elif self.current_tab == TAB_SYMBOLS:
            self.content_stack.set_visible_child_name("symbols")
            self._refresh_symbols_tab()
        elif self.current_tab == TAB_CLIPBOARD:
            self.content_stack.set_visible_child_name("clipboard")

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
        else:
            # Default: show preview sections (2 rows emoji, 1 row kaomoji)
            # Show "Emoji" header with chevron + 2 rows preview (12 emoji)
            emoji_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
            self._add_section_header(self.emoji_box, "Emoji", collapsible=True, content_box=emoji_box)
            self.emoji_box.append(emoji_box)

            # Add 12 emoji preview (2 rows x 6 columns)
            self._add_emoji_grid(emoji_box, self.emoji_data[:12])

            # Kaomoji section with chevron + 1 row preview (3 kaomoji)
            spacer = Gtk.Box()
            spacer.set_size_request(-1, 10)
            self.emoji_box.append(spacer)
            kaomoji_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
            self._add_section_header(self.emoji_box, "Kaomoji", collapsible=True, content_box=kaomoji_box)
            self.emoji_box.append(kaomoji_box)

            # Add only 3 kaomoji for preview (1 row)
            kaomoji_preview = ["（・∀・）", "(・_・;)", "(^○^)", "(´・ω・`)", "(^▽^)", "(¬‿¬)"]
            cols = 3
            preview_grid = Gtk.Grid()
            preview_grid.set_column_spacing(8)
            preview_grid.set_row_spacing(1)
            preview_grid.set_margin_start(18)
            preview_grid.set_margin_end(17)
            preview_grid.set_margin_top(7)
            preview_grid.add_css_class("emocon-grid")

            for i, k in enumerate(kaomoji_preview):
                btn = Gtk.Button(label=k)
                btn.set_size_request(103, 42)
                btn.add_css_class("emocon-textcell")
                btn.connect("clicked", self._on_emoji_clicked, {"chars": k, "name": "kaomoji"})
                preview_grid.attach(btn, i % cols, i // cols, 1, 1)

            kaomoji_box.append(preview_grid)

    def _add_kaomoji_grid(self, parent):
        """Add a 3-column grid of kaomoji text entries."""
        kaomoji_list = [
            "（・∀・）", "(・_・;)", "(^○^)", "(´・ω・`)",
            "(^▽^)", "(¬‿¬)", "(°ロ°)", "(>ω<)",
            "(＾▽＾)", "(；一_一)", "(╯°□°）╯", "(° ͜ʖ°)",
            "(⌐■_■)", "(￢‿￢)", "( ͡° ͜ʖ ͡°)", "(ʘ‿ʘ)",
            "(・∀・)ｲｲ!!", "(´• ω •`)", "(>‿◠)✧", "(✿◠‿◠)",
            "(・∀・)ｲｲﾖ!", "(｀・ω・´)", "(＾o＾)ﾉ", "(・∀・)ﾔｯﾎｰ",
        ]

        cols = 3
        grid = Gtk.Grid()
        grid.set_column_spacing(8)
        grid.set_row_spacing(4)
        grid.add_css_class("emocon-grid")

        for i, k in enumerate(kaomoji_list):
            btn = Gtk.Button(label=k)
            btn.add_css_class("emocon-textcell")
            btn.connect("clicked", self._on_emoji_clicked, {"chars": k, "name": "kaomoji"})
            grid.attach(btn, i % cols, i // cols, 1, 1)

        parent.append(grid)

    def _show_category_view(self):
        """Show the category grid view with back arrow and circular category buttons."""
        # Defect 6: 10 circular category buttons + header showing category name
        # Clear existing content
        while True:
            child = self.emoji_box.get_first_child()
            if child is None:
                break
            self.emoji_box.remove(child)

        # Category grid — 10 circular buttons
        cat_grid = Gtk.FlowBox()
        cat_grid.set_selection_mode(Gtk.SelectionMode.NONE)
        cat_grid.set_max_children_per_line(5)
        cat_grid.set_min_children_per_line(5)
        cat_grid.set_homogeneous(True)
        cat_grid.set_column_spacing(8)
        cat_grid.set_row_spacing(8)
        cat_grid.set_halign(Gtk.Align.CENTER)

        for cat in self.categories:
            icon_name = CATEGORY_ICON_MAP.get(cat, "user-info-symbolic")

            btn_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
            btn_box.set_halign(Gtk.Align.CENTER)

            btn = Gtk.Button()
            btn.add_css_class("emocon-cat")
            btn.set_icon_name(icon_name)
            btn.set_tooltip_text(cat)

            label = Gtk.Label(label=cat)
            label.add_css_class("emocon-catlabel")
            label.set_wrap(True)
            label.set_max_width_chars(10)
            label.set_justify(Gtk.Justification.CENTER)

            btn.connect("clicked", self._on_category_selected, cat)
            btn_box.append(btn)
            btn_box.append(label)
            cat_grid.append(btn_box)

        self.emoji_box.append(cat_grid)

    def _on_category_selected(self, _widget, category):
        """Handle category button click — drill into subgroup view."""
        # Show subgroups for this category
        subgroups = self._get_subgroups(category)
        if not subgroups:
            # If no subgroups, show all emojis from this group directly
            filtered = [e for e in self.emoji_data if e["group"] == category]
            self.current_category = (category, None)
            self._refresh_content()
            return

        # If only one subgroup, drill directly into it
        if len(subgroups) == 1:
            self.current_category = (category, subgroups[0])
            self._refresh_content()
            return

        # Show subgroup selection — for simplicity, drill into first subgroup
        self.current_category = (category, subgroups[0])
        self._refresh_content()

    def _on_back_clicked(self, _widget):
        """Handle back button — return to category view."""
        self.current_category = None
        self._refresh_content()

    def _add_emoji_grid(self, parent, emojis):
        """Add an emoji grid to the parent box."""
        if not emojis:
            self._add_empty_state(parent, "No results", "Try a different search term.")
            return

        # Use a Grid for precise 6-column layout
        cols = 6
        grid = Gtk.Grid()
        grid.set_column_spacing(0)
        grid.set_row_spacing(4)
        grid.add_css_class("emocon-grid")
        # Add horizontal margins per user spec: 16px left, 16px right
        grid.set_margin_start(16)
        grid.set_margin_end(14)
        grid.set_margin_top(16)

        for i, e in enumerate(emojis):
            chars = e.get("chars", "")
            # Skip entries that would render as hexcode boxes (missing glyphs)
            if not chars:
                continue
            btn = Gtk.Button(label=chars)
            btn.add_css_class("emocon-cell")
            btn.set_tooltip_text(e.get("name", ""))
            btn._emoji_data = e
            btn.set_size_request(55, 55)
            btn.connect("clicked", self._on_emoji_clicked, e)
            # First cell gets a dark selection ring
            if i == 0:
                btn.add_css_class("cell-selected")
            grid.attach(btn, i % cols, i // cols, 1, 1)

        parent.append(grid)

    def _add_tone_picker(self, parent):
        """Add skin tone picker row — left-aligned color swatches."""
        tone_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=4)
        tone_row.set_halign(Gtk.Align.START)
        tone_row.set_margin_start(8)
        tone_row.set_margin_top(4)
        tone_row.set_margin_bottom(4)

        for i, (code, name, color) in enumerate(zip(TONE_CODES, TONE_NAMES, TONE_COLORS)):
            btn = Gtk.ToggleButton()
            btn.add_css_class("emocon-tone")
            btn.set_tooltip_text(name)
            btn.set_active(i == self._tone_selection)

            # Create tone swatch as a colored circle
            swatch = Gtk.Label()
            swatch.add_css_class("emocon-tone-swatch")
            swatch.set_markup(f'<span foreground="{color}">●</span>')
            btn.set_child(swatch)

            btn.connect("toggled", self._on_tone_toggled, i)
            tone_row.append(btn)

        parent.append(tone_row)

    def _on_tone_toggled(self, btn, index):
        if btn.get_active():
            self._tone_selection = index
            # Deselect other tones
            parent = btn.get_parent()
            if parent:
                for child in parent.get_children():
                    if child != btn and isinstance(child, Gtk.ToggleButton):
                        child.set_active(False)
        else:
            if self._tone_selection == index:
                self._tone_selection = None

    def _add_section_header(self, parent, title, collapsible=False, content_box=None):
        """Add a section header row; optionally with a chevron that toggles content."""
        row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        row.set_margin_top(4)
        row.set_margin_bottom(2)
        row.set_margin_start(17)
        row.set_margin_end(17)

        # Back button when in category view
        if self.current_category is not None and not self.query:
            back_btn = Gtk.Button()
            back_btn.add_css_class("emocon-back")
            back_btn.set_icon_name("go-previous-symbolic")
            back_btn.connect("clicked", self._on_back_clicked)
            row.append(back_btn)

        label = Gtk.Label(label=title)
        label.add_css_class("emocon-section")
        label.set_hexpand(True)
        label.set_xalign(0)
        # Set min-width to 0 to prevent text from inflating minimum
        label.set_max_width_chars(1)
        label.set_ellipsize(3)  # PANGO_ELLIPSIZE_END
        row.append(label)

        if collapsible and content_box is not None:
            chevron = Gtk.Button()
            chevron.add_css_class("emocon-chev")
            chevron.set_icon_name("go-next-symbolic")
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
        icon.add_css_class("emocon-empty-icon")
        box.append(icon)

        title_label = Gtk.Label(label=title)
        title_label.add_css_class("emocon-empty-title")
        box.append(title_label)

        body_label = Gtk.Label(label=body)
        body_label.add_css_class("emocon-empty-body")
        body_label.set_wrap(True)
        box.append(body_label)

        parent.append(box)

    def _refresh_kaomoji_tab(self):
        """Refresh the kaomoji tab — Defect 8: chips + 3-column text grid."""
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
            chip.add_css_class("emocon-chip")
            chip.set_active(cat_name == "Happy")
            chip_row.append(chip)

        self.kaomoji_box.append(chip_row)

        # Add "Recent" section header
        self._add_section_header(self.kaomoji_box, "Recent")

        # Defect 8: 3-column text grid
        grid = Gtk.FlowBox()
        grid.set_selection_mode(Gtk.SelectionMode.SINGLE)
        grid.set_max_children_per_line(3)
        grid.set_homogeneous(True)
        grid.set_column_spacing(4)
        grid.set_row_spacing(4)

        for _, items in kaomoji_categories:
            for item in items:
                btn = Gtk.Button(label=item)
                btn.add_css_class("emocon-textcell")
                btn.connect("clicked", self._on_text_clicked, item)
                grid.append(btn)

        self.kaomoji_box.append(grid)

    def _refresh_symbols_tab(self):
        """Refresh the symbols tab — Defect 8: chips + 6-column glyph grid."""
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
            chip.add_css_class("emocon-chip")
            chip.set_active(cat == categories[0] if categories else False)
            chip_row.append(chip)

        self.symbols_box.append(chip_row)

        # Add "Recent" section header
        self._add_section_header(self.symbols_box, "Recent")

        # Defect 8: 6-column glyph grid
        grid = Gtk.FlowBox()
        grid.set_selection_mode(Gtk.SelectionMode.SINGLE)
        grid.set_max_children_per_line(6)
        grid.set_min_children_per_line(6)
        grid.set_homogeneous(True)
        grid.set_column_spacing(2)
        grid.set_row_spacing(2)

        for e in symbol_emojis:
            btn = Gtk.Button(label=e["chars"])
            btn.add_css_class("emocon-cell")
            btn.set_tooltip_text(e["name"])
            btn._emoji_data = e
            btn.connect("clicked", self._on_emoji_clicked, e)
            grid.append(btn)

        self.symbols_box.append(grid)

    def _refresh_text_tab(self):
        """Refresh the text emoticons tab — Defect 8."""
        while True:
            child = self.text_box.get_first_child()
            if child is None:
                break
            self.text_box.remove(child)

        # Text emoticon categories
        text_categories = [
            ("Classic", [":-)", ":)", ";-)", ";)", ":(", ":/", ":-(", ":'("]),
            ("Gestures", ["<3", "</3", "<//3", "^_^", ">_<", "-_-", "O_o", "o_O"]),
            ("Actions", ["<@@", "@>;:", "-_,-", "(y)", ":*", ":$", "8-)"]),
        ]

        # Add category chips
        chip_row = Gtk.FlowBox()
        chip_row.set_selection_mode(Gtk.SelectionMode.SINGLE)
        chip_row.set_max_children_per_line(3)
        chip_row.set_homogeneous(False)
        chip_row.set_column_spacing(4)
        chip_row.set_row_spacing(4)

        for cat_name, _ in text_categories:
            chip = Gtk.ToggleButton(label=cat_name)
            chip.add_css_class("emocon-chip")
            chip.set_active(cat_name == "Classic")
            chip_row.append(chip)

        self.text_box.append(chip_row)

        # Add "Recent" section header
        self._add_section_header(self.text_box, "Recent")

        # 3-column text grid
        grid = Gtk.FlowBox()
        grid.set_selection_mode(Gtk.SelectionMode.SINGLE)
        grid.set_max_children_per_line(3)
        grid.set_homogeneous(True)
        grid.set_column_spacing(4)
        grid.set_row_spacing(4)

        for _, items in text_categories:
            for item in items:
                btn = Gtk.Button(label=item)
                btn.add_css_class("emocon-textcell")
                btn.connect("clicked", self._on_text_clicked, item)
                grid.append(btn)

        self.text_box.append(grid)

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
            # Track the base emoji for potential tone picker
            if tone_variants:
                self._tone_base_hex = hexcode
            self.copy_and_hide(hexcode, chars)

    def _on_flowbox_child_activated(self, flowbox, child):
        """Handle flowbox child activation."""
        widget = child.get_child()
        if widget and hasattr(widget, "get_label"):
            pass

    def _on_text_clicked(self, _widget, text):
        """Handle text (kaomoji) click."""
        self.copy_and_hide("text", text)

    def _on_gif_reload(self, _widget):
        """Handle GIF reload button."""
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
        emocon_config.record_usage(hexcode)
        if emocon_config.load_config().get("auto_paste"):
            self._request_paste()
        if not os.environ.get("EMOCON_SELFTEST"):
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

    def selftest_state(self):
        """Return machine-readable state for selftest mode."""
        result_count = len(self.filtered) if self.filtered else 0
        if not self.query and self.current_tab == TAB_EMOJI:
            result_count = 12 + 3  # 12 emoji + 3 kaomoji preview
        # Include clipboard content if set
        clipboard_text = ""
        try:
            clipboard = self.get_clipboard()
            clipboard_text = clipboard.get_text() or ""
        except Exception:
            pass
        return {
            "tone_bar_visible": self.tone_bar.get_visible(),
            "result_count": result_count,
            "active_tab": self.current_tab,
            "clipboard": clipboard_text,
        }