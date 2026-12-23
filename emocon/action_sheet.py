"""In-panel right-click action sheet: Pin/Unpin, one-off skin tones, and custom search tags."""
import unicodedata

import gi

gi.require_version("Gtk", "4.0")
from gi.repository import Gtk

from emocon.widgets import clear_box, make_cell_button


def describe_symbol(text):
    """Return a readable lowercase Unicode name for a symbol glyph."""
    parts = []
    for ch in text:
        name = unicodedata.name(ch, "")
        if name:
            parts.append(name.lower())
    return " ".join(parts) if parts else "symbol"


class ActionSheet:
    """Docked bottom sheet inside the 360x400 panel (no X11 popup windows)."""

    def __init__(
        self,
        *,
        catalog,
        is_pinned,
        on_toggle_pin,
        on_pick_tone_variant,
        get_custom_tags,
        on_save_custom_tags,
        on_request_focus,
        on_dismissed,
    ):
        self.catalog = catalog
        self._is_pinned = is_pinned
        self._on_toggle_pin = on_toggle_pin
        self._on_pick_tone_variant = on_pick_tone_variant
        self._get_custom_tags = get_custom_tags
        self._on_save_custom_tags = on_save_custom_tags
        self._on_request_focus = on_request_focus
        self._on_dismissed = on_dismissed

        self._current = None

        self.revealer = Gtk.Revealer()
        self.revealer.set_transition_type(Gtk.RevealerTransitionType.SLIDE_UP)
        self.revealer.set_transition_duration(120)
        self.revealer.set_reveal_child(False)

        card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        card.add_css_class("emocon-sheet")
        self.revealer.set_child(card)

        # Header: glyph + name + Pin pill + Close
        hdr = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        hdr.set_valign(Gtk.Align.CENTER)
        self._title_lbl = Gtk.Label(label="")
        self._title_lbl.add_css_class("emocon-sheet-title")
        self._title_lbl.set_hexpand(True)
        self._title_lbl.set_xalign(0)
        self._title_lbl.set_max_width_chars(1)
        self._title_lbl.set_ellipsize(3)
        hdr.append(self._title_lbl)

        self._pin_btn = Gtk.Button(label="★ Pin")
        self._pin_btn.add_css_class("emocon-action-pill")
        self._pin_btn.set_can_focus(False)
        self._pin_btn.connect("clicked", lambda *_: self._handle_pin())
        hdr.append(self._pin_btn)

        close_btn = Gtk.Button(label="×")
        close_btn.add_css_class("emocon-sheet-close")
        close_btn.set_size_request(24, 24)
        close_btn.set_can_focus(False)
        close_btn.connect("clicked", lambda *_: self.hide())
        hdr.append(close_btn)
        card.append(hdr)

        # One-off skin-tone row (only visible for tone-capable emojis)
        self._tones_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=4)
        self._tones_row.set_halign(Gtk.Align.CENTER)
        self._tones_row.set_visible(False)
        card.append(self._tones_row)

        # Custom tags row (only visible for emojis)
        self._tags_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        self._tags_row.set_valign(Gtk.Align.CENTER)
        self._tags_row.set_visible(False)

        tag_lbl = Gtk.Label(label="Tags")
        tag_lbl.add_css_class("emocon-setting-desc")
        self._tags_row.append(tag_lbl)

        self.tags_entry = Gtk.Entry()
        self.tags_entry.add_css_class("emocon-search")
        self.tags_entry.add_css_class("emocon-tags-entry")
        self.tags_entry.set_placeholder_text("e.g. ded, lit, goat")
        self.tags_entry.set_hexpand(True)
        self.tags_entry.set_width_chars(1)
        self.tags_entry.set_size_request(-1, 28)
        self.tags_entry.connect("activate", lambda *_: self._handle_save_tags())

        click = Gtk.GestureClick()
        click.set_propagation_phase(Gtk.PropagationPhase.CAPTURE)
        click.connect("pressed", self._on_tags_clicked)
        self.tags_entry.add_controller(click)
        self._tags_row.append(self.tags_entry)

        save_btn = Gtk.Button(label="Save")
        save_btn.add_css_class("emocon-action-pill")
        save_btn.set_can_focus(False)
        save_btn.connect("clicked", lambda *_: self._handle_save_tags())
        self._tags_row.append(save_btn)
        card.append(self._tags_row)

    @property
    def is_open(self):
        return bool(self.revealer.get_reveal_child())

    def tags_has_focus(self):
        if self.tags_entry.has_focus():
            return True
        try:
            d = self.tags_entry.get_delegate()
            if d is not None and d.has_focus():
                return True
        except Exception:
            pass
        return False

    def _on_tags_clicked(self, gesture, _n_press, _x, _y):
        ts = 0
        try:
            ts = int(gesture.get_current_event_time() or 0)
        except Exception:
            ts = 0
        self._on_request_focus(ts, self.tags_entry)

    def show_emoji(self, base_entry, shown_entry=None):
        entry = shown_entry if shown_entry is not None else base_entry
        hexcode = entry["hexcode"]
        base_hex = base_entry["hexcode"]
        self._current = {
            "kind": "emoji",
            "value": hexcode,
            "base_hex": base_hex,
            "base_entry": base_entry,
        }
        self._title_lbl.set_text(f"{entry['chars']}  {base_entry.get('name', '')}")
        self._sync_pin_button()

        # Quick one-off skin-tone buttons
        clear_box(self._tones_row)
        variants = self.catalog.tone_variants.get(base_hex)
        if variants:
            options = [base_entry] + [variants[i] for i in range(1, 6) if i in variants]
            for opt in options:
                btn = make_cell_button(
                    opt["chars"],
                    "emocon-cell",
                    44,
                    40,
                    lambda e=opt: self._handle_tone_pick(e),
                )
                btn.add_css_class("emocon-sheet-tonecell")
                self._tones_row.append(btn)
            self._tones_row.set_visible(True)
        else:
            self._tones_row.set_visible(False)

        # Custom tags
        tags = self._get_custom_tags(base_hex)
        self.tags_entry.set_text(", ".join(tags))
        self._tags_row.set_visible(True)
        self.revealer.set_reveal_child(True)

    def show_text_item(self, kind, text):
        item_kind = "kaomoji" if kind == "kaomoji" else "symbol"
        self._current = {"kind": item_kind, "value": text}
        if item_kind == "symbol":
            self._title_lbl.set_text(f"{text}  {describe_symbol(text)}")
        else:
            self._title_lbl.set_text(f"{text}  kaomoji")
        self._sync_pin_button()
        self._tones_row.set_visible(False)
        self._tags_row.set_visible(False)
        self.revealer.set_reveal_child(True)

    def hide(self):
        was_open = self.is_open
        self._current = None
        self.revealer.set_reveal_child(False)
        if was_open and self._on_dismissed is not None:
            self._on_dismissed()

    def _sync_pin_button(self):
        if not self._current:
            return
        pinned = self._is_pinned(self._current["kind"], self._current["value"])
        self._pin_btn.set_label("★ Unpin" if pinned else "★ Pin")
        if pinned:
            self._pin_btn.add_css_class("pinned")
        else:
            self._pin_btn.remove_css_class("pinned")

    def _handle_pin(self):
        if not self._current:
            return
        self._on_toggle_pin(self._current["kind"], self._current["value"])
        self._sync_pin_button()

    def _handle_tone_pick(self, entry):
        self.hide()
        self._on_pick_tone_variant(entry)

    def _handle_save_tags(self):
        if not self._current or self._current["kind"] != "emoji":
            return
        raw = self.tags_entry.get_text()
        tags = [t.strip().lower() for t in raw.replace(";", ",").split(",") if t.strip()]
        self._on_save_custom_tags(self._current["base_hex"], tags)
        self.hide()
