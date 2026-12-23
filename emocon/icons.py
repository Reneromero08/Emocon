"""Cairo-drawn vector icons, swatches, and palette constants for Emocon."""
import math

import gi

gi.require_version("Gtk", "4.0")
from gi.repository import Gtk

TONE_COLORS = [
    (255, 200, 61), (247, 215, 196), (216, 176, 148),
    (187, 145, 103), (142, 86, 46), (97, 61, 48),
]
TONE_NAMES = ["Default", "Light", "Medium-Light", "Medium", "Medium-Dark", "Dark"]

CATEGORY_TOOL_ICONS = {
    "Recent": "clock",
    "Smiley faces and animals": "face",
    "People": "people",
    "Celebrations and objects": "celebration",
    "Food and plants": "food",
    "Transportation and places": "transport",
    "Symbols": "symbol",
}


def rrect(cr, x, y, w, h, r):
    cr.new_sub_path()
    cr.arc(x + w - r, y + r, r, -math.pi / 2, 0)
    cr.arc(x + w - r, y + h - r, r, 0, math.pi / 2)
    cr.arc(x + r, y + h - r, r, math.pi / 2, math.pi)
    cr.arc(x + r, y + r, r, math.pi, 3 * math.pi / 2)
    cr.close_path()


def draw_tab_icon(area, cr, w, h, kind):
    cr.translate(8, 8)
    cr.scale(1.06, 1.06)
    cr.translate(-8, -8)
    col = area.get_color()
    cr.set_source_rgba(col.red, col.green, col.blue, col.alpha)
    cr.set_line_width(1.2)
    cr.set_line_cap(1)
    cr.set_line_join(1)
    if kind == 0:  # card with heart
        rrect(cr, 1.2, 2.8, 11.4, 11.4, 2.0)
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
        rrect(cr, 1.2, 3.4, 13.6, 9.2, 2.0)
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
        rrect(cr, 3.4, 3.0, 9.2, 11.8, 1.4)
        cr.stroke()
        rrect(cr, 5.5, 1.4, 5.0, 3.0, 1.0)
        cr.fill()
        cr.set_line_width(1.1)
        for yy in (7.0, 9.3, 11.6):
            cr.move_to(5.6, yy)
            cr.line_to(10.4, yy)
            cr.stroke()


def make_tab_icon(kind):
    area = Gtk.DrawingArea()
    area.set_content_width(16)
    area.set_content_height(16)
    area.set_halign(Gtk.Align.CENTER)
    area.set_valign(Gtk.Align.CENTER)
    area.set_draw_func(draw_tab_icon, kind)
    return area


def draw_tool_icon(area, cr, w, h, kind):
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
        rrect(cr, 3.1, 7.4, 9.8, 6.0, 1.0); cr.stroke()
        cr.move_to(8, 7.4); cr.line_to(8, 13.4); cr.stroke()
        cr.arc(6.2, 5.2, 1.5, 0, 2 * math.pi); cr.stroke()
        cr.arc(9.8, 5.2, 1.5, 0, 2 * math.pi); cr.stroke()
    elif kind == "food":
        cr.move_to(2.0, 13.2); cr.line_to(13.6, 13.2); cr.line_to(8.0, 3.0); cr.close_path(); cr.stroke()
        for cx, cy in ((7.2, 9.0), (9.2, 11.0), (9.5, 8.0)):
            cr.arc(cx, cy, 0.9, 0, 2 * math.pi); cr.fill()
    elif kind == "transport":
        rrect(cr, 2.0, 6.0, 12.0, 5.8, 1.6); cr.stroke()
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


def make_tool_icon(kind):
    area = Gtk.DrawingArea()
    area.set_content_width(16)
    area.set_content_height(16)
    area.set_halign(Gtk.Align.CENTER)
    area.set_valign(Gtk.Align.CENTER)
    area.set_draw_func(draw_tool_icon, kind)
    return area


def draw_swatch(area, cr, w, h, data):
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


def draw_clipboard_icon(area, cr, w, h, dark):
    fg = (0.85, 0.85, 0.85) if dark else (0.25, 0.25, 0.25)
    cr.set_source_rgb(*fg)
    cr.set_line_width(1.5)
    cr.set_line_join(1)
    rrect(cr, 3.0, 8.0, 32.0, 42.0, 4.0)
    cr.stroke()
    rrect(cr, 12.0, 3.0, 14.0, 9.0, 2.0)
    cr.set_source_rgb(0.18, 0.18, 0.18) if dark else cr.set_source_rgb(0.92, 0.92, 0.92)
    cr.fill_preserve()
    cr.set_source_rgb(*fg)
    cr.stroke()
    cr.arc(14.0, 25.0, 1.7, 0, 2 * math.pi); cr.fill()
    cr.arc(24.0, 25.0, 1.7, 0, 2 * math.pi); cr.fill()
    cr.arc(19.0, 27.0, 6.5, 0.15 * math.pi, 0.85 * math.pi); cr.stroke()


def draw_title_grid(area, cr, w, h):
    c = area.get_color()
    cr.set_source_rgba(c.red, c.green, c.blue, c.alpha)
    for gy in (1.0, 7.0):
        for gx in (1.0, 7.0):
            rrect(cr, gx, gy, 4.0, 4.0, 0.8)
            cr.fill()


def draw_title_dot(area, cr, w, h):
    c = area.get_color()
    cr.set_source_rgba(c.red, c.green, c.blue, c.alpha)
    cr.set_line_width(1.0)
    rrect(cr, 1.0, 1.0, 10.5, 10.5, 2.0)
    cr.stroke()
    cr.arc(9.6, 9.6, 1.4, 0, 2 * math.pi)
    cr.stroke()


def draw_title_close(area, cr, w, h):
    c = area.get_color()
    cr.set_source_rgba(c.red, c.green, c.blue, c.alpha)
    cx, cy = w / 2.0, h / 2.0
    r = min(w, h) * 0.30
    cr.set_line_width(1.25)
    cr.set_line_cap(1)
    cr.move_to(cx - r, cy - r); cr.line_to(cx + r, cy + r)
    cr.move_to(cx + r, cy - r); cr.line_to(cx - r, cy + r)
    cr.stroke()


def draw_title_gear(area, cr, w, h):
    c = area.get_color()
    cr.set_source_rgba(c.red, c.green, c.blue, c.alpha)
    cx, cy = w / 2.0, h / 2.0
    r_inner = min(w, h) * 0.19
    r_mid = min(w, h) * 0.34
    r_tooth = min(w, h) * 0.45
    cr.set_line_width(1.2)
    cr.set_line_cap(1)
    cr.arc(cx, cy, r_inner, 0, 2 * math.pi)
    cr.stroke()
    cr.arc(cx, cy, r_mid, 0, 2 * math.pi)
    cr.stroke()
    for i in range(8):
        ang = i * (math.pi / 4.0)
        cr.move_to(cx + math.cos(ang) * r_mid, cy + math.sin(ang) * r_mid)
        cr.line_to(cx + math.cos(ang) * r_tooth, cy + math.sin(ang) * r_tooth)
    cr.stroke()
