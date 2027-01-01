/* Hot-reloadable implementation for Emocon Bridge.
 * Edits to this file are automatically reloaded by extension.js via
 * cache-busted dynamic import (`bridge_impl.js?v=<timestamp>`). */
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';

import * as Main from 'resource:///org/gnome/shell/ui/main.js';

export class EmoconBridgeImpl {
    constructor(instanceSeq = 0) {
        this._windowListenerId = 0;
        this._focusListenerId = 0;
        this._lastTargetWindow = null;
        this._hadTrackedTarget = false;
        // Non-repeating epoch namespace across dynamic reloads so stale tokens from a prior
        // EmoconBridgeImpl instance can NEVER resolve to a different window after reload.
        const baseEpoch = (typeof globalThis !== 'undefined' && Number.isInteger(globalThis.__emoconBridgeEpoch))
            ? globalThis.__emoconBridgeEpoch
            : ((Number((typeof GLib !== 'undefined' && typeof GLib.get_monotonic_time === 'function')
                ? GLib.get_monotonic_time()
                : Date.now()) & 0x0fffffff) || 1);
        let nextEpoch = ((baseEpoch + 1) & 0x0fffffff) || 1;
        if (Number(instanceSeq) > 0 && nextEpoch === baseEpoch)
            nextEpoch = ((nextEpoch + Number(instanceSeq)) & 0x0fffffff) || 1;
        if (typeof globalThis !== 'undefined')
            globalThis.__emoconBridgeEpoch = nextEpoch;
        this._tokenEpoch = nextEpoch;
        this._nextTargetSeq = 1;
        this._winToToken = new WeakMap();
        this._tokenToWin = new Map();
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
        this._tokenToWin.clear();
    }

    _isWindowAlive(win) {
        if (!win || this._isEmoconWindow(win))
            return false;
        if (win.destroyed || win._destroyed)
            return false;
        if (typeof win.get_compositor_private === 'function') {
            try {
                if (!win.get_compositor_private())
                    return false;
            } catch (_e) {
                return false;
            }
        }
        return true;
    }

    _tokenForWindow(win) {
        if (!this._isWindowAlive(win))
            return 0;
        let tok = this._winToToken.get(win);
        if (!tok || !this._tokenToWin.has(tok)) {
            if (this._nextTargetSeq >= 0x0fffff) {
                this._tokenEpoch = ((this._tokenEpoch + 1) & 0x0fffffff) || 1;
                if (typeof globalThis !== 'undefined')
                    globalThis.__emoconBridgeEpoch = this._tokenEpoch;
                this._nextTargetSeq = 1;
            }
            tok = (this._tokenEpoch * 0x100000) + (this._nextTargetSeq++);
            this._winToToken.set(win, tok);
            this._tokenToWin.set(tok, win);
            if (this._tokenToWin.size > 64) {
                const oldestTok = this._tokenToWin.keys().next().value;
                const oldestWin = this._tokenToWin.get(oldestTok);
                this._tokenToWin.delete(oldestTok);
                if (oldestWin)
                    this._winToToken.delete(oldestWin);
            }
        }
        return tok;
    }

    _resolveToken(token) {
        const key = Number(token);
        if (!key || !this._tokenToWin.has(key))
            return null;
        const win = this._tokenToWin.get(key);
        if (!this._isWindowAlive(win)) {
            this._tokenToWin.delete(key);
            return null;
        }
        return win;
    }

    _isEmoconWindow(win) {
        if (!win)
            return false;
        /* Never trust window titles for picker identity — an unrelated browser tab, editor,
         * or terminal titled "Emocon" must NEVER be classified as Emocon or redirect text! */
        const appId = (typeof win.get_gtk_application_id === 'function')
            ? (win.get_gtk_application_id() || '')
            : '';
        if (appId) {
            return appId === 'io.github.reneromero08.Emocon'
                || appId === 'io.github.reneromero08.Emocon.Blood';
        }
        const wmClass = (typeof win.get_wm_class === 'function')
            ? (win.get_wm_class() || '')
            : '';
        const wmInst = (typeof win.get_wm_class_instance === 'function')
            ? (win.get_wm_class_instance() || '')
            : '';
        const cls = wmClass.toLowerCase();
        const inst = wmInst.toLowerCase();
        return cls === 'io.github.reneromero08.emocon'
            || cls === 'io.github.reneromero08.emocon.blood'
            || inst === 'io.github.reneromero08.emocon'
            || inst === 'io.github.reneromero08.emocon.blood'
            || cls === 'emocon-blood'
            || inst === 'emocon-blood';
    }

