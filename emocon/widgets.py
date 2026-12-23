"""Reusable GTK4 UI builders shared across Emocon pages."""
import gi

gi.require_version("Gtk", "4.0")
from gi.repository import GLib, Gtk

from emocon.icons import (
    TONE_COLORS,
    TONE_NAMES,
    draw_swatch,
    make_tab_icon,
    make_tool_icon,
)


def clear_box(box):
    """Remove all children from a Gtk.Box or Gtk.Grid."""
    while True:
        child = box.get_first_child()
        if child is None:
            break
        box.remove(child)


def flash_button(btn):
    """Briefly highlight a cell button on click for tactile feedback."""
    if btn is None:
        return
    btn.add_css_class("emocon-cell-flash")
    GLib.timeout_add(
        120, lambda b=btn: (b.remove_css_class("emocon-cell-flash"), False)[1]
    )


def attach_hover(widget, text_or_fn, on_hover):
    """Notify on_hover(text) on pointer enter and on_hover('') on leave."""
    if on_hover is None:
        return
    motion = Gtk.EventControllerMotion.new()
    motion.connect(
        "enter",
        lambda *_a: on_hover(text_or_fn() if callable(text_or_fn) else text_or_fn),
    )
    motion.connect("leave", lambda *_a: on_hover(""))
    widget.add_controller(motion)


def attach_right_click(widget, callback):
    """Attach a secondary-button (right-click) gesture to a widget."""
    if callback is None:
        return
    click = Gtk.GestureClick()
    click.set_button(3)
    click.connect("pressed", lambda *_a: callback())
    widget.add_controller(click)


def make_section_row(title, action_label=None, action_callback=None):
    """Create a section heading row with an optional subtle right-side action pill."""
    row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
    row.set_margin_top(10)
    row.set_margin_bottom(2)
    row.set_margin_start(16)
    row.set_margin_end(16)

    label = Gtk.Label(label=title)
    label.add_css_class("emocon-section")
    label.set_hexpand(True)
    label.set_xalign(0)
    label.set_max_width_chars(1)
    label.set_ellipsize(3)
    row.append(label)

    action_btn = None
    if action_label:
        action_btn = Gtk.Button(label=action_label)
        action_btn.add_css_class("emocon-action-pill")
        action_btn.set_valign(Gtk.Align.CENTER)
        action_btn.set_can_focus(False)
        if action_callback is not None:
            action_btn.connect("clicked", lambda *_: action_callback())
        row.append(action_btn)
    return row, action_btn


def make_top_tab_button(kind, label_text, active, callback):
    """Create a persistent top-level navigation tab button (icon + label + indicator)."""
    btn = Gtk.Button()
    btn.add_css_class("emocon-toptab")
    if active:
        btn.add_css_class("active")
    btn.set_hexpand(True)
    btn.set_valign(Gtk.Align.CENTER)
    btn.set_can_focus(False)

    col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
    col.set_halign(Gtk.Align.CENTER)
    col.set_valign(Gtk.Align.CENTER)

    inner = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
    inner.set_halign(Gtk.Align.CENTER)
    inner.set_valign(Gtk.Align.CENTER)
    inner.append(make_tab_icon(kind))
    lbl = Gtk.Label(label=label_text)
    lbl.add_css_class("emocon-toptab-label")
    inner.append(lbl)
    col.append(inner)

    ind = Gtk.Box()
    ind.add_css_class("emocon-tabindicator")
    if not active:
        ind.add_css_class("inactive")
    ind.set_size_request(24, 3)
    ind.set_halign(Gtk.Align.CENTER)
    col.append(ind)

    btn.set_child(col)
    if callback is not None:
        btn.connect("clicked", lambda *_: callback())
    return btn, ind


def make_nav_button(kind, active, callback, indicator=True, width=42):
    """Create an icon-only inner toolbar button with bottom active indicator."""
    btn = Gtk.Button()
    btn.add_css_class("emocon-tab")
    btn.set_size_request(width, 32)
    btn.set_valign(Gtk.Align.CENTER)
    btn.set_can_focus(False)

    col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=5)
    col.set_halign(Gtk.Align.CENTER)
    col.set_valign(Gtk.Align.CENTER)
    icon = make_tab_icon(kind) if isinstance(kind, int) else make_tool_icon(kind)
    col.append(icon)

    ind = Gtk.Box()
    ind.add_css_class("emocon-tabindicator")
    if not active:
        ind.add_css_class("inactive")
    ind.set_size_request(18, 3)
    ind.set_halign(Gtk.Align.CENTER)
    if not indicator:
        ind.set_opacity(0.0)
    col.append(ind)

    btn.set_child(col)
    if callback is not None:
        btn.connect("clicked", lambda *_: callback())
    return btn, ind


def make_chip_button(name, active, callback):
    """Create a text category chip button for Kaomoji / Symbols inner bars."""
    btn = Gtk.Button()
    btn.add_css_class("emocon-chipbtn")
    btn.set_valign(Gtk.Align.CENTER)
    btn.set_can_focus(False)

    box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=5)
    box.set_halign(Gtk.Align.CENTER)
    box.set_valign(Gtk.Align.CENTER)
    label = Gtk.Label(label=name)
    box.append(label)

    ind = Gtk.Box()
    ind.add_css_class("emocon-chipindicator")
    if not active:
        ind.add_css_class("inactive")
    ind.set_size_request(18, 3)
    ind.set_halign(Gtk.Align.CENTER)
    box.append(ind)

    btn.set_child(box)
    btn.connect("clicked", lambda *_: callback(name))
    return btn, ind


