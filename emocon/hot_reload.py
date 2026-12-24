"""Lightweight live hot-reload for Emocon (CSS in-place reload + Python auto-restart)."""
import os
import sys

from gi.repository import GLib


class HotReloader:
    """Watches emocon/ source files and hot-reloads CSS in-place or restarts on .py edits."""

    def __init__(self, root_dir, css_path, on_css_changed, on_before_restart=None):
        self._root_dir = root_dir
        self._css_path = css_path
        self._on_css_changed = on_css_changed
        self._on_before_restart = on_before_restart
        self._py_mtimes = {}
        self._css_mtime = self._mtime(css_path)
        self._timer_id = None
        self._restarting = False

    @staticmethod
    def _mtime(path):
        try:
            return os.path.getmtime(path)
        except OSError:
            return 0.0

    def _scan_py_files(self):
        out = {}
        emocon_dir = os.path.join(self._root_dir, "emocon")
        entry = os.path.join(self._root_dir, "emocon.py")
        if os.path.isfile(entry):
            out[entry] = self._mtime(entry)
        for dirpath, dirnames, filenames in os.walk(emocon_dir):
            dirnames[:] = [d for d in dirnames if d != "__pycache__"]
            for fn in filenames:
                if fn.endswith(".py"):
                    full = os.path.join(dirpath, fn)
                    out[full] = self._mtime(full)
        return out

    def start(self, interval_ms=500):
        if os.environ.get("EMOCON_SELFTEST") or os.environ.get("EMOCON_NO_HOT_RELOAD"):
            return
        self._py_mtimes = self._scan_py_files()
        self._css_mtime = self._mtime(self._css_path)
        if self._timer_id is None:
            self._timer_id = GLib.timeout_add(interval_ms, self._poll)

    def stop(self):
        if self._timer_id is not None:
            GLib.source_remove(self._timer_id)
            self._timer_id = None

    def _poll(self):
        if self._restarting:
            return False

        # 1. Instant in-place CSS reload (no window restart)
        css_mt = self._mtime(self._css_path)
        if css_mt and css_mt != self._css_mtime:
            self._css_mtime = css_mt
            try:
                self._on_css_changed()
            except Exception:
                pass

        # 2. Clean in-place re-exec on Python source changes
        cur_py = self._scan_py_files()
        if cur_py != self._py_mtimes:
            self._py_mtimes = cur_py
            self._restarting = True
            GLib.timeout_add(200, self._do_restart)
            return False

        return True

    def _do_restart(self):
        if self._on_before_restart is not None:
            try:
                self._on_before_restart()
            except Exception:
                pass
        try:
            os.execv(sys.executable, [sys.executable] + sys.argv)
        except OSError:
            self._restarting = False
        return False
