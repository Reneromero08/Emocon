#include "emocon_x11.h"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <string.h>

static Display *g_disp = NULL;

static Display *get_disp(void) {
    if (!g_disp) {
        g_disp = XOpenDisplay(NULL);
    }
    return g_disp;
}

static Atom intern(Display *d, const char *name) {
    return XInternAtom(d, name, False);
}

void emocon_x11_set_window_states(unsigned long xid, bool above, bool sticky) {
    Display *d = get_disp();
    if (!d || !xid) return;
    /* Stamp verified GTK application ID on X11/XWayland so GNOME Shell identifies Emocon by app ID, not title. */
    Atom app_id_atom = intern(d, "_GTK_APPLICATION_ID");
    Atom utf8_atom = intern(d, "UTF8_STRING");
    const char *app_id = "io.github.reneromero08.Emocon";
    XChangeProperty(d, (Window)xid, app_id_atom, utf8_atom, 8, PropModeReplace,
                    (const unsigned char *)app_id, (int)strlen(app_id));

    Window root = DefaultRootWindow(d);
    Atom states[2];
    int n = 0;
    if (above) states[n++] = intern(d, "_NET_WM_STATE_ABOVE");
    if (sticky) states[n++] = intern(d, "_NET_WM_STATE_STICKY");
    if (n == 0) return;

    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.send_event = True;
    ev.xclient.display = d;
    ev.xclient.window = (Window)xid;
    ev.xclient.message_type = intern(d, "_NET_WM_STATE");
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = 1; /* _NET_WM_STATE_ADD */
    ev.xclient.data.l[1] = (long)states[0];
    ev.xclient.data.l[2] = (n > 1) ? (long)states[1] : 0;
    ev.xclient.data.l[3] = 1;
    XSendEvent(d, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(d);
}

void emocon_x11_set_accept_input(unsigned long xid, bool accept) {
    Display *d = get_disp();
    if (!d || !xid) return;

    XWMHints *hints = XGetWMHints(d, (Window)xid);
    if (hints) {
        hints->flags |= InputHint;
        hints->input = accept ? True : False;
        XSetWMHints(d, (Window)xid, hints);
        XFree(hints);
    } else {
        XWMHints h;
        memset(&h, 0, sizeof(h));
        h.flags = InputHint | StateHint;
        h.input = accept ? True : False;
        h.initial_state = NormalState;
        XSetWMHints(d, (Window)xid, &h);
    }

    Atom proto_atom = intern(d, "WM_PROTOCOLS");
    Atom take_focus = intern(d, "WM_TAKE_FOCUS");
    Atom actual_type = None;
    int actual_fmt = 0;
    unsigned long nitems = 0, bytes_after = 0;
    unsigned char *prop = NULL;
    if (XGetWindowProperty(d, (Window)xid, proto_atom, 0, 32, False, XA_ATOM,
                           &actual_type, &actual_fmt, &nitems, &bytes_after, &prop) == Success && prop) {
        Atom *atoms = (Atom *)prop;
        Atom next[64];
        int out_n = 0;
        bool has_tf = false;
        for (unsigned long i = 0; i < nitems && out_n < 63; i++) {
            if (atoms[i] == take_focus) {
                has_tf = true;
                if (!accept) continue;
            }
            next[out_n++] = atoms[i];
        }
        if (accept && !has_tf && out_n < 64) {
            next[out_n++] = take_focus;
        }
        if (out_n > 0) {
            XChangeProperty(d, (Window)xid, proto_atom, XA_ATOM, 32, PropModeReplace,
                            (unsigned char *)next, out_n);
        }
        XFree(prop);
    }

    Atom ut_atom = intern(d, "_NET_WM_USER_TIME");
    if (!accept) {
        unsigned long zero = 0;
        XChangeProperty(d, (Window)xid, ut_atom, XA_CARDINAL, 32, PropModeReplace,
                        (unsigned char *)&zero, 1);
    } else {
        XDeleteProperty(d, (Window)xid, ut_atom);
    }
    XSync(d, False);
}

void emocon_x11_activate_window(unsigned long xid, unsigned long timestamp) {
    Display *d = get_disp();
    if (!d || !xid) return;
    Window root = DefaultRootWindow(d);
    Atom ut_atom = intern(d, "_NET_WM_USER_TIME");
    if (timestamp) {
        XChangeProperty(d, (Window)xid, ut_atom, XA_CARDINAL, 32, PropModeReplace,
                        (unsigned char *)&timestamp, 1);
    } else {
        XDeleteProperty(d, (Window)xid, ut_atom);
    }
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.send_event = True;
    ev.xclient.display = d;
    ev.xclient.window = (Window)xid;
    ev.xclient.message_type = intern(d, "_NET_ACTIVE_WINDOW");
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = 2;
    ev.xclient.data.l[1] = (long)timestamp;
    XSendEvent(d, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XSetInputFocus(d, (Window)xid, RevertToParent, timestamp ? (Time)timestamp : CurrentTime);
    XSync(d, False);
}

void emocon_x11_set_position_hint(unsigned long xid, int x, int y, int w, int h, int min_w, int min_h) {
    Display *d = get_disp();
    if (!d || !xid) return;
    XSizeHints sh;
    memset(&sh, 0, sizeof(sh));
    sh.flags = USPosition | PPosition | PSize | PMinSize | PWinGravity;
    sh.x = x;
    sh.y = y;
    sh.width = w;
    sh.height = h;
    sh.min_width = min_w;
    sh.min_height = min_h;
    sh.win_gravity = NorthWestGravity;
    XSetWMNormalHints(d, (Window)xid, &sh);
    XMoveWindow(d, (Window)xid, x, y);
    XSync(d, False);
}

void emocon_x11_move_window(unsigned long xid, int x, int y) {
    Display *d = get_disp();
    if (!d || !xid) return;
    Window root = DefaultRootWindow(d);
    XMoveWindow(d, (Window)xid, x, y);
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.send_event = True;
    ev.xclient.display = d;
    ev.xclient.window = (Window)xid;
    ev.xclient.message_type = intern(d, "_NET_MOVERESIZE_WINDOW");
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = NorthWestGravity | (1 << 8) | (1 << 9) | (2 << 12);
    ev.xclient.data.l[1] = x;
    ev.xclient.data.l[2] = y;
    XSendEvent(d, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XSync(d, False);
}

void emocon_x11_resize_window(unsigned long xid, int w, int h) {
    Display *d = get_disp();
    if (!d || !xid) return;
    Window root = DefaultRootWindow(d);
    XResizeWindow(d, (Window)xid, (unsigned int)w, (unsigned int)h);
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.send_event = True;
    ev.xclient.display = d;
    ev.xclient.window = (Window)xid;
    ev.xclient.message_type = intern(d, "_NET_MOVERESIZE_WINDOW");
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = NorthWestGravity | (1 << 10) | (1 << 11) | (2 << 12);
    ev.xclient.data.l[3] = w;
    ev.xclient.data.l[4] = h;
    XSendEvent(d, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XSync(d, False);
}

bool emocon_x11_get_window_pos(unsigned long xid, int *out_x, int *out_y) {
    Display *d = get_disp();
    if (!d || !xid) return false;
    Window root = DefaultRootWindow(d);
    Window child = None;
    int dx = 0, dy = 0;
    if (XTranslateCoordinates(d, (Window)xid, root, 0, 0, &dx, &dy, &child)) {
        if (out_x) *out_x = dx;
        if (out_y) *out_y = dy;
        return true;
    }
    return false;
}

bool emocon_x11_get_pointer_pos(int *out_x, int *out_y) {
    Display *d = get_disp();
    if (!d) return false;
    Window root = DefaultRootWindow(d);
    Window r_ret = None, c_ret = None;
    int rx = 0, ry = 0, wx = 0, wy = 0;
    unsigned int mask = 0;
    if (XQueryPointer(d, root, &r_ret, &c_ret, &rx, &ry, &wx, &wy, &mask)) {
        if (out_x) *out_x = rx;
        if (out_y) *out_y = ry;
        return true;
    }
    return false;
}

bool emocon_x11_withdraw_window(unsigned long xid) {
    Display *d = get_disp();
    if (!d || !xid) return false;
    XWithdrawWindow(d, (Window)xid, DefaultScreen(d));
    XSync(d, False);
    return true;
}

void emocon_x11_map_no_focus(unsigned long xid, bool above, bool sticky, bool has_pos, int x, int y, int w, int h) {
    Display *d = get_disp();
    if (!d || !xid) return;
    if (has_pos) {
        emocon_x11_set_position_hint(xid, x, y, w, h, 320, 340);
    }
    emocon_x11_set_accept_input(xid, false);
    XMapWindow(d, (Window)xid);
    XSync(d, False);
    emocon_x11_set_accept_input(xid, false);
    emocon_x11_set_window_states(xid, above, sticky);
    if (has_pos) {
        emocon_x11_move_window(xid, x, y);
    }
}
