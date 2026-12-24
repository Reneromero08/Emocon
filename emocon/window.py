"""Emocon picker window — modular GTK4 + libadwaita emoji, kaomoji, and symbol picker."""
import os
import warnings

if os.environ.get("DISPLAY"):
    os.environ.setdefault("GDK_BACKEND", "x11")

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")

from gi.repository import Adw, Gdk, GLib, Gtk

from emocon import config as emocon_config
from emocon import x11util
from emocon.action_sheet import ActionSheet
from emocon.data import EmojiCatalog
from emocon.delivery import DeliveryController
from emocon.hot_reload import HotReloader
from emocon.icons import draw_title_close, draw_title_gear
from emocon.pages import EmojiPage, KaomojiPage, SettingsPage, SymbolsPage
from emocon.widgets import attach_hover, make_top_tab_button

ROOT_DIR = os.path.dirname(os.path.dirname(__file__))
CSS_PATH = os.path.join(ROOT_DIR, "emocon", "style.css")

DEBOUNCE_MS = 45
PAGE_ORDER = ["emoji", "kaomoji", "symbols"]
PAGE_TAB_INDEX = {p: i for i, p in enumerate(PAGE_ORDER)}
TAB_SPECS = [
    ("emoji", 1, "Emoji"),
    ("kaomoji", 3, "Kaomoji"),
    ("symbols", 4, "Symbols"),
]


_CSS_PROVIDER = None


def _load_css():
    global _CSS_PROVIDER
    display = Gdk.Display.get_default()
    if display is None:
        return
    if _CSS_PROVIDER is None:
        _CSS_PROVIDER = Gtk.CssProvider()
        Gtk.StyleContext.add_provider_for_display(
            display, _CSS_PROVIDER, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
        )
    _CSS_PROVIDER.load_from_path(CSS_PATH)


