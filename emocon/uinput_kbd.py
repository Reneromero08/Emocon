"""Minimal uinput virtual keyboard for direct Unicode/ASCII typing and Ctrl+V on Wayland."""
import atexit
import fcntl
import os
import struct
import threading
import time

_UI_SET_EVBIT = 0x40045564
_UI_SET_KEYBIT = 0x40045565
_UI_DEV_CREATE = 0x5501
_UI_DEV_DESTROY = 0x5502
_EV_SYN = 0
_EV_KEY = 1
_SYN_REPORT = 0
_KEY_LEFTCTRL = 29
_KEY_LEFTSHIFT = 42
_KEY_U = 22
_KEY_V = 47
_KEY_SPACE = 57
_KEY_ENTER = 28
_KEY_TAB = 15

# US-QWERTY Linux evdev keycodes: char -> (keycode, needs_shift)
_ASCII_MAP = {
    " ": (57, False), "\t": (15, False), "\n": (28, False),
    "1": (2, False), "!": (2, True),
    "2": (3, False), "@": (3, True),
    "3": (4, False), "#": (4, True),
    "4": (5, False), "$": (5, True),
    "5": (6, False), "%": (6, True),
    "6": (7, False), "^": (7, True),
    "7": (8, False), "&": (8, True),
    "8": (9, False), "*": (9, True),
    "9": (10, False), "(": (10, True),
    "0": (11, False), ")": (11, True),
    "-": (12, False), "_": (12, True),
    "=": (13, False), "+": (13, True),
    "q": (16, False), "Q": (16, True),
    "w": (17, False), "W": (17, True),
    "e": (18, False), "E": (18, True),
    "r": (19, False), "R": (19, True),
    "t": (20, False), "T": (20, True),
    "y": (21, False), "Y": (21, True),
    "u": (22, False), "U": (22, True),
    "i": (23, False), "I": (23, True),
    "o": (24, False), "O": (24, True),
    "p": (25, False), "P": (25, True),
    "[": (26, False), "{": (26, True),
    "]": (27, False), "}": (27, True),
    "a": (30, False), "A": (30, True),
    "s": (31, False), "S": (31, True),
    "d": (32, False), "D": (32, True),
    "f": (33, False), "F": (33, True),
    "g": (34, False), "G": (34, True),
    "h": (35, False), "H": (35, True),
    "j": (36, False), "J": (36, True),
    "k": (37, False), "K": (37, True),
    "l": (38, False), "L": (38, True),
    ";": (39, False), ":": (39, True),
    "'": (40, False), '"': (40, True),
    "`": (41, False), "~": (41, True),
    "\\": (43, False), "|": (43, True),
    "z": (44, False), "Z": (44, True),
    "x": (45, False), "X": (45, True),
    "c": (46, False), "C": (46, True),
    "v": (47, False), "V": (47, True),
    "b": (48, False), "B": (48, True),
    "n": (49, False), "N": (49, True),
    "m": (50, False), "M": (50, True),
    ",": (51, False), "<": (51, True),
    ".": (52, False), ">": (52, True),
    "/": (53, False), "?": (53, True),
}


class VirtualKeyboard:
    def __init__(self, name="Emocon Virtual Keyboard"):
        self.fd = None
        self._destroyed = False
        self._created_at = 0.0
        self._lock = threading.Lock()
        self.fd = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
        fcntl.ioctl(self.fd, _UI_SET_EVBIT, _EV_KEY)
        fcntl.ioctl(self.fd, _UI_SET_EVBIT, _EV_SYN)
        # Register standard keyboard keys (1..127) so udev tags ID_INPUT_KEYBOARD=1
        # and Mutter/libinput accepts synthetic key events.
        for code in range(1, 128):
            fcntl.ioctl(self.fd, _UI_SET_KEYBIT, code)
        buf = bytearray(1116)
        nb = name.encode("utf-8", "ignore")[:79]
        buf[0:len(nb)] = nb
        # struct input_id: bustype, vendor, product, version
        struct.pack_into("<HHHH", buf, 80, 0x03, 0x1, 0x1, 0x0001)
        # ff_effects_max at offset 88 = 0; abs max/min/fuzz/flat arrays zero
        os.write(self.fd, bytes(buf))
        fcntl.ioctl(self.fd, _UI_DEV_CREATE)
        self._created_at = time.monotonic()
        atexit.register(self.destroy)

    @staticmethod
    def _event(ev_type, code, value):
        # Native struct input_event: struct timeval (2x long) + u16 type + u16 code + s32 value
        # (24 bytes on 64-bit Linux; '=' would shrink 'l' to 4 bytes and fail with EINVAL).
        return struct.pack("llHHi", 0, 0, ev_type, code, value)

    def _emit(self, ev_type, code, value):
        if self.fd is None:
            raise OSError("virtual keyboard closed")
        os.write(self.fd, self._event(ev_type, code, value))

    def _emit_key(self, code, value):
        self._emit(_EV_KEY, code, value)
        self._emit(_EV_SYN, _SYN_REPORT, 0)

    def _wait_ready(self):
        age = time.monotonic() - self._created_at
        if age < 0.20:
            time.sleep(0.20 - age)

    def _tap(self, code, shift=False, hold=0.005, gap=0.005):
        if shift:
            self._emit_key(_KEY_LEFTSHIFT, 1)
            time.sleep(0.005)
        self._emit_key(code, 1)
        time.sleep(hold)
        self._emit_key(code, 0)
        if shift:
            time.sleep(0.005)
            self._emit_key(_KEY_LEFTSHIFT, 0)
        time.sleep(gap)

    def _type_unicode_cp(self, cp):
        # IBus / GTK Unicode entry: Ctrl+Shift+U, hex codepoint, Space.
        # Verified timings against GNOME Shell 50.1 Wayland + ibus-daemon:
        # IBus needs ~65ms after Ctrl+Shift+U to enter Unicode preedit mode.
        self._emit_key(_KEY_LEFTCTRL, 1)
        time.sleep(0.010)
        self._emit_key(_KEY_LEFTSHIFT, 1)
        time.sleep(0.010)
        self._emit_key(_KEY_U, 1)
        time.sleep(0.025)
        self._emit_key(_KEY_U, 0)
        time.sleep(0.010)
        self._emit_key(_KEY_LEFTSHIFT, 0)
        time.sleep(0.010)
        self._emit_key(_KEY_LEFTCTRL, 0)
        time.sleep(0.065)
        for ch in f"{cp:x}":
            code, shift = _ASCII_MAP[ch]
            self._tap(code, shift=shift, hold=0.015, gap=0.020)
        time.sleep(0.025)
        self._tap(_KEY_SPACE, hold=0.015, gap=0.025)

    def type_text(self, text):
        """Type text directly into the focused app without touching the clipboard."""
        if self.fd is None or not text:
            return False
        with self._lock:
            try:
                self._wait_ready()
                for ch in text:
                    mapped = _ASCII_MAP.get(ch)
                    if mapped is not None:
                        code, shift = mapped
                        self._tap(code, shift=shift)
                    else:
                        self._type_unicode_cp(ord(ch))
                return True
            except OSError:
                return False

    def send_ctrl_v(self):
        if self.fd is None:
            return False
        with self._lock:
            try:
                self._wait_ready()
                self._emit_key(_KEY_LEFTCTRL, 1)
                time.sleep(0.012)
                self._emit_key(_KEY_V, 1)
                time.sleep(0.018)
                self._emit_key(_KEY_V, 0)
                time.sleep(0.012)
                self._emit_key(_KEY_LEFTCTRL, 0)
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
