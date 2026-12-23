/* Emocon Bridge — GNOME Shell extension for non-focus-stealing text insertion. */
import GLib from 'gi://GLib';
import Gio from 'gi://Gio';
import St from 'gi://St';
import Clutter from 'gi://Clutter';

import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import { Extension } from 'resource:///org/gnome/shell/extensions/extension.js';

const DBUS_IFACE = `
<node>
  <interface name="io.github.reneshizzle.Emocon.Bridge">
    <method name="Ping">
      <arg type="b" direction="out" name="ok"/>
    </method>
    <method name="InsertText">
      <arg type="s" direction="in" name="text"/>
      <arg type="b" direction="out" name="ok"/>
    </method>
    <method name="InsertTextV2">
      <arg type="s" direction="in" name="text"/>
      <arg type="b" direction="out" name="ok"/>
    </method>
    <method name="FocusLastWindow">
      <arg type="b" direction="out" name="ok"/>
    </method>
    <method name="GetPointerMonitor">
      <arg type="i" direction="out" name="px"/>
      <arg type="i" direction="out" name="py"/>
      <arg type="i" direction="out" name="mx"/>
      <arg type="i" direction="out" name="my"/>
      <arg type="i" direction="out" name="mw"/>
      <arg type="i" direction="out" name="mh"/>
    </method>
  </interface>
</node>
`;

const DBUS_NAME = 'io.github.reneshizzle.Emocon.Bridge';
const DBUS_PATH = '/io/github/reneshizzle/Emocon/Bridge';

const TERMINAL_CLASSES = new Set([
    'gnome-terminal-server',
    'org.gnome.terminal',
    'org.gnome.console',
    'kgx',
    'kitty',
    'alacritty',
    'com.mitchellh.ghostty',
    'ghostty',
    'org.wezfurlong.wezterm',
    'wezterm',
    'tilix',
    'terminator',
    'konsole',
    'xterm',
    'foot',
    'ptyxis',
    'org.gnome.ptyxis',
]);

export default class EmoconBridgeExtension extends Extension {
    constructor(metadata) {
        super(metadata);
        this._vkbd = null;
        this._clipboard = null;
        this._dbusImpl = null;
        this._busNameId = 0;
        this._windowListenerId = 0;
        this._focusListenerId = 0;
        this._lastTargetWindow = null;
        this._timeouts = [];
    }

    _getVirtualKeyboard() {
        if (!this._vkbd) {
            this._vkbd = Clutter.get_default_backend()
                .get_default_seat()
                .create_virtual_device(Clutter.InputDeviceType.KEYBOARD_DEVICE);
        }
        return this._vkbd;
    }

    _clearTimeouts() {
        for (const id of this._timeouts) {
            try {
                GLib.Source.remove(id);
            } catch (_e) {
                // ignore
            }
        }
        this._timeouts = [];
    }

    _isTerminalFocused() {
        try {
            const win = global.display.get_focus_window();
            if (!win)
                return false;
            const wmClass = (win.get_wm_class() || '').toLowerCase();
            const wmInst = (win.get_wm_class_instance() || '').toLowerCase();
            return TERMINAL_CLASSES.has(wmClass) || TERMINAL_CLASSES.has(wmInst);
        } catch (_e) {
            return false;
        }
    }

    Ping() {
        return true;
    }

    FocusLastWindow() {
        try {
            if (this._lastTargetWindow) {
                this._lastTargetWindow.activate(global.get_current_time());
                return true;
            }
        } catch (_e) {
            // ignore
        }
        return false;
    }

