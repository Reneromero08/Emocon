"""Minimal uinput virtual keyboard used to inject Ctrl+V on Wayland (no ydotool needed)."""
import atexit
import fcntl
import os
import struct

_UI_SET_EVBIT = 0x40045564
_UI_SET_KEYBIT = 0x40045565
_UI_DEV_CREATE = 0x5501
_UI_DEV_DESTROY = 0x5502
_EV_SYN = 0
_EV_KEY = 1
_SYN_REPORT = 0
_KEY_LEFTCTRL = 29
_KEY_V = 47


class VirtualKeyboard:
    def __init__(self, name="Emocon Virtual Keyboard"):
        self.fd = None
        self._destroyed = False
        self.fd = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
        fcntl.ioctl(self.fd, _UI_SET_EVBIT, _EV_KEY)
        fcntl.ioctl(self.fd, _UI_SET_EVBIT, _EV_SYN)
        for code in (_KEY_LEFTCTRL, _KEY_V):
            fcntl.ioctl(self.fd, _UI_SET_KEYBIT, code)
        buf = bytearray(1116)
        nb = name.encode("utf-8", "ignore")[:79]
        buf[0:len(nb)] = nb
        # struct input_id: bustype, vendor, product, version
        struct.pack_into("<HHHH", buf, 80, 0x03, 0x1, 0x1, 0x0001)
        # ff_effects_max at offset 88 = 0; abs max/min/fuzz/flat arrays zero
        os.write(self.fd, bytes(buf))
        fcntl.ioctl(self.fd, _UI_DEV_CREATE)
        atexit.register(self.destroy)

    @staticmethod
    def _event(ev_type, code, value):
        return struct.pack("=llHHi", 0, 0, ev_type, code, value)

    def _emit(self, ev_type, code, value):
        if self.fd is None:
            raise OSError("virtual keyboard closed")
        os.write(self.fd, self._event(ev_type, code, value))

    def send_ctrl_v(self):
        if self.fd is None:
            return False
        try:
            self._emit(_EV_KEY, _KEY_LEFTCTRL, 1)
            self._emit(_EV_KEY, _KEY_V, 1)
            self._emit(_EV_KEY, _KEY_V, 0)
            self._emit(_EV_KEY, _KEY_LEFTCTRL, 0)
            self._emit(_EV_SYN, _SYN_REPORT, 0)
            return True
        except OSError:
            return False

    def destroy(self):
        if self._destroyed or self.fd is None:
            return
        self._destroyed = True
        try:
            fcntl.ioctl(self.fd, _UI_DEV_DESTROY)
        except OSError:
            pass
        try:
            os.close(self.fd)
        except OSError:
            pass
        self.fd = None