    _isTerminalWindow(win) {
        if (!win)
            return false;
        const appId = ((typeof win.get_gtk_application_id === 'function')
            ? (win.get_gtk_application_id() || '')
            : '').toLowerCase();
        const cls = ((typeof win.get_wm_class === 'function')
            ? (win.get_wm_class() || '')
            : '').toLowerCase();
        const inst = ((typeof win.get_wm_class_instance === 'function')
            ? (win.get_wm_class_instance() || '')
            : '').toLowerCase();
        const terms = new Set([
            'org.gnome.terminal', 'gnome-terminal', 'gnome-terminal-server',
            'org.gnome.console', 'kgx',
            'org.gnome.ptyxis', 'app.devsuite.ptyxis', 'ptyxis',
            'com.mitchellh.ghostty', 'ghostty',
            'kitty', 'alacritty',
            'org.wezfurlong.wezterm', 'wezterm', 'wezterm-gui',
            'foot', 'footclient',
            'com.gexperts.tilix', 'tilix',
            'org.kde.konsole', 'konsole',
            'terminator', 'xfce4-terminal', 'mate-terminal', 'lxterminal',
            'xterm', 'uxterm', 'urxvt', 'rxvt', 'st', 'st-256color',
            'rio', 'dev.warp.warp', 'warpterminal',
            'com.raggesilver.blackbox', 'blackbox',
            'guake', 'tilda', 'yakuake', 'sakura', 'terminology', 'contour',
            'tabby', 'hyper',
        ]);
        return terms.has(appId) || terms.has(cls) || terms.has(inst);
    }