    GetPointerMonitor() {
        try {
            const [px, py] = global.get_pointer();
            const monIdx = global.display.get_current_monitor();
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

    _isEmoconWindow(win) {
        if (!win)
            return false;
        return win.get_title() === 'Emocon'
            || win.get_gtk_application_id() === 'io.github.reneshizzle.Emocon';
    }

    _onFocusWindowChanged() {
        try {
            const win = global.display.get_focus_window();
            if (win && !this._isEmoconWindow(win))
                this._lastTargetWindow = win;
        } catch (_e) {
            // ignore
        }
    }

    InsertText(text) {
        return this.InsertTextV2(text);
    }

    InsertTextV2(text) {
        if (!text)
            return false;

        // If Emocon somehow has focus, activate the last writing window first
        // (Emocon stays visible on top via make_above()).
        try {
            const cur = global.display.get_focus_window();
            if (this._isEmoconWindow(cur) && this._lastTargetWindow) {
                this._lastTargetWindow.activate(global.get_current_time());
            }
        } catch (_e) {
            // ignore
        }

        // Compositor-level insertion: works while Emocon stays unfocused and
        // never hides/reopens; saves and restores the user's previous clipboard.
        const useShift = this._isTerminalFocused();
        const clip = this._clipboard;

        clip.get_text(St.ClipboardType.CLIPBOARD, (_c, prevText) => {
            clip.set_text(St.ClipboardType.CLIPBOARD, text);

            const t1 = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 25, () => {
                const vk = this._getVirtualKeyboard();
                const now = Clutter.get_current_event_time();
                vk.notify_keyval(now, Clutter.KEY_Control_L, Clutter.KeyState.RELEASED);
                vk.notify_keyval(now, Clutter.KEY_Control_L, Clutter.KeyState.PRESSED);
                if (useShift)
                    vk.notify_keyval(now, Clutter.KEY_Shift_L, Clutter.KeyState.PRESSED);
                vk.notify_keyval(now, Clutter.KEY_v, Clutter.KeyState.PRESSED);
                return GLib.SOURCE_REMOVE;
            });

            const t2 = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 65, () => {
                const vk = this._getVirtualKeyboard();
                const now = Clutter.get_current_event_time();
                vk.notify_keyval(now, Clutter.KEY_v, Clutter.KeyState.RELEASED);
                if (useShift)
                    vk.notify_keyval(now, Clutter.KEY_Shift_L, Clutter.KeyState.RELEASED);
                vk.notify_keyval(now, Clutter.KEY_Control_L, Clutter.KeyState.RELEASED);
                return GLib.SOURCE_REMOVE;
            });

            const t3 = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 220, () => {
                if (prevText !== null && prevText !== undefined && prevText !== text) {
                    clip.get_text(St.ClipboardType.CLIPBOARD, (_c2, curText) => {
                        if (curText === text)
                            clip.set_text(St.ClipboardType.CLIPBOARD, prevText);
                    });
                }
                return GLib.SOURCE_REMOVE;
            });

            this._timeouts.push(t1, t2, t3);
        });

        return true;
    }

    _onWindowCreated(_display, window) {
        try {
            const actor = window.get_compositor_private();
            if (!actor)
                return;
            actor.connect('realize', () => {
                try {
                    if (window.get_title() === 'Emocon'
                        || window.get_gtk_application_id() === 'io.github.reneshizzle.Emocon') {
                        window.make_above();
                    }
                } catch (_e) {
                    // ignore
                }
            });
        } catch (_e) {
            // ignore
        }
    }

    enable() {
        this._clipboard = St.Clipboard.get_default();
        this._clearTimeouts();

        this._dbusImpl = Gio.DBusExportedObject.wrapJSObject(DBUS_IFACE, this);
        this._dbusImpl.export(Gio.DBus.session, DBUS_PATH);
        this._busNameId = Gio.bus_own_name(
            Gio.BusType.SESSION,
            DBUS_NAME,
            Gio.BusNameOwnerFlags.NONE,
            null,
            null,
            null,
        );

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

    disable() {
        this._clearTimeouts();

        if (this._focusListenerId) {
            global.display.disconnect(this._focusListenerId);
            this._focusListenerId = 0;
        }
        this._lastTargetWindow = null;
        if (this._windowListenerId) {
            global.display.disconnect(this._windowListenerId);
            this._windowListenerId = 0;
        }
        if (this._busNameId) {
            Gio.bus_unown_name(this._busNameId);
            this._busNameId = 0;
        }
        if (this._dbusImpl) {
            this._dbusImpl.unexport();
            this._dbusImpl = null;
        }

        this._vkbd = null;
        this._clipboard = null;
    }
}