class PickerWindow(Adw.ApplicationWindow):
    def __init__(self, emoji_data=None, **kwargs):
        super().__init__(**kwargs)
        self.set_title("Emocon")

        self.catalog = EmojiCatalog(emoji_data=emoji_data)
        self.panels = self.catalog.panels
        size = self.panels.get("panel_size", [360, 400])
        self._default_panel_w = int(size[0])
        self._default_panel_h = int(size[1])

        cfg = emocon_config.load_config()
        self._panel_w = int(cfg.get("window_w") or self._default_panel_w)
        self._panel_h = int(cfg.get("window_h") or self._default_panel_h)
        self.set_default_size(self._panel_w, self._panel_h)
        self.set_size_request(320, 340)
        self.set_resizable(True)
        self.set_decorated(False)
        self.add_css_class("emocon-root")
        _load_css()

        self._theme_mode = cfg.get("theme", "dark")
        self._style_manager = Adw.StyleManager.get_default()
        self._style_manager.connect("notify::dark", self._on_system_dark_changed)
        self._apply_theme(self._theme_mode)

        self._placement_mode = cfg.get("placement_mode", "cursor")
        self._close_on_pick = bool(cfg.get("close_on_pick", False))
        self._always_on_top = bool(cfg.get("always_on_top", True))
        self._saved_pos = (
            (cfg["window_x"], cfg["window_y"])
            if cfg.get("window_x") is not None and cfg.get("window_y") is not None
            else None
        )
        self._saved_size = (
            (cfg["window_w"], cfg["window_h"])
            if cfg.get("window_w") is not None and cfg.get("window_h") is not None
            else None
        )
        self._last_observed_size = (self._panel_w, self._panel_h)
        self._size_stable_ticks = 0
        self._pos_applied = False
        self._initial_placed_pos = None
        self._last_observed_pos = None
        self._pos_stable_ticks = 0
        self._in_settings = False

        self.page = "emoji"
        self.current_tab = 0
        self.query = ""
        self._debounce_id = None
        self._grid_focus_idx = 0
        self._xid = 0
        self._last_target_xid = 0
        self._track_id = None
        self._delivery = DeliveryController()
        self._search_active = False
        self._search_activating = False
        self._pre_search_xid = 0
        self._restoring_focus = False
        self._current_inner_bar = None

        self._build_ui()
        self._refresh_page_chrome()
        self._hot_reloader = HotReloader(
            ROOT_DIR,
            CSS_PATH,
            on_css_changed=_load_css,
            on_before_restart=self._prepare_hot_restart,
        )
        self._hot_reloader.start()

    def _prepare_hot_restart(self):
        self._save_window_position()
        if self._delivery._ibus is not None:
            self._delivery._ibus.restore_sync()

    # ------------------------------------------------------------ properties

    @property
    def emoji_category(self):
        return self.emoji_page.active_category

    @property
    def tone_index(self):
        return self.emoji_page.tone_index

    @property
    def tone_bar(self):
        return self.emoji_page.tone_bar

    @property
    def filtered(self):
        return self.emoji_page.filtered

    @property
    def emoji_recent(self):
        return self.emoji_page.emoji_recent

    @property
    def recents_expanded(self):
        return self.emoji_page.recents_expanded

    # --------------------------------------------------------------- X11/focus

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
            surface = self.get_surface()
            if surface is not None and hasattr(surface, "get_xid"):
                with warnings.catch_warnings():
                    warnings.simplefilter("ignore", DeprecationWarning)
                    xid = surface.get_xid()
                if xid:
                    return int(xid)
        except Exception:
            pass
        try:
            import subprocess

            out = subprocess.check_output(
                [
                    "xdotool",
                    "search",
                    "--onlyvisible",
                    "--pid",
                    str(os.getpid()),
                    "--name",
                    "Emocon",
                ],
                stderr=subprocess.DEVNULL,
                text=True,
                timeout=1,
            ).strip().splitlines()
            if out:
                return int(out[0])
        except Exception:
            pass
        return 0

    def _ensure_vkbd(self):
        self._delivery.ensure_ibus()
        return self._delivery.ensure_vkbd()

    def _get_monitor_rects(self):
        rects = []
        try:
            display = Gdk.Display.get_default()
            if display is not None:
                mons = display.get_monitors()
                for i in range(mons.get_n_items()):
                    m = mons.get_item(i)
                    if m is not None:
                        g = m.get_geometry()
                        if g.width > 0 and g.height > 0:
                            rects.append((int(g.x), int(g.y), int(g.width), int(g.height)))
        except Exception:
            pass
        if not rects:
            scr = x11util.get_screen_size()
            if scr is not None:
                rects.append((0, 0, scr[0], scr[1]))
        return rects

    def _monitor_for_point(self, px, py):
        rects = self._get_monitor_rects()
        for rx, ry, rw, rh in rects:
            if rx <= px < rx + rw and ry <= py < ry + rh:
                return (rx, ry, rw, rh)
        return rects[0] if rects else None

    def _clamp_to_rect(self, x, y, rx, ry, rw, rh, margin=12):
        min_x = rx + margin
        min_y = ry + margin
        max_x = max(min_x, rx + rw - self._panel_w - margin)
        max_y = max(min_y, ry + rh - self._panel_h - margin)
        return (
            max(min_x, min(int(x), max_x)),
            max(min_y, min(int(y), max_y)),
        )

    def _clamp_position(self, x, y):
        mon = self._monitor_for_point(x + self._panel_w // 2, y + self._panel_h // 2)
        if mon is None:
            return (max(0, int(x)), max(0, int(y)))
        return self._clamp_to_rect(x, y, *mon)

    def _center_on_monitor(self, mon=None):
        if mon is None:
            # Prefer the monitor the user is currently on (mapped window -> bridge -> pointer -> primary)
            if self._xid and self.get_mapped():
                cur = x11util.get_window_position(self._xid)
                if cur is not None:
                    mon = self._monitor_for_point(
                        cur[0] + self._panel_w // 2, cur[1] + self._panel_h // 2
                    )
            if mon is None:
                pm = self._delivery.bridge_get_pointer_monitor()
                if pm is not None and pm[4] > 0 and pm[5] > 0:
                    mon = (pm[2], pm[3], pm[4], pm[5])
            if mon is None:
                ptr = x11util.get_pointer_position()
                if ptr is not None and ptr != (0, 0):
                    mon = self._monitor_for_point(ptr[0], ptr[1])
            if mon is None:
                rects = self._get_monitor_rects()
                mon = rects[0] if rects else None
        if mon is None:
            return None
        rx, ry, rw, rh = mon
        return self._clamp_to_rect(
            rx + (rw - self._panel_w) // 2,
            ry + int((rh - self._panel_h) * 0.38),
            rx, ry, rw, rh,
        )

    def _compute_initial_position(self):
        mode = self._placement_mode
        if mode == "remember" and self._saved_pos is not None:
            return self._clamp_position(self._saved_pos[0], self._saved_pos[1])
        if mode == "cursor":
            pm = self._delivery.bridge_get_pointer_monitor()
            if pm is not None and pm[4] > 0 and pm[5] > 0:
                px, py, mx, my, mw, mh = pm
                below_y = py + 18
                ty = below_y if (below_y + self._panel_h + 12 <= my + mh) else (py - self._panel_h - 18)
                return self._clamp_to_rect(px - self._panel_w // 2, ty, mx, my, mw, mh)
            ptr = x11util.get_pointer_position()
            if ptr is not None and ptr != (0, 0):
                px, py = ptr
                mon = self._monitor_for_point(px, py)
                if mon is not None:
                    mx, my, mw, mh = mon
                    below_y = py + 18
                    ty = below_y if (below_y + self._panel_h + 12 <= my + mh) else (py - self._panel_h - 18)
                    return self._clamp_to_rect(px - self._panel_w // 2, ty, mx, my, mw, mh)
        return self._center_on_monitor()

    def _apply_pre_map_position(self):
        xid = self._xid or self._get_x11_xid()
        if not xid:
            return
        self._xid = xid
        pos = self._compute_initial_position()
        if pos is not None:
            x11util.set_position_hint(xid, pos[0], pos[1], self._panel_w, self._panel_h)
            self._initial_placed_pos = pos
            self._last_observed_pos = pos

    def _apply_initial_position(self):
        if not self._xid:
            return False
        pos = self._initial_placed_pos or self._compute_initial_position()
        if pos is not None:
            x11util.move_window(self._xid, pos[0], pos[1])
            self._initial_placed_pos = pos
            self._last_observed_pos = pos
        return False

    def _has_user_dragged(self, pos):
        if pos is None:
            return False
        if self._initial_placed_pos is None:
            return True
        return (
            abs(pos[0] - self._initial_placed_pos[0]) > 8
            or abs(pos[1] - self._initial_placed_pos[1]) > 8
        )

    def _save_window_position(self, pos=None):
        if pos is None and self._xid:
            pos = x11util.get_window_position(self._xid)
        if pos is None or not self._has_user_dragged(pos):
            return
        clamped = self._clamp_position(pos[0], pos[1])
        if clamped != self._saved_pos:
            self._saved_pos = clamped
            self._initial_placed_pos = clamped
            emocon_config.update_config(window_x=clamped[0], window_y=clamped[1])

    def _apply_x11_window(self):
        self._ensure_vkbd()
        xid = self._get_x11_xid()
        if xid:
            self._xid = xid
            x11util.set_window_states(xid, above=self._always_on_top, sticky=True)
            x11util.set_accept_input(xid, self._search_active)
            if not self._pos_applied:
                self._pos_applied = True
                self._apply_initial_position()
                GLib.timeout_add(60, self._apply_initial_position)
            if self._track_id is None:
                self._track_id = GLib.timeout_add(100, self._track_active_window)
        return False

    def _on_search_clicked(self, gesture, _n_press, _x, _y):
        ts = 0
        try:
            ts = int(gesture.get_current_event_time() or 0)
        except Exception:
            ts = 0
        self._activate_search_focus(timestamp=ts)

    def _activate_search_focus(self, timestamp=0, target_entry=None):
        if not self._search_active:
            cur_xid = x11util.get_focused_x11_window()
            self._pre_search_xid = cur_xid if (cur_xid and cur_xid != self._xid) else 0
        self._search_active = True
        self._search_activating = True
        self._focus_target_entry = target_entry or self.search_entry
        xid = self._xid or self._get_x11_xid()
        if xid:
            self._xid = xid
            x11util.set_accept_input(xid, True)
            x11util.set_window_states(xid, above=self._always_on_top, sticky=True)
            x11util.activate_window(xid, timestamp=timestamp)
        try:
            self.present()
        except Exception:
            pass
        self._focus_search_entry()
        GLib.timeout_add(40, self._focus_search_entry)
        GLib.timeout_add(110, self._finish_search_activating)

    def _focus_search_entry(self):
        if self._search_active:
            try:
                entry = getattr(self, "_focus_target_entry", None) or self.search_entry
                entry.grab_focus()
            except Exception:
                pass
        return False

    def _finish_search_activating(self):
        self._search_activating = False
        if self._search_active:
            try:
                entry = getattr(self, "_focus_target_entry", None) or self.search_entry
                entry.grab_focus()
            except Exception:
                pass
        return False

    def _on_is_active_changed(self, _window, _param):
        if self._search_active and not self._search_activating and not self.is_active():
            # User clicked outside Emocon; return to non-focus-stealing mode.
            self._search_active = False
            if self._xid:
                x11util.set_accept_input(self._xid, False)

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
        if self._xid and self._pos_applied:
            pos = x11util.get_window_position(self._xid)
            if pos is not None:
                if pos != self._last_observed_pos:
                    self._last_observed_pos = pos
                    self._pos_stable_ticks = 0
                elif pos != self._saved_pos:
                    self._pos_stable_ticks += 1
                    if self._pos_stable_ticks == 5:
                        self._save_window_position(pos)
        self._sync_window_size()
        return True

    def _sync_window_size(self):
        w = self.get_width()
        h = self.get_height()
        if w < 300 or h < 300:
            return
        cur = (int(w), int(h))
        if cur[0] != self._panel_w or cur[1] != self._panel_h:
            self._panel_w, self._panel_h = cur
            self._reflow_grids_for_width(cur[0])
        if cur != self._last_observed_size:
            self._last_observed_size = cur
            self._size_stable_ticks = 0
        elif cur != self._saved_size and cur != (self._default_panel_w, self._default_panel_h):
            self._size_stable_ticks += 1
            if self._size_stable_ticks == 5:
                self._saved_size = cur
                emocon_config.update_config(window_w=cur[0], window_h=cur[1])

    def _reflow_grids_for_width(self, width):
        avail = max(280, int(width) - 34)
        emoji_cols = max(5, (avail + 5) // 55)
        kao_cols = max(2, (avail + 6) // 110)
        sym_cols = max(5, (avail + 5) // 54)
        self.emoji_page.set_grid_cols(emoji_cols)
        self.kaomoji_page.set_grid_cols(kao_cols)
        self.symbols_page.set_grid_cols(sym_cols)

    def _apply_theme(self, mode):
        self._theme_mode = mode if mode in emocon_config.THEME_CHOICES else "dark"
        sm = self._style_manager
        if self._theme_mode == "dark":
            sm.set_color_scheme(Adw.ColorScheme.FORCE_DARK)
            is_dark = True
        elif self._theme_mode == "light":
            sm.set_color_scheme(Adw.ColorScheme.FORCE_LIGHT)
            is_dark = False
        else:
            sm.set_color_scheme(Adw.ColorScheme.DEFAULT)
            is_dark = bool(sm.get_dark())
        if is_dark:
            self.add_css_class("dark")
            self.remove_css_class("light")
        else:
            self.add_css_class("light")
            self.remove_css_class("dark")

    def _on_system_dark_changed(self, *_args):
        if self._theme_mode == "system":
            self._apply_theme("system")

    # --------------------------------------------------------------- build UI

    def _build_ui(self):
        root = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        root.add_css_class("emocon-panel")
        self.set_content(root)

        # Draggable title row
        title_handle = Gtk.WindowHandle()
        title_handle.set_child(self._build_title_row())
        title_handle.set_margin_top(10)
        title_handle.set_margin_bottom(6)
        root.append(title_handle)

        # Persistent top navigation bar: Emoji | Kaomoji | Symbols
        self.tab_strip = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=4)
        self.tab_strip.add_css_class("emocon-tabstrip")
        self.tab_strip.set_margin_start(12)
        self.tab_strip.set_margin_end(12)
        self.tab_strip.set_margin_bottom(4)
        self.tab_buttons = []
        self.tab_indicators = []
        for name, icon_kind, label_text in TAB_SPECS:
            btn, ind = make_top_tab_button(
                icon_kind,
                label_text,
                name == self.page,
                lambda n=name: self.show_page(n),
            )
            self.tab_strip.append(btn)
            self.tab_buttons.append(btn)
            self.tab_indicators.append(ind)
        root.append(self.tab_strip)

        # Inner category toolbar slot (stays right underneath persistent top bar)
        self.inner_bar_slot = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        root.append(self.inner_bar_slot)

        # Search bar (visible on Emoji tab; CAPTURE gesture ensures click focuses)
        self.search_entry = Gtk.Entry()
        self.search_entry.set_placeholder_text("Search emojis")
        self.search_entry.add_css_class("emocon-search")
        self.search_entry.set_icon_from_icon_name(
            Gtk.EntryIconPosition.PRIMARY, "edit-find-symbolic"
        )
        self.search_entry.set_icon_activatable(Gtk.EntryIconPosition.PRIMARY, False)
        self.search_entry.set_icon_activatable(Gtk.EntryIconPosition.SECONDARY, True)
        self.search_entry.connect("changed", self._on_search_changed)
        self.search_entry.connect("icon-press", self._on_search_icon_press)

        search_click = Gtk.GestureClick()
        search_click.set_propagation_phase(Gtk.PropagationPhase.CAPTURE)
        search_click.connect("pressed", self._on_search_clicked)
        self.search_entry.add_controller(search_click)

        self.search_entry.set_width_chars(1)
        self.search_entry.set_size_request(-1, 34)
        self.search_entry.set_hexpand(True)
        self.search_entry.set_margin_start(16)
        self.search_entry.set_margin_end(16)
        self.search_entry.set_margin_top(4)
        self.search_entry.set_margin_bottom(6)
        root.append(self.search_entry)

        # Modular pages
        self.emoji_page = EmojiPage(
            catalog=self.catalog,
            on_activate_emoji=self._activate_emoji,
            on_activate_text=self._activate_text_item,
            on_hover=self._set_hover_text,
            on_context_emoji=self._open_emoji_actions,
            on_context_text=self._open_text_actions,
        )
        self.kaomoji_page = KaomojiPage(
            panels=self.panels,
            on_activate_text=self._activate_text_item,
            on_hover=self._set_hover_text,
            on_context_text=self._open_text_actions,
            on_add_custom=self._open_add_snippet,
        )
        self.symbols_page = SymbolsPage(
            panels=self.panels,
            on_activate_text=self._activate_text_item,
            on_hover=self._set_hover_text,
            on_context_text=self._open_text_actions,
        )
        self._pages = {
            "emoji": self.emoji_page,
            "kaomoji": self.kaomoji_page,
            "symbols": self.symbols_page,
        }

        self.settings_page = SettingsPage(
            on_back=lambda: self.toggle_settings(False),
            on_theme_changed=self._on_theme_changed,
            on_placement_changed=self._on_placement_changed,
            on_recents_expanded_changed=self._on_recents_expanded_setting,
            on_recent_limit_changed=self._on_recent_limit_changed,
            on_close_on_pick_changed=self._on_close_on_pick_changed,
            on_always_on_top_changed=self._on_always_on_top_changed,
            on_tone_changed=self.set_tone,
            on_clear_recents=self.clear_all_recents,
            on_reset_position=self.reset_saved_position,
            on_export_config=self._export_config_dialog,
            on_import_config=self._import_config_dialog,
        )

        self.content_stack = Gtk.Stack()
        self.content_stack.set_vexpand(True)
        self.content_stack.set_transition_type(Gtk.StackTransitionType.NONE)
        self.content_stack.add_named(self.emoji_page.widget, "emoji")
        self.content_stack.add_named(self.kaomoji_page.widget, "kaomoji")
        self.content_stack.add_named(self.symbols_page.widget, "symbols")
        self.content_stack.add_named(self.settings_page.widget, "settings")
        root.append(self.content_stack)

        # Docked right-click action sheet (Pin, one-off skin tones, custom tags & snippets)
        self.action_sheet = ActionSheet(
            catalog=self.catalog,
            is_pinned=self.emoji_page.is_pinned,
            on_toggle_pin=self.emoji_page.toggle_pin,
            on_pick_tone_variant=self._activate_emoji,
            get_custom_tags=self.emoji_page.get_custom_tags,
            on_save_custom_tags=self.emoji_page.set_custom_tags,
            on_request_focus=lambda ts, entry: self._activate_search_focus(
                timestamp=ts, target_entry=entry
            ),
            on_dismissed=self._release_search_focus,
            is_custom_snippet=self.kaomoji_page.is_custom_item,
            on_add_snippet=self._on_add_custom_snippet,
            on_delete_snippet=self._on_delete_custom_snippet,
        )
        root.append(self.action_sheet.revealer)

        # Compact 1-line hover footer + subtle bottom-right resize grip
        footer = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        footer.add_css_class("emocon-footer")
        self._footer_default_hint = "Right-click to pin, tag, or pick tone"
        self.footer_label = Gtk.Label(label=self._footer_default_hint)
        self.footer_label.add_css_class("emocon-footer-label")
        self.footer_label.set_xalign(0)
        self.footer_label.set_hexpand(True)
        self.footer_label.set_max_width_chars(1)
        self.footer_label.set_ellipsize(3)
        footer.append(self.footer_label)

        grip = Gtk.DrawingArea()
        grip.add_css_class("emocon-resize-grip")
        grip.set_content_width(14)
        grip.set_content_height(14)
        grip.set_valign(Gtk.Align.END)
        grip.set_cursor_from_name("se-resize")
        grip.set_draw_func(self._draw_resize_grip)
        attach_hover(grip, "Drag to resize · Double-click to reset size", self._set_hover_text)
        grip_click = Gtk.GestureClick()
        grip_click.set_button(1)
        grip_click.connect("pressed", self._on_resize_grip_pressed)
        grip.add_controller(grip_click)
        footer.append(grip)
        root.append(footer)

        if self._panel_w != self._default_panel_w:
            self._reflow_grids_for_width(self._panel_w)

        keys = Gtk.EventControllerKey.new()
        keys.connect("key-pressed", self._on_key_pressed)
        self.add_controller(keys)

        self.connect("realize", self._on_window_realize)
        self.connect("map", self._on_window_map)
        self.connect("notify::is-active", self._on_is_active_changed)

    def _build_title_row(self):
        row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        row.set_margin_start(16)
        row.set_margin_end(12)
        row.set_valign(Gtk.Align.CENTER)

        title = Gtk.Label(label="Emocon")
        title.add_css_class("emocon-title")
        title.set_hexpand(True)
        title.set_xalign(0)
        title.set_valign(Gtk.Align.CENTER)
        row.append(title)

        self.settings_btn = Gtk.Button()
        self.settings_btn.add_css_class("emocon-closebtn")
        self.settings_btn.set_size_request(26, 26)
        self.settings_btn.set_valign(Gtk.Align.CENTER)
        self.settings_btn.set_can_focus(False)
        self.settings_btn.connect("clicked", lambda *_: self.toggle_settings())
        attach_hover(self.settings_btn, "Settings", self._set_hover_text)

        gear_area = Gtk.DrawingArea()
        gear_area.set_content_width(16)
        gear_area.set_content_height(16)
        gear_area.set_halign(Gtk.Align.CENTER)
        gear_area.set_valign(Gtk.Align.CENTER)
        gear_area.set_draw_func(draw_title_gear)
        self.settings_btn.set_child(gear_area)
        row.append(self.settings_btn)

        close_btn = Gtk.Button()
        close_btn.add_css_class("emocon-closebtn")
        close_btn.set_size_request(26, 26)
        close_btn.set_valign(Gtk.Align.CENTER)
        close_btn.set_can_focus(False)
        close_btn.connect("clicked", lambda *_: self._close_panel())
        attach_hover(close_btn, "Close", self._set_hover_text)

        close_area = Gtk.DrawingArea()
        close_area.set_content_width(16)
        close_area.set_content_height(16)
        close_area.set_halign(Gtk.Align.CENTER)
        close_area.set_valign(Gtk.Align.CENTER)
        close_area.set_draw_func(draw_title_close)
        close_btn.set_child(close_area)
        row.append(close_btn)
        return row

    # ------------------------------------------------------------ navigation

    def _update_tab_indicators(self):
        idx = PAGE_TAB_INDEX.get(self.page, 0)
        for i, (btn, ind) in enumerate(zip(self.tab_buttons, self.tab_indicators)):
            if i == idx:
                btn.add_css_class("active")
                ind.remove_css_class("inactive")
            else:
                btn.remove_css_class("active")
                ind.add_css_class("inactive")

    def _refresh_page_chrome(self):
        if self._in_settings:
            self.settings_btn.add_css_class("active")
            self.inner_bar_slot.set_visible(False)
            self.search_entry.set_visible(False)
            self.settings_page.sync_from_config()
            self.content_stack.set_visible_child_name("settings")
            return

        self.settings_btn.remove_css_class("active")
        self.inner_bar_slot.set_visible(True)
        self._update_tab_indicators()
        placeholders = {
            "emoji": "Search emojis",
            "kaomoji": "Search kaomoji",
            "symbols": "Search symbols",
        }
        self.search_entry.set_placeholder_text(placeholders.get(self.page, "Search"))
        self.search_entry.set_visible(True)

        desired_bar = self._pages[self.page].toolbar
        if desired_bar is not self._current_inner_bar:
            child = self.inner_bar_slot.get_first_child()
            if child is not None:
                self.inner_bar_slot.remove(child)
            self.inner_bar_slot.append(desired_bar)
            self._current_inner_bar = desired_bar

        if self.page == "kaomoji":
            self.kaomoji_page.ensure_built()
        elif self.page == "symbols":
            self.symbols_page.ensure_built()

        self.content_stack.set_visible_child_name(self.page)

    def _set_hover_text(self, text):
        lbl = getattr(self, "footer_label", None)
        if lbl is None:
            return
        if text:
            lbl.set_text(text)
            lbl.add_css_class("active")
        else:
            lbl.set_text(self._footer_default_hint)
            lbl.remove_css_class("active")

    def _open_emoji_actions(self, base_entry, shown_entry):
        self.action_sheet.show_emoji(base_entry, shown_entry)

    def _open_text_actions(self, kind, text):
        self.action_sheet.show_text_item(kind, text)

    def _open_add_snippet(self):
        self.action_sheet.show_add_snippet()

    def _on_add_custom_snippet(self, text, tags):
        self.kaomoji_page.add_custom_item(text, tags)
        if self.page == "emoji" and self.query.strip():
            self.emoji_page.render()

    def _on_delete_custom_snippet(self, text):
        self.kaomoji_page.remove_custom_item(text)
        if self.page == "emoji" and self.query.strip():
            self.emoji_page.render()

    def _export_config_dialog(self, done_cb):
        try:
            from gi.repository import Gio

            dlg = Gtk.FileDialog(title="Export Emocon Backup")
            dlg.set_initial_name("emocon-backup.json")
            dlg.set_initial_folder(Gio.File.new_for_path(os.path.expanduser("~")))

            def on_saved(d, res):
                try:
                    gfile = d.save_finish(res)
                    path = gfile.get_path() if gfile else None
                    if path:
                        emocon_config.export_config_to_file(path)
                        done_cb(True)
                except Exception:
                    pass

            dlg.save(self, None, on_saved)
        except Exception:
            try:
                fallback = os.path.join(os.path.expanduser("~"), "emocon-backup.json")
                emocon_config.export_config_to_file(fallback)
                done_cb(True)
            except Exception:
                done_cb(False)

    def _import_config_dialog(self, done_cb):
        try:
            from gi.repository import Gio

            dlg = Gtk.FileDialog(title="Import Emocon Backup")
            dlg.set_initial_folder(Gio.File.new_for_path(os.path.expanduser("~")))

            def on_opened(d, res):
                try:
                    gfile = d.open_finish(res)
                    path = gfile.get_path() if gfile else None
                    if path:
                        self.import_config_from_path(path)
                        done_cb(True)
                except Exception:
                    pass

            dlg.open(self, None, on_opened)
        except Exception:
            done_cb(False)

    def import_config_from_path(self, path):
        cfg = emocon_config.import_config_from_file(path)
        self._apply_theme(cfg.get("theme", "dark"))
        self._placement_mode = cfg.get("placement_mode", "cursor")
        self._close_on_pick = bool(cfg.get("close_on_pick", False))
        self._always_on_top = bool(cfg.get("always_on_top", True))
        if self._xid:
            x11util.set_window_states(self._xid, above=self._always_on_top, sticky=True)
        self.emoji_page.reload_from_config()
        self.kaomoji_page.reload_from_config()
        self.symbols_page.reload_from_config()
        return cfg

    def toggle_settings(self, show=None):
        want = (not self._in_settings) if show is None else bool(show)
        self._in_settings = want
        if want:
            self.action_sheet.hide()
            self._release_search_focus()
        self._refresh_page_chrome()

    @staticmethod
    def _draw_resize_grip(area, cr, w, h):
        c = area.get_color()
        cr.set_source_rgba(c.red, c.green, c.blue, 0.45)
        cr.set_line_width(1.2)
        cr.set_line_cap(1)
        for offset in (4.0, 8.0, 12.0):
            cr.move_to(w - offset, h - 1.5)
            cr.line_to(w - 1.5, h - offset)
        cr.stroke()

    def _on_resize_grip_pressed(self, gesture, n_press, _x, _y):
        if n_press == 2:
            self.reset_window_size()
            return
        try:
            surface = self.get_surface()
            if surface is None or not hasattr(surface, "begin_resize"):
                return
            ev = gesture.get_current_event()
            device = gesture.get_device()
            ts = int(gesture.get_current_event_time() or 0)
            rx, ry = 0.0, 0.0
            if ev is not None:
                ok, ex, ey = ev.get_position()
                if ok:
                    rx, ry = float(ex), float(ey)
            surface.begin_resize(Gdk.SurfaceEdge.SOUTH_EAST, device, 1, rx, ry, ts)
        except Exception:
            pass

    def reset_window_size(self):
        self._saved_size = None
        self._panel_w = self._default_panel_w
        self._panel_h = self._default_panel_h
        self._last_observed_size = (self._panel_w, self._panel_h)
        self._size_stable_ticks = 0
        emocon_config.update_config(window_w=None, window_h=None)
        self._reflow_grids_for_width(self._panel_w)
        self.set_default_size(self._panel_w, self._panel_h)
        if self._xid:
            x11util.resize_window(self._xid, self._panel_w, self._panel_h)

    def _on_theme_changed(self, mode):
        self._apply_theme(mode)
        emocon_config.update_config(theme=self._theme_mode)

    def _on_recent_limit_changed(self, limit):
        self.emoji_page.set_recent_limit(limit)

    def _on_placement_changed(self, mode):
        self._placement_mode = mode
        emocon_config.update_config(placement_mode=mode)

    def _on_recents_expanded_setting(self, expanded):
        self.emoji_page.set_recents_expanded(expanded)

    def _on_close_on_pick_changed(self, enabled):
        self._close_on_pick = bool(enabled)
        emocon_config.update_config(close_on_pick=self._close_on_pick)

    def _on_always_on_top_changed(self, enabled):
        self._always_on_top = bool(enabled)
        emocon_config.update_config(always_on_top=self._always_on_top)
        if self._xid:
            x11util.set_window_states(self._xid, above=self._always_on_top, sticky=True)

    def clear_all_recents(self):
        self.emoji_page.clear_recents()
        self.kaomoji_page.clear_recents()
        self.symbols_page.clear_recents()

    def reset_saved_position(self):
        self._saved_pos = None
        self.reset_window_size()
        emocon_config.update_config(
            window_x=None, window_y=None, window_w=None, window_h=None
        )
        if self._xid:
            center = self._center_on_monitor()
            if center is not None:
                x11util.move_window(self._xid, center[0], center[1])
                self._initial_placed_pos = center
                self._last_observed_pos = center
                self._pos_stable_ticks = 0

    def _release_search_focus(self):
        if self._search_active:
            self._search_active = False
            self._search_activating = False
            if self._xid:
                x11util.set_accept_input(self._xid, False)

    def show_page(self, name):
        if name == "home":
            name = "emoji"
        if name not in PAGE_ORDER:
            return
        self._in_settings = False
        self.action_sheet.hide()
        if name != self.page:
            if self._debounce_id:
                GLib.source_remove(self._debounce_id)
                self._debounce_id = None
            if self.search_entry.get_text():
                self.search_entry.set_text("")
                if self._debounce_id:
                    GLib.source_remove(self._debounce_id)
                    self._debounce_id = None
                self.query = ""
                self._pages[self.page].set_query("")
            self._release_search_focus()
        self.page = name
        self.current_tab = PAGE_TAB_INDEX[name]
        self._refresh_page_chrome()

    def show_emoji_category(self, name):
        self.show_page("emoji")
        self.emoji_page.set_category(name)

    def select_kaomoji_chip(self, name):
        self.show_page("kaomoji")
        self.kaomoji_page.select_chip(name)

    def select_symbols_chip(self, name):
        self.show_page("symbols")
        self.symbols_page.select_chip(name)

    def set_tone(self, index):
        self.emoji_page.set_tone(index)

    def toggle_recents_expanded(self):
        self.emoji_page.toggle_recents_expanded()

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
        self._pages[self.page].set_query(self.query)
        return False

    def _on_search_icon_press(self, _entry, icon_pos, *_extra):
        if icon_pos == Gtk.EntryIconPosition.SECONDARY:
            self.search_entry.set_text("")
            self._release_search_focus()

    def focus_search(self):
        self._activate_search_focus()

    # ------------------------------------------------------------ delivery

    def _set_clipboard(self, text):
        self.get_clipboard().set(text)

    def _activate_emoji(self, entry):
        chars = entry["chars"]
        hexcode = entry["hexcode"]
        has_direct = self._delivery.has_direct_input()
        if not has_direct:
            self._set_clipboard(chars)
        emocon_config.record_usage(hexcode)
        self.emoji_page.record_recent(hexcode)
        self._deliver_to_focused_app(text=chars if has_direct else None)

    def _activate_text_item(self, kind, text):
        has_direct = self._delivery.has_direct_input()
        if not has_direct:
            self._set_clipboard(text)
        item_kind = "kaomoji" if kind == "kaomoji" else "symbol"
        self.emoji_page.record_recent_item(item_kind, text)
        self._deliver_to_focused_app(text=text if has_direct else None)

    def _deliver_to_focused_app(self, text=None):
        if os.environ.get("EMOCON_SELFTEST"):
            return
        if self._restoring_focus:
            return

        # Never hide/reopen if we can return focus cleanly without unmapping!
        if self._search_active or self.is_active():
            pre_xid = self._pre_search_xid
            self._pre_search_xid = 0
            self._release_search_focus()
            # 1. Ask bridge to focus previous window without hiding, then commit atomically
            if self._delivery.bridge_focus_last():
                GLib.timeout_add(45, self._paste_visible_tick, text)
                return
            # 2. Pure X11 session (not Wayland): activate previous X11 window directly
            if not os.environ.get("WAYLAND_DISPLAY") and pre_xid and pre_xid != self._xid:
                x11util.activate_window(pre_xid)
                GLib.timeout_add(45, self._paste_visible_tick, text)
                return
            # 3. Wayland session when bridge isn't reloaded yet: withdraw Emocon so Mutter
            #    hands focus straight back to the previous app, commit, then remap no-focus.
            self._restore_and_paste(text)
            return

        if self._search_active:
            self._release_search_focus()
        GLib.timeout_add(20, self._paste_visible_tick, text)

    def _paste_visible_tick(self, text=None):
        self._send_text_or_ctrl_v(text)
        if self._close_on_pick:
            GLib.timeout_add(120, lambda: (self._close_panel(), False)[1])
        return False

    def _send_text_or_ctrl_v(self, text=None):
        return self._delivery.send_text_or_ctrl_v(
            text=text, target_xid=self._last_target_xid, own_xid=self._xid
        )

    def _restore_and_paste(self, text=None):
        if self._restoring_focus:
            return
        self._restoring_focus = True
        self._search_active = False
        self._pre_unmap_pos = (
            x11util.get_window_position(self._xid)
            if self._xid
            else None
        ) or self._last_observed_pos or self._initial_placed_pos
        try:
            self.set_focus(None)
        except Exception:
            pass
        if self._xid and x11util.unmap_window(self._xid):
            self._used_x11_unmap = True
            GLib.timeout_add(75, self._restore_paste_step, text)
        else:
            self._used_x11_unmap = False
            self.hide()
            GLib.timeout_add(120, self._restore_paste_step, text)

    def _restore_paste_step(self, text=None):
        self._send_text_or_ctrl_v(text)
        if self._close_on_pick:
            self._restoring_focus = False
            GLib.timeout_add(120, lambda: (self._close_panel(), False)[1])
            return False
        delay = 85 if getattr(self, "_used_x11_unmap", False) else 150
        GLib.timeout_add(delay, self._restore_show_step)
        return False

    def _restore_show_step(self):
        saved_pos = getattr(self, "_pre_unmap_pos", None)
        if getattr(self, "_used_x11_unmap", False) and self._xid:
            x11util.map_window_no_focus(
                self._xid,
                above=self._always_on_top,
                sticky=True,
                pos=saved_pos,
                size=(self._panel_w, self._panel_h),
            )
            GLib.timeout_add(60, self._post_show_x11)
            self._restoring_focus = False
            return False

        xid = self._get_x11_xid() or self._xid
        if xid:
            self._xid = xid
            if saved_pos is not None:
                x11util.set_position_hint(
                    xid, saved_pos[0], saved_pos[1], self._panel_w, self._panel_h
                )
            x11util.set_accept_input(xid, False)
            x11util.set_window_states(xid, above=self._always_on_top, sticky=True)
        try:
            surface = self.get_surface()
            if surface is not None and hasattr(surface, "set_user_time"):
                surface.set_user_time(0)
        except Exception:
            pass
        self.set_visible(True)
        xid2 = self._get_x11_xid() or self._xid
        if xid2:
            self._xid = xid2
            x11util.set_accept_input(xid2, False)
            x11util.set_window_states(xid2, above=self._always_on_top, sticky=True)
            if saved_pos is not None:
                x11util.move_window(xid2, saved_pos[0], saved_pos[1])
        GLib.timeout_add(80, self._post_show_x11)
        self._restoring_focus = False
        return False

    def _post_show_x11(self):
        xid = self._get_x11_xid()
        if xid:
            self._xid = xid
        if self._xid:
            x11util.set_accept_input(self._xid, False)
            x11util.set_window_states(self._xid, above=self._always_on_top, sticky=True)
            saved_pos = getattr(self, "_pre_unmap_pos", None)
            if saved_pos is not None:
                x11util.move_window(self._xid, saved_pos[0], saved_pos[1])
                self._last_observed_pos = saved_pos
        return False

    # ------------------------------------------------------------ keyboard

    def _current_grid_buttons(self):
        if self.page == "emoji":
            return self.emoji_page.get_nav_buttons()
        return self._pages[self.page].get_buttons()

    def _grid_columns(self):
        if self.page == "kaomoji":
            return self.kaomoji_page.cols
        if self.page == "symbols":
            return self.symbols_page.cols
        return self.emoji_page.cols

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
        target = next((b for b in buttons if b.has_css_class("cell-selected")), buttons[0])
        target.emit("clicked")
        return True

    def _close_panel(self):
        self._save_window_position()
        self.hide()
        app = self.get_application()
        if app is not None:
            GLib.timeout_add(40, lambda: (app.quit(), False)[1])

    def _search_has_focus(self):
        if self.search_entry.has_focus():
            return True
        try:
            delegate = self.search_entry.get_delegate()
            if delegate is not None and delegate.has_focus():
                return True
        except Exception:
            pass
        return False

    def _on_key_pressed(self, _controller, keyval, _keycode, state):
        if keyval == Gdk.KEY_Escape:
            if self.action_sheet.is_open:
                self.action_sheet.hide()
                return True
            if self._in_settings:
                self.toggle_settings(False)
                return True
            if self.search_entry.get_visible() and self.search_entry.get_text():
                self.search_entry.set_text("")
                self._release_search_focus()
                return True
            self._close_panel()
            return True
        if self.action_sheet.is_open and self.action_sheet.tags_has_focus():
            return False
        if keyval in (Gdk.KEY_q, Gdk.KEY_Q) and state & Gdk.ModifierType.CONTROL_MASK:
            self._close_panel()
            return True
        if self.search_entry.get_visible() and self._search_has_focus():
            if keyval in (Gdk.KEY_Left, Gdk.KEY_Right):
                return False
            if keyval in (Gdk.KEY_Up, Gdk.KEY_Down):
                self._navigate_grid(keyval)
                return True
            if keyval in (Gdk.KEY_Return, Gdk.KEY_KP_Enter):
                return self._activate_focused()
        if keyval in (Gdk.KEY_Left, Gdk.KEY_Right, Gdk.KEY_Up, Gdk.KEY_Down):
            self._navigate_grid(keyval)
            return True
        if keyval in (Gdk.KEY_Return, Gdk.KEY_KP_Enter):
            return self._activate_focused()
        return False

    # ------------------------------------------------------------ accessors

    def _get_emoji_buttons(self):
        return self.emoji_page.get_buttons()

    def _get_recent_emoji_buttons(self):
        return self.emoji_page.get_recent_buttons()

    def _get_kaomoji_buttons(self):
        return self.kaomoji_page.get_buttons() if self.page == "kaomoji" else []

    def _get_symbols_buttons(self):
        return self.symbols_page.get_buttons() if self.page == "symbols" else []

    def selftest_state(self):
        if self.query.strip() and self.page == "emoji":
            result_count = len(self.emoji_page.filtered)
        else:
            result_count = len(self.emoji_page.get_buttons())
        clipboard_text = ""
        try:
            clipboard_text = self.get_clipboard().get_text() or ""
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
            "recents_expanded": bool(self.recents_expanded),
            "clipboard": clipboard_text,
        }
