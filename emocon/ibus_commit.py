"""Zero-clipboard, zero-logout atomic Unicode text insertion via a live IBus engine.

Registers an in-process IBus.Engine component with the user's running ibus-daemon.
On each insert, briefly switches to the engine, commits the entire UTF-8 string
atomically via IBus.Engine.commit_text(), and restores the previous engine (e.g.
xkb:us::eng) without ever touching the clipboard or requiring a GNOME logout.
"""
import atexit
import glob
import os

from gi.repository import GLib

ENGINE_NAME = "emocon-commit"
COMP_NAME = "io.github.reneromero08.Emocon.IBus"


_ENGINE_CLS = None
_ACTIVE_COMMITTER = None


def _ensure_wayland_ibus_address(force=False):
    """Populate IBUS_ADDRESS from ~/.config/ibus/bus/*-unix-$WAYLAND_DISPLAY if unset."""
    if not force and os.environ.get("IBUS_ADDRESS"):
        return
    wl = os.environ.get("WAYLAND_DISPLAY")
    if not wl:
        return
    bus_dir = os.path.join(os.path.expanduser("~"), ".config", "ibus", "bus")
    matches = (
        glob.glob(os.path.join(bus_dir, f"*-unix-{wl}"))
        + glob.glob(os.path.join(bus_dir, f"*-unix-wayland-{wl}"))
    )
    for path in matches:
        try:
            with open(path, encoding="utf-8") as f:
                for line in f:
                    if line.startswith("IBUS_ADDRESS="):
                        addr = line.split("=", 1)[1].strip().strip("'\"")
                        if addr:
                            os.environ["IBUS_ADDRESS"] = addr
                            return
        except OSError:
            continue


def _get_engine_class(IBus):
    """Define the GObject IBus.Engine subclass once per process."""
    global _ENGINE_CLS
    if _ENGINE_CLS is not None:
        return _ENGINE_CLS

    class _EmoconIBusEngine(IBus.Engine):
        __gtype_name__ = "EmoconAtomicIBusEngine"

        def do_enable(self):
            if _ACTIVE_COMMITTER is not None:
                _ACTIVE_COMMITTER._on_engine_ready(self)

        def do_focus_in(self):
            if _ACTIVE_COMMITTER is not None:
                _ACTIVE_COMMITTER._on_engine_ready(self)

        def do_disable(self):
            if _ACTIVE_COMMITTER is not None and _ACTIVE_COMMITTER._active_engine is self:
                _ACTIVE_COMMITTER._active_engine = None

        def do_destroy(self):
            if _ACTIVE_COMMITTER is not None and _ACTIVE_COMMITTER._active_engine is self:
                _ACTIVE_COMMITTER._active_engine = None

    _ENGINE_CLS = _EmoconIBusEngine
    return _ENGINE_CLS


class IBusCommitter:
    """In-process IBus engine that commits whole UTF-8 strings atomically."""

    def __init__(self):
        self._available = False
        self._bus = None
        self._factory = None
        self._IBus = None
        self._queue = []
        self._active_engine = None
        self._prev_engine = "xkb:us::eng"
        self._restore_id = None
        self._init_ibus()

    def _init_ibus(self):
        global _ACTIVE_COMMITTER
        if os.environ.get("EMOCON_SELFTEST") or os.environ.get("EMOCON_DISABLE_UINPUT"):
            return
        try:
            import gi

            gi.require_version("IBus", "1.0")
            from gi.repository import IBus
        except Exception:
            return

        try:
            _ensure_wayland_ibus_address(force=False)
            IBus.init()
            bus = IBus.Bus()
            if not bus.is_connected():
                _ensure_wayland_ibus_address(force=True)
                bus = IBus.Bus()
            if not bus.is_connected():
                return

            _ACTIVE_COMMITTER = self
            engine_cls = _get_engine_class(IBus)

            factory = IBus.Factory.new(bus.get_connection())
            factory.add_engine(ENGINE_NAME, engine_cls)

            comp = IBus.Component.new(
                COMP_NAME, "Emocon", "1.0", "MIT", "Emocon", "", "", "emocon"
            )
            desc = IBus.EngineDesc.new(
                ENGINE_NAME, "Emocon Atomic Commit", "Emocon", "en", "MIT", "Emocon", "", "us"
            )
            comp.add_engine(desc)
            bus.register_component(comp)
            bus.request_name(COMP_NAME, 0)

            self._IBus = IBus
            self._bus = bus
            self._factory = factory
            self._available = True
            atexit.register(self.restore_sync)
        except Exception:
            self._available = False

    @property
    def available(self):
        return bool(self._available and self._bus and self._bus.is_connected())

    def _on_engine_ready(self, engine):
        self._active_engine = engine
        self._flush_queue()

    def _flush_queue(self):
        if self._active_engine is None or not self._queue:
            return
        IBus = self._IBus
        while self._queue:
            txt = self._queue.pop(0)
            try:
                self._active_engine.commit_text(IBus.Text.new_from_string(txt))
            except Exception:
                pass
        self._schedule_restore()

    def _schedule_restore(self):
        if self._restore_id is not None:
            GLib.source_remove(self._restore_id)
            self._restore_id = None
        self._restore_id = GLib.timeout_add(80, self._restore_prev_engine)

    def _restore_prev_engine(self):
        self._restore_id = None
        if self._queue:
            self._flush_queue()
            return False
        if self._bus and self._bus.is_connected() and self._prev_engine:
            try:
                self._bus.set_global_engine_async(self._prev_engine, -1, None, None)
            except Exception:
                pass
        return False

    def _get_global_engine_name(self):
        """Read IBus GlobalEngine name via D-Bus without triggering libibus C warnings."""
        if not (self._bus and self._bus.is_connected()):
            return None
        try:
            from gi.repository import Gio

            conn = self._bus.get_connection()
            if conn is None:
                return None
            res = conn.call_sync(
                "org.freedesktop.IBus",
                "/org/freedesktop/IBus",
                "org.freedesktop.DBus.Properties",
                "Get",
                GLib.Variant("(ss)", ("org.freedesktop.IBus", "GlobalEngine")),
                GLib.VariantType("(v)"),
                Gio.DBusCallFlags.NONE,
                200,
                None,
            )
            if not res:
                return None
            val = res.unpack()[0]
            # IBusEngineDesc serialized as (sa{sv}sssssssssssss...) where name is field 2
            if isinstance(val, tuple) and len(val) >= 3 and isinstance(val[2], str):
                return val[2]
        except Exception:
            return None
        return None

    def restore_sync(self):
        if not (self._bus and self._bus.is_connected()):
            return
        try:
            name = self._get_global_engine_name()
            if name == ENGINE_NAME and self._prev_engine:
                self._bus.set_global_engine(self._prev_engine)
        except Exception:
            pass

    def commit_text(self, text):
        """Commit text atomically to the focused app with zero clipboard usage."""
        if not text or not self.available:
            return False
        try:
            if self._restore_id is not None:
                GLib.source_remove(self._restore_id)
                self._restore_id = None

            if self._active_engine is not None:
                self._queue.append(text)
                self._flush_queue()
                return True

            name = self._get_global_engine_name()
            if name and name != ENGINE_NAME:
                self._prev_engine = name

            self._queue.append(text)
            self._bus.set_global_engine_async(ENGINE_NAME, -1, None, None)
            return True
        except Exception:
            return False
