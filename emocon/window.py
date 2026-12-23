"""Emocon picker window — modular GTK4 + libadwaita emoji, kaomoji, and symbol picker."""
import os

if os.environ.get("DISPLAY"):
    os.environ.setdefault("GDK_BACKEND", "x11")

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")

from gi.repository import Adw, Gdk, GLib, Gtk

from emocon import config as emocon_config
from emocon import x11util
from emocon.data import EmojiCatalog, load_emoji_data
from emocon.delivery import DeliveryController
from emocon.icons import draw_title_close
from emocon.pages import EmojiPage, KaomojiPage, SymbolsPage
from emocon.widgets import make_top_tab_button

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


def _load_css():
    display = Gdk.Display.get_default()
    if display is None:
        return
    provider = Gtk.CssProvider()
    provider.load_from_path(CSS_PATH)
    Gtk.StyleContext.add_provider_for_display(
        display, provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
    )


class PickerWindow(Adw.ApplicationWindow):
    def __init__(self, emoji_data=None, **kwargs):
        super().__init__(**kwargs)
        self.set_title("Emocon")

        self.catalog = EmojiCatalog(emoji_data=emoji_data)
        self.panels = self.catalog.panels
        size = self.panels.get("panel_size", [360, 400])
        self.set_default_size(int(size[0]), int(size[1]))
        self.set_resizable(False)
        self.set_decorated(False)
        self.add_css_class("emocon-root")
        self.add_css_class("dark")
        _load_css()

        self.page = "emoji"
        self.current_tab = 0
        self.query = ""
        self._auto_paste = False
        self._debounce_id = None
        self._grid_focus_idx = 0
        self._xid = 0
        self._last_target_xid = 0
        self._track_id = None
        self._delivery = DeliveryController()
        self._search_active = False
        self._search_activating = False
        self._restoring_focus = False
        self._current_inner_bar = None

        self._build_ui()
        self._refresh_page_chrome()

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
        return self._delivery.ensure_vkbd()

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

    def _on_search_clicked(self, gesture, _n_press, _x, _y):
        ts = 0
        try:
            ts = int(gesture.get_current_event_time() or 0)
        except Exception:
            ts = 0
        self._activate_search_focus(timestamp=ts)

    def _activate_search_focus(self, timestamp=0):
        self._search_active = True
        self._search_activating = True
        xid = self._xid or self._get_x11_xid()
        if xid:
            self._xid = xid
            x11util.set_accept_input(xid, True)
            x11util.set_window_states(xid, above=True, sticky=True)
            x11util.activate_window(xid, timestamp=timestamp)
        try:
            if timestamp and hasattr(self, "present_with_time"):
                self.present_with_time(timestamp)
            else:
                self.present()
        except Exception:
            self.present()
        self._focus_search_entry()
        GLib.timeout_add(40, self._focus_search_entry)
        GLib.timeout_add(110, self._finish_search_activating)

    def _focus_search_entry(self):
        if self._search_active:
            try:
                self.search_entry.grab_focus()
            except Exception:
                pass
        return False

    def _finish_search_activating(self):
        self._search_activating = False
        if self._search_active:
            try:
                self.search_entry.grab_focus()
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
        return True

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
            btn.set_tooltip_text(label_text)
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
        )
        self.kaomoji_page = KaomojiPage(
            panels=self.panels,
            on_activate_text=self._activate_text_item,
        )
        self.symbols_page = SymbolsPage(
            panels=self.panels,
            on_activate_text=self._activate_text_item,
        )
        self._pages = {
            "emoji": self.emoji_page,
            "kaomoji": self.kaomoji_page,
            "symbols": self.symbols_page,
        }

        self.content_stack = Gtk.Stack()
        self.content_stack.set_vexpand(True)
        self.content_stack.set_margin_bottom(8)
        self.content_stack.set_transition_type(Gtk.StackTransitionType.NONE)
        self.content_stack.add_named(self.emoji_page.widget, "emoji")
        self.content_stack.add_named(self.kaomoji_page.widget, "kaomoji")
        self.content_stack.add_named(self.symbols_page.widget, "symbols")
        root.append(self.content_stack)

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

        close_btn = Gtk.Button()
        close_btn.add_css_class("emocon-closebtn")
        close_btn.set_size_request(26, 26)
        close_btn.set_valign(Gtk.Align.CENTER)
        close_btn.set_can_focus(False)
        close_btn.set_tooltip_text("Close")
        close_btn.connect("clicked", lambda *_: self._close_panel())

        close_area = Gtk.DrawingArea()
        close_area.set_content_width(14)
        close_area.set_content_height(14)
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
        self._update_tab_indicators()
        self.search_entry.set_visible(self.page == "emoji")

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

    def show_page(self, name):
        if name == "home":
            name = "emoji"
        if name not in PAGE_ORDER:
            return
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
        self.emoji_page.set_query(self.query)
        return False

    def _on_search_icon_press(self, _entry, icon_pos, _event):
        if icon_pos == Gtk.EntryIconPosition.SECONDARY:
            self.search_entry.set_text("")

    def focus_search(self):
        self._activate_search_focus()

    # ------------------------------------------------------------ delivery

    def _set_clipboard(self, text):
        self.get_clipboard().set(text)

    def _activate_emoji(self, entry):
        chars = entry["chars"]
        hexcode = entry["hexcode"]
        vkbd = self._ensure_vkbd()
        if vkbd is None:
            self._set_clipboard(chars)
        emocon_config.record_usage(hexcode)
        self.emoji_page.record_recent(hexcode)
        self._deliver_to_focused_app(text=chars if vkbd is not None else None)

    def _activate_text_item(self, _kind, text):
        vkbd = self._ensure_vkbd()
        if vkbd is None:
            self._set_clipboard(text)
        self._deliver_to_focused_app(text=text if vkbd is not None else None)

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

    def _send_text_or_ctrl_v(self, text=None):
        return self._delivery.send_text_or_ctrl_v(
            text=text, target_xid=self._last_target_xid, own_xid=self._xid
        )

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

    # ------------------------------------------------------------ keyboard

    def _current_grid_buttons(self):
        return self._pages[self.page].get_buttons()

    def _grid_columns(self):
        return 3 if self.page == "kaomoji" else 6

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
        if self.search_entry.get_visible() and self._search_has_focus():
            if keyval in (Gdk.KEY_Left, Gdk.KEY_Right):
                return False
            if keyval in (Gdk.KEY_Up, Gdk.KEY_Down) and self.page == "emoji":
                self._navigate_grid(keyval)
                return True
            if keyval in (Gdk.KEY_Return, Gdk.KEY_KP_Enter) and self.page == "emoji":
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
