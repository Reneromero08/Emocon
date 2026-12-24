"""Multi-monitor window placement, clamping, and responsive column math for Emocon."""
import gi

gi.require_version("Gdk", "4.0")
from gi.repository import Gdk

from emocon import x11util


def get_monitor_rects():
    """Return list of (x, y, width, height) tuples for all active monitors."""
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


def monitor_for_point(px, py):
    """Return the (x, y, w, h) monitor rectangle containing (px, py), or the primary monitor."""
    rects = get_monitor_rects()
    for rx, ry, rw, rh in rects:
        if rx <= px < rx + rw and ry <= py < ry + rh:
            return (rx, ry, rw, rh)
    return rects[0] if rects else None


def clamp_to_rect(x, y, panel_w, panel_h, rx, ry, rw, rh, margin=12):
    """Clamp window top-left (x, y) to stay inside monitor rect with margin."""
    min_x = rx + margin
    min_y = ry + margin
    max_x = max(min_x, rx + rw - panel_w - margin)
    max_y = max(min_y, ry + rh - panel_h - margin)
    return (
        max(min_x, min(int(x), max_x)),
        max(min_y, min(int(y), max_y)),
    )


def clamp_position(x, y, panel_w, panel_h):
    """Clamp (x, y) to whichever monitor contains the window center."""
    mon = monitor_for_point(x + panel_w // 2, y + panel_h // 2)
    if mon is None:
        return (max(0, int(x)), max(0, int(y)))
    return clamp_to_rect(x, y, panel_w, panel_h, *mon)


def center_on_monitor(panel_w, panel_h, mon=None, xid=0, is_mapped=False, bridge_pm=None):
    """Compute centered (x, y) on the active monitor."""
    if mon is None:
        if xid and is_mapped:
            cur = x11util.get_window_position(xid)
            if cur is not None:
                mon = monitor_for_point(cur[0] + panel_w // 2, cur[1] + panel_h // 2)
        if mon is None and bridge_pm is not None and bridge_pm[4] > 0 and bridge_pm[5] > 0:
            mon = (bridge_pm[2], bridge_pm[3], bridge_pm[4], bridge_pm[5])
        if mon is None:
            ptr = x11util.get_pointer_position()
            if ptr is not None and ptr != (0, 0):
                mon = monitor_for_point(ptr[0], ptr[1])
        if mon is None:
            rects = get_monitor_rects()
            mon = rects[0] if rects else None
    if mon is None:
        return None
    rx, ry, rw, rh = mon
    return clamp_to_rect(
        rx + (rw - panel_w) // 2,
        ry + int((rh - panel_h) * 0.38),
        panel_w,
        panel_h,
        rx,
        ry,
        rw,
        rh,
    )


def compute_initial_position(mode, panel_w, panel_h, saved_pos=None, bridge_pm=None, xid=0, is_mapped=False):
    """Compute initial window (x, y) for placement mode ('cursor', 'remember', or 'center')."""
    if mode == "remember" and saved_pos is not None:
        return clamp_position(saved_pos[0], saved_pos[1], panel_w, panel_h)
    if mode == "cursor":
        if bridge_pm is not None and bridge_pm[4] > 0 and bridge_pm[5] > 0:
            px, py, mx, my, mw, mh = bridge_pm
            below_y = py + 18
            ty = below_y if (below_y + panel_h + 12 <= my + mh) else (py - panel_h - 18)
            return clamp_to_rect(px - panel_w // 2, ty, panel_w, panel_h, mx, my, mw, mh)
        ptr = x11util.get_pointer_position()
        if ptr is not None and ptr != (0, 0):
            px, py = ptr
            mon = monitor_for_point(px, py)
            if mon is not None:
                mx, my, mw, mh = mon
                below_y = py + 18
                ty = below_y if (below_y + panel_h + 12 <= my + mh) else (py - panel_h - 18)
                return clamp_to_rect(px - panel_w // 2, ty, panel_w, panel_h, mx, my, mw, mh)
    return center_on_monitor(
        panel_w, panel_h, xid=xid, is_mapped=is_mapped, bridge_pm=bridge_pm
    )


def compute_grid_cols(width):
    """Return responsive (emoji_cols, kaomoji_cols, symbols_cols) for a given panel width."""
    avail = max(280, int(width) - 34)
    return (
        max(5, (avail + 5) // 55),
        max(2, (avail + 6) // 110),
        max(5, (avail + 5) // 54),
    )
