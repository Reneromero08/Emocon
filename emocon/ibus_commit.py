"""Zero-clipboard, zero-logout atomic Unicode text insertion via a live IBus engine.

Registers an in-process IBus.Engine component with the user's running ibus-daemon.
On each insert, briefly switches to the engine, commits the entire UTF-8 string
atomically via IBus.Engine.commit_text(), and restores the previous engine (e.g.
xkb:us::eng) without ever touching the clipboard or requiring a GNOME logout.
"""
import atexit
import os

from gi.repository import GLib

ENGINE_NAME = "emocon-commit"
COMP_NAME = "io.github.reneshizzle.Emocon.IBus"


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
        if os.environ.get("EMOCON_SELFTEST") or os.environ.get("EMOCON_DISABLE_UINPUT"):
            return
        try:
            import gi

            gi.require_version("IBus", "1.0")
            from gi.repository import IBus
        except Exception:
            return

        try:
            IBus.init()
            bus = IBus.Bus()
            if not bus.is_connected():
                return

            committer = self

            class _EmoconIBusEngine(IBus.Engine):
                __gtype_name__ = "EmoconAtomicIBusEngine"

                def do_enable(self):
                    committer._on_engine_ready(self)

                def do_focus_in(self):
                    committer._on_engine_ready(self)

                def do_disable(self):
                    if committer._active_engine is self:
                        committer._active_engine = None

                def do_destroy(self):
                    if committer._active_engine is self:
                        committer._active_engine = None

            factory = IBus.Factory.new(bus.get_connection())
            factory.add_engine(ENGINE_NAME, _EmoconIBusEngine)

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

    def restore_sync(self):
        if not (self._bus and self._bus.is_connected()):
            return
        try:
            ge = self._bus.get_global_engine()
            if ge and ge.get_name() == ENGINE_NAME and self._prev_engine:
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

            ge = self._bus.get_global_engine()
            if ge is not None:
                name = ge.get_name()
                if name and name != ENGINE_NAME:
                    self._prev_engine = name

            self._queue.append(text)
            self._bus.set_global_engine_async(ENGINE_NAME, -1, None, None)
            return True
        except Exception:
            return False