    _onFocusWindowChanged() {
        try {
            const win = global.display.get_focus_window();
            if (this._pendingPasteTarget && win !== this._pendingPasteTarget)
                this._cancelPendingPaste();
            if (win && !this._isEmoconWindow(win)) {
                this._lastTargetWindow = win;
                this._hadTrackedTarget = true;
                this._tokenForWindow(win);
            }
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

    ProtocolVersion() {
        return 2;
    }

    _activateVerifiedWindow(win) {
        if (!this._isWindowAlive(win))
            return false;
        try {
            win.activate(global.get_current_time());
            return true;
        } catch (_e) {
            if (this._lastTargetWindow === win)
                this._lastTargetWindow = null;
            return false;
        }
    }

    _focusTarget() {
        /* NEVER redirect a disappeared remembered target to an unrelated window from get_tab_list()! */
        if (this._lastTargetWindow) {
            if (this._activateVerifiedWindow(this._lastTargetWindow))
                return this._lastTargetWindow;
            this._lastTargetWindow = null;
            return null;
        }
        if (this._hadTrackedTarget)
            return null;
        try {
            const cur = global.display.get_focus_window();
            if (cur && !this._isEmoconWindow(cur) && this._activateVerifiedWindow(cur)) {
                this._lastTargetWindow = cur;
                this._hadTrackedTarget = true;
                return cur;
            }
        } catch (_e) {
            // ignore
        }
        return null;
    }

    CaptureAndFocusTarget() {
        const win = this._focusTarget();
        return win ? this._tokenForWindow(win) : 0;
    }

    CaptureTarget() {
        if (this._lastTargetWindow) {
            if (this._isWindowAlive(this._lastTargetWindow))
                return this._tokenForWindow(this._lastTargetWindow);
            this._lastTargetWindow = null;
            return 0;
        }
        if (this._hadTrackedTarget)
            return 0;
        try {
            const cur = global.display.get_focus_window();
            if (cur && !this._isEmoconWindow(cur) && this._isWindowAlive(cur)) {
                this._lastTargetWindow = cur;
                this._hadTrackedTarget = true;
                return this._tokenForWindow(cur);
            }
        } catch (_e) {
            // ignore
        }
        return 0;
    }

    VerifyTargetActive(targetToken) {
        const tok = Number(targetToken);
        if (!tok)
            return false;
        const expected = this._resolveToken(tok);
        if (!expected)
            return false;
        try {
            const nowFocus = global.display.get_focus_window();
            return Boolean(nowFocus && nowFocus === expected && this._isWindowAlive(nowFocus));
        } catch (_e) {
            return false;
        }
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

    _ensureVirtualKeyboard() {
        if (!this._vkb) {
            const seat = this._getBackend()?.get_default_seat();
            this._vkb = seat?.create_virtual_device(Clutter.InputDeviceType.KEYBOARD_DEVICE);
        }
        return this._vkb;
    }

    _copyModifiersHeld() {
        const [, , mods] = global.get_pointer();
        const mask = Clutter.ModifierType;
        return mods & (mask.SUPER_MASK | mask.MOD4_MASK | mask.SHIFT_MASK
            | mask.CONTROL_MASK | mask.MOD1_MASK | mask.ALT_MASK | mask.MOD5_MASK);
    }

    // Share the pending delivery slot so a focus change, reload, new delivery
    // or disable cancels the wait and completes the original D-Bus call once.
    CopySelectionAsync(done) {
        this._cancelPendingPaste();
        try {
            const target = global.display.get_focus_window();
            if (!this._isWindowAlive(target)) {
                done(false);
                return;
            }
            const deadline = GLib.get_monotonic_time() + 350000;
            const gen = this._deliveryGen;
            this._pendingPasteTarget = target;
            this._pendingPasteDone = done;
            this._pendingPasteTimerId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 20, () => {
                if (gen !== this._deliveryGen)
                    return GLib.SOURCE_REMOVE;
                let ready = false;
                try {
                    if (GLib.get_monotonic_time() < deadline &&
                        global.display.get_focus_window() === target && this._isWindowAlive(target)) {
                        if (this._copyModifiersHeld())
                            return GLib.SOURCE_CONTINUE;
                        ready = true;
                    }
                } catch (_e) {
                    // Leave the manual one-shot armed.
                }
                this._pendingPasteTimerId = 0;
                this._pendingPasteTarget = null;
                this._pendingPasteDone = null;
                done(ready && this.CopySelection(target));
                return GLib.SOURCE_REMOVE;
            });
        } catch (_e) {
            this._pendingPasteDone = done;
            this._cancelPendingPaste();
        }
    }

    CopySelection(target = global.display.get_focus_window()) {
        const pressed = [];
        let keyboard;
        let ok = false;
        try {
            if (!this._isWindowAlive(target) || this._copyModifiersHeld())
                return false;
            keyboard = this._ensureVirtualKeyboard();
            if (!keyboard || global.display.get_focus_window() !== target)
                return false;
            // Linux evdev Ctrl, optional Shift, C. Ctrl+C interrupts a terminal.
            const chord = this._isTerminalWindow(target) ? [29, 42, 46] : [29, 46];
            for (const key of chord) {
                keyboard.notify_key(GLib.get_monotonic_time(), key, Clutter.KeyState.PRESSED);
                pressed.push(key);
            }
            ok = true;
        } catch (_e) {
            ok = false;
        } finally {
            for (const key of pressed.reverse()) {
                try {
                    keyboard.notify_key(GLib.get_monotonic_time(), key, Clutter.KeyState.RELEASED);
                } catch (_e) {
                    ok = false;
                }
            }
        }
        return ok;
    }

    _scheduleVerifiedPaste(targetToken, onDone) {
        this._cancelPendingPaste();
        try {
            let targetWin = null;
            if (!(Number(targetToken) > 0)) {
                /* Target-unaware token 0 is prohibited: caller must hold an immutable token from this bridge! */
                onDone(false);
                return;
            }
            targetWin = this._resolveToken(targetToken);
            if (!targetWin) {
                onDone(false);
                return;
            }
            const cur = global.display.get_focus_window();
            if (cur && !this._isEmoconWindow(cur) && cur !== targetWin) {
                /* User switched foreground to another application while delivery was pending; abort! */
                onDone(false);
                return;
            }
            if (!cur || this._isEmoconWindow(cur)) {
                if (!this._activateVerifiedWindow(targetWin)) {
                    onDone(false);
                    return;
                }
            }
            const vkb = this._ensureVirtualKeyboard();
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
                    if (nowFocus && nowFocus === expectedWin && this._isWindowAlive(nowFocus)) {
                        const now = GLib.get_monotonic_time();
                        const KEY_LEFTCTRL = 29;
                        const KEY_LEFTSHIFT = 42;
                        const KEY_V = 47;
                        if (this._isTerminalWindow(nowFocus)) {
                            vkb.notify_key(now, KEY_LEFTCTRL, Clutter.KeyState.PRESSED);
                            vkb.notify_key(now + 500, KEY_LEFTSHIFT, Clutter.KeyState.PRESSED);
                            vkb.notify_key(now + 1000, KEY_V, Clutter.KeyState.PRESSED);
                            vkb.notify_key(now + 2000, KEY_V, Clutter.KeyState.RELEASED);
                            vkb.notify_key(now + 2500, KEY_LEFTSHIFT, Clutter.KeyState.RELEASED);
                            vkb.notify_key(now + 3000, KEY_LEFTCTRL, Clutter.KeyState.RELEASED);
                        } else {
                            vkb.notify_key(now, KEY_LEFTCTRL, Clutter.KeyState.PRESSED);
                            vkb.notify_key(now + 1000, KEY_V, Clutter.KeyState.PRESSED);
                            vkb.notify_key(now + 2000, KEY_V, Clutter.KeyState.RELEASED);
                            vkb.notify_key(now + 3000, KEY_LEFTCTRL, Clutter.KeyState.RELEASED);
                        }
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

    PasteClipboardForTargetAsync(targetToken, invocation) {
        this._scheduleVerifiedPaste(targetToken, ok => {
            try {
                invocation.return_value(new GLib.Variant('(b)', [Boolean(ok)]));
            } catch (_e) {
                // ignore
            }
        });
    }

    PasteClipboardAsync(invocation) {
        this.PasteClipboardForTargetAsync(0, invocation);
    }

    PasteClipboard() {
        // Legacy synchronous entry point kept side-effect free: callers must use PasteClipboardAsync
        // so verified 90ms focus checks report actual completion without firing stray key events.
        return false;
    }

    /* Tri-state return:
     *   1 = committed directly via text-input-v3 to verified intended target
     *   0 = target verified intact, but non-Wayland (XWayland) or IM unavailable (safe for IBus)
     *  -1 = target disappeared or foreground switched away from intended target (PROHIBIT IBus!) */
    InsertTextForTarget(text, targetToken) {
        if (!text)
            return 0;

        this._cancelPendingPaste();

        let expected = null;
        if (!(Number(targetToken) > 0)) {
            /* Target-unaware token 0 is prohibited: caller must hold an immutable token from this bridge! */
            return -1;
        }
        expected = this._resolveToken(targetToken);
        if (!expected)
            return -1;
        try {
            const cur = global.display.get_focus_window();
            if (!cur || this._isEmoconWindow(cur)) {
                if (!this._activateVerifiedWindow(expected))
                    return -1;
            }
        } catch (_e) {
            return -1;
        }

        // Zero-clipboard atomic commit via Mutter's Clutter.InputMethod (text-input-v3).
        try {
            const nowFocus = global.display.get_focus_window();
            if (!nowFocus || !this._isWindowAlive(nowFocus))
                return -1;
            if (expected && nowFocus !== expected)
                return -1;
            if (nowFocus.get_client_type() !== Meta.WindowClientType.WAYLAND)
                return 0;
            const backend = this._getBackend();
            const im = backend ? backend.get_input_method() : null;
            if (!im)
                return 0;
            im.commit(text);
            return 1;
        } catch (_e) {
            return 0;
        }
    }

    InsertTextV2(text) {
        return this.InsertTextForTarget(text, 0) === 1;
    }
}
