"""Unified Emoji page: expandable Recently Used row(s) above regular emojis + category inner bar."""
import gi

gi.require_version("Gtk", "4.0")
from gi.repository import GLib, Gtk

from emocon import config as emocon_config
from emocon.icons import CATEGORY_TOOL_ICONS
from emocon.search import search_emojis
from emocon.widgets import (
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


class EmojiPage:
    """Self-contained Emoji tab: inner category bar + unified Recents & Emoji grid + search."""

    def __init__(self, catalog, on_activate_emoji, on_tone_changed=None):
        self.catalog = catalog
        self._on_activate_emoji = on_activate_emoji
        self._on_tone_changed = on_tone_changed

        cfg = emocon_config.load_config()
        self.tone_index = max(0, min(5, int(cfg.get("tone_index", 0) or 0)))
        self.recents_expanded = bool(cfg.get("recents_expanded", True))

        saved_recent = [h for h in cfg.get("emoji_recent", []) if h in self.catalog.by_hex]
        self._has_user_recents = bool(saved_recent)
        self.emoji_recent = (
            saved_recent
            if saved_recent
            else list(self.catalog.emoji_recent_default[:DEFAULT_STARTER_COUNT])
        )

        self.categories = list(self.catalog.emoji_category_order)
        self.default_category = (
            self.categories[0] if self.categories else "Smiley faces and animals"
        )
        self.active_category = self.default_category
        self.query = ""
        self.filtered = []
        self._buttons = []
        self._recent_buttons = []
        self._recent_grid = None
        self._recent_section = None
        self._cat_cache = {}
        self._cat_indicators = {}
        self.tone_bar = make_tone_bar(self.tone_index, self.set_tone, show=False)

        self.toolbar = self._build_toolbar()
        self.widget, self.scroll, self.content_box = self._build_scroll_area()
        self.render()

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
            btn.set_tooltip_text(name)
            self._cat_indicators[name] = ind
            tb.append(btn)
        return tb

    def _build_scroll_area(self):
        scroll = Gtk.ScrolledWindow()
        scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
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

    def _make_emoji_button(self, entry, base_entry=None, selected=False):
        btn = make_cell_button(
            entry["chars"],
            "emocon-cell",
            54,
            52,
            lambda: self._on_button_clicked(btn),
        )
        btn.set_tooltip_text(entry.get("name", ""))
        btn._emoji_data = entry
        btn._base_emoji = base_entry if base_entry is not None else entry
        if selected:
            btn.add_css_class("cell-selected")
        return btn

    def _on_button_clicked(self, btn):
        entry = getattr(btn, "_emoji_data", None)
        if entry is not None:
            self._on_activate_emoji(entry)

    def _build_emoji_grid(self, entries, parent, apply_tone=True, selected=False, target_list=None):
        grid = Gtk.Grid()
        grid.set_column_spacing(0)
        grid.set_row_spacing(4)
        grid.add_css_class("emocon-grid")
        grid.set_margin_start(16)
        grid.set_margin_end(14)
        grid.set_margin_top(6)
        out = target_list if target_list is not None else self._buttons
        for i, base in enumerate(entries):
            shown = self.catalog.display_entry(base, self.tone_index, apply_tone=apply_tone)
            btn = self._make_emoji_button(shown, base_entry=base, selected=(selected and i == 0))
            grid.attach(btn, i % 6, i // 6, 1, 1)
            out.append(btn)
        parent.append(grid)
        return grid

    # ------------------------------------------------------------ recents

    def _visible_recent_entries(self):
        resolved = [self.catalog.by_hex[h] for h in self.emoji_recent if h in self.catalog.by_hex]
        if not self._has_user_recents:
            return resolved[:DEFAULT_STARTER_COUNT], len(resolved)
        total = len(resolved)
        if self.recents_expanded:
            return resolved[: emocon_config.MAX_RECENTS], total
        return resolved[:COLLAPSED_RECENT_COUNT], total

    def _build_recent_section(self):
        entries, total = self._visible_recent_entries()
        if not entries:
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

        recent_btns = []
        self._recent_grid = self._build_emoji_grid(
            entries, sec, apply_tone=False, selected=True, target_list=recent_btns
        )
        divider = Gtk.Box()
        divider.add_css_class("emocon-section-divider")
        divider.set_margin_start(16)
        divider.set_margin_end(16)
        divider.set_margin_top(10)
        sec.append(divider)
        return sec, recent_btns

    def toggle_recents_expanded(self):
        self.recents_expanded = not self.recents_expanded
        emocon_config.update_config(recents_expanded=self.recents_expanded)
        if not self.query.strip() and self.active_category == self.default_category:
            self.render()

    def record_recent(self, hexcode):
        if hexcode not in self.catalog.by_hex:
            return
        if not self._has_user_recents:
            # First real emoji used: transition from starter defaults to actually-used list
            self._has_user_recents = True
            self.emoji_recent = [hexcode]
        else:
            recent = [hexcode] + [h for h in self.emoji_recent if h != hexcode]
            self.emoji_recent = recent[: emocon_config.MAX_RECENTS]
        emocon_config.update_config(emoji_recent=self.emoji_recent)
        if not self.query.strip() and self.active_category == self.default_category:
            GLib.idle_add(self._idle_refresh_recents)

    def _idle_refresh_recents(self):
        if self.query.strip() or self.active_category != self.default_category:
            return False
        entries, total = self._visible_recent_entries()
        # Fast path: same count and no header toggle change -> update in place
        had_toggle = self._has_user_recents and total > COLLAPSED_RECENT_COUNT
        if (
            len(entries) == len(self._recent_buttons)
            and self._recent_grid is not None
            and (not had_toggle or self.recents_expanded)
        ):
            for btn, entry in zip(self._recent_buttons, entries):
                btn.set_label(entry["chars"])
                btn.set_tooltip_text(entry.get("name", ""))
                btn._emoji_data = entry
                btn._base_emoji = entry
            return False
        self.render()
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
            self.query, self.catalog.all_emoji, self.catalog.panels.get("search_cases")
        )
        self.filtered = results
        self._buttons = []
        self._recent_buttons = []
        if not results:
            self.tone_bar = make_tone_bar(self.tone_index, self.set_tone, show=False)
            return
        header, _ = make_section_row("Emoji")
        self.content_box.append(header)
        tone_show = any(self.catalog.is_tone_capable(e) for e in results)
        self.tone_bar = make_tone_bar(self.tone_index, self.set_tone, show=tone_show)
        if tone_show:
            self.content_box.append(self.tone_bar)
        self._build_emoji_grid(results, self.content_box, apply_tone=True, selected=False)

    def render(self):
        clear_box(self.content_box)
        self._buttons = []
        self._recent_buttons = []
        self._recent_grid = None
        self.filtered = []

        if self.query.strip():
            self._render_search()
            return

        if self.active_category == self.default_category:
            sec, recent_btns = self._build_recent_section()
            if sec is not None:
                self.content_box.append(sec)
                self._recent_buttons = recent_btns
                self._buttons.extend(recent_btns)

        cached = self._get_category_block(
            self.active_category, selected_first=(not self._buttons)
        )
        self.tone_bar = cached["tone_bar"]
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

    def get_buttons(self):
        return list(self._buttons)

    def get_recent_buttons(self):
        return list(self._recent_buttons)
