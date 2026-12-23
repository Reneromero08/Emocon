"""Emocon picker window — functional 1:1 replica of the Windows 11 emoji panel."""
import json
import math
import os
import time
if os.environ.get("DISPLAY"):
    os.environ.setdefault("GDK_BACKEND", "x11")

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")

from gi.repository import Adw, Gdk, Gio, GLib, Gtk

from emocon import config as emocon_config
from emocon import x11util
from emocon.search import base_emojis, is_tone_variant, search_emojis

ROOT_DIR = os.path.dirname(os.path.dirname(__file__))
DATA_PATH = os.path.join(ROOT_DIR, "data", "emoji.json")
PANELS_PATH = os.path.join(ROOT_DIR, "data", "windows_panels.json")
CSS_PATH = os.path.join(ROOT_DIR, "emocon", "style.css")

DEBOUNCE_MS = 100
SKIN_TONE_TOKENS = ["1F3FB", "1F3FC", "1F3FD", "1F3FE", "1F3FF"]
TONE_COLORS = [
    (255, 200, 61), (247, 215, 196), (216, 176, 148),
    (187, 145, 103), (142, 86, 46), (97, 61, 48),
]
TONE_NAMES = ["Default", "Light", "Medium-Light", "Medium", "Medium-Dark", "Dark"]

PAGE_ORDER = ["home", "emoji", "gif", "kaomoji", "symbols", "clipboard"]
PAGE_TAB_INDEX = {p: i for i, p in enumerate(PAGE_ORDER)}
TAB_LABELS = ["Home", "Emoji", "GIF", "Kaomoji", "Symbols", "Clipboard"]
TONE_TOKENS_SET = set(SKIN_TONE_TOKENS)


def _load_css():
    display = Gdk.Display.get_default()
    if display is None:
        return
    provider = Gtk.CssProvider()
    provider.load_from_path(CSS_PATH)
    Gtk.StyleContext.add_provider_for_display(
        display, provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
    )


def _load_panels():
    try:
        with open(PANELS_PATH, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, json.JSONDecodeError):
        return {}


def load_emoji_data():
    """Load emoji data and filter entries by font coverage / combining marks."""
    if not os.path.exists(DATA_PATH):
        return []
    with open(DATA_PATH, encoding="utf-8") as f:
        emoji_data = json.load(f)

    combining_ranges = [
        (0x0300, 0x036F), (0x1AB0, 0x1AFF), (0x1DC0, 0x1DFF),
        (0x20D0, 0x20FF), (0xFE20, 0xFE2F),
    ]

    def is_combining(first_cp):
        for start, end in combining_ranges:
            if start <= first_cp <= end:
                return True
        return False

    try:
        from fontTools.ttLib import TTFont

        font_paths = [
            "/usr/share/fonts/truetype/noto/NotoColorEmoji.ttf",
            "/usr/share/fonts/truetype/noto/NotoColorEmoji-Regular.ttf",
        ]
        font_path = next((p for p in font_paths if os.path.exists(p)), None)
        if font_path:
            font = TTFont(font_path, fontNumber=0)
            cmap = font.getBestCmap()
            filtered = []
            for entry in emoji_data:
                hexcode = entry.get("hexcode", "")
                if not hexcode:
                    filtered.append(entry)
                    continue
                first_cp = int(hexcode.split()[0], 16)
                if is_combining(first_cp):
                    continue
                if first_cp in cmap:
                    filtered.append(entry)
            return filtered
    except Exception:
        pass

    filtered = []
    for entry in emoji_data:
        hexcode = entry.get("hexcode", "")
        if not hexcode:
            filtered.append(entry)
            continue
        first_cp = int(hexcode.split()[0], 16)
        if not is_combining(first_cp):
            filtered.append(entry)
    return filtered


# --------------------------------------------------------------- cairo icons

def _rrect(cr, x, y, w, h, r):
    cr.new_sub_path()
    cr.arc(x + w - r, y + r, r, -math.pi / 2, 0)
    cr.arc(x + w - r, y + h - r, r, 0, math.pi / 2)
    cr.arc(x + r, y + h - r, r, math.pi / 2, math.pi)
    cr.arc(x + r, y + r, r, math.pi, 3 * math.pi / 2)
    cr.close_path()


def _draw_tab_icon(area, cr, w, h, kind):
    cr.translate(8, 8)
    cr.scale(1.06, 1.06)
    cr.translate(-8, -8)
    col = area.get_color()
    cr.set_source_rgba(col.red, col.green, col.blue, col.alpha)
    cr.set_line_width(1.2)
    cr.set_line_cap(1)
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
    elif kind == 1:  # face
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
    elif kind == 4:  # symbols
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


def _draw_tool_icon(area, cr, w, h, kind):
    col = area.get_color()
    cr.set_source_rgba(col.red, col.green, col.blue, col.alpha)
    cr.set_line_width(1.25)
    cr.set_line_cap(1)
    cr.set_line_join(1)
    if kind == "back":
        cr.move_to(12.5, 8); cr.line_to(3.5, 8); cr.stroke()
        cr.move_to(7.5, 4); cr.line_to(3.5, 8); cr.line_to(7.5, 12); cr.stroke()
    elif kind == "clock":
        cr.arc(8, 8, 6.0, 0, 2 * math.pi); cr.stroke()
        cr.move_to(8, 4.6); cr.line_to(8, 8.2); cr.line_to(10.6, 9.8); cr.stroke()
    elif kind == "face":
        cr.arc(8, 8, 6.0, 0, 2 * math.pi); cr.stroke()
        cr.arc(5.8, 6.7, 0.85, 0, 2 * math.pi); cr.fill()
        cr.arc(10.2, 6.7, 0.85, 0, 2 * math.pi); cr.fill()
        cr.arc(8, 8.2, 3.4, 0.15 * math.pi, 0.85 * math.pi); cr.stroke()
    elif kind == "people":
        cr.arc(5.7, 6.2, 2.0, 0, 2 * math.pi); cr.stroke()
        cr.arc(10.4, 6.2, 2.0, 0, 2 * math.pi); cr.stroke()
        cr.arc(5.7, 13.0, 3.4, 1.15 * math.pi, 1.85 * math.pi); cr.stroke()
        cr.arc(10.4, 13.0, 3.4, 1.15 * math.pi, 1.85 * math.pi); cr.stroke()
    elif kind == "celebration":
        _rrect(cr, 3.1, 7.4, 9.8, 6.0, 1.0); cr.stroke()
        cr.move_to(8, 7.4); cr.line_to(8, 13.4); cr.stroke()
        cr.arc(6.2, 5.2, 1.5, 0, 2 * math.pi); cr.stroke()
        cr.arc(9.8, 5.2, 1.5, 0, 2 * math.pi); cr.stroke()
    elif kind == "food":
        cr.move_to(2.0, 13.2); cr.line_to(13.6, 13.2); cr.line_to(8.0, 3.0); cr.close_path(); cr.stroke()
        for cx, cy in ((7.2, 9.0), (9.2, 11.0), (9.5, 8.0)):
            cr.arc(cx, cy, 0.9, 0, 2 * math.pi); cr.fill()
    elif kind == "transport":
        _rrect(cr, 2.0, 6.0, 12.0, 5.8, 1.6); cr.stroke()
        cr.move_to(4.4, 6.0); cr.line_to(6.2, 3.4); cr.line_to(10.0, 3.4); cr.line_to(11.8, 6.0); cr.stroke()
        cr.arc(4.6, 12.3, 1.25, 0, 2 * math.pi); cr.fill()
        cr.arc(11.4, 12.3, 1.25, 0, 2 * math.pi); cr.fill()
    elif kind == "symbol":
        hx, hy, hs = 8.0, 9.0, 4.6
        cr.new_path()
        cr.move_to(hx, hy + hs * 0.85)
        cr.curve_to(hx - hs * 1.5, hy - hs * 0.15, hx - hs * 0.9, hy - hs * 1.2, hx, hy - hs * 0.4)
        cr.curve_to(hx + hs * 0.9, hy - hs * 1.2, hx + hs * 1.5, hy - hs * 0.15, hx, hy + hs * 0.85)
        cr.close_path()
        cr.stroke()
    elif kind == "gifarrow":
        cr.move_to(2.0, 11.8); cr.line_to(5.8, 7.6); cr.line_to(8.6, 9.8); cr.line_to(13.6, 4.2); cr.stroke()
        cr.move_to(10.2, 4.2); cr.line_to(13.6, 4.2); cr.line_to(13.6, 7.6); cr.stroke()
    elif kind == "leftchev":
        cr.move_to(10.0, 4.0); cr.line_to(6.0, 8.0); cr.line_to(10.0, 12.0); cr.stroke()
    elif kind == "rightchev":
        cr.move_to(6.0, 4.0); cr.line_to(10.0, 8.0); cr.line_to(6.0, 12.0); cr.stroke()
    elif kind == "menu":
        for cx in (4.0, 8.0, 12.0):
            cr.arc(cx, 8.0, 1.05, 0, 2 * math.pi); cr.fill()
    elif kind == "pin":
        cr.move_to(5.0, 10.5); cr.line_to(10.8, 4.7); cr.stroke()
        cr.move_to(9.5, 3.4); cr.line_to(12.6, 6.5); cr.stroke()
        cr.move_to(4.5, 9.2); cr.line_to(6.8, 11.5); cr.stroke()


