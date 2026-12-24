"""Minimal X11 helpers for always-on-top and active-window tracking (ctypes libX11)."""
import ctypes

_lib = None
_display = None


class _XClientMessageData(ctypes.Union):
    _fields_ = [("b", ctypes.c_char * 20), ("s", ctypes.c_short * 10), ("l", ctypes.c_long * 5)]


class _XClientMessageEvent(ctypes.Structure):
    _fields_ = [
        ("type", ctypes.c_int),
        ("serial", ctypes.c_ulong),
        ("send_event", ctypes.c_int),
        ("display", ctypes.c_void_p),
        ("window", ctypes.c_ulong),
        ("message_type", ctypes.c_ulong),
        ("format", ctypes.c_int),
        ("data", _XClientMessageData),
    ]


class _XEvent(ctypes.Union):
    _fields_ = [("type", ctypes.c_int), ("xclient", _XClientMessageEvent),
                ("pad", ctypes.c_long * 24)]


class _XWMHints(ctypes.Structure):
    _fields_ = [
        ("flags", ctypes.c_long),
        ("input", ctypes.c_int),
        ("initial_state", ctypes.c_int),
        ("icon_pixmap", ctypes.c_ulong),
        ("icon_window", ctypes.c_ulong),
        ("icon_x", ctypes.c_int),
        ("icon_y", ctypes.c_int),
        ("icon_mask", ctypes.c_ulong),
        ("window_group", ctypes.c_ulong),
    ]


class _XSizeHints(ctypes.Structure):
    _fields_ = [
        ("flags", ctypes.c_long),
        ("x", ctypes.c_int),
        ("y", ctypes.c_int),
        ("width", ctypes.c_int),
        ("height", ctypes.c_int),
        ("min_width", ctypes.c_int),
        ("min_height", ctypes.c_int),
        ("max_width", ctypes.c_int),
        ("max_height", ctypes.c_int),
        ("width_inc", ctypes.c_int),
        ("height_inc", ctypes.c_int),
        ("min_aspect_x", ctypes.c_int),
        ("min_aspect_y", ctypes.c_int),
        ("max_aspect_x", ctypes.c_int),
        ("max_aspect_y", ctypes.c_int),
        ("base_width", ctypes.c_int),
        ("base_height", ctypes.c_int),
        ("win_gravity", ctypes.c_int),
    ]


def _get_lib():
    global _lib, _display
    if _lib is None:
        lib = ctypes.CDLL("libX11.so.6")
        lib.XOpenDisplay.argtypes = [ctypes.c_char_p]
        lib.XOpenDisplay.restype = ctypes.c_void_p
        lib.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
        lib.XDefaultRootWindow.restype = ctypes.c_ulong
        lib.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
        lib.XInternAtom.restype = ctypes.c_ulong
        lib.XSendEvent.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int,
                                   ctypes.c_long, ctypes.c_void_p]
        lib.XSendEvent.restype = ctypes.c_int
        lib.XFlush.argtypes = [ctypes.c_void_p]
        lib.XGetWindowProperty.argtypes = [
            ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_long,
            ctypes.c_long, ctypes.c_int, ctypes.c_ulong,
            ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_int),
            ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_ulong),
            ctypes.POINTER(ctypes.c_void_p),
        ]
        lib.XGetWindowProperty.restype = ctypes.c_int
        lib.XFree.argtypes = [ctypes.c_void_p]
        lib.XGetInputFocus.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_ulong),
                                       ctypes.POINTER(ctypes.c_int)]
        lib.XGetInputFocus.restype = ctypes.c_int
        lib.XChangeProperty.argtypes = [
            ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_ulong,
            ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_int,
        ]
        lib.XChangeProperty.restype = ctypes.c_int
        lib.XDeleteProperty.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong]
        lib.XDeleteProperty.restype = ctypes.c_int
        lib.XSetInputFocus.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_ulong]
        lib.XSetInputFocus.restype = ctypes.c_int
        lib.XDefaultScreen.argtypes = [ctypes.c_void_p]
        lib.XDefaultScreen.restype = ctypes.c_int
        lib.XDisplayWidth.argtypes = [ctypes.c_void_p, ctypes.c_int]
        lib.XDisplayWidth.restype = ctypes.c_int
        lib.XDisplayHeight.argtypes = [ctypes.c_void_p, ctypes.c_int]
        lib.XDisplayHeight.restype = ctypes.c_int
        lib.XMoveWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int]
        lib.XMoveWindow.restype = ctypes.c_int
        lib.XResizeWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_uint, ctypes.c_uint]
        lib.XResizeWindow.restype = ctypes.c_int
        lib.XUnmapWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        lib.XUnmapWindow.restype = ctypes.c_int
        lib.XWithdrawWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int]
        lib.XWithdrawWindow.restype = ctypes.c_int
        lib.XMapWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        lib.XMapWindow.restype = ctypes.c_int
        lib.XTranslateCoordinates.argtypes = [
            ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong,
            ctypes.c_int, ctypes.c_int,
            ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int),
            ctypes.POINTER(ctypes.c_ulong),
        ]
        lib.XTranslateCoordinates.restype = ctypes.c_int
        lib.XQueryPointer.argtypes = [
            ctypes.c_void_p, ctypes.c_ulong,
            ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_ulong),
            ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int),
            ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int),
            ctypes.POINTER(ctypes.c_uint),
        ]
        lib.XQueryPointer.restype = ctypes.c_int
        lib.XGetWMHints.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        lib.XGetWMHints.restype = ctypes.POINTER(_XWMHints)
        lib.XSetWMHints.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(_XWMHints)]
        lib.XSetWMHints.restype = ctypes.c_int
        lib.XSetWMNormalHints.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(_XSizeHints)]
        lib.XSetWMNormalHints.restype = None
        lib.XFlush.restype = ctypes.c_int
        lib.XSync.argtypes = [ctypes.c_void_p, ctypes.c_int]
        lib.XSync.restype = ctypes.c_int
        _lib = lib
        _display = lib.XOpenDisplay(None)
    return _lib, _display