def make_cell_button(text, css_class, width, height, callback):
    """Create a clickable emoji / kaomoji / symbol grid cell."""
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
        btn.connect("clicked", lambda b: (flash_button(b), callback()))
    return btn


def make_tone_bar(tone_index, on_select, show=True):
    """Create the 6-swatch skin-tone selector strip."""
    bar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
    bar.set_halign(Gtk.Align.START)
    bar.set_margin_start(18)
    bar.set_margin_top(8)
    bar.set_margin_bottom(4)
    areas = []
    for idx, color in enumerate(TONE_COLORS):
        btn = Gtk.Button()
        btn.add_css_class("emocon-swatch")
        btn.set_size_request(24, 24)
        btn.set_can_focus(False)
        area = Gtk.DrawingArea()
        area.set_content_width(22)
        area.set_content_height(22)
        area.set_halign(Gtk.Align.CENTER)
        area.set_valign(Gtk.Align.CENTER)
        area.set_draw_func(draw_swatch, (color, idx == tone_index))
        btn.set_child(area)
        btn.connect("clicked", lambda *_, i=idx: on_select(i))
        bar.append(btn)
        areas.append((idx, color, area))
    bar._swatch_areas = areas
    bar.set_visible(show)
    return bar


def refresh_tone_swatches(bar, tone_index):
    """Redraw skin-tone swatches in-place when tone_index changes."""
    for idx, color, area in getattr(bar, "_swatch_areas", []):
        area.set_draw_func(draw_swatch, (color, idx == tone_index))
        area.queue_draw()


def make_chip_toolbar(chips, active_name, on_select):
    """Build a horizontally scrollable category chip bar (no back button)."""
    tb = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=0)
    tb.add_css_class("emocon-toolstrip")
    tb.set_margin_start(10)
    tb.set_margin_end(10)
    tb.set_margin_bottom(6)

    indicators = {}

    left_btn = Gtk.Button()
    left_btn.add_css_class("emocon-scrollbtn")
    left_btn.set_child(make_tool_icon("leftchev"))
    left_btn.set_valign(Gtk.Align.CENTER)
    left_btn.set_can_focus(False)
    left_btn.set_visible(False)
    tb.append(left_btn)

    scroller = Gtk.ScrolledWindow()
    scroller.set_policy(Gtk.PolicyType.EXTERNAL, Gtk.PolicyType.NEVER)
    scroller.set_size_request(-1, 32)
    scroller.set_hexpand(True)
    scroller.set_valign(Gtk.Align.CENTER)

    chip_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=2)
    chip_box.set_valign(Gtk.Align.CENTER)

    clock, clk_ind = make_nav_button(
        "clock", active_name == "Recent", lambda: on_select("Recent"), indicator=True, width=36
    )
    indicators["Recent"] = clk_ind
    chip_box.append(clock)

    for name in chips:
        chip, ind = make_chip_button(name, active_name == name, on_select)
        indicators[name] = ind
        chip_box.append(chip)

    scroller.set_child(chip_box)
    tb.append(scroller)

    right_btn = Gtk.Button()
    right_btn.add_css_class("emocon-scrollbtn")
    right_btn.set_child(make_tool_icon("rightchev"))
    right_btn.set_valign(Gtk.Align.CENTER)
    right_btn.set_can_focus(False)
    tb.append(right_btn)

    def _update_arrows():
        try:
            adj = scroller.get_hadjustment()
            val = adj.get_value()
            page = adj.get_page_size()
            upper = adj.get_upper()
            left_btn.set_visible(val > 1.0)
            right_btn.set_visible(val + page < upper - 1.0)
        except Exception:
            pass

    def _scroll(delta):
        try:
            adj = scroller.get_hadjustment()
            val = adj.get_value() + delta
            val = max(adj.get_lower(), min(val, adj.get_upper() - adj.get_page_size()))
            adj.set_value(val)
            _update_arrows()
        except Exception:
            pass

    wheel = Gtk.EventControllerScroll.new(Gtk.EventControllerScrollFlags.VERTICAL)
    wheel.connect("scroll", lambda _c, _dx, dy: (_scroll(dy * 60), True)[1])
    scroller.add_controller(wheel)
    left_btn.connect("clicked", lambda *_: _scroll(-140))
    right_btn.connect("clicked", lambda *_: _scroll(140))
    try:
        adj = scroller.get_hadjustment()
        adj.connect("value-changed", lambda *_: _update_arrows())
        adj.connect("changed", lambda *_: _update_arrows())
    except Exception:
        pass
    GLib.idle_add(lambda: (_update_arrows(), False)[1])

    def set_active(name):
        for n, ind in indicators.items():
            if n == name:
                ind.remove_css_class("inactive")
            else:
                ind.add_css_class("inactive")
        GLib.idle_add(lambda: (_update_arrows(), False)[1])

    return tb, set_active


def draw_thin_scrollbar(scroll_widget, _area, cr, _w, h):
    """Draw a minimal 2px overlay scroll thumb."""
    adj = scroll_widget.get_vadjustment()
    upper = adj.get_upper()
    page = adj.get_page_size()
    if upper <= page or upper <= 0 or h <= 4:
        return
    frac = max(0.0, min(1.0, page / upper))
    thumb = min(float(h), max(22.0, frac * h))
    span = max(0.0, float(h) - thumb)
    ratio = max(0.0, min(1.0, adj.get_value() / max(1.0, upper - page)))
    pos = ratio * span
    cr.set_source_rgba(0.55, 0.55, 0.55, 0.85)
    cr.rectangle(0, pos, 2, thumb)
    cr.fill()
