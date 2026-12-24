"""In-panel Settings page for Emocon."""
import gi

gi.require_version("Gtk", "4.0")
from gi.repository import GLib, Gtk

from emocon import config as emocon_config
from emocon.widgets import make_tone_bar, refresh_tone_swatches

PLACEMENT_MODES = [
    ("cursor", "Near cursor", "Open below pointer on active monitor"),
    ("remember", "Last position", "Reopen where you last dragged it"),
    ("center", "Always center", "Open centered on screen"),
]

THEME_MODES = [
    ("dark", "Dark"),
    ("light", "Light"),
    ("system", "System"),
]


class SettingsPage:
    """In-panel settings view for Emocon."""

    def __init__(
        self,
        *,
        on_back,
        on_theme_changed,
        on_placement_changed,
        on_recents_expanded_changed,
        on_recent_limit_changed,
        on_close_on_pick_changed,
        on_always_on_top_changed,
        on_tone_changed,
        on_clear_recents,
        on_reset_position,
        on_export_config=None,
        on_import_config=None,
    ):
        self._on_back = on_back
        self._on_theme_changed = on_theme_changed
        self._on_placement_changed = on_placement_changed
        self._on_recents_expanded_changed = on_recents_expanded_changed
        self._on_recent_limit_changed = on_recent_limit_changed
        self._on_close_on_pick_changed = on_close_on_pick_changed
        self._on_always_on_top_changed = on_always_on_top_changed
        self._on_tone_changed = on_tone_changed
        self._on_clear_recents = on_clear_recents
        self._on_reset_position = on_reset_position
        self._on_export_config = on_export_config
        self._on_import_config = on_import_config

        self._theme_buttons = {}
        self._limit_buttons = {}
        self._placement_buttons = {}
        self._syncing = False

        self.widget = Gtk.ScrolledWindow()
        self.widget.set_policy(Gtk.PolicyType.EXTERNAL, Gtk.PolicyType.AUTOMATIC)
        self.widget.set_propagate_natural_width(False)
        self.widget.set_min_content_width(280)
        self.widget.add_css_class("emocon-scroll")

        root = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        root.set_margin_start(16)
        root.set_margin_end(16)
        root.set_margin_top(6)
        root.set_margin_bottom(24)
        self.widget.set_child(root)

        # Header row with Back button and centered Settings title
        hdr = Gtk.CenterBox()
        back_btn = Gtk.Button(label="← Back")
        back_btn.add_css_class("emocon-action-pill")
        back_btn.set_can_focus(False)
        back_btn.connect("clicked", lambda *_: self._on_back())
        hdr.set_start_widget(back_btn)

        title = Gtk.Label(label="Settings")
        title.add_css_class("emocon-settings-title")
        title.set_halign(Gtk.Align.CENTER)
        hdr.set_center_widget(title)
        root.append(hdr)

        # 0. Appearance (Dark / Light / System)
        root.append(self._make_group_label("Appearance"))
        theme_card = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        theme_card.add_css_class("emocon-settings-card")
        theme_card.set_homogeneous(True)
        for key, label_txt in THEME_MODES:
            btn = Gtk.Button(label=label_txt)
            btn.add_css_class("emocon-seg-pill")
            btn.set_hexpand(True)
            btn.set_can_focus(False)
            btn.connect("clicked", lambda *_, m=key: self._select_theme(m))
            theme_card.append(btn)
            self._theme_buttons[key] = btn
        root.append(theme_card)

        # 1. Window placement
        root.append(self._make_group_label("Window placement"))
        seg_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        seg_box.add_css_class("emocon-settings-card")
        for key, label_txt, subtitle in PLACEMENT_MODES:
            btn = Gtk.Button()
            btn.add_css_class("emocon-choice-row")
            btn.set_can_focus(False)
            row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
            col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=1)
            col.set_hexpand(True)
            l1 = Gtk.Label(label=label_txt)
            l1.add_css_class("emocon-setting-name")
            l1.set_xalign(0)
            l2 = Gtk.Label(label=subtitle)
            l2.add_css_class("emocon-setting-desc")
            l2.set_xalign(0)
            col.append(l1)
            col.append(l2)
            row.append(col)
            dot = Gtk.Box()
            dot.add_css_class("emocon-choice-dot")
            dot.set_size_request(10, 10)
            dot.set_valign(Gtk.Align.CENTER)
            row.append(dot)
            btn.set_child(row)
            btn.connect("clicked", lambda *_, m=key: self._select_placement(m))
            seg_box.append(btn)
            self._placement_buttons[key] = (btn, dot)
        root.append(seg_box)

        # 2. Behavior toggles
        root.append(self._make_group_label("Behavior"))
        beh_card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        beh_card.add_css_class("emocon-settings-card")

        self.sw_expand = self._add_toggle_row(
            beh_card,
            "Expand recently used",
            "Show all used items instead of 1 row",
            self._handle_expand_toggle,
        )

        # Recently used count selector
        lim_row = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=5)
        lim_lbl = Gtk.Label(label="Recently used amount")
        lim_lbl.add_css_class("emocon-setting-name")
        lim_lbl.set_xalign(0)
        lim_row.append(lim_lbl)
        lim_pills = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        lim_pills.set_homogeneous(True)
        for count in emocon_config.RECENT_LIMIT_CHOICES:
            btn = Gtk.Button(label=str(count))
            btn.add_css_class("emocon-seg-pill")
            btn.set_hexpand(True)
            btn.set_can_focus(False)
            btn.connect("clicked", lambda *_, n=count: self._select_recent_limit(n))
            lim_pills.append(btn)
            self._limit_buttons[count] = btn
        lim_row.append(lim_pills)
        beh_card.append(lim_row)

        self.sw_close_on_pick = self._add_toggle_row(
            beh_card,
            "Close after picking",
            "Auto-hide panel after inserting a glyph",
            self._handle_close_toggle,
        )
        self.sw_always_on_top = self._add_toggle_row(
            beh_card,
            "Keep on top",
            "Float Emocon above other windows",
            self._handle_ontop_toggle,
        )
        root.append(beh_card)

        # 3. Default skin tone
        root.append(self._make_group_label("Default skin tone"))
        tone_card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        tone_card.add_css_class("emocon-settings-card")
        self.tone_bar = make_tone_bar(0, self._handle_tone_select, show=True)
        self.tone_bar.set_halign(Gtk.Align.CENTER)
        self.tone_bar.set_margin_start(0)
        self.tone_bar.set_margin_top(4)
        self.tone_bar.set_margin_bottom(4)
        tone_card.append(self.tone_bar)
        root.append(tone_card)

        # 4. Data & Backup actions
        root.append(self._make_group_label("Data"))
        backup_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        self._export_btn = Gtk.Button(label="Export backup")
        self._export_btn.add_css_class("emocon-action-pill")
        self._export_btn.set_hexpand(True)
        self._export_btn.set_can_focus(False)
        self._export_btn.connect("clicked", lambda *_: self._handle_export(self._export_btn))
        backup_row.append(self._export_btn)

        self._import_btn = Gtk.Button(label="Import backup")
        self._import_btn.add_css_class("emocon-action-pill")
        self._import_btn.set_hexpand(True)
        self._import_btn.set_can_focus(False)
        self._import_btn.connect("clicked", lambda *_: self._handle_import(self._import_btn))
        backup_row.append(self._import_btn)
        root.append(backup_row)

        act_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        self._clear_btn = Gtk.Button(label="Clear recents")
        self._clear_btn.add_css_class("emocon-danger-pill")
        self._clear_btn.set_hexpand(True)
        self._clear_btn.set_can_focus(False)
        self._clear_btn.connect("clicked", lambda *_: self._handle_clear_recents(self._clear_btn))
        act_row.append(self._clear_btn)

        self._reset_pos_btn = Gtk.Button(label="Reset window")
        self._reset_pos_btn.add_css_class("emocon-action-pill")
        self._reset_pos_btn.set_hexpand(True)
        self._reset_pos_btn.set_can_focus(False)
        self._reset_pos_btn.connect("clicked", lambda *_: self._handle_reset_pos(self._reset_pos_btn))
        act_row.append(self._reset_pos_btn)
        root.append(act_row)

        self.sync_from_config()

    def _make_group_label(self, text):
        lbl = Gtk.Label(label=text)
        lbl.add_css_class("emocon-section")
        lbl.set_xalign(0)
        lbl.set_margin_top(4)
        return lbl

    def _add_toggle_row(self, parent, title, subtitle, callback):
        row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        row.set_valign(Gtk.Align.CENTER)
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=1)
        col.set_hexpand(True)
        l1 = Gtk.Label(label=title)
        l1.add_css_class("emocon-setting-name")
        l1.set_xalign(0)
        l2 = Gtk.Label(label=subtitle)
        l2.add_css_class("emocon-setting-desc")
        l2.set_xalign(0)
        col.append(l1)
        col.append(l2)
        row.append(col)

        sw = Gtk.Switch()
        sw.add_css_class("emocon-switch")
        sw.set_valign(Gtk.Align.CENTER)
        sw.set_can_focus(False)
        sw.connect("notify::active", lambda s, _p: callback(s.get_active()))
        row.append(sw)
        parent.append(row)
        return sw

    def sync_from_config(self):
        self._syncing = True
        try:
            cfg = emocon_config.load_config()
            theme = cfg.get("theme", "dark")
            for k, btn in self._theme_buttons.items():
                if k == theme:
                    btn.add_css_class("active")
                else:
                    btn.remove_css_class("active")
            limit = int(cfg.get("recent_limit", 24) or 24)
            for n, btn in self._limit_buttons.items():
                if n == limit:
                    btn.add_css_class("active")
                else:
                    btn.remove_css_class("active")
            mode = cfg.get("placement_mode", "cursor")
            for k, (btn, _dot) in self._placement_buttons.items():
                if k == mode:
                    btn.add_css_class("active")
                else:
                    btn.remove_css_class("active")
            self.sw_expand.set_active(bool(cfg.get("recents_expanded", True)))
            self.sw_close_on_pick.set_active(bool(cfg.get("close_on_pick", False)))
            self.sw_always_on_top.set_active(bool(cfg.get("always_on_top", True)))
            refresh_tone_swatches(self.tone_bar, int(cfg.get("tone_index", 0) or 0))
            self._clear_btn.set_label("Clear recents")
            self._reset_pos_btn.set_label("Reset window")
            self._export_btn.set_label("Export backup")
            self._import_btn.set_label("Import backup")
        finally:
            self._syncing = False

    def _select_theme(self, theme):
        for k, btn in self._theme_buttons.items():
            if k == theme:
                btn.add_css_class("active")
            else:
                btn.remove_css_class("active")
        self._on_theme_changed(theme)

    def _select_recent_limit(self, count):
        for n, btn in self._limit_buttons.items():
            if n == count:
                btn.add_css_class("active")
            else:
                btn.remove_css_class("active")
        self._on_recent_limit_changed(count)

    def _select_placement(self, mode):
        for k, (btn, _dot) in self._placement_buttons.items():
            if k == mode:
                btn.add_css_class("active")
            else:
                btn.remove_css_class("active")
        self._on_placement_changed(mode)

    def _handle_expand_toggle(self, active):
        if not self._syncing:
            self._on_recents_expanded_changed(bool(active))

    def _handle_close_toggle(self, active):
        if not self._syncing:
            self._on_close_on_pick_changed(bool(active))

    def _handle_ontop_toggle(self, active):
        if not self._syncing:
            self._on_always_on_top_changed(bool(active))

    def _handle_tone_select(self, idx):
        refresh_tone_swatches(self.tone_bar, idx)
        self._on_tone_changed(idx)

    def _handle_clear_recents(self, btn):
        self._on_clear_recents()
        btn.set_label("Cleared ✓")
        GLib.timeout_add(1500, lambda: (btn.set_label("Clear recents"), False)[1])

    def _handle_reset_pos(self, btn):
        self._on_reset_position()
        btn.set_label("Reset ✓")
        GLib.timeout_add(1500, lambda: (btn.set_label("Reset window"), False)[1])

    def _handle_export(self, btn):
        if self._on_export_config is None:
            return

        def done(ok):
            btn.set_label("Exported ✓" if ok else "Export failed")
            GLib.timeout_add(1800, lambda: (btn.set_label("Export backup"), False)[1])

        self._on_export_config(done)

    def _handle_import(self, btn):
        if self._on_import_config is None:
            return

        def done(ok):
            if ok:
                self.sync_from_config()
            btn.set_label("Imported ✓" if ok else "Import failed")
            GLib.timeout_add(1800, lambda: (btn.set_label("Import backup"), False)[1])

        self._on_import_config(done)