def _atom(lib, disp, name):
    return lib.XInternAtom(disp, name.encode(), 0)


def set_window_states(xid, above=True, sticky=True):
    """Ask the window manager to add _NET_WM_STATE_ABOVE / STICKY for xid."""
    try:
        lib, disp = _get_lib()
        if not disp or not xid:
            return False
        root = lib.XDefaultRootWindow(disp)
        ev = _XEvent()
        ev.xclient.type = 33  # ClientMessage
        ev.xclient.serial = 0
        ev.xclient.send_event = 1
        ev.xclient.display = disp
        ev.xclient.window = int(xid)
        ev.xclient.message_type = _atom(lib, disp, "_NET_WM_STATE")
        ev.xclient.format = 32
        states = []
        if above:
            states.append(_atom(lib, disp, "_NET_WM_STATE_ABOVE"))
        if sticky:
            states.append(_atom(lib, disp, "_NET_WM_STATE_STICKY"))
        if not states:
            return False
        ev.xclient.data.l[0] = 1  # add
        ev.xclient.data.l[1] = states[0]
        ev.xclient.data.l[2] = states[1] if len(states) > 1 else 0
        ev.xclient.data.l[3] = 1  # source indication: normal application
        ev.xclient.data.l[4] = 0
        mask = (1 << 20) | (1 << 19)  # SubstructureRedirect | SubstructureNotify
        ok = lib.XSendEvent(disp, root, 0, mask, ctypes.byref(ev))
        lib.XFlush(disp)
        return bool(ok)
    except Exception:
        return False


def get_focused_x11_window():
    """Return the X11 window that currently holds X input focus, or 0 if a Wayland window has focus."""
    try:
        lib, disp = _get_lib()
        if not disp:
            return 0
        focus = ctypes.c_ulong(0)
        revert = ctypes.c_int(0)
        lib.XGetInputFocus(disp, ctypes.byref(focus), ctypes.byref(revert))
        if focus.value > 1:
            return int(focus.value)
        return 0
    except Exception:
        return 0