def _make_tool_icon(kind):
    area = Gtk.DrawingArea()
    area.set_content_width(16)
    area.set_content_height(16)
    area.set_halign(Gtk.Align.CENTER)
    area.set_valign(Gtk.Align.CENTER)
    area.set_draw_func(_draw_tool_icon, kind)
    return area


CATEGORY_TOOL_ICONS = {
    "Recent": "clock",
    "Smiley faces and animals": "face",
    "People": "people",
    "Celebrations and objects": "celebration",
    "Food and plants": "food",
    "Transportation and places": "transport",
    "Symbols": "symbol",
}


def _draw_swatch(area, cr, w, h, data):
    color, selected = data
    r, g, b = color
    cr.arc(11, 11, 7.4, 0, 2 * math.pi)
    cr.set_source_rgb(r / 255.0, g / 255.0, b / 255.0)
    cr.fill()
    if selected:
        cr.arc(11, 11, 9.0, 0, 2 * math.pi)
        cr.set_source_rgb(0, 103 / 255.0, 192 / 255.0)
        cr.set_line_width(2.0)
        cr.stroke()


def _draw_clipboard_icon(area, cr, w, h, data):
    dark = data
    fg = (0.85, 0.85, 0.85) if dark else (0.25, 0.25, 0.25)
    cr.set_source_rgb(*fg)
    cr.set_line_width(1.5)
    cr.set_line_join(1)
    _rrect(cr, 3.0, 8.0, 32.0, 42.0, 4.0)
    cr.stroke()
    _rrect(cr, 12.0, 3.0, 14.0, 9.0, 2.0)
    cr.set_source_rgb(0.18, 0.18, 0.18) if dark else cr.set_source_rgb(0.92, 0.92, 0.92)
    cr.fill_preserve()
    cr.set_source_rgb(*fg)
    cr.stroke()
    cr.arc(14.0, 25.0, 1.7, 0, 2 * math.pi); cr.fill()
    cr.arc(24.0, 25.0, 1.7, 0, 2 * math.pi); cr.fill()
    cr.arc(19.0, 27.0, 6.5, 0.15 * math.pi, 0.85 * math.pi); cr.stroke()


