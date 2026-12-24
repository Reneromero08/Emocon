"""Unified Emoji page: expandable mixed Recently Used (emojis, kaomoji, symbols) above regular emojis."""
import unicodedata

import gi

gi.require_version("Gtk", "4.0")
from gi.repository import GLib, Gtk, Pango

from emocon import config as emocon_config
from emocon.action_sheet import describe_symbol
from emocon.icons import CATEGORY_TOOL_ICONS
from emocon.search import search_emojis, search_kaomoji, search_symbols
from emocon.widgets import (
    attach_hover,
    attach_right_click,
    clear_box,
    draw_thin_scrollbar,
    make_cell_button,
    make_nav_button,
    make_section_row,
    make_tone_bar,
    refresh_tone_swatches,
)

COLLAPSED_RECENT_COUNT = 6
DEFAULT_STARTER_COUNT = 6
MIXED_GRID_COLS = 6
MIXED_CELL_W = 50
MIXED_CELL_H = 44
MIXED_COL_GAP = 5
MIXED_ROW_GAP = 5


def _visual_width(text):
    w = 0.0
    for ch in text:
        ea = unicodedata.east_asian_width(ch)
        w += 1.6 if ea in ("W", "F") else 1.0
    return w


def _mixed_item_span(item):
    """Systemic 6-column span (1, 2, or 3) based on visual width."""
    if item["kind"] != "kaomoji":
        return 1
    vw = _visual_width(item["value"])
    if vw <= 3.2:
        return 1
    if vw <= 13.5:
        return 2
    return 3


