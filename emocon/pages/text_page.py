"""Shared sectioned text-grid page base used by Kaomoji and Symbols tabs."""
import gi

gi.require_version("Gtk", "4.0")
from gi.repository import GLib, Gtk

from emocon import config as emocon_config
from emocon.action_sheet import describe_symbol
from emocon.search import search_kaomoji, search_symbols
from emocon.widgets import (
    attach_hover,
    attach_right_click,
    clear_box,
    make_cell_button,
    make_chip_toolbar,
    make_section_row,
)


class TextGridPage:
    """Reusable sectioned text-cell page with a scrollable category chip inner bar."""

    def __init__(
        self,
        *,
        kind,
        panels,
        order_key,
        data_key,
        recent_default_key,
        config_key,
        css_class,
        cols,
        cell_w,
        cell_h,
        col_space,
        row_space,
        margin_end,
        section_gap,
        on_activate_text,
        on_hover=None,
        on_context_text=None,
        on_add_custom=None,
    ):
        self.kind = kind
        self.panels = panels
        self.order_key = order_key
        self.data_key = data_key
        self.config_key = config_key
        self.css_class = css_class
        self.cols = cols
        self.cell_w = cell_w
        self.cell_h = cell_h
        self.col_space = col_space
        self.row_space = row_space
        self.margin_end = margin_end
        self.section_gap = section_gap
        self._on_activate_text = on_activate_text
        self._on_hover = on_hover
        self._on_context_text = on_context_text
        self._on_add_custom = on_add_custom

        cfg = emocon_config.load_config()
        default_recent = list(panels.get(recent_default_key, []))
        saved = list(cfg.get(config_key, []) or [])
        self.recent = saved if saved else default_recent
        self.custom_items = list(cfg.get("custom_kaomoji", [])) if kind == "kaomoji" else []

        self.active_chip = "Recent"
        self.query = ""
        self.filtered = []
        self._built = False
        self._buttons = []
        self._sections = {}
        self._offsets = {}
        self._recent_grid = None

        cat_order = panels.get(order_key, [])
        data_cats = panels.get(data_key, {})
        chips = [n for n in cat_order if n != "Recent" and n in data_cats]
        self.toolbar, self._set_chip_active = make_chip_toolbar(
            chips, self.active_chip, self.select_chip
        )

        self.widget = Gtk.ScrolledWindow()
        self.widget.set_policy(Gtk.PolicyType.EXTERNAL, Gtk.PolicyType.AUTOMATIC)
        self.widget.set_propagate_natural_width(False)
        self.widget.set_min_content_width(280)
        self.widget.add_css_class("emocon-scroll")
        self.content_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.content_box.set_margin_top(4)
        self.content_box.set_margin_bottom(24)
        self.widget.set_child(self.content_box)

    def ensure_built(self):
        if not self._built:
            self.render()

    def _make_item_button(self, text):
        btn = make_cell_button(
            text,
            self.css_class,
            self.cell_w,
            self.cell_h,
            lambda t=text: self._handle_click(t),
        )
        hover_txt = (
            f"{text}  {describe_symbol(text)}"
            if self.kind == "symbols"
            else f"{text}  kaomoji"
        )
        attach_hover(btn, hover_txt, self._on_hover)
        if self._on_context_text is not None:
            ctx_kind = "kaomoji" if self.kind == "kaomoji" else "symbol"
            attach_right_click(btn, lambda t=text, k=ctx_kind: self._on_context_text(k, t))
        return btn

    def _make_grid(self, items, selected_first=False):
        grid = Gtk.Grid()
        grid.set_column_homogeneous(True)
        grid.set_column_spacing(self.col_space)
        grid.set_row_spacing(self.row_space)
        grid.set_margin_start(16)
        grid.set_margin_end(self.margin_end)
        grid.set_margin_top(8)
        buttons = []
        for i, text in enumerate(items):
            btn = self._make_item_button(text)
            btn.set_hexpand(True)
            if selected_first and i == 0:
                btn.add_css_class("cell-selected")
            grid.attach(btn, i % self.cols, i // self.cols, 1, 1)
            buttons.append(btn)
        if 0 < len(items) < self.cols:
            for c in range(len(items), self.cols):
                sp = Gtk.Box()
                sp.set_size_request(self.cell_w, 1)
                sp.set_hexpand(True)
                grid.attach(sp, c, 0, 1, 1)
        return grid, buttons

    def set_grid_cols(self, cols):
        cols = max(2, int(cols))
        if cols == self.cols:
            return
        self.cols = cols
        if self._built:
            self.render()

    def render(self):
        clear_box(self.content_box)
        self._buttons = []
        self._sections = {}
        self._offsets = {}
        self._recent_grid = None
        self.filtered = []

        if self.query.strip():
            results = (
                search_kaomoji(self.query, self.panels, custom_kaomoji=self.custom_items)
                if self.kind == "kaomoji"
                else search_symbols(self.query, self.panels)
            )
            self.filtered = results
            if results:
                title = "Kaomoji" if self.kind == "kaomoji" else "Symbols"
                header, _ = make_section_row(title)
                self.content_box.append(header)
                grid, buttons = self._make_grid(results, selected_first=False)
                self._buttons.extend(buttons)
                self.content_box.append(grid)
            self._built = True
            return

        order = self.panels.get(self.order_key, ["Recent"])
        data = self.panels.get(self.data_key, {})
        y = 0
        for sec_index, name in enumerate(order):
            items = list(self.recent) if name == "Recent" else list(data.get(name, []))
            sec = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
            if sec_index > 0:
                sec.set_margin_top(self.section_gap)
            add_lbl = "+ Add" if (name == "Recent" and self._on_add_custom is not None) else None
            header, _ = make_section_row(
                name,
                action_label=add_lbl,
                action_callback=self._on_add_custom if add_lbl else None,
            )
            sec.append(header)
            grid, buttons = self._make_grid(items, selected_first=(name == "Recent"))
            if name == "Recent":
                self._recent_grid = grid
            self._buttons.extend(buttons)
            sec.append(grid)
            self.content_box.append(sec)
            self._sections[name] = sec
            self._offsets[name] = y
            rows = max(1, (len(items) + self.cols - 1) // self.cols)
            y += 27 + rows * (self.cell_h + self.row_space)

            if name == "Recent" and self.kind == "kaomoji" and self.custom_items:
                c_sec = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
                c_sec.set_margin_top(self.section_gap)
                c_hdr, _ = make_section_row("Custom")
                c_sec.append(c_hdr)
                c_texts = [it["text"] for it in self.custom_items]
                c_grid, c_btns = self._make_grid(c_texts, selected_first=False)
                self._buttons.extend(c_btns)
                c_sec.append(c_grid)
                self.content_box.append(c_sec)
                self._sections["Custom"] = c_sec
                self._offsets["Custom"] = y
                c_rows = max(1, (len(c_texts) + self.cols - 1) // self.cols)
                y += 27 + c_rows * (self.cell_h + self.row_space)
        self._built = True

    def _handle_click(self, text):
        recent = [text] + [t for t in self.recent if t != text]
        self.recent = recent[:24]
        emocon_config.update_config(**{self.config_key: self.recent})
        self._rebuild_recent_only()
        self._on_activate_text(self.kind, text)

    def _rebuild_recent_only(self):
        if self._recent_grid is None:
            return
        adj = self.widget.get_vadjustment()
        old_val = float(adj.get_value()) if adj is not None else 0.0
        clear_box(self._recent_grid)
        for i, text in enumerate(self.recent):
            btn = self._make_item_button(text)
            btn.set_hexpand(True)
            self._recent_grid.attach(btn, i % self.cols, i // self.cols, 1, 1)
        if 0 < len(self.recent) < self.cols:
            for c in range(len(self.recent), self.cols):
                sp = Gtk.Box()
                sp.set_size_request(self.cell_w, 1)
                sp.set_hexpand(True)
                self._recent_grid.attach(sp, c, 0, 1, 1)
        if adj is not None and old_val > 0.0:
            GLib.idle_add(lambda v=old_val: (adj.set_value(min(v, max(0.0, adj.get_upper() - adj.get_page_size()))), False)[1])

    def select_chip(self, name):
        if name not in self.panels.get(self.order_key, []):
            return
        self.active_chip = name
        self.ensure_built()
        self._set_chip_active(name)
        self._scroll_to_section(name)

    def _scroll_to_section(self, name):
        if name == "Recent":
            self.widget.get_vadjustment().set_value(0)
            return
        sec = self._sections.get(name)
        if sec is None:
            return
        fallback = self._offsets.get(name, 0)

        def _do():
            val = fallback
            try:
                gi.require_version("Graphene", "1.0")
                from gi.repository import Graphene

                pt = sec.compute_point(self.content_box, Graphene.Point().init(0, 0))
                if pt is not None:
                    val = pt.y
            except Exception:
                pass
            adj = self.widget.get_vadjustment()
            adj.set_value(max(0.0, float(val)))
            return False

        GLib.idle_add(_do)

    def set_query(self, query):
        self.query = query or ""
        self.widget.get_vadjustment().set_value(0)
        self.render()

    def clear_recents(self):
        self.recent = list(self.panels.get(f"{self.kind}_recent_default", []))
        emocon_config.update_config(**{self.config_key: []})
        if self._built:
            self._rebuild_recent_only()

    def is_custom_item(self, text):
        return any(it["text"] == text for it in self.custom_items)

    def add_custom_item(self, text, tags=None):
        txt = str(text or "").strip()
        if not txt:
            return
        clean_tags = [str(t).strip().lower() for t in (tags or []) if str(t).strip()]
        self.custom_items = [{"text": txt, "tags": clean_tags}] + [
            it for it in self.custom_items if it["text"] != txt
        ]
        emocon_config.update_config(custom_kaomoji=self.custom_items)
        if self._built:
            self.render()

    def remove_custom_item(self, text):
        self.custom_items = [it for it in self.custom_items if it["text"] != text]
        emocon_config.update_config(custom_kaomoji=self.custom_items)
        if self._built:
            self.render()

    def reload_from_config(self):
        cfg = emocon_config.load_config()
        saved = list(cfg.get(self.config_key, []) or [])
        default_recent = list(self.panels.get(f"{self.kind}_recent_default", []))
        self.recent = saved if saved else default_recent
        if self.kind == "kaomoji":
            self.custom_items = list(cfg.get("custom_kaomoji", []))
        if self._built:
            self.render()

    def get_buttons(self):
        return list(self._buttons)