def get_active_window():
    """Return the X11 _NET_ACTIVE_WINDOW id, or 0."""
    try:
        lib, disp = _get_lib()
        if not disp:
            return 0
        root = lib.XDefaultRootWindow(disp)
        atom = _atom(lib, disp, "_NET_ACTIVE_WINDOW")
        actual_type = ctypes.c_ulong(0)
        actual_format = ctypes.c_int(0)
        nitems = ctypes.c_ulong(0)
        bytes_after = ctypes.c_ulong(0)
        prop = ctypes.c_void_p()
        rc = lib.XGetWindowProperty(
            disp, root, atom, 0, 1, 0, 33,  # XA_WINDOW = 33
            ctypes.byref(actual_type), ctypes.byref(actual_format),
            ctypes.byref(nitems), ctypes.byref(bytes_after), ctypes.byref(prop),
        )
        result = 0
        if rc == 0 and prop.value and nitems.value >= 1:
            result = int(ctypes.cast(prop, ctypes.POINTER(ctypes.c_ulong))[0])
        if prop.value:
            lib.XFree(prop)
        if result and result > 1:
            return result
        focus = ctypes.c_ulong(0)
        revert = ctypes.c_int(0)
        lib.XGetInputFocus(disp, ctypes.byref(focus), ctypes.byref(revert))
        if focus.value > 1:
            return int(focus.value)
        return 0
    except Exception:
        return 0


def set_accept_input(xid, accept):
    """Set ICCCM No-Input / Globally-Active state so clicking Emocon never steals focus.

    GTK4 X11 adds WM_TAKE_FOCUS to WM_PROTOCOLS; if WM_TAKE_FOCUS remains present
    while WM_HINTS.input=0, Mutter treats the window as Globally Active and still
    focuses it on click. Removing WM_TAKE_FOCUS makes it truly No-Input.
    """
    try:
        lib, disp = _get_lib()
        if not disp or not xid:
            return False
        hints = lib.XGetWMHints(disp, int(xid))
        if hints:
            h = hints.contents
            h.flags |= 1  # InputHint
            h.input = 1 if accept else 0
            lib.XSetWMHints(disp, int(xid), hints)
            lib.XFree(hints)
        else:
            h = _XWMHints()
            h.flags = 1 | 2  # InputHint | StateHint
            h.input = 1 if accept else 0
            h.initial_state = 1  # NormalState
            lib.XSetWMHints(disp, int(xid), ctypes.byref(h))

        # Update WM_PROTOCOLS to strip/restore WM_TAKE_FOCUS.
        proto_atom = _atom(lib, disp, "WM_PROTOCOLS")
        take_focus = _atom(lib, disp, "WM_TAKE_FOCUS")
        xa_atom = 4  # XA_ATOM
        actual_type = ctypes.c_ulong(0)
        actual_format = ctypes.c_int(0)
        nitems = ctypes.c_ulong(0)
        bytes_after = ctypes.c_ulong(0)
        prop = ctypes.c_void_p()
        rc = lib.XGetWindowProperty(
            disp, int(xid), proto_atom, 0, 32, 0, xa_atom,
            ctypes.byref(actual_type), ctypes.byref(actual_format),
            ctypes.byref(nitems), ctypes.byref(bytes_after), ctypes.byref(prop),
        )
        atoms = []
        if rc == 0 and prop.value and nitems.value > 0:
            arr = ctypes.cast(prop, ctypes.POINTER(ctypes.c_ulong))
            atoms = [int(arr[i]) for i in range(nitems.value)]
        if prop.value:
            lib.XFree(prop)
        if not accept:
            atoms = [a for a in atoms if a != take_focus]
        elif take_focus not in atoms:
            atoms.append(take_focus)
        if atoms:
            c_atoms = (ctypes.c_ulong * len(atoms))(*atoms)
            lib.XChangeProperty(
                disp, int(xid), proto_atom, xa_atom, 32, 0,
                ctypes.byref(c_atoms), len(atoms),
            )

        ut_atom = _atom(lib, disp, "_NET_WM_USER_TIME")
        if not accept:
            # EWMH: _NET_WM_USER_TIME = 0 tells Mutter not to focus on map.
            zero = ctypes.c_ulong(0)
            lib.XChangeProperty(
                disp, int(xid), ut_atom, 6, 32, 0, ctypes.byref(zero), 1  # XA_CARDINAL=6
            )
        else:
            # Remove _NET_WM_USER_TIME=0 so Mutter allows activation when search is clicked.
            lib.XDeleteProperty(disp, int(xid), ut_atom)
        lib.XSync(disp, 0)
        return True
    except Exception:
        return False