class EmojiPage:
    """Self-contained Emoji tab: inner category bar + unified Recents & Emoji grid + search."""

    def __init__(
        self,
        catalog,
        on_activate_emoji,
        on_activate_text=None,
        on_tone_changed=None,
        on_hover=None,
        on_context_emoji=None,
        on_context_text=None,
    ):
        self.catalog = catalog
        self._on_activate_emoji = on_activate_emoji
        self._on_activate_text = on_activate_text
        self._on_tone_changed = on_tone_changed
        self._on_hover = on_hover
        self._on_context_emoji = on_context_emoji
        self._on_context_text = on_context_text

        cfg = emocon_config.load_config()
        self.tone_index = max(0, min(5, int(cfg.get("tone_index", 0) or 0)))
        self.recents_expanded = bool(cfg.get("recents_expanded", True))
        self.recent_limit = int(cfg.get("recent_limit", 24) or 24)
        self.custom_tags = dict(cfg.get("custom_tags", {}) or {})
        self.cols = MIXED_GRID_COLS
        self._pinned_section_widget = None
        self._recent_section_widget = None
        self._category_buttons = []

        # Load pinned_items (emoji + kaomoji + symbol)
        self.pinned_items = []
        for it in cfg.get("pinned_items", []):
            if not isinstance(it, dict):
                continue
            kind, val = it.get("kind"), it.get("value")
            if not isinstance(val, str) or not val:
                continue
            if kind == "emoji" and val in self.catalog.by_hex:
                self.pinned_items.append({"kind": "emoji", "value": val})
            elif kind in ("kaomoji", "symbol"):
                self.pinned_items.append({"kind": kind, "value": val})

        # Load unified recent_items (emoji + kaomoji + symbol), migrating from emoji_recent if present
        raw_recent_items = cfg.get("recent_items", [])
        valid_items = []
        for it in raw_recent_items:
            if not isinstance(it, dict):
                continue
            kind = it.get("kind")
            val = it.get("value")
            if not isinstance(val, str) or not val:
                continue
            if kind == "emoji" and val in self.catalog.by_hex:
                valid_items.append({"kind": "emoji", "value": val})
            elif kind in ("kaomoji", "symbol"):
                valid_items.append({"kind": kind, "value": val})

        if valid_items:
            self._has_user_recents = True
            self.recent_items = valid_items[: emocon_config.MAX_RECENTS]
        else:
            saved_emoji = [h for h in cfg.get("emoji_recent", []) if h in self.catalog.by_hex]
            if saved_emoji:
                self._has_user_recents = True
                self.recent_items = [
                    {"kind": "emoji", "value": h}
                    for h in saved_emoji[: emocon_config.MAX_RECENTS]
                ]
            else:
                self._has_user_recents = False
                self.recent_items = [
                    {"kind": "emoji", "value": h}
                    for h in self.catalog.emoji_recent_default[:DEFAULT_STARTER_COUNT]
                ]

        self.categories = list(self.catalog.emoji_category_order)
        self.default_category = (
            self.categories[0] if self.categories else "Smiley faces and animals"
        )
        self.active_category = self.default_category
        self.query = ""
        self.filtered = []
        self._buttons = []
        self._extra_search_buttons = []
        self._pinned_buttons = []
        self._recent_buttons = []
        self._cat_cache = {}
        self._cat_indicators = {}
        self.tone_bar = make_tone_bar(self.tone_index, self.set_tone, show=False)

        self.toolbar = self._build_toolbar()
        self.widget, self.scroll, self.content_box = self._build_scroll_area()
        self.render()

    @property
    def emoji_recent(self):
        return [it["value"] for it in self.recent_items if it["kind"] == "emoji"]

    # --------------------------------------------------------------- widgets

    def _build_toolbar(self):
        tb = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=0)
        tb.add_css_class("emocon-toolstrip")
        tb.set_margin_start(12)
        tb.set_margin_end(12)
        tb.set_margin_bottom(6)
        self._cat_indicators = {}
        for name in self.categories:
            kind = CATEGORY_TOOL_ICONS.get(name, "symbol")
            btn, ind = make_nav_button(
                kind,
                self.active_category == name,
                lambda n=name: self.set_category(n),
                indicator=True,
                width=46,
            )
            btn.set_hexpand(True)
            attach_hover(btn, name, self._on_hover)
            self._cat_indicators[name] = ind
            tb.append(btn)
        return tb

    def _build_scroll_area(self):
        scroll = Gtk.ScrolledWindow()
        scroll.set_policy(Gtk.PolicyType.EXTERNAL, Gtk.PolicyType.AUTOMATIC)
        scroll.set_propagate_natural_width(False)
        scroll.set_min_content_width(280)
        scroll.add_css_class("emocon-scroll")

        overlay = Gtk.Overlay()
        overlay.set_child(scroll)

        bar = Gtk.DrawingArea()
        bar.set_content_width(2)
        bar.set_halign(Gtk.Align.END)
        bar.set_valign(Gtk.Align.FILL)
        bar.set_margin_end(4)
        bar.set_margin_top(4)
        bar.set_margin_bottom(12)
        bar.set_draw_func(lambda a, cr, w, h: draw_thin_scrollbar(scroll, a, cr, w, h))
        overlay.add_overlay(bar)

        scroll.get_vadjustment().connect("value-changed", lambda *_: bar.queue_draw())
        scroll.get_vadjustment().connect("changed", lambda *_: bar.queue_draw())

        content_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        content_box.set_margin_bottom(24)
        scroll.set_child(content_box)
        return overlay, scroll, content_box

    def _update_cat_indicators(self):
        for name, ind in self._cat_indicators.items():
            if name == self.active_category:
                ind.remove_css_class("inactive")
            else:
                ind.add_css_class("inactive")

    def _emoji_hover_text(self, btn):
        entry = getattr(btn, "_emoji_data", None)
        base = getattr(btn, "_base_emoji", None) or entry
        if entry is None:
            return ""
        name = entry.get("name", "")
        tags = self.custom_tags.get(base["hexcode"], []) if base else []
        if tags:
            return f"{entry['chars']}  {name}  ·  {', '.join(tags)}"
        return f"{entry['chars']}  {name}"

    def _make_emoji_button(self, entry, base_entry=None, selected=False, width=54, height=52):
        btn = make_cell_button(
            entry["chars"],
            "emocon-cell",
            width,
            height,
            lambda: self._on_button_clicked(btn),
        )
        btn._emoji_data = entry
        btn._base_emoji = base_entry if base_entry is not None else entry
        attach_hover(btn, lambda b=btn: self._emoji_hover_text(b), self._on_hover)
        if self._on_context_emoji is not None:
            attach_right_click(
                btn,
                lambda b=btn: self._on_context_emoji(b._base_emoji, b._emoji_data),
            )
        if selected:
            btn.add_css_class("cell-selected")
        return btn

    def _on_button_clicked(self, btn):
        entry = getattr(btn, "_emoji_data", None)
        if entry is not None:
            self._on_activate_emoji(entry)

    def _build_emoji_grid(self, entries, parent, apply_tone=True, selected=False, target_list=None):
        grid = Gtk.Grid()
        grid.set_column_homogeneous(True)
        grid.set_column_spacing(0)
        grid.set_row_spacing(4)
        grid.add_css_class("emocon-grid")
        grid.set_margin_start(16)
        grid.set_margin_end(14)
        grid.set_margin_top(6)
        out = target_list if target_list is not None else self._buttons
        cols = self.cols
        for i, base in enumerate(entries):
            shown = self.catalog.display_entry(base, self.tone_index, apply_tone=apply_tone)
            btn = self._make_emoji_button(shown, base_entry=base, selected=(selected and i == 0))
            btn.set_hexpand(True)
            grid.attach(btn, i % cols, i // cols, 1, 1)
            out.append(btn)
        if 0 < len(entries) < cols:
            for c in range(len(entries), cols):
                sp = Gtk.Box()
                sp.set_size_request(54, 1)
                sp.set_hexpand(True)
                grid.attach(sp, c, 0, 1, 1)
        parent.append(grid)
        return grid

    # ------------------------------------------------------------ unified recents

    def _visible_recent_items(self):
        capped = self.recent_items[: self.recent_limit]
        total = len(capped)
        if not self._has_user_recents:
            return capped[:DEFAULT_STARTER_COUNT], total
        if self.recents_expanded:
            return capped, total
        return capped[:COLLAPSED_RECENT_COUNT], total

    def _make_recent_item_button(self, item, span=1, selected=False):
        kind = item["kind"]
        val = item["value"]
        width = span * MIXED_CELL_W + (span - 1) * MIXED_COL_GAP
        if kind == "emoji":
            entry = self.catalog.by_hex.get(val)
            if entry is None:
                return None
            # Resolve true base entry so right-clicking a toned recent/pinned emoji
            # still shows its 6-tone quick picker and custom tags.
            base_entry = entry
            toks = val.split()
            stripped = [t for t in toks if t not in ("1F3FB", "1F3FC", "1F3FD", "1F3FE", "1F3FF")]
            if len(stripped) != len(toks):
                cand = self.catalog.by_hex.get(" ".join(stripped))
                if cand is None:
                    cand = self.catalog.by_hex.get(" ".join(stripped + ["FE0F"]))
                if cand is not None:
                    base_entry = cand
            btn = self._make_emoji_button(
                entry,
                base_entry=base_entry,
                selected=selected,
                width=width,
                height=MIXED_CELL_H,
            )
            btn.add_css_class("emocon-recent-emoji")
            btn.set_hexpand(True)
            btn.set_halign(Gtk.Align.FILL)
            btn.set_valign(Gtk.Align.FILL)
            return btn
        if kind == "symbol":
            btn = make_cell_button(
                val,
                "emocon-symcell",
                width,
                MIXED_CELL_H,
                lambda t=val: self._on_activate_text("symbols", t) if self._on_activate_text else None,
            )
            btn.add_css_class("emocon-recent-tile")
            btn.set_hexpand(True)
            btn.set_halign(Gtk.Align.FILL)
            btn.set_valign(Gtk.Align.FILL)
            attach_hover(btn, f"{val}  {describe_symbol(val)}", self._on_hover)
            if self._on_context_text is not None:
                attach_right_click(btn, lambda t=val: self._on_context_text("symbol", t))
            if selected:
                btn.add_css_class("cell-selected")
            return btn
        # kaomoji: systemic 1/2/3-column tile matching exact row height
        btn = Gtk.Button(label=val)
        btn.add_css_class("emocon-kaocell")
        btn.add_css_class("emocon-recent-kao")
        btn.add_css_class("emocon-recent-tile")
        btn.set_size_request(width, MIXED_CELL_H)
        btn.set_hexpand(True)
        btn.set_halign(Gtk.Align.FILL)
        btn.set_valign(Gtk.Align.FILL)
        btn.set_can_focus(False)
        lbl = btn.get_child()
        if isinstance(lbl, Gtk.Label):
            lbl.set_ellipsize(Pango.EllipsizeMode.END)
            lbl.set_max_width_chars(1)
            lbl.set_justify(Gtk.Justification.CENTER)
        btn.connect(
            "clicked",
            lambda _b, t=val: self._on_activate_text("kaomoji", t) if self._on_activate_text else None,
        )
        attach_hover(btn, f"{val}  kaomoji", self._on_hover)
        if self._on_context_text is not None:
            attach_right_click(btn, lambda t=val: self._on_context_text("kaomoji", t))
        if selected:
            btn.add_css_class("cell-selected")
        return btn

    def _build_mixed_items_container(self, items, parent, selected_first=False):
        btns = []
        has_mixed = any(it["kind"] != "emoji" for it in items)
        if not has_mixed:
            entries = [
                self.catalog.by_hex[it["value"]]
                for it in items
                if it["value"] in self.catalog.by_hex
            ]
            self._build_emoji_grid(
                entries, parent, apply_tone=False, selected=selected_first, target_list=btns
            )
            return btns

        grid = Gtk.Grid()
        grid.add_css_class("emocon-recent-grid")
        grid.set_column_homogeneous(True)
        grid.set_row_homogeneous(True)
        grid.set_column_spacing(MIXED_COL_GAP)
        grid.set_row_spacing(MIXED_ROW_GAP)
        grid.set_margin_start(16)
        grid.set_margin_end(16)
        grid.set_margin_top(6)

        # Ensure all 6 columns exist even if a single row has fewer than 6 cols
        # by placing invisible 0-height column anchors on a hidden track? Not needed if
        # we only want strict 6-column width: add 6 zero-height spacers in row 0, items start row 1?
        # Even cleaner: set exact width via spacers only when total cols < 6, or pack items from row 0
        # and pad remaining cols of row 0 with invisible spacers if row == 0 and col < 6.
        cols = self.cols
        row = 0
        col = 0
        max_col = 0
        first_rendered = True
        for item in items:
            span = min(cols, _mixed_item_span(item))
            btn = self._make_recent_item_button(
                item, span=span, selected=(selected_first and first_rendered)
            )
            if btn is None:
                continue
            first_rendered = False
            if col + span > cols:
                row += 1
                col = 0
            grid.attach(btn, col, row, span, 1)
            col += span
            if col > max_col:
                max_col = col
            btns.append(btn)

        # Anchor all columns when fewer than `cols` columns were populated so items
        # never stretch wider than their systemic column width.
        if 0 < max_col < cols:
            for c in range(max_col, cols):
                spacer = Gtk.Box()
                spacer.set_size_request(MIXED_CELL_W, 1)
                spacer.set_hexpand(True)
                grid.attach(spacer, c, 0, 1, 1)

        parent.append(grid)
        return btns

    def _build_pinned_section(self):
        if not self.pinned_items:
            return None, []
        sec = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        header, _ = make_section_row("Pinned")
        sec.append(header)
        pinned_btns = self._build_mixed_items_container(
            self.pinned_items, sec, selected_first=True
        )
        divider = Gtk.Box()
        divider.add_css_class("emocon-section-divider")
        divider.set_margin_start(16)
        divider.set_margin_end(16)
        divider.set_margin_top(10)
        sec.append(divider)
        return sec, pinned_btns

    def _build_recent_section(self, selected_first=True):
        items, total = self._visible_recent_items()
        if not items:
            return None, []

        sec = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        sec.add_css_class("emocon-recents-section")

        action_label = None
        if self._has_user_recents and total > COLLAPSED_RECENT_COUNT:
            action_label = "Less ▴" if self.recents_expanded else f"More ({total}) ▾"
        header, _ = make_section_row(
            "Recently used",
            action_label=action_label,
            action_callback=self.toggle_recents_expanded if action_label else None,
        )
        sec.append(header)

        recent_btns = self._build_mixed_items_container(
            items, sec, selected_first=selected_first
        )

        divider = Gtk.Box()
        divider.add_css_class("emocon-section-divider")
        divider.set_margin_start(16)
        divider.set_margin_end(16)
        divider.set_margin_top(10)
        sec.append(divider)
        return sec, recent_btns

    def is_pinned(self, kind, value):
        return any(it["kind"] == kind and it["value"] == value for it in self.pinned_items)

    def toggle_pin(self, kind, value):
        if self.is_pinned(kind, value):
            self.pinned_items = [
                it for it in self.pinned_items if not (it["kind"] == kind and it["value"] == value)
            ]
        else:
            if kind == "emoji" and value not in self.catalog.by_hex:
                return False
            self.pinned_items = [{"kind": kind, "value": value}] + self.pinned_items
        emocon_config.update_config(pinned_items=self.pinned_items)
        if not self.query.strip() and self.active_category == self.default_category:
            self.render()
        return self.is_pinned(kind, value)

    def get_custom_tags(self, base_hex):
        return list(self.custom_tags.get(base_hex, []))

    def set_custom_tags(self, base_hex, tags):
        clean = [str(t).strip().lower() for t in tags if str(t).strip()]
        if clean:
            self.custom_tags[base_hex] = clean
        else:
            self.custom_tags.pop(base_hex, None)
        emocon_config.update_config(custom_tags=self.custom_tags)
        if self.query.strip():
            self.render()

    def toggle_recents_expanded(self):
        self.recents_expanded = not self.recents_expanded
        emocon_config.update_config(recents_expanded=self.recents_expanded)
        if not self.query.strip() and self.active_category == self.default_category:
            self._refresh_recents_in_place()

    def set_recents_expanded(self, expanded):
        self.recents_expanded = bool(expanded)
        emocon_config.update_config(recents_expanded=self.recents_expanded)
        if not self.query.strip() and self.active_category == self.default_category:
            self._refresh_recents_in_place()

    def set_recent_limit(self, limit):
        try:
            limit = int(limit)
        except (TypeError, ValueError):
            return
        if limit not in emocon_config.RECENT_LIMIT_CHOICES:
            return
        self.recent_limit = limit
        emocon_config.update_config(recent_limit=limit)
        if not self.query.strip() and self.active_category == self.default_category:
            self._refresh_recents_in_place()

    def set_grid_cols(self, cols):
        cols = max(5, int(cols))
        if cols == self.cols:
            return
        self.cols = cols
        self._cat_cache.clear()
        adj = self.scroll.get_vadjustment()
        saved_v = adj.get_value() if adj is not None else 0.0
        self.render()
        if adj is not None and saved_v > 0:
            GLib.idle_add(lambda v=saved_v: (adj.set_value(min(v, max(0.0, adj.get_upper() - adj.get_page_size()))), False)[1])

    def clear_recents(self):
        self._has_user_recents = False
        self.recent_items = [
            {"kind": "emoji", "value": h}
            for h in self.catalog.emoji_recent_default[:DEFAULT_STARTER_COUNT]
        ]
        emocon_config.update_config(recent_items=[], emoji_recent=[])
        emocon_config.clear_history()
        if not self.query.strip() and self.active_category == self.default_category:
            self._refresh_recents_in_place()

    def record_recent_item(self, kind, value):
        if kind == "emoji" and value not in self.catalog.by_hex:
            return
        if not value:
            return
        new_item = {"kind": kind, "value": value}
        if not self._has_user_recents:
            self._has_user_recents = True
            self.recent_items = [new_item]
        else:
            self.recent_items = [new_item] + [
                it
                for it in self.recent_items
                if not (it["kind"] == kind and it["value"] == value)
            ]
            self.recent_items = self.recent_items[: emocon_config.MAX_RECENTS]
        emocon_config.update_config(
            recent_items=self.recent_items,
            emoji_recent=self.emoji_recent,
        )
        if not self.query.strip() and self.active_category == self.default_category:
            GLib.idle_add(self._idle_refresh_recents)

    def record_recent(self, hexcode):
        self.record_recent_item("emoji", hexcode)

    def _refresh_recents_in_place(self):
        """Swap only the Recently Used section without resetting scroll position."""
        if self.query.strip() or self.active_category != self.default_category:
            return
        adj = self.scroll.get_vadjustment()
        old_val = float(adj.get_value()) if adj is not None else 0.0
        old_sec = self._recent_section_widget
        old_h = old_sec.get_height() if old_sec is not None else 0

        new_sec, recent_btns = self._build_recent_section(
            selected_first=(not self._pinned_buttons)
        )

        if old_sec is not None and old_sec.get_parent() is self.content_box:
            if new_sec is not None:
                self.content_box.insert_child_after(new_sec, old_sec)
            self.content_box.remove(old_sec)
        elif new_sec is not None:
            if self._pinned_section_widget is not None and self._pinned_section_widget.get_parent() is self.content_box:
                self.content_box.insert_child_after(new_sec, self._pinned_section_widget)
            else:
                self.content_box.prepend(new_sec)

        self._recent_section_widget = new_sec
        self._recent_buttons = recent_btns
        self._buttons = list(self._pinned_buttons) + list(self._recent_buttons) + list(self._category_buttons)

        if adj is not None and old_val > 0.0:
            def _restore_scroll():
                new_h = new_sec.get_height() if new_sec is not None else 0
                delta = (new_h - old_h) if (old_h > 0 and new_h > 0) else 0
                max_v = max(0.0, adj.get_upper() - adj.get_page_size())
                adj.set_value(max(0.0, min(old_val + delta, max_v)))
                return False

            GLib.idle_add(_restore_scroll)

    def _idle_refresh_recents(self):
        self._refresh_recents_in_place()
        return False

    # ------------------------------------------------------------ rendering

    def _get_category_block(self, category, selected_first=False):
        cached = self._cat_cache.get(category)
        if cached is None:
            wrap = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
            header, _ = make_section_row(category)
            wrap.append(header)
            tone_bar = make_tone_bar(
                self.tone_index, self.set_tone, show=(category == "People")
            )
            if category == "People":
                wrap.append(tone_bar)
            buttons = []
            entries = self.catalog.emoji_categories.get(category, [])
            self._build_emoji_grid(
                entries, wrap, apply_tone=True, selected=selected_first, target_list=buttons
            )
            cached = {
                "box": wrap,
                "buttons": buttons,
                "tone_bar": tone_bar,
                "tone": self.tone_index,
            }
            self._cat_cache[category] = cached
        else:
            if cached["tone"] != self.tone_index:
                refresh_tone_swatches(cached["tone_bar"], self.tone_index)
                self._apply_tone_in_place(cached["buttons"])
                cached["tone"] = self.tone_index
            parent = cached["box"].get_parent()
            if parent is not None:
                parent.remove(cached["box"])
        return cached

    def _render_search(self):
        results = search_emojis(
            self.query,
            self.catalog.all_emoji,
            self.catalog.panels.get("search_cases"),
            custom_tags=self.custom_tags,
        )
        self.filtered = results
        self._buttons = []
        self._extra_search_buttons = []
        self._pinned_buttons = []
        self._recent_buttons = []

        tone_show = bool(results and any(self.catalog.is_tone_capable(e) for e in results))
        self.tone_bar = make_tone_bar(self.tone_index, self.set_tone, show=tone_show)

        has_any_section = False
        if results:
            header, _ = make_section_row("Emoji")
            self.content_box.append(header)
            if tone_show:
                self.content_box.append(self.tone_bar)
            self._build_emoji_grid(results, self.content_box, apply_tone=True, selected=False)
            has_any_section = True

        # Cross-tab unified search: surface matching Kaomoji (incl. custom snippets) & Symbols
        cfg = emocon_config.load_config()
        kao_hits = search_kaomoji(
            self.query,
            self.catalog.panels,
            custom_kaomoji=cfg.get("custom_kaomoji", []),
        )[:12]
        if kao_hits:
            if has_any_section:
                div = Gtk.Box()
                div.add_css_class("emocon-section-divider")
                div.set_margin_start(16)
                div.set_margin_end(16)
                div.set_margin_top(10)
                self.content_box.append(div)
            k_hdr, _ = make_section_row("Kaomoji")
            self.content_box.append(k_hdr)
            k_items = [{"kind": "kaomoji", "value": k} for k in kao_hits]
            k_btns = self._build_mixed_items_container(
                k_items, self.content_box, selected_first=False
            )
            self._extra_search_buttons.extend(k_btns)
            has_any_section = True

        sym_hits = search_symbols(self.query, self.catalog.panels)[:18]
        if sym_hits:
            if has_any_section:
                div = Gtk.Box()
                div.add_css_class("emocon-section-divider")
                div.set_margin_start(16)
                div.set_margin_end(16)
                div.set_margin_top(10)
                self.content_box.append(div)
            s_hdr, _ = make_section_row("Symbols")
            self.content_box.append(s_hdr)
            s_items = [{"kind": "symbol", "value": s} for s in sym_hits]
            s_btns = self._build_mixed_items_container(
                s_items, self.content_box, selected_first=False
            )
            self._extra_search_buttons.extend(s_btns)

    def render(self):
        clear_box(self.content_box)
        self._buttons = []
        self._extra_search_buttons = []
        self._pinned_buttons = []
        self._recent_buttons = []
        self._category_buttons = []
        self._pinned_section_widget = None
        self._recent_section_widget = None
        self.filtered = []

        if self.query.strip():
            self._render_search()
            return

        if self.active_category == self.default_category:
            psec, pinned_btns = self._build_pinned_section()
            if psec is not None:
                self.content_box.append(psec)
                self._pinned_section_widget = psec
                self._pinned_buttons = pinned_btns
                self._buttons.extend(pinned_btns)

            sec, recent_btns = self._build_recent_section(selected_first=(not self._buttons))
            if sec is not None:
                self.content_box.append(sec)
                self._recent_section_widget = sec
                self._recent_buttons = recent_btns
                self._buttons.extend(recent_btns)

        cached = self._get_category_block(
            self.active_category, selected_first=(not self._buttons)
        )
        self.tone_bar = cached["tone_bar"]
        self._category_buttons = list(cached["buttons"])
        self._buttons.extend(cached["buttons"])
        self.content_box.append(cached["box"])

    # ------------------------------------------------------------ actions

    def set_category(self, name):
        if name not in self.categories:
            return
        self.active_category = name
        self._update_cat_indicators()
        self.scroll.get_vadjustment().set_value(0)
        self.render()

    def set_query(self, query):
        self.query = query or ""
        self.scroll.get_vadjustment().set_value(0)
        self.render()

    def _apply_tone_in_place(self, buttons):
        for btn in buttons:
            base = getattr(btn, "_base_emoji", None)
            if base is None:
                continue
            shown = self.catalog.display_entry(base, self.tone_index, apply_tone=True)
            if shown is not None and shown["chars"] != btn.get_label():
                btn.set_label(shown["chars"])
                btn._emoji_data = shown

    def set_tone(self, index):
        try:
            index = int(index)
        except (TypeError, ValueError):
            return
        if index < 0 or index > 5:
            return
        self.tone_index = index
        emocon_config.update_config(tone_index=index)
        refresh_tone_swatches(self.tone_bar, self.tone_index)
        if self.query.strip():
            self._apply_tone_in_place(self._buttons)
        else:
            cached = self._cat_cache.get(self.active_category)
            if cached is not None:
                self._apply_tone_in_place(cached["buttons"])
                cached["tone"] = self.tone_index
        if self._on_tone_changed is not None:
            self._on_tone_changed(index)

    def reload_from_config(self):
        """Reload user preferences, pins, recents, and custom tags after backup import."""
        cfg = emocon_config.load_config()
        self.tone_index = max(0, min(5, int(cfg.get("tone_index", 0) or 0)))
        self.recents_expanded = bool(cfg.get("recents_expanded", True))
        self.recent_limit = int(cfg.get("recent_limit", 24) or 24)
        self.custom_tags = dict(cfg.get("custom_tags", {}) or {})
        self.pinned_items = []
        for it in cfg.get("pinned_items", []):
            if not isinstance(it, dict):
                continue
            kind, val = it.get("kind"), it.get("value")
            if not isinstance(val, str) or not val:
                continue
            if kind == "emoji" and val in self.catalog.by_hex:
                self.pinned_items.append({"kind": "emoji", "value": val})
            elif kind in ("kaomoji", "symbol"):
                self.pinned_items.append({"kind": kind, "value": val})
        valid_items = []
        for it in cfg.get("recent_items", []):
            if not isinstance(it, dict):
                continue
            kind, val = it.get("kind"), it.get("value")
            if not isinstance(val, str) or not val:
                continue
            if kind == "emoji" and val in self.catalog.by_hex:
                valid_items.append({"kind": "emoji", "value": val})
            elif kind in ("kaomoji", "symbol"):
                valid_items.append({"kind": kind, "value": val})
        if valid_items:
            self._has_user_recents = True
            self.recent_items = valid_items[: emocon_config.MAX_RECENTS]
        else:
            self._has_user_recents = False
            self.recent_items = [
                {"kind": "emoji", "value": h}
                for h in self.catalog.emoji_recent_default[:DEFAULT_STARTER_COUNT]
            ]
        self._cat_cache.clear()
        self.render()

    def get_buttons(self):
        return list(self._buttons)

    def get_nav_buttons(self):
        return list(self._buttons) + list(self._extra_search_buttons)

    def get_pinned_buttons(self):
        return list(self._pinned_buttons)

    def get_recent_buttons(self):
        return list(self._recent_buttons)
