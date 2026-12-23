"""In-panel Settings page for Emocon."""
import gi

gi.require_version("Gtk", "4.0")
from gi.repository import Gtk

from emocon import config as emocon_config
from emocon.widgets import make_tone_bar, refresh_tone_swatches

PLACEMENT_MODES = [
    ("cursor", "Near cursor", "Open below pointer on active monitor"),
    ("remember", "Last position", "Reopen where you last dragged it"),
    ("center", "Always center", "Open centered on screen"),
]


class SettingsPage:
    """Sleek dark settings view inside the 360x400 Emocon panel."""

    def __init__(
        self,
        *,
        on_back,
        on_placement_changed,
        on_recents_expanded_changed,
        on_close_on_pick_changed,
        on_always_on_top_changed,
        on_tone_changed,
        on_clear_recents,
        on_reset_position,
    ):
        self._on_back = on_back
        self._on_placement_changed = on_placement_changed
        self._on_recents_expanded_changed = on_recents_expanded_changed
        self._on_close_on_pick_changed = on_close_on_pick_changed
        self._on_always_on_top_changed = on_always_on_top_changed
        self._on_tone_changed = on_tone_changed
        self._on_clear_recents = on_clear_recents
        self._on_reset_position = on_reset_position

        self._placement_buttons = {}
        self._syncing = False

        self.widget = Gtk.ScrolledWindow()
        self.widget.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.widget.add_css_class("emocon-scroll")

        root = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        root.set_margin_start(16)
        root.set_margin_end(16)
        root.set_margin_top(6)
        root.set_margin_bottom(24)
        self.widget.set_child(root)

        # Header row with Back button
        hdr = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        back_btn = Gtk.Button(label="← Back")
        back_btn.add_css_class("emocon-action-pill")
        back_btn.set_can_focus(False)
        back_btn.connect("clicked", lambda *_: self._on_back())
        hdr.append(back_btn)

        title = Gtk.Label(label="Settings")
        title.add_css_class("emocon-settings-title")
        title.set_xalign(0)
        title.set_hexpand(True)
        hdr.append(title)
        root.append(hdr)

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
        self.tone_bar.set_margin_start(6)
        self.tone_bar.set_margin_top(4)
        self.tone_bar.set_margin_bottom(4)
        tone_card.append(self.tone_bar)
        root.append(tone_card)

        # 4. Data & Reset actions
        root.append(self._make_group_label("Data"))
        act_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        clear_btn = Gtk.Button(label="Clear recents")
        clear_btn.add_css_class("emocon-danger-pill")
        clear_btn.set_hexpand(True)
        clear_btn.set_can_focus(False)
        clear_btn.connect("clicked", lambda *_: self._handle_clear_recents(clear_btn))
        act_row.append(clear_btn)

        reset_pos_btn = Gtk.Button(label="Reset position")
        reset_pos_btn.add_css_class("emocon-action-pill")
        reset_pos_btn.set_hexpand(True)
        reset_pos_btn.set_can_focus(False)
        reset_pos_btn.connect("clicked", lambda *_: self._handle_reset_pos(reset_pos_btn))
        act_row.append(reset_pos_btn)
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
        finally:
            self._syncing = False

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

    def _handle_reset_pos(self, btn):
        self._on_reset_position()
        btn.set_label("Reset ✓")