def activate_window(xid, timestamp=0):
    """Request the window manager to activate/focus xid (for search typing)."""
    try:
        lib, disp = _get_lib()
        if not disp or not xid:
            return False
        root = lib.XDefaultRootWindow(disp)
        ut_atom = _atom(lib, disp, "_NET_WM_USER_TIME")
        if timestamp:
            ts_val = ctypes.c_ulong(int(timestamp))
            lib.XChangeProperty(
                disp, int(xid), ut_atom, 6, 32, 0, ctypes.byref(ts_val), 1
            )
        else:
            lib.XDeleteProperty(disp, int(xid), ut_atom)

        ev = _XEvent()
        ev.xclient.type = 33  # ClientMessage
        ev.xclient.serial = 0
        ev.xclient.send_event = 1
        ev.xclient.display = disp
        ev.xclient.window = int(xid)
        ev.xclient.message_type = _atom(lib, disp, "_NET_ACTIVE_WINDOW")
        ev.xclient.format = 32
        ev.xclient.data.l[0] = 2  # source indication: pager/direct user action
        ev.xclient.data.l[1] = int(timestamp) if timestamp else 0
        ev.xclient.data.l[2] = 0
        ev.xclient.data.l[3] = 0
        ev.xclient.data.l[4] = 0
        mask = (1 << 20) | (1 << 19)  # SubstructureRedirect | SubstructureNotify
        lib.XSendEvent(disp, root, 0, mask, ctypes.byref(ev))
        lib.XSetInputFocus(disp, int(xid), 1, int(timestamp) if timestamp else 0)  # RevertToParent=1
        lib.XSync(disp, 0)
        return True
    except Exception:
        return False


def get_screen_size():
    """Return (width, height) of the default X11 screen, or None."""
    try:
        lib, disp = _get_lib()
        if not disp:
            return None
        scr = lib.XDefaultScreen(disp)
        w = int(lib.XDisplayWidth(disp, scr))
        h = int(lib.XDisplayHeight(disp, scr))
        if w > 0 and h > 0:
            return (w, h)
        return None
    except Exception:
        return None


def get_pointer_position():
    """Return root-window (x, y) pointer coordinates, or None."""
    try:
        lib, disp = _get_lib()
        if not disp:
            return None
        root = lib.XDefaultRootWindow(disp)
        root_ret = ctypes.c_ulong(0)
        child_ret = ctypes.c_ulong(0)
        rx = ctypes.c_int(0)
        ry = ctypes.c_int(0)
        wx = ctypes.c_int(0)
        wy = ctypes.c_int(0)
        mask = ctypes.c_uint(0)
        ok = lib.XQueryPointer(
            disp, root, ctypes.byref(root_ret), ctypes.byref(child_ret),
            ctypes.byref(rx), ctypes.byref(ry), ctypes.byref(wx), ctypes.byref(wy),
            ctypes.byref(mask),
        )
        if ok:
            return (int(rx.value), int(ry.value))
        return None
    except Exception:
        return None


def get_window_position(xid):
    """Return top-left (x, y) of xid in root-window coordinates, or None."""
    try:
        lib, disp = _get_lib()
        if not disp or not xid:
            return None
        root = lib.XDefaultRootWindow(disp)
        dx = ctypes.c_int(0)
        dy = ctypes.c_int(0)
        child = ctypes.c_ulong(0)
        ok = lib.XTranslateCoordinates(
            disp, int(xid), root, 0, 0,
            ctypes.byref(dx), ctypes.byref(dy), ctypes.byref(child),
        )
        if ok:
            return (int(dx.value), int(dy.value))
        return None
    except Exception:
        return None


def set_position_hint(xid, x, y, w=360, h=400, min_w=320, min_h=340):
    """Set WM_NORMAL_HINTS USPosition/PPosition + PMinSize so Mutter honors (x, y) and resizing."""
    try:
        lib, disp = _get_lib()
        if not disp or not xid:
            return False
        sh = _XSizeHints()
        # USPosition(1) | PPosition(4) | PSize(8) | PMinSize(16) | PWinGravity(512)
        sh.flags = 1 | 4 | 8 | 16 | 512
        sh.x = int(x)
        sh.y = int(y)
        sh.width = int(w)
        sh.height = int(h)
        sh.min_width = int(min_w)
        sh.min_height = int(min_h)
        sh.win_gravity = 1  # NorthWestGravity
        lib.XSetWMNormalHints(disp, int(xid), ctypes.byref(sh))
        lib.XMoveWindow(disp, int(xid), int(x), int(y))
        lib.XSync(disp, 0)
        return True
    except Exception:
        return False


