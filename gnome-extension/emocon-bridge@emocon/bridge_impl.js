/* Hot-reloadable implementation for Emocon Bridge.
 * Edits to this file are automatically reloaded by extension.js via
 * cache-busted dynamic import (`bridge_impl.js?v=<timestamp>`). */
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';

import * as Main from 'resource:///org/gnome/shell/ui/main.js';

export class EmoconBridgeImpl {
    constructor() {
        this._windowListenerId = 0;
        this._focusListenerId = 0;
        this._lastTargetWindow = null;
        this._pendingPasteTimerId = 0;
        this._pendingPasteDone = null;
        this._pendingPasteTarget = null;
        this._deliveryGen = 0;

        this._windowListenerId = global.display.connect(
            'window-created',
            this._onWindowCreated.bind(this),
        );
        this._focusListenerId = global.display.connect(
            'notify::focus-window',
            this._onFocusWindowChanged.bind(this),
        );
        this._onFocusWindowChanged();
    }

    _cancelPendingPaste() {
        this._deliveryGen++;
        if (this._pendingPasteTimerId) {
            try {
                GLib.source_remove(this._pendingPasteTimerId);
            } catch (_e) {
                // ignore
            }
            this._pendingPasteTimerId = 0;
        }
        const done = this._pendingPasteDone;
        this._pendingPasteDone = null;
        this._pendingPasteTarget = null;
        if (done) {
            try {
                done(false);
            } catch (_e) {
                // ignore
            }
        }
    }

    destroy() {
        this._cancelPendingPaste();
        if (this._focusListenerId) {
            global.display.disconnect(this._focusListenerId);
            this._focusListenerId = 0;
        }
        if (this._windowListenerId) {
            global.display.disconnect(this._windowListenerId);
            this._windowListenerId = 0;
        }
        this._lastTargetWindow = null;
    }

    _isEmoconWindow(win) {
        if (!win)
            return false;
        const appId = win.get_gtk_application_id();
        return win.get_title() === 'Emocon'
            || appId === 'io.github.reneromero08.Emocon'
            || appId === 'io.github.reneromero08.Emocon.Blood';
    }

    _onFocusWindowChanged() {
        try {
            const win = global.display.get_focus_window();
            if (this._pendingPasteTarget && win && win !== this._pendingPasteTarget)
                this._cancelPendingPaste();
            if (win && !this._isEmoconWindow(win))
                this._lastTargetWindow = win;
        } catch (_e) {
            // ignore
        }
    }

    _readNextPos() {
        try {
            const path = GLib.build_filenamev([GLib.get_user_config_dir(), 'emocon', 'next_pos.json']);
            const file = Gio.File.new_for_path(path);
            const [ok, bytes] = file.load_contents(null);
            if (!ok || !bytes)
                return null;
            const txt = new TextDecoder('utf-8').decode(bytes);
            const obj = JSON.parse(txt);
            if (typeof obj.x === 'number' && typeof obj.y === 'number')
                return { x: Math.round(obj.x), y: Math.round(obj.y) };
        } catch (_e) {
            // ignore
        }
        return null;
    }

    _onWindowCreated(_display, window) {
        try {
            if (this._isEmoconWindow(window))
                this._cancelPendingPaste();
            const applyPos = () => {
                try {
                    if (!this._isEmoconWindow(window))
                        return;
                    window.make_above();
                    const pos = this._readNextPos();
                    if (pos)
                        window.move_frame(false, pos.x, pos.y);
                    window.activate(global.get_current_time());
                } catch (_e) {
                    // ignore
                }
            };
            const actor = window.get_compositor_private();
            if (actor) {
                actor.connect('realize', applyPos);
                actor.connect('show', applyPos);
            }
            GLib.idle_add(GLib.PRIORITY_DEFAULT, () => {
                applyPos();
                return GLib.SOURCE_REMOVE;
            });
            GLib.timeout_add(GLib.PRIORITY_DEFAULT, 50, () => {
                applyPos();
                return GLib.SOURCE_REMOVE;
            });
        } catch (_e) {
            // ignore
        }
    }

    Ping() {
        const [hasIm, hasSeat] = this.Capabilities();
        return hasIm || hasSeat;
    }

    Capabilities() {
        const backend = this._getBackend();
        if (!backend)
            return [false, false];
        let hasIm = false;
        let hasSeat = false;
        try {
            hasIm = Boolean(typeof backend.get_input_method === 'function' && backend.get_input_method());
        } catch (_e) {
            hasIm = false;
        }
        try {
            hasSeat = Boolean(typeof backend.get_default_seat === 'function' && backend.get_default_seat());
        } catch (_e) {
            hasSeat = false;
        }
        return [hasIm, hasSeat];
    }

    _focusTarget() {
        try {
            if (this._lastTargetWindow && !this._isEmoconWindow(this._lastTargetWindow)) {
                this._lastTargetWindow.activate(global.get_current_time());
                return this._lastTargetWindow;
            }
        } catch (_e) {
            this._lastTargetWindow = null;
        }
        try {
            const wins = global.display.get_tab_list(Meta.TabList.NORMAL, null) || [];
            for (const w of wins) {
                if (w && !this._isEmoconWindow(w)) {
                    this._lastTargetWindow = w;
                    w.activate(global.get_current_time());
                    return w;
                }
            }
        } catch (_e) {
            // ignore
        }
        return null;
    }

    FocusLastWindow() {
        return Boolean(this._focusTarget());
    }

