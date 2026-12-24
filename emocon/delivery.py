"""Text delivery engine: GNOME Shell D-Bus bridge, uinput direct typing, and X11 fallback."""
import os
import subprocess
import threading
import time

from gi.repository import Gio, GLib

BRIDGE_BUS = "io.github.reneromero08.Emocon.Bridge"
BRIDGE_PATH = "/io/github/reneromero08/Emocon/Bridge"
BRIDGE_IFACE = "io.github.reneromero08.Emocon.Bridge"


class DeliveryController:
    """Delivers selected text into the user's focused window without blocking GTK."""

    def __init__(self):
        self._vkbd = None
        self._vkbd_tried = False
        self._ibus = None
        self._ibus_retry_after = 0.0
        self._bridge_retry_after = 0.0

    def ensure_ibus(self):
        if self._ibus is not None and self._ibus.available:
            return self._ibus
        now = time.monotonic()
        if now < self._ibus_retry_after:
            return None
        if os.environ.get("EMOCON_SELFTEST") or os.environ.get("EMOCON_DISABLE_UINPUT"):
            return None
        try:
            from emocon.ibus_commit import IBusCommitter

            committer = IBusCommitter()
            if committer.available:
                self._ibus = committer
                return self._ibus
        except Exception:
            pass
        self._ibus = None
        self._ibus_retry_after = now + 1.0
        return None

    def ensure_vkbd(self):
        if not self._vkbd_tried:
            self._vkbd_tried = True
            if not (os.environ.get("EMOCON_SELFTEST") or os.environ.get("EMOCON_DISABLE_UINPUT")):
                try:
                    from emocon.uinput_kbd import VirtualKeyboard
                    self._vkbd = VirtualKeyboard()
                except Exception:
                    self._vkbd = None
        return self._vkbd

    def has_direct_input(self):
        return self.ensure_ibus() is not None or self.ensure_vkbd() is not None

    def bridge_insert_text(self, text):
        """Ask GNOME Shell Emocon Bridge (InsertTextV2) to insert text."""
        if (
            not text
            or os.environ.get("EMOCON_SELFTEST")
            or os.environ.get("EMOCON_DISABLE_UINPUT")
            or not os.environ.get("WAYLAND_DISPLAY")
        ):
            return False
        now = time.monotonic()
        if now < self._bridge_retry_after:
            return False
        try:
            bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
            res = bus.call_sync(
                BRIDGE_BUS,
                BRIDGE_PATH,
                BRIDGE_IFACE,
                "InsertTextV2",
                GLib.Variant("(s)", (text,)),
                GLib.VariantType("(b)"),
                Gio.DBusCallFlags.NONE,
                350,
                None,
            )
            return bool(res and res.unpack()[0])
        except Exception:
            self._bridge_retry_after = now + 5.0
            return False

    def bridge_focus_last(self):
        """Ask GNOME Shell bridge to return focus to the previous window without hiding Emocon."""
        if (
            os.environ.get("EMOCON_SELFTEST")
            or not os.environ.get("WAYLAND_DISPLAY")
        ):
            return False
        try:
            bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
            res = bus.call_sync(
                BRIDGE_BUS,
                BRIDGE_PATH,
                BRIDGE_IFACE,
                "FocusLastWindow",
                None,
                GLib.VariantType("(b)"),
                Gio.DBusCallFlags.NONE,
                250,
                None,
            )
            return bool(res and res.unpack()[0])
        except Exception:
            return False

    def bridge_get_pointer_monitor(self):
        """Return (px, py, mx, my, mw, mh) from GNOME Shell bridge, or None."""
        if (
            os.environ.get("EMOCON_SELFTEST")
            or not os.environ.get("WAYLAND_DISPLAY")
        ):
            return None
        try:
            bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
            res = bus.call_sync(
                BRIDGE_BUS,
                BRIDGE_PATH,
                BRIDGE_IFACE,
                "GetPointerMonitor",
                None,
                GLib.VariantType("(iiiiii)"),
                Gio.DBusCallFlags.NONE,
                250,
                None,
            )
            if res:
                return tuple(int(v) for v in res.unpack())
        except Exception:
            pass
        return None

    def send_text_or_ctrl_v(self, text=None, target_xid=0, own_xid=0):
        # 1. Zero-logout, zero-clipboard atomic IBus commit (works immediately on Wayland & X11!)
        if text:
            ibus = self.ensure_ibus()
            if ibus is not None and ibus.commit_text(text):
                return True
        # 2. Zero-clipboard GNOME Shell bridge atomic commit (native Wayland)
        if text and self.bridge_insert_text(text):
            return True
        # 3. Zero-clipboard /dev/uinput direct typing fallback
        vkbd = self.ensure_vkbd()
        if text and vkbd is not None:
            threading.Thread(target=vkbd.type_text, args=(text,), daemon=True).start()
            return True
        return self.send_ctrl_v(target_xid=target_xid, own_xid=own_xid)

    def send_ctrl_v(self, target_xid=0, own_xid=0):
        vkbd = self.ensure_vkbd()
        if vkbd is not None:
            try:
                if vkbd.send_ctrl_v():
                    return True
            except Exception:
                pass
        # Never call xdotool key under Wayland: Xwayland XTest triggers GNOME's
        # Remote Desktop portal permission prompt.
        if os.environ.get("WAYLAND_DISPLAY"):
            return False
        self.request_x11_paste(target_xid, own_xid)
        return False

    @staticmethod
    def request_x11_paste(target=0, own=0):
        target = int(target or 0)
        own = int(own or 0)
        script = (
            'TARGET=%d; OWN=%d; ' % (target, own) +
            'if command -v xdotool >/dev/null 2>&1; then '
            'if [ -n "$TARGET" ] && [ "$TARGET" != "0" ] && [ "$TARGET" != "$OWN" ] && '
            'xdotool getwindowgeometry --shell "$TARGET" >/dev/null 2>&1; then '
            'tn=$(xdotool getwindowname "$TARGET" 2>/dev/null || true); '
            'if [ -n "$tn" ] && [ "$tn" != "Emocon" ]; then '
            'xdotool windowactivate --sync "$TARGET" 2>/dev/null || true; '
            'xdotool windowfocus "$TARGET" 2>/dev/null || true; '
            'sleep 0.05; '
            'cur=$(xdotool getwindowfocus 2>/dev/null || true); '
            'if [ "$cur" = "$TARGET" ]; then '
            'xdotool key --clearmodifiers ctrl+v; exit 0; fi; fi; fi; '
            'cur=$(xdotool getactivewindow 2>/dev/null || xdotool getwindowfocus 2>/dev/null || true); '
            'if [ -n "$cur" ] && [ "$cur" != "$OWN" ]; then '
            'name=$(xdotool getwindowname "$cur" 2>/dev/null || true); '
            'if [ -n "$name" ] && [ "$name" != "Emocon" ]; then '
            'xdotool key --clearmodifiers ctrl+v; exit 0; fi; fi; fi; '
            'if command -v wtype >/dev/null 2>&1; then '
            'wtype -M ctrl -k v -m ctrl; fi'
        )
        try:
            subprocess.Popen(
                ["/bin/sh", "-c", script],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
        except OSError:
            pass