class PickerWindow(Adw.ApplicationWindow):
    def __init__(self, emoji_data=None, **kwargs):
        super().__init__(**kwargs)
        self.set_title("Emocon")

        self.panels = _load_panels()
        size = self.panels.get("panel_size", [360, 400])
        self.set_default_size(int(size[0]), int(size[1]))
        self.set_resizable(False)
        self.set_decorated(False)
        self.add_css_class("emocon-root")
        _load_css()

        sm = Adw.StyleManager.get_default()
        self._sync_scheme(sm)
        sm.connect("notify::dark", self._sync_scheme)

        self.all_emoji = emoji_data if emoji_data is not None else load_emoji_data()
        self.by_hex = {e["hexcode"]: e for e in self.all_emoji}
        self.base_emojis = base_emojis(self.all_emoji)
        self.by_chars_base = {}
        for e in self.base_emojis:
            self.by_chars_base.setdefault(e["chars"], e)
        self.by_chars_all = {}
        for e in self.all_emoji:
            self.by_chars_all.setdefault(e["chars"], e)

        self.tone_variants = {}
        for e in self.all_emoji:
            toks = e["hexcode"].split()
            tones = [t for t in toks if t in TONE_TOKENS_SET]
            if len(tones) == 1 and tones[0] in SKIN_TONE_TOKENS:
                base_hex = " ".join(t for t in toks if t not in TONE_TOKENS_SET)
                if base_hex in self.by_hex:
                    idx = SKIN_TONE_TOKENS.index(tones[0]) + 1
                    self.tone_variants.setdefault(base_hex, {})[idx] = e

        self.emoji_categories = self._build_emoji_categories()

        cfg = emocon_config.load_config()
        self._auto_paste = False
        self.tone_index = max(0, min(5, int(cfg.get("tone_index", 0) or 0)))
        self.clipboard_history_enabled = bool(cfg.get("clipboard_history_enabled", False))
        self.clipboard_items = list(cfg.get("clipboard_items", []) or [])
        self.clipboard_pinned = [t for t in (cfg.get("clipboard_pinned", []) or []) if t in self.clipboard_items]
        self._clipboard_poll_id = None
        self._last_clipboard_text = None

        def _default_hex(chars_list):
            out = []
            for c in chars_list:
                e = self.by_chars_base.get(c) or self.by_chars_all.get(c)
                if e is not None and e["hexcode"] not in out:
                    out.append(e["hexcode"])
            return out

        self.emoji_recent_default = _default_hex(self.panels.get("emoji_recent_default_chars", []))
        saved_emoji = [h for h in cfg.get("emoji_recent", []) if h in self.by_hex]
        self.emoji_recent = saved_emoji if saved_emoji else list(self.emoji_recent_default)

        kao_def = list(self.panels.get("kaomoji_recent_default", []))
        saved_kao = list(cfg.get("kaomoji_recent", []) or [])
        self.kaomoji_recent = saved_kao if saved_kao else kao_def

        sym_def = list(self.panels.get("symbols_recent_default", []))
        saved_sym = list(cfg.get("symbols_recent", []) or [])
        self.symbols_recent = saved_sym if saved_sym else sym_def

        self.page = "home"
        self.current_tab = 0
        self.emoji_category = "Recent"
        self.kaomoji_chip = "Recent"
        self.symbols_chip = "Recent"
        self.query = ""
        self.filtered = []
        self._debounce_id = None
        self._chevron_visible = False
        self._emoji_buttons = []
        self._kaomoji_buttons = []
        self._symbols_buttons = []
        self._home_kaomoji_buttons = []
        self._grid_focus_idx = 0
        self._had_focus = False
        self._xid = 0
        self._last_target_xid = 0
        self._track_id = None
        self._vkbd = None
        self._vkbd_tried = False
        self._search_active = False
        self._restoring_focus = False
        self._kaomoji_built = False
        self._symbols_built = False
        self._kaomoji_dirty = True
        self._symbols_dirty = True
        self._kaomoji_sections = {}
        self._symbols_sections = {}
        self._kaomoji_offsets = {}
        self._symbols_offsets = {}
        self._kaomoji_recent_grid = None
        self._symbols_recent_grid = None
        self._chip_indicators = {}
        self.tone_bar = Gtk.Box()
        self.tone_bar.set_visible(False)

        self._build_ui()
        self._refresh_content()
        if self.clipboard_history_enabled:
            self._start_clipboard_poll()

    # --------------------------------------------------------------- helpers

    def _sync_scheme(self, sm, *_):
        if getattr(sm, "get_dark", lambda: False)():
            self.add_css_class("dark")
        else:
            self.remove_css_class("dark")

    def _on_window_realize(self, *_args):
        xid = self._get_x11_xid()
        if xid:
            self._xid = xid
            x11util.set_accept_input(xid, self._search_active)

    def _on_window_map(self, *_args):
        self._apply_x11_window()
        GLib.idle_add(self._apply_x11_window)

    def _get_x11_xid(self):
        try:
            gi.require_version("GdkX11", "4.0")
            from gi.repository import GdkX11
            surface = self.get_surface()
            if surface is not None:
                xid = GdkX11.X11Surface.get_xid(surface)
                if xid:
                    return int(xid)
        except Exception:
            pass
        try:
            import subprocess
            out = subprocess.check_output(
                ["xdotool", "search", "--onlyvisible", "--pid", str(os.getpid()), "--name", "Emocon"],
                stderr=subprocess.DEVNULL, text=True, timeout=1,
            ).strip().splitlines()
            if out:
                return int(out[0])
        except Exception:
            pass
        return 0

    def _ensure_vkbd(self):
        if not self._vkbd_tried:
            self._vkbd_tried = True
            if not (os.environ.get("EMOCON_SELFTEST") or os.environ.get("EMOCON_DISABLE_UINPUT")):
                try:
                    from emocon.uinput_kbd import VirtualKeyboard
                    self._vkbd = VirtualKeyboard()
                except Exception:
                    self._vkbd = None
        return self._vkbd

    def _apply_x11_window(self):
        self._ensure_vkbd()
        xid = self._get_x11_xid()
        if xid:
            self._xid = xid
            x11util.set_window_states(xid, above=True, sticky=True)
            x11util.set_accept_input(xid, self._search_active)
            if self._track_id is None:
                self._track_id = GLib.timeout_add(100, self._track_active_window)
        return False

    def _on_search_clicked(self, *_args):
        self._search_active = True
        if self._xid:
            x11util.set_accept_input(self._xid, True)
            x11util.set_window_states(self._xid, above=True, sticky=True)
            if not os.environ.get("WAYLAND_DISPLAY"):
                try:
                    import subprocess
                    subprocess.Popen(["xdotool", "windowactivate", str(self._xid)],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                except Exception:
                    pass
        self.present()
        GLib.timeout_add(80, self._focus_search_entry)
        return False

    def _focus_search_entry(self):
        if self._search_active:
            try:
                self.search_entry.grab_focus()
            except Exception:
                pass
        return False

    def _track_active_window(self):
        if not self.get_visible():
            return True
        if not self._xid:
            xid = self._get_x11_xid()
            if xid:
                self._xid = xid
        active = x11util.get_active_window()
        if active and active != self._xid:
            self._last_target_xid = active
        return True

    def _build_emoji_categories(self):
        cats = {name: [] for name in self.panels.get("emoji_category_order", []) if name != "Recent"}
        for e in self.base_emojis:
            group = e.get("group", "")
            subgroup = e.get("subgroup", "")
            if group == "Smileys & Emotion" or (group == "Animals & Nature" and subgroup.startswith("animal-")):
                cats.setdefault("Smiley faces and animals", []).append(e)
            elif group == "People & Body":
                cats.setdefault("People", []).append(e)
            elif group in ("Activities", "Objects"):
                cats.setdefault("Celebrations and objects", []).append(e)
            elif group == "Food & Drink" or (group == "Animals & Nature" and subgroup.startswith("plant-")):
                cats.setdefault("Food and plants", []).append(e)
            elif group == "Travel & Places":
                cats.setdefault("Transportation and places", []).append(e)
            elif group in ("Symbols", "Flags"):
                cats.setdefault("Symbols", []).append(e)
        return cats

    def _is_tone_capable(self, entry):
        if entry is None:
            return False
        return entry["hexcode"] in self.tone_variants and bool(self.tone_variants[entry["hexcode"]])

    def _display_entry(self, entry, apply_tone=True):
        if entry is None:
            return None
        if apply_tone and self.tone_index > 0:
            variants = self.tone_variants.get(entry["hexcode"])
            if variants and self.tone_index in variants:
                return variants[self.tone_index]
        return entry

    def _clear_box(self, box):
        while True:
            child = box.get_first_child()
            if child is None:
                break
            box.remove(child)

    def _make_section_row(self, title, chevron=False, callback=None):
        row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        row.set_margin_top(10)
        row.set_margin_bottom(2)
        row.set_margin_start(17)
        row.set_margin_end(17)
        label = Gtk.Label(label=title)
        label.add_css_class("emocon-section")
        label.set_hexpand(True)
        label.set_xalign(0)
        label.set_max_width_chars(1)
        label.set_ellipsize(3)
        row.append(label)
        if chevron:
            btn = Gtk.Button()
            btn.add_css_class("emocon-chev")
            btn.set_icon_name("go-next-symbolic")
            btn.set_valign(Gtk.Align.CENTER)
            btn.set_can_focus(False)
            if callback is not None:
                btn.connect("clicked", lambda *_: callback())
            row.append(btn)
        return row

    def _make_nav_button(self, kind, active, callback, indicator=True, width=40):
        btn = Gtk.Button()
        btn.add_css_class("emocon-tab")
        btn.set_size_request(width, -1)
        btn.set_can_focus(False)
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        col.set_halign(Gtk.Align.CENTER)
        col.set_valign(Gtk.Align.START)
        icon = _make_tab_icon(kind) if isinstance(kind, int) else _make_tool_icon(kind)
        col.append(icon)
        ind = Gtk.Box()
        ind.add_css_class("emocon-tabindicator")
        if not active:
            ind.add_css_class("inactive")
        ind.set_size_request(16, 3)
        ind.set_halign(Gtk.Align.CENTER)
        if not indicator:
            ind.set_opacity(0.0)
        col.append(ind)
        btn.set_child(col)
        if callback is not None:
            btn.connect("clicked", lambda *_: callback())
        return btn, ind

    def _make_chip_button(self, name, active, callback):
        btn = Gtk.Button()
        btn.add_css_class("emocon-chipbtn")
        btn.set_can_focus(False)
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_halign(Gtk.Align.CENTER)
        label = Gtk.Label(label=name)
        box.append(label)
        ind = Gtk.Box()
        ind.add_css_class("emocon-chipindicator")
        if not active:
            ind.add_css_class("inactive")
        ind.set_size_request(16, 3)
        ind.set_halign(Gtk.Align.CENTER)
        box.append(ind)
        btn.set_child(box)
        btn.connect("clicked", lambda *_: callback(name))
        return btn, ind

    # --------------------------------------------------------------- build

    def _build_ui(self):
        root = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        root.add_css_class("emocon-panel")
        root.set_margin_start(0)
        root.set_margin_end(0)
        self.set_content(root)

        title_row = self._build_title_row()
        title_handle = Gtk.WindowHandle()
        title_handle.set_child(title_row)
        title_handle.set_margin_top(10)
        title_handle.set_margin_bottom(18)
        root.append(title_handle)

        self.header_slot = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        root.append(self.header_slot)

        self.tab_strip = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=1)
        self.tab_strip.set_margin_start(17)
        self.tab_strip.add_css_class("emocon-tabstrip")
        self.tab_strip.set_margin_bottom(10)
        self.tab_buttons = []
        self.tab_indicators = []
        for i in range(6):
            name = PAGE_ORDER[i]
            btn, ind = self._make_nav_button(
                i, name == "home", lambda idx=i: self.show_page(PAGE_ORDER[idx])
            )
            btn.set_tooltip_text(TAB_LABELS[i])
            self.tab_strip.append(btn)
            self.tab_buttons.append(btn)
            self.tab_indicators.append(ind)

        self.search_entry = Gtk.Entry()
        self.search_entry.set_placeholder_text("Search")
        self.search_entry.add_css_class("emocon-search")
        self.search_entry.set_icon_from_icon_name(Gtk.EntryIconPosition.PRIMARY, "edit-find-symbolic")
        self.search_entry.set_icon_activatable(Gtk.EntryIconPosition.PRIMARY, False)
        self.search_entry.set_icon_activatable(Gtk.EntryIconPosition.SECONDARY, True)
        self.search_entry.connect("changed", self._on_search_changed)
        self.search_entry.connect("icon-press", self._on_search_icon_press)
        search_click = Gtk.GestureClick()
        search_click.connect("pressed", self._on_search_clicked)
        self.search_entry.add_controller(search_click)
        self.search_entry.set_width_chars(1)
        self.search_entry.set_size_request(-1, 33)
        self.search_entry.set_hexpand(True)
        self.search_entry.set_margin_start(16)
        self.search_entry.set_margin_end(16)
        self.search_entry.set_margin_top(5)
        self.search_entry.set_margin_bottom(11)
        root.append(self.search_entry)

        self.content_stack = Gtk.Stack()
        self.content_stack.set_vexpand(True)
        self.content_stack.set_transition_type(Gtk.StackTransitionType.NONE)
        root.append(self.content_stack)

        # Home + Emoji page share the overlay-scroll emoji content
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

        # GIF page
        self.gif_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.gif_box.set_halign(Gtk.Align.CENTER)
        self.gif_box.set_valign(Gtk.Align.START)
        self.gif_box.set_margin_top(51)
        self.content_stack.add_named(self.gif_box, "gif")
        self._render_gif()

        # Kaomoji page
        self.kaomoji_scroll = Gtk.ScrolledWindow()
        self.kaomoji_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.kaomoji_scroll.add_css_class("emocon-scroll")
        self.kaomoji_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.kaomoji_box.set_margin_top(8)
        self.kaomoji_scroll.set_child(self.kaomoji_box)
        self.content_stack.add_named(self.kaomoji_scroll, "kaomoji")

        # Symbols page
        self.symbols_scroll = Gtk.ScrolledWindow()
        self.symbols_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.symbols_scroll.add_css_class("emocon-scroll")
        self.symbols_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.symbols_box.set_margin_top(8)
        self.symbols_scroll.set_child(self.symbols_box)
        self.content_stack.add_named(self.symbols_scroll, "symbols")

        # Clipboard page
        self.clipboard_scroll = Gtk.ScrolledWindow()
        self.clipboard_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.clipboard_scroll.add_css_class("emocon-scroll")
        self.clipboard_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.clipboard_box.set_margin_top(8)
        self.clipboard_scroll.set_child(self.clipboard_box)
        self.content_stack.add_named(self.clipboard_scroll, "clipboard")

        keys = Gtk.EventControllerKey.new()
        keys.connect("key-pressed", self._on_key_pressed)
        self.add_controller(keys)

        self.connect("realize", self._on_window_realize)
        self.connect("map", self._on_window_map)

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
        grid_btn.set_size_request(16, 16)
        grid_btn.set_can_focus(False)
        grid_btn.set_tooltip_text("Emoji and more")
        grid_area = Gtk.DrawingArea()
        grid_area.set_content_width(12)
        grid_area.set_content_height(12)
        grid_area.set_halign(Gtk.Align.CENTER)
        grid_area.set_valign(Gtk.Align.CENTER)

        def _draw_grid(area, cr, w, h):
            c = area.get_color()
            cr.set_source_rgba(c.red, c.green, c.blue, c.alpha)
            for gy in (1.0, 7.0):
                for gx in (1.0, 7.0):
                    _rrect(cr, gx, gy, 4.0, 4.0, 0.8)
                    cr.fill()

        grid_area.set_draw_func(_draw_grid)
        grid_btn.set_child(grid_area)
        row.append(grid_btn)

        dot_btn = Gtk.Button()
        dot_btn.add_css_class("emocon-titlebtn")
        dot_btn.set_size_request(16, 16)
        dot_btn.set_can_focus(False)
        dot_btn.set_tooltip_text("Emoji and more")
        dot = Gtk.DrawingArea()
        dot.set_content_width(13)
        dot.set_content_height(13)
        dot.set_halign(Gtk.Align.CENTER)
        dot.set_valign(Gtk.Align.CENTER)

        def _draw_dot(area, cr, w, h):
            c = area.get_color()
            cr.set_source_rgba(c.red, c.green, c.blue, c.alpha)
            cr.set_line_width(1.0)
            _rrect(cr, 1.0, 1.0, 10.5, 10.5, 2.0)
            cr.stroke()
            cr.arc(9.6, 9.6, 1.4, 0, 2 * math.pi)
            cr.stroke()

        dot.set_draw_func(_draw_dot)
        dot_btn.set_child(dot)
        row.append(dot_btn)

        spacer = Gtk.Box()
        spacer.set_hexpand(True)
        row.append(spacer)

        close_btn = Gtk.Button()
        close_btn.add_css_class("emocon-closebtn")
        close_btn.set_size_request(22, 22)
        close_btn.set_can_focus(False)
        close_btn.connect("clicked", lambda *_: self._close_panel())
        close_area = Gtk.DrawingArea()
        close_area.set_content_width(16)
        close_area.set_content_height(16)
        close_area.set_halign(Gtk.Align.CENTER)
        close_area.set_valign(Gtk.Align.CENTER)

        def _draw_close(area, cr, w, h):
            c = area.get_color()
            cr.set_source_rgba(c.red, c.green, c.blue, c.alpha)
            cr.set_line_width(1.1)
            cr.set_line_cap(1)
            cr.move_to(3.5, 3.5); cr.line_to(12.5, 12.5)
            cr.move_to(12.5, 3.5); cr.line_to(3.5, 12.5)
            cr.stroke()

        close_area.set_draw_func(_draw_close)
        close_btn.set_child(close_area)
        row.append(close_btn)
        return row

    def _draw_emocon_scrollbar(self, area, cr, w, h):
        adj = self.emoji_scroll.get_vadjustment()
        upper = adj.get_upper()
        page = adj.get_page_size()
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

    # ------------------------------------------------------------ toolbars

    def _build_page_toolbar(self):
        tb = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=0)
        tb.add_css_class("emocon-toolstrip")
        tb.set_margin_start(3)
        tb.set_margin_bottom(10)
        back, _ = self._make_nav_button("back", False, lambda: self.show_page("home"), indicator=False)
        tb.append(back)
        spacer = Gtk.Box()
        spacer.set_size_request(12, -1)
        tb.append(spacer)

        if self.page == "emoji":
            for name in self.panels.get("emoji_category_order", []):
                kind = CATEGORY_TOOL_ICONS.get(name, "symbol")
                btn, _ = self._make_nav_button(
                    kind, self.emoji_category == name,
                    lambda n=name: self.show_emoji_category(n), indicator=True
                )
                btn.set_tooltip_text(name)
                tb.append(btn)
        elif self.page == "gif":
            clock, _ = self._make_nav_button("clock", False, None, indicator=True)
            tb.append(clock)
            gifb, _ = self._make_nav_button("gifarrow", True, None, indicator=True)
            gifb.set_tooltip_text("GIF")
            tb.append(gifb)
        elif self.page in ("kaomoji", "symbols"):
            self._chip_indicators = {}
            is_kao = self.page == "kaomoji"
            active = self.kaomoji_chip if is_kao else self.symbols_chip

            left_btn = Gtk.Button()
            left_btn.add_css_class("emocon-scrollbtn")
            left_btn.set_child(_make_tool_icon("leftchev"))
            left_btn.set_can_focus(False)
            left_btn.set_visible(False)
            tb.append(left_btn)

            self.chip_scroller = Gtk.ScrolledWindow()
            self.chip_scroller.set_policy(Gtk.PolicyType.EXTERNAL, Gtk.PolicyType.NEVER)
            self.chip_scroller.set_size_request(-1, 29)
            self.chip_scroller.set_hexpand(True)
            self.chip_scroller.set_valign(Gtk.Align.CENTER)
            chip_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=0)
            chip_box.set_valign(Gtk.Align.CENTER)
            clock_cb = (lambda: self.select_kaomoji_chip("Recent")) if is_kao else (lambda: self.select_symbols_chip("Recent"))
            clock, clk_ind = self._make_nav_button("clock", active == "Recent", clock_cb, indicator=True)
            self._chip_indicators["Recent"] = clk_ind
            chip_box.append(clock)
            cat_order = self.panels.get("kaomoji" if is_kao else "symbols_category_order", [])
            data_cats = self.panels.get("kaomoji" if is_kao else "symbols", {})
            chips = [n for n in cat_order if n != "Recent" and n in data_cats]
            for name in chips:
                callback = self.select_kaomoji_chip if is_kao else self.select_symbols_chip
                chip, ind = self._make_chip_button(name, active == name, callback)
                self._chip_indicators[name] = ind
                chip_box.append(chip)
            self.chip_scroller.set_child(chip_box)
            tb.append(self.chip_scroller)

            right_btn = Gtk.Button()
            right_btn.add_css_class("emocon-scrollbtn")
            right_btn.set_child(_make_tool_icon("rightchev"))
            right_btn.set_can_focus(False)
            tb.append(right_btn)

            self._chip_left_btn = left_btn
            self._chip_right_btn = right_btn
            left_btn.connect("clicked", lambda *_: self._scroll_chips(-140))
            right_btn.connect("clicked", lambda *_: self._scroll_chips(140))
            try:
                adj = self.chip_scroller.get_hadjustment()
                adj.connect("value-changed", lambda *_: self._update_chip_arrows())
                adj.connect("changed", lambda *_: self._update_chip_arrows())
            except Exception:
                pass
            GLib.idle_add(self._idle_chip_arrows)
        return tb

    def _scroll_chips(self, delta):
        try:
            adj = self.chip_scroller.get_hadjustment()
            val = adj.get_value() + delta
            val = max(adj.get_lower(), min(val, adj.get_upper() - adj.get_page_size()))
            adj.set_value(val)
            self._update_chip_arrows()
        except Exception:
            pass

    def _update_chip_arrows(self):
        try:
            adj = self.chip_scroller.get_hadjustment()
            val = adj.get_value()
            page = adj.get_page_size()
            upper = adj.get_upper()
            self._chip_left_btn.set_visible(val > 1.0)
            self._chip_right_btn.set_visible(val + page < upper - 1.0)
        except Exception:
            pass

    def _idle_chip_arrows(self):
        self._update_chip_arrows()
        return False

    def _set_chip_active(self, name):
        for n, ind in self._chip_indicators.items():
            if n == name:
                ind.remove_css_class("inactive")
            else:
                ind.add_css_class("inactive")

    def _update_tab_indicators(self):
        idx = PAGE_TAB_INDEX.get(self.page, 0)
        for i, ind in enumerate(self.tab_indicators):
            if i == idx:
                ind.remove_css_class("inactive")
            else:
                ind.add_css_class("inactive")

    # ------------------------------------------------------------ search

    def _on_search_changed(self, _entry):
        self._sync_search_icon()
        if self._debounce_id:
            GLib.source_remove(self._debounce_id)
            self._debounce_id = None
        self._debounce_id = GLib.timeout_add(DEBOUNCE_MS, self._apply_search)

    def _sync_search_icon(self):
        try:
            has = bool(self.search_entry.get_text())
            self.search_entry.set_icon_from_icon_name(
                Gtk.EntryIconPosition.SECONDARY,
                "edit-clear-symbolic" if has else None,
            )
            self.search_entry.set_icon_activatable(Gtk.EntryIconPosition.SECONDARY, has)
        except Exception:
            pass

    def _apply_search(self):
        self._debounce_id = None
        self.query = self.search_entry.get_text()
        if self.page in ("home", "emoji"):
            self.emoji_scroll.get_vadjustment().set_value(0)
            self._refresh_content()
        return False

    def _on_search_icon_press(self, _entry, icon_pos, _event):
        if icon_pos == Gtk.EntryIconPosition.SECONDARY:
            self.search_entry.set_text("")

    # ------------------------------------------------------------ tone bar

    def _build_tone_bar(self, show):
        bar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=19)
        bar.set_halign(Gtk.Align.START)
        bar.set_margin_start(23)
        bar.set_margin_top(26)
        bar.set_margin_bottom(6)
        for idx, color in enumerate(TONE_COLORS):
            btn = Gtk.Button()
            btn.add_css_class("emocon-swatch")
            btn.set_size_request(22, 22)
            btn.set_tooltip_text(TONE_NAMES[idx])
            btn.set_can_focus(False)
            area = Gtk.DrawingArea()
            area.set_content_width(22)
            area.set_content_height(22)
            area.set_draw_func(_draw_swatch, (color, idx == self.tone_index))
            btn.set_child(area)
            btn.connect("clicked", lambda *_, i=idx: self.set_tone(i))
            bar.append(btn)
        bar.set_visible(show)
        return bar

    def set_tone(self, index):
        try:
            index = int(index)
        except (TypeError, ValueError):
            return
        if index < 0 or index > 5:
            return
        self.tone_index = index
        emocon_config.update_config(tone_index=index)
        if self.page in ("home", "emoji"):
            self._refresh_content()

    # ------------------------------------------------------------ emoji grids

    def _cell_button(self, text, css_class, width, height, callback):
        btn = Gtk.Button(label=text)
        btn.add_css_class(css_class)
        btn.set_size_request(width, height)
        btn.set_can_focus(False)
        try:
            lbl = btn.get_child()
            if isinstance(lbl, Gtk.Label):
                lbl.set_ellipsize(3)
                lbl.set_max_width_chars(1)
                lbl.set_justify(Gtk.Justification.CENTER)
        except Exception:
            pass
        if callback is not None:
            btn.connect("clicked", lambda *_: callback())
        return btn

    def _make_emoji_button(self, entry, selected=False):
        btn = self._cell_button(entry["chars"], "emocon-cell", 55, 55,
                                lambda: self._on_emoji_button_clicked(btn))
        btn.set_tooltip_text(entry.get("name", ""))
        btn._emoji_data = entry
        if selected:
            btn.add_css_class("cell-selected")
        return btn

    def _build_emoji_grid(self, entries, parent, apply_tone=True, selected=False):
        grid = Gtk.Grid()
        grid.set_column_spacing(0)
        grid.set_row_spacing(4)
        grid.add_css_class("emocon-grid")
        grid.set_margin_start(16)
        grid.set_margin_end(14)
        grid.set_margin_top(10)
        for i, base in enumerate(entries):
            shown = self._display_entry(base, apply_tone=apply_tone)
            btn = self._make_emoji_button(shown, selected=(selected and i == 0))
            grid.attach(btn, i % 6, i // 6, 1, 1)
            self._emoji_buttons.append(btn)
        if not selected:
            self._grid_focus_idx = 0
        parent.append(grid)
        return grid

    def _on_emoji_button_clicked(self, btn):
        entry = getattr(btn, "_emoji_data", None)
        if entry is None:
            return
        self._activate_emoji(entry)

    def _set_clipboard(self, text):
        self.get_clipboard().set(text)

    def _activate_emoji(self, entry):
        chars = entry["chars"]
        hexcode = entry["hexcode"]
        vkbd = self._ensure_vkbd()
        if vkbd is None:
            self._set_clipboard(chars)
        emocon_config.record_usage(hexcode)
        self._record_emoji_recent(hexcode)
        if self.clipboard_history_enabled and vkbd is None:
            self._add_clipboard_item(chars, render=False)
        if self.page == "home" or (self.page == "emoji" and self.emoji_category == "Recent"):
            GLib.idle_add(self._idle_refresh_emoji)
        self._deliver_to_focused_app(text=chars if vkbd is not None else None)

    def _idle_refresh_emoji(self):
        if self.page in ("home", "emoji"):
            self._refresh_content()
        return False

    def _record_emoji_recent(self, hexcode):
        if hexcode not in self.by_hex:
            return
        recent = [hexcode] + [h for h in self.emoji_recent if h != hexcode]
        self.emoji_recent = recent[:24]
        emocon_config.update_config(emoji_recent=self.emoji_recent)

    def _maybe_auto_paste(self):
        # Kept for API compatibility; activation always delivers.
        pass

    def _deliver_to_focused_app(self, text=None):
        if os.environ.get("EMOCON_SELFTEST"):
            return
        if self._restoring_focus:
            return
        if not self._search_active:
            GLib.timeout_add(20, self._paste_visible_tick, text)
        else:
            self._restore_and_paste(text)

    def _paste_visible_tick(self, text=None):
        self._send_text_or_ctrl_v(text)
        return False

    def _bridge_insert_text(self, text):
        """Ask the GNOME Shell Emocon Bridge extension to insert text without focus stealing."""
        if (
            not text
            or os.environ.get("EMOCON_SELFTEST")
            or os.environ.get("EMOCON_DISABLE_UINPUT")
            or not os.environ.get("WAYLAND_DISPLAY")
        ):
            return False
        try:
            bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
            res = bus.call_sync(
                "io.github.reneshizzle.Emocon.Bridge",
                "/io/github/reneshizzle/Emocon/Bridge",
                "io.github.reneshizzle.Emocon.Bridge",
                "InsertTextV2",
                GLib.Variant("(s)", (text,)),
                GLib.VariantType("(b)"),
                Gio.DBusCallFlags.NONE,
                500,
                None,
            )
            return bool(res and res.unpack()[0])
        except Exception:
            return False

    def _send_text_or_ctrl_v(self, text=None):
        if text and self._bridge_insert_text(text):
            return True
        vkbd = self._ensure_vkbd()
        if text and vkbd is not None:
            import threading
            threading.Thread(target=vkbd.type_text, args=(text,), daemon=True).start()
            return True
        return self._send_ctrl_v()

    def _send_ctrl_v(self):
        vkbd = self._ensure_vkbd()
        if vkbd is not None:
            try:
                if vkbd.send_ctrl_v():
                    return True
            except Exception:
                pass
        # Never call xdotool key under Wayland: Xwayland XTest triggers GNOME's
        # Remote Desktop portal permission prompt.
        if os.environ.get("WAYLAND_DISPLAY"):
            return False
        self._request_paste(self._last_target_xid, self._xid)
        return False

    def _restore_and_paste(self, text=None):
        if self._restoring_focus:
            return
        self._restoring_focus = True
        self._search_active = False
        self.hide()
        GLib.timeout_add(120, self._restore_paste_step, text)

    def _restore_paste_step(self, text=None):
        self._send_text_or_ctrl_v(text)
        GLib.timeout_add(150, self._restore_show_step)
        return False

    def _restore_show_step(self):
        xid = self._get_x11_xid() or self._xid
        if xid:
            self._xid = xid
            x11util.set_accept_input(xid, False)
            x11util.set_window_states(xid, above=True, sticky=True)
        self.set_visible(True)
        xid2 = self._get_x11_xid() or self._xid
        if xid2:
            self._xid = xid2
            x11util.set_accept_input(xid2, False)
            x11util.set_window_states(xid2, above=True, sticky=True)
        GLib.timeout_add(100, self._post_show_x11)
        self._restoring_focus = False
        return False

    def _post_show_x11(self):
        xid = self._get_x11_xid()
        if xid:
            self._xid = xid
        if self._xid:
            x11util.set_accept_input(self._xid, False)
            x11util.set_window_states(self._xid, above=True, sticky=True)
        return False

    def _paste_to_target(self, target=0, own=0):
        self._request_paste(target, own)

    def _request_paste(self, target=0, own=0):
        target = int(target or 0)
        own = int(own or self._xid or 0)
        script = (
            'TARGET=%d; OWN=%d; ' % (target, own) +
            'if command -v xdotool >/dev/null 2>&1; then '
            'if [ -n "$TARGET" ] && [ "$TARGET" != "0" ] && [ "$TARGET" != "$OWN" ] && '
            'xdotool getwindowgeometry --shell "$TARGET" >/dev/null 2>&1; then '
            'tn=$(xdotool getwindowname "$TARGET" 2>/dev/null || true); '
            'if [ -n "$tn" ] && [ "$tn" != "Emocon" ]; then '
            'xdotool windowactivate --sync "$TARGET" 2>/dev/null || true; '
            'xdotool windowfocus "$TARGET" 2>/dev/null || true; '
            'sleep 0.05; '
            'cur=$(xdotool getwindowfocus 2>/dev/null || true); '
            'if [ "$cur" = "$TARGET" ]; then '
            'xdotool key --clearmodifiers ctrl+v; exit 0; fi; fi; fi; '
            'cur=$(xdotool getactivewindow 2>/dev/null || xdotool getwindowfocus 2>/dev/null || true); '
            'if [ -n "$cur" ] && [ "$cur" != "$OWN" ]; then '
            'name=$(xdotool getwindowname "$cur" 2>/dev/null || true); '
            'if [ -n "$name" ] && [ "$name" != "Emocon" ]; then '
            'xdotool key --clearmodifiers ctrl+v; exit 0; fi; fi; fi; '
            'if command -v wtype >/dev/null 2>&1; then '
            'wtype -M ctrl -k v -m ctrl; fi'
        )
        try:
            import subprocess
            subprocess.Popen(
                ["/bin/sh", "-c", script],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
        except OSError:
            pass

    # -------------------------------------------------------- page rendering

    def _render_gif(self):
        self._clear_box(self.gif_box)
        icon = Gtk.Label(label="⚠️")
        icon.add_css_class("emocon-empty-icon-warning")
        icon.set_margin_top(0)
        self.gif_box.append(icon)
        title = Gtk.Label(label="You're offline.")
        title.add_css_class("emocon-empty-title")
        title.set_margin_top(24)
        self.gif_box.append(title)
        body = Gtk.Label(label="Check your network and try again.")
        body.add_css_class("emocon-empty-body")
        body.set_wrap(True)
        body.set_max_width_chars(30)
        body.set_margin_top(4)
        self.gif_box.append(body)
        btn = Gtk.Button(label="Reload page")
        btn.add_css_class("emocon-winbtn")
        btn.set_halign(Gtk.Align.CENTER)
        btn.set_margin_top(16)
        btn.connect("clicked", self._on_gif_reload)
        self.gif_box.append(btn)

    def _on_gif_reload(self, _widget):
        # Offline state refresh (network unavailable)
        self._render_gif()

    def _render_search(self, parent, full):
        results = search_emojis(self.query, self.all_emoji, self.panels.get("search_cases"))
        self.filtered = results
        self._emoji_buttons = []
        if not results:
            self._chevron_visible = False
            self.tone_bar = self._build_tone_bar(False)
            return
        show_chev = (not full) and len(results) > 12
        self._chevron_visible = bool(show_chev)
        parent.append(self._make_section_row(
            "Emoji", chevron=show_chev, callback=(lambda: self.show_page("emoji")) if show_chev else None
        ))
        entries = results[:12] if not full else results
        tone_show = any(self._is_tone_capable(e) for e in entries)
        bar = self._build_tone_bar(tone_show)
        self.tone_bar = bar
        if tone_show:
            parent.append(bar)
        self._build_emoji_grid(entries, parent, apply_tone=True, selected=False)

    def _render_home(self):
        self._clear_box(self.emoji_box)
        self._emoji_buttons = []
        self._home_kaomoji_buttons = []
        self.filtered = []
        if self.query.strip():
            self._render_search(self.emoji_box, full=False)
            return
        self._chevron_visible = False
        self.tone_bar = self._build_tone_bar(False)

        self.emoji_box.append(self._make_section_row(
            "Emoji", chevron=True, callback=lambda: self.show_page("emoji")
        ))
        entries = [self.by_hex[h] for h in self.emoji_recent if h in self.by_hex][:12]
        self._build_emoji_grid(entries, self.emoji_box, apply_tone=False, selected=True)

        spacer = Gtk.Box()
        spacer.set_size_request(-1, 10)
        self.emoji_box.append(spacer)
        self.emoji_box.append(self._make_section_row(
            "Kaomoji", chevron=True, callback=lambda: self.show_page("kaomoji")
        ))
        self._build_home_kaomoji_grid(self.emoji_box, self.kaomoji_recent[:12])

    def _build_home_kaomoji_grid(self, parent, items):
        grid = Gtk.Grid()
        grid.set_column_spacing(5)
        grid.set_row_spacing(5)
        grid.add_css_class("emocon-grid")
        grid.set_margin_start(16)
        grid.set_margin_end(16)
        grid.set_margin_top(6)
        cols = 3
        for i, text in enumerate(items):
            btn = self._cell_button(text, "emocon-kaocell", 106, 30,
                                    lambda t=text: self._on_text_cell("kaomoji", t))
            grid.attach(btn, i % cols, i // cols, 1, 1)
            self._home_kaomoji_buttons.append(btn)
        parent.append(grid)
        return self._home_kaomoji_buttons

    def _render_emoji_page(self):
        self._clear_box(self.emoji_box)
        self._emoji_buttons = []
        self.filtered = []
        if self.query.strip():
            self._render_search(self.emoji_box, full=True)
            return
        self._chevron_visible = False
        self.tone_bar = self._build_tone_bar(False)
        category = self.emoji_category
        self.emoji_box.append(self._make_section_row(category, chevron=False))
        if category == "Recent":
            entries = [self.by_hex[h] for h in self.emoji_recent if h in self.by_hex]
            apply_tone = False
        else:
            entries = self.emoji_categories.get(category, [])
            apply_tone = True
        if category == "People":
            bar = self._build_tone_bar(True)
            self.tone_bar = bar
            self.emoji_box.append(bar)
        self._build_emoji_grid(entries, self.emoji_box, apply_tone=apply_tone, selected=True)

    # ------------------------------------------------------- text pages

    def _make_text_grid(self, kind, items, cols, cell_w, cell_h, col_space, row_space, margin_start, margin_end, selected_first=False):
        grid = Gtk.Grid()
        grid.set_column_homogeneous(True)
        grid.set_column_spacing(col_space)
        grid.set_row_spacing(row_space)
        grid.set_margin_start(margin_start)
        grid.set_margin_end(margin_end)
        grid.set_margin_top(12)
        buttons = []
        for i, text in enumerate(items):
            btn = self._cell_button(
                text, "emocon-kaocell" if kind == "kaomoji" else "emocon-symcell",
                cell_w, cell_h, lambda k=kind, t=text: self._on_text_cell(k, t)
            )
            if selected_first and i == 0:
                btn.add_css_class("cell-selected")
            grid.attach(btn, i % cols, i // cols, 1, 1)
            buttons.append(btn)
        return grid, buttons

    def _render_kaomoji(self):
        self._clear_box(self.kaomoji_box)
        self._kaomoji_buttons = []
        self._kaomoji_sections = {}
        self._kaomoji_offsets = {}
        self._kaomoji_recent_grid = None
        order = self.panels.get("kaomoji_category_order", ["Recent"])
        data = self.panels.get("kaomoji", {})
        y = 0
        for sec_index, name in enumerate(order):
            if name == "Recent":
                items = list(self.kaomoji_recent)
            else:
                items = list(data.get(name, []))
            sec = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
            if sec_index > 0:
                sec.set_margin_top(17)
            sec.append(self._make_section_row(name, chevron=False))
            grid, buttons = self._make_text_grid(
                "kaomoji", items, 3, 106, 30, 5, 5, 16, 16,
                selected_first=(name == "Recent")
            )
            if name == "Recent":
                self._kaomoji_recent_grid = grid
            self._kaomoji_buttons.extend(buttons)
            sec.append(grid)
            self.kaomoji_box.append(sec)
            self._kaomoji_sections[name] = sec
            self._kaomoji_offsets[name] = y
            rows = max(1, (len(items) + 2) // 3)
            y += 27 + rows * 35
        self._kaomoji_built = True
        self._kaomoji_dirty = False
        self._grid_focus_idx = 0

    def _render_symbols(self):
        self._clear_box(self.symbols_box)
        self._symbols_buttons = []
        self._symbols_sections = {}
        self._symbols_offsets = {}
        self._symbols_recent_grid = None
        order = self.panels.get("symbols_category_order", ["Recent"])
        data = self.panels.get("symbols", {})
        recent_default = list(self.panels.get("symbols_recent_default", []))
        y = 0
        for sec_index, name in enumerate(order):
            if name == "Recent":
                items = list(self.symbols_recent)
            else:
                items = list(data.get(name, []))
            sec = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
            if sec_index > 0:
                sec.set_margin_top(20)
            sec.append(self._make_section_row(name, chevron=False))
            grid, buttons = self._make_text_grid(
                "symbols", items, 6, 50, 49, 5, 6, 16, 17,
                selected_first=(name == "Recent")
            )
            if name == "Recent":
                self._symbols_recent_grid = grid
            self._symbols_buttons.extend(buttons)
            sec.append(grid)
            self.symbols_box.append(sec)
            self._symbols_sections[name] = sec
            self._symbols_offsets[name] = y
            rows = max(1, (len(items) + 5) // 6)
            y += 27 + rows * 55
        self._symbols_built = True
        self._symbols_dirty = False
        self._grid_focus_idx = 0

    def _on_text_cell(self, kind, text):
        vkbd = self._ensure_vkbd()
        if vkbd is None:
            self._set_clipboard(text)
        if self.clipboard_history_enabled and vkbd is None:
            self._add_clipboard_item(text, render=False)
        if kind == "kaomoji":
            recent = [text] + [t for t in self.kaomoji_recent if t != text]
            self.kaomoji_recent = recent[:24]
            emocon_config.update_config(kaomoji_recent=self.kaomoji_recent)
            self._kaomoji_dirty = True
            self._rebuild_recent_only("kaomoji")
        else:
            recent = [text] + [t for t in self.symbols_recent if t != text]
            self.symbols_recent = recent[:24]
            emocon_config.update_config(symbols_recent=self.symbols_recent)
            self._symbols_dirty = True
            self._rebuild_recent_only("symbols")
        self._deliver_to_focused_app(text=text if vkbd is not None else None)

    def _rebuild_recent_only(self, kind):
        grid = self._kaomoji_recent_grid if kind == "kaomoji" else self._symbols_recent_grid
        if grid is None:
            return
        items = self.kaomoji_recent if kind == "kaomoji" else self.symbols_recent
        while True:
            ch = grid.get_first_child()
            if ch is None:
                break
            grid.remove(ch)
        cols = 3 if kind == "kaomoji" else 6
        for i, text in enumerate(items):
            btn = self._cell_button(
                text, "emocon-kaocell" if kind == "kaomoji" else "emocon-symcell",
                106 if kind == "kaomoji" else 50, 30 if kind == "kaomoji" else 49,
                lambda k=kind, t=text: self._on_text_cell(k, t)
            )
            grid.attach(btn, i % cols, i // cols, 1, 1)

    def _scroll_to_section(self, scroll, container, sections, offsets, name):
        if name == "Recent":
            scroll.get_vadjustment().set_value(0)
            return
        sec = sections.get(name)
        if sec is None:
            return
        fallback = offsets.get(name, 0)

        def _do():
            val = fallback
            try:
                gi.require_version("Graphene", "1.0")
                from gi.repository import Graphene
                pt = sec.compute_point(container, Graphene.Point().init(0, 0))
                if pt is not None:
                    val = pt.y
            except Exception:
                pass
            adj = scroll.get_vadjustment()
            adj.set_value(max(0.0, float(val)))
            return False

        GLib.idle_add(_do)

    def select_kaomoji_chip(self, name):
        if name not in self.panels.get("kaomoji_category_order", []):
            return
        was_here = self.page == "kaomoji"
        self.page = "kaomoji"
        self.kaomoji_chip = name
        if not was_here or not self._kaomoji_built:
            self._refresh_content()
        self._set_chip_active(name)
        self._scroll_to_section(self.kaomoji_scroll, self.kaomoji_box,
                                self._kaomoji_sections, self._kaomoji_offsets, name)

    def select_symbols_chip(self, name):
        if name not in self.panels.get("symbols_category_order", []):
            return
        was_here = self.page == "symbols"
        self.page = "symbols"
        self.symbols_chip = name
        if not was_here or not self._symbols_built:
            self._refresh_content()
        self._set_chip_active(name)
        self._scroll_to_section(self.symbols_scroll, self.symbols_box,
                                self._symbols_sections, self._symbols_offsets, name)

    # ------------------------------------------------------- clipboard page

    def _render_clipboard(self):
        self._clear_box(self.clipboard_box)
        dark = self.has_css_class("dark")
        if not self.clipboard_history_enabled:
            self.clipboard_box.append(self._make_section_row("Clipboard", chevron=False))
            wrap = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
            wrap.set_halign(Gtk.Align.CENTER)
            wrap.set_margin_top(36)
            icon = Gtk.DrawingArea()
            icon.set_content_width(38)
            icon.set_content_height(54)
            icon.set_halign(Gtk.Align.CENTER)
            icon.set_draw_func(_draw_clipboard_icon, dark)
            wrap.append(icon)
            title = Gtk.Label(label="Let's get started")
            title.add_css_class("emocon-empty-title")
            title.set_margin_top(25)
            wrap.append(title)
            body = Gtk.Label(label="Turn on clipboard history to copy and view multiple items.")
            body.add_css_class("emocon-empty-body")
            body.set_wrap(True)
            body.set_max_width_chars(30)
            body.set_justify(Gtk.Justification.CENTER)
            body.set_margin_top(4)
            wrap.append(body)
            btn = Gtk.Button(label="Turn on")
            btn.add_css_class("emocon-winbtn")
            btn.set_halign(Gtk.Align.CENTER)
            btn.set_margin_top(34)
            btn.connect("clicked", self._on_clipboard_enable)
            wrap.append(btn)
            self.clipboard_box.append(wrap)
            return
        header = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        header.set_margin_top(10)
        header.set_margin_bottom(2)
        header.set_margin_start(17)
        header.set_margin_end(17)
        title = Gtk.Label(label="Clipboard")
        title.add_css_class("emocon-section")
        title.set_hexpand(True)
        title.set_xalign(0)
        header.append(title)
        clear_btn = Gtk.Button(label="Clear all")
        clear_btn.add_css_class("emocon-winbtn")
        clear_btn.add_css_class("emocon-winbtn-sm")
        clear_btn.set_can_focus(False)
        clear_btn.connect("clicked", self._on_clipboard_clear_all)
        header.append(clear_btn)
        self.clipboard_box.append(header)
        cards = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        cards.set_margin_start(16)
        cards.set_margin_end(16)
        cards.set_margin_top(12)
        ordered_items = [t for t in self.clipboard_items if t in self.clipboard_pinned] + [
            t for t in self.clipboard_items if t not in self.clipboard_pinned
        ]
        for text in ordered_items:
            is_pinned = text in self.clipboard_pinned
            card_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=4)
            card_row.add_css_class("emocon-clipcard")
            card_btn = Gtk.Button()
            card_btn.add_css_class("emocon-clipbtn")
            card_btn.set_hexpand(True)
            card_btn.set_can_focus(False)
            lbl = Gtk.Label(label=text)
            lbl.set_hexpand(True)
            lbl.set_xalign(0)
            lbl.set_ellipsize(3)
            lbl.set_max_width_chars(24)
            lbl.set_margin_start(6)
            card_btn.set_child(lbl)
            card_btn.connect("clicked", lambda *_, t=text: self._on_clipboard_card_clicked(t))
            card_row.append(card_btn)

            menu = Gtk.MenuButton()
            menu.add_css_class("emocon-clipbtn")
            menu.set_child(_make_tool_icon("menu"))
            menu.set_can_focus(False)
            pop = Gtk.Popover()
            pop_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
            pop_box.set_margin_start(4)
            pop_box.set_margin_end(4)
            pop_box.set_margin_top(4)
            pop_box.set_margin_bottom(4)
            pin_action = Gtk.Button(label="Unpin" if is_pinned else "Pin")
            pin_action.add_css_class("emocon-winbtn")
            pin_action.add_css_class("emocon-winbtn-sm")
            pin_action.connect("clicked", lambda *_, t=text, p=pop: (p.popdown(), self._toggle_clipboard_pin(t)))
            pop_box.append(pin_action)
            del_action = Gtk.Button(label="Delete")
            del_action.add_css_class("emocon-winbtn")
            del_action.add_css_class("emocon-winbtn-sm")
            del_action.connect("clicked", lambda *_, t=text, p=pop: (p.popdown(), self._delete_clipboard_item(t)))
            pop_box.append(del_action)
            pop.set_child(pop_box)
            menu.set_popover(pop)
            card_row.append(menu)

            pin_btn = Gtk.Button()
            pin_btn.add_css_class("emocon-clipbtn")
            if is_pinned:
                pin_btn.add_css_class("pinned")
            pin_btn.set_can_focus(False)
            pin_btn.set_tooltip_text("Unpin" if is_pinned else "Pin")
            pin_icon = Gtk.Image.new_from_icon_name("view-pin-symbolic")
            pin_icon.set_pixel_size(14)
            pin_btn.set_child(pin_icon)
            pin_btn.connect("clicked", lambda *_, t=text: self._toggle_clipboard_pin(t))
            card_row.append(pin_btn)
            cards.append(card_row)
        self.clipboard_box.append(cards)

    def _on_clipboard_enable(self, _btn):
        self.clipboard_history_enabled = True
        emocon_config.update_config(clipboard_history_enabled=True)
        self._start_clipboard_poll()
        self._render_clipboard()
        self._read_clipboard_once()

    def _start_clipboard_poll(self):
        if self._clipboard_poll_id is None:
            self._clipboard_poll_id = GLib.timeout_add(600, self._clipboard_poll_tick)

    def _clipboard_poll_tick(self):
        if not self.clipboard_history_enabled:
            self._clipboard_poll_id = None
            return False
        self._read_clipboard_once()
        return True

    def _read_clipboard_once(self):
        clip = self.get_clipboard()

        def done(c, res):
            try:
                text = c.read_text_finish(res)
            except Exception:
                return
            if text and text != self._last_clipboard_text:
                self._last_clipboard_text = text
                self._add_clipboard_item(text, render=True)

        try:
            clip.read_text_async(None, done)
        except Exception:
            pass

    def _add_clipboard_item(self, text, render=True):
        if not text:
            return
        items = [text] + [t for t in self.clipboard_items if t != text]
        self.clipboard_items = items[:25]
        emocon_config.update_config(clipboard_items=self.clipboard_items)
        if render and self.page == "clipboard":
            self._render_clipboard()

    def _toggle_clipboard_pin(self, text):
        if text in self.clipboard_pinned:
            self.clipboard_pinned = [t for t in self.clipboard_pinned if t != text]
        else:
            self.clipboard_pinned = [text] + [t for t in self.clipboard_pinned if t != text]
        emocon_config.update_config(clipboard_pinned=self.clipboard_pinned)
        if self.page == "clipboard":
            self._render_clipboard()

    def _delete_clipboard_item(self, text):
        self.clipboard_items = [t for t in self.clipboard_items if t != text]
        self.clipboard_pinned = [t for t in self.clipboard_pinned if t != text]
        emocon_config.update_config(
            clipboard_items=self.clipboard_items,
            clipboard_pinned=self.clipboard_pinned,
        )
        if self.page == "clipboard":
            self._render_clipboard()

    def _on_clipboard_clear_all(self, _btn):
        kept = [t for t in self.clipboard_items if t in self.clipboard_pinned]
        self.clipboard_items = kept
        emocon_config.update_config(clipboard_items=self.clipboard_items)
        if self.page == "clipboard":
            self._render_clipboard()

    def _on_clipboard_card_clicked(self, text):
        vkbd = self._ensure_vkbd()
        self._set_clipboard(text)
        self._deliver_to_focused_app(text=text if vkbd is not None else None)

    # ------------------------------------------------------- page switching

    def show_page(self, name):
        if name not in PAGE_ORDER:
            return
        old = self.page
        self.page = name
        self.current_tab = PAGE_TAB_INDEX.get(name, 0)
        if name in ("emoji", "gif", "kaomoji", "symbols") and old == "home":
            # keep query if active; scroll reset
            pass
        if name in ("home", "emoji") and old != name:
            self.emoji_scroll.get_vadjustment().set_value(0)
        self._refresh_content()

    def show_emoji_category(self, name):
        if name not in self.panels.get("emoji_category_order", []):
            return
        self.page = "emoji"
        self.current_tab = PAGE_TAB_INDEX["emoji"]
        self.emoji_category = name
        self.emoji_scroll.get_vadjustment().set_value(0)
        self._refresh_content()

    def _refresh_content(self):
        # search field visibility / placeholder
        if self.page == "home":
            self.search_entry.set_placeholder_text("Search")
            self.search_entry.set_visible(True)
        elif self.page == "emoji":
            self.search_entry.set_placeholder_text("Search emojis")
            self.search_entry.set_visible(True)
        elif self.page == "gif":
            self.search_entry.set_placeholder_text("Search Tenor GIFs")
            self.search_entry.set_visible(True)
        else:
            self.search_entry.set_visible(False)

        # header strip vs page toolbar
        child = self.header_slot.get_first_child()
        if child is not None:
            self.header_slot.remove(child)
        if self.page in ("home", "clipboard"):
            self.header_slot.append(self.tab_strip)
            self.tab_strip.set_visible(True)
            self._update_tab_indicators()
        else:
            self.header_slot.append(self._build_page_toolbar())

        # pages without search should not leave a visible tone bar
        if self.page not in ("home", "emoji"):
            self.tone_bar = self._build_tone_bar(False)

        if self.page == "home":
            self.content_stack.set_visible_child_name("emoji")
            self._render_home()
        elif self.page == "emoji":
            self.content_stack.set_visible_child_name("emoji")
            self._render_emoji_page()
        elif self.page == "gif":
            self.content_stack.set_visible_child_name("gif")
        elif self.page == "kaomoji":
            self.content_stack.set_visible_child_name("kaomoji")
            if not self._kaomoji_built:
                self._render_kaomoji()
        elif self.page == "symbols":
            self.content_stack.set_visible_child_name("symbols")
            if not self._symbols_built:
                self._render_symbols()
        elif self.page == "clipboard":
            self.content_stack.set_visible_child_name("clipboard")
            self._render_clipboard()

    # ------------------------------------------------------- accessors

    def _get_emoji_buttons(self):
        return list(self._emoji_buttons)

    def _get_kaomoji_buttons(self):
        if self.page == "home":
            return list(self._home_kaomoji_buttons)
        if self.page == "kaomoji":
            return list(self._kaomoji_buttons)
        return []

    def _get_symbols_buttons(self):
        if self.page == "symbols":
            return list(self._symbols_buttons)
        return []

    # ------------------------------------------------------- keyboard / focus

    def _current_grid_buttons(self):
        if self.page in ("home", "emoji"):
            return self._emoji_buttons
        if self.page == "kaomoji":
            return self._kaomoji_buttons
        if self.page == "symbols":
            return self._symbols_buttons
        return []

    def _grid_columns(self):
        if self.page in ("home", "emoji"):
            return 6
        if self.page == "kaomoji":
            return 3
        if self.page == "symbols":
            return 6
        return 1

    def _select_grid_index(self, buttons, idx):
        if not buttons:
            return
        idx = max(0, min(len(buttons) - 1, idx))
        for b in buttons:
            b.remove_css_class("cell-selected")
        buttons[idx].add_css_class("cell-selected")
        self._grid_focus_idx = idx
        try:
            buttons[idx].grab_focus()
        except Exception:
            pass

    def _navigate_grid(self, keyval):
        buttons = self._current_grid_buttons()
        if not buttons:
            return
        cols = self._grid_columns()
        has_ring = any(b.has_css_class("cell-selected") for b in buttons)
        if not has_ring:
            self._select_grid_index(buttons, 0)
            return
        idx = self._grid_focus_idx
        for i, b in enumerate(buttons):
            if b.has_css_class("cell-selected"):
                idx = i
                break
        if keyval == Gdk.KEY_Left:
            idx = idx - 1 if idx > 0 else idx
        elif keyval == Gdk.KEY_Right:
            idx = (idx + 1) % len(buttons)
        elif keyval == Gdk.KEY_Up:
            idx = idx - cols if idx - cols >= 0 else idx
        elif keyval == Gdk.KEY_Down:
            idx = idx + cols if idx + cols < len(buttons) else idx
        self._select_grid_index(buttons, idx)

    def _activate_focused(self):
        buttons = self._current_grid_buttons()
        if not buttons:
            return False
        target = None
        for b in buttons:
            if b.has_css_class("cell-selected"):
                target = b
                break
        if target is None:
            target = buttons[0]
        target.emit("clicked")
        return True

    def _close_panel(self):
        self.hide()
        app = self.get_application()
        if app is not None:
            GLib.timeout_add(40, lambda: (app.quit(), False)[1])

    def _on_key_pressed(self, _controller, keyval, _keycode, state):
        if keyval == Gdk.KEY_Escape:
            if self.search_entry.get_visible() and self.search_entry.get_text():
                self.search_entry.set_text("")
                return True
            self._close_panel()
            return True
        if keyval in (Gdk.KEY_q, Gdk.KEY_Q) and state & Gdk.ModifierType.CONTROL_MASK:
            app = self.get_application()
            if app is not None:
                app.quit()
            return True
        if self.search_entry.get_visible() and self.search_entry.has_focus():
            if keyval in (Gdk.KEY_Left, Gdk.KEY_Right):
                return False
            if keyval in (Gdk.KEY_Up, Gdk.KEY_Down):
                if self.page in ("home", "emoji"):
                    self._navigate_grid(keyval)
                    return True
            if keyval in (Gdk.KEY_Return, Gdk.KEY_KP_Enter):
                if self.page in ("home", "emoji"):
                    return self._activate_focused()
                return False
        if keyval in (Gdk.KEY_Left, Gdk.KEY_Right, Gdk.KEY_Up, Gdk.KEY_Down):
            self._navigate_grid(keyval)
            return True
        if keyval in (Gdk.KEY_Return, Gdk.KEY_KP_Enter):
            return self._activate_focused()
        return False

    def _on_focus_notify(self, _window, _param):
        if self.has_focus():
            self._had_focus = True

    def focus_search(self):
        self.search_entry.grab_focus()

    # ------------------------------------------------------- compatibility

    def copy_and_hide(self, hexcode, chars):
        self._set_clipboard(chars)
        emocon_config.record_usage(hexcode)
        self._deliver_to_focused_app()

    def selftest_state(self):
        if self.query.strip() and self.page in ("home", "emoji"):
            result_count = len(self.filtered)
        else:
            result_count = len(self._emoji_buttons)
        clipboard_text = ""
        try:
            clipboard = self.get_clipboard()
            clipboard_text = clipboard.get_text() or ""
        except Exception:
            pass
        return {
            "page": self.page,
            "active_tab": PAGE_TAB_INDEX.get(self.page, 0),
            "category": self.emoji_category,
            "query": self.query,
            "result_count": result_count,
            "tone_bar_visible": bool(self.tone_bar.get_visible()),
            "tone_index": self.tone_index,
            "clipboard": clipboard_text,
            "chevron_visible": bool(self._chevron_visible),
        }