    GetPointerMonitor() {
        try {
            const [px, py] = global.get_pointer();
            let monIdx = global.display.get_current_monitor();
            const mons = Main.layoutManager.monitors || [];
            for (let i = 0; i < mons.length; i++) {
                const m = mons[i];
                if (px >= m.x && px < m.x + m.width && py >= m.y && py < m.y + m.height) {
                    monIdx = i;
                    break;
                }
            }
            const area = Main.layoutManager.getWorkAreaForMonitor(monIdx);
            return [
                Math.round(px),
                Math.round(py),
                Math.round(area.x),
                Math.round(area.y),
                Math.round(area.width),
                Math.round(area.height),
            ];
        } catch (_e) {
            return [0, 0, 0, 0, 0, 0];
        }
    }

    _getBackend() {
        /* Mutter's global.backend is Meta.Backend (not Clutter.Backend).
         * get_default_seat() and get_input_method() live on Clutter.Backend:
         * GNOME 51+ exposes it via global.stage.context.get_backend(), while
         * GNOME 45-50 expose Clutter.get_default_backend(). */
        try {
            if (typeof global !== 'undefined' && global.stage?.context?.get_backend) {
                const b = global.stage.context.get_backend();
                if (b)
                    return b;
            }
        } catch (_e) {
            // fall through to legacy Clutter accessor
        }
        try {
            if (typeof Clutter !== 'undefined' && typeof Clutter.get_default_backend === 'function')
                return Clutter.get_default_backend();
        } catch (_e) {
            // ignore
        }
        return null;
    }

    InsertText(text) {
        return this.InsertTextV2(text);
    }

    _scheduleVerifiedPaste(onDone) {
        this._cancelPendingPaste();
        try {
            const targetWin = this._focusTarget();
            if (!targetWin || this._isEmoconWindow(targetWin)) {
                onDone(false);
                return;
            }
            const backend = this._getBackend();
            const seat = backend ? backend.get_default_seat() : null;
            if (!seat) {
                onDone(false);
                return;
            }
            if (!this._vkb)
                this._vkb = seat.create_virtual_device(Clutter.InputDeviceType.KEYBOARD_DEVICE);
            const vkb = this._vkb;
            if (!vkb) {
                onDone(false);
                return;
            }
            const expectedWin = targetWin;
            const myGen = ++this._deliveryGen;
            this._pendingPasteDone = onDone;
            this._pendingPasteTarget = expectedWin;
            // Give Mutter/XWayland ~90ms to finish focus transfer + clipboard sync, then verify
            // the exact intended target window still has focus BEFORE emitting Ctrl+V.
            this._pendingPasteTimerId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 90, () => {
                this._pendingPasteTimerId = 0;
                const finish = this._pendingPasteDone;
                this._pendingPasteDone = null;
                this._pendingPasteTarget = null;
                if (myGen !== this._deliveryGen) {
                    if (finish)
                        finish(false);
                    return GLib.SOURCE_REMOVE;
                }
                let ok = false;
                try {
                    const nowFocus = global.display.get_focus_window();
                    if (nowFocus && nowFocus === expectedWin && !this._isEmoconWindow(nowFocus)) {
                        const now = GLib.get_monotonic_time();
                        const KEY_LEFTCTRL = 29;
                        const KEY_V = 47;
                        vkb.notify_key(now, KEY_LEFTCTRL, Clutter.KeyState.PRESSED);
                        vkb.notify_key(now + 1000, KEY_V, Clutter.KeyState.PRESSED);
                        vkb.notify_key(now + 2000, KEY_V, Clutter.KeyState.RELEASED);
                        vkb.notify_key(now + 3000, KEY_LEFTCTRL, Clutter.KeyState.RELEASED);
                        ok = true;
                    }
                } catch (_e) {
                    ok = false;
                }
                if (finish)
                    finish(ok);
                return GLib.SOURCE_REMOVE;
            });
        } catch (_e) {
            onDone(false);
        }
    }

    PasteClipboardAsync(invocation) {
        this._scheduleVerifiedPaste(ok => {
            try {
                invocation.return_value(new GLib.Variant('(b)', [Boolean(ok)]));
            } catch (_e) {
                // ignore
            }
        });
    }

    PasteClipboard() {
        let syncResult = false;
        let completed = false;
        this._scheduleVerifiedPaste(ok => {
            completed = true;
            syncResult = Boolean(ok);
        });
        return completed ? syncResult : false;
    }

    InsertTextV2(text) {
        if (!text)
            return false;

        this._cancelPendingPaste();

        // Capture and verify an immutable intended target window before committing text.
        let expected = this._lastTargetWindow;
        try {
            const cur = global.display.get_focus_window();
            if (!cur || this._isEmoconWindow(cur)) {
                const focused = this._focusTarget();
                if (!focused)
                    return false;
                expected = focused;
            } else if (!expected) {
                expected = cur;
            }
        } catch (_e) {
            return false;
        }

        // Zero-clipboard atomic commit via Mutter's Clutter.InputMethod (text-input-v3).
        try {
            const nowFocus = global.display.get_focus_window();
            if (!nowFocus || this._isEmoconWindow(nowFocus))
                return false;
            if (expected && nowFocus !== expected)
                return false;
            if (nowFocus.get_client_type() !== Meta.WindowClientType.WAYLAND)
                return false;
            const backend = this._getBackend();
            const im = backend ? backend.get_input_method() : null;
            if (!im)
                return false;
            im.commit(text);
            return true;
        } catch (_e) {
            return false;
        }
    }
}