def move_window(xid, x, y):
    """Move xid to root-window coordinates (x, y) via XMoveWindow + _NET_MOVERESIZE_WINDOW."""
    try:
        lib, disp = _get_lib()
        if not disp or not xid:
            return False
        root = lib.XDefaultRootWindow(disp)
        lib.XMoveWindow(disp, int(xid), int(x), int(y))
        # EWMH _NET_MOVERESIZE_WINDOW: NorthWestGravity(1) | x(1<<8) | y(1<<9) | source=pager(2<<12)
        ev = _XEvent()
        ev.xclient.type = 33
        ev.xclient.serial = 0
        ev.xclient.send_event = 1
        ev.xclient.display = disp
        ev.xclient.window = int(xid)
        ev.xclient.message_type = _atom(lib, disp, "_NET_MOVERESIZE_WINDOW")
        ev.xclient.format = 32
        ev.xclient.data.l[0] = 1 | (1 << 8) | (1 << 9) | (2 << 12)
        ev.xclient.data.l[1] = int(x)
        ev.xclient.data.l[2] = int(y)
        ev.xclient.data.l[3] = 0
        ev.xclient.data.l[4] = 0
        mask = (1 << 20) | (1 << 19)
        lib.XSendEvent(disp, root, 0, mask, ctypes.byref(ev))
        lib.XSync(disp, 0)
        return True
    except Exception:
        return False


def resize_window(xid, w, h):
    """Resize xid to (w, h) via XResizeWindow + _NET_MOVERESIZE_WINDOW."""
    try:
        lib, disp = _get_lib()
        if not disp or not xid:
            return False
        root = lib.XDefaultRootWindow(disp)
        lib.XResizeWindow(disp, int(xid), int(w), int(h))
        # NorthWestGravity(1) | width(1<<10) | height(1<<11) | source=pager(2<<12)
        ev = _XEvent()
        ev.xclient.type = 33
        ev.xclient.serial = 0
        ev.xclient.send_event = 1
        ev.xclient.display = disp
        ev.xclient.window = int(xid)
        ev.xclient.message_type = _atom(lib, disp, "_NET_MOVERESIZE_WINDOW")
        ev.xclient.format = 32
        ev.xclient.data.l[0] = 1 | (1 << 10) | (1 << 11) | (2 << 12)
        ev.xclient.data.l[1] = 0
        ev.xclient.data.l[2] = 0
        ev.xclient.data.l[3] = int(w)
        ev.xclient.data.l[4] = int(h)
        mask = (1 << 20) | (1 << 19)
        lib.XSendEvent(disp, root, 0, mask, ctypes.byref(ev))
        lib.XSync(disp, 0)
        return True
    except Exception:
        return False


def unmap_window(xid):
    """Withdraw xid directly at the X11 layer (ICCCM 4.1.4) so Mutter yields focus immediately."""
    try:
        lib, disp = _get_lib()
        if not disp or not xid:
            return False
        scr = lib.XDefaultScreen(disp)
        lib.XWithdrawWindow(disp, int(xid), scr)
        lib.XSync(disp, 0)
        return True
    except Exception:
        return False


def map_window_no_focus(xid, above=True, sticky=True, pos=None, size=None):
    """Re-map xid directly with No-Input hints and exact (x, y) position intact."""
    try:
        lib, disp = _get_lib()
        if not disp or not xid:
            return False
        if pos is not None:
            w = int(size[0]) if size else 360
            h = int(size[1]) if size else 400
            set_position_hint(xid, pos[0], pos[1], w, h)
        set_accept_input(xid, False)
        lib.XMapWindow(disp, int(xid))
        lib.XSync(disp, 0)
        set_accept_input(xid, False)
        set_window_states(xid, above=above, sticky=sticky)
        if pos is not None:
            move_window(xid, pos[0], pos[1])
        return True
    except Exception:
        return False
