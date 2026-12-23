/* Emocon Bridge — GNOME Shell extension for zero-clipboard atomic text insertion,
 * non-hiding focus return, and Wayland pointer/monitor placement. */
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import Meta from 'gi://Meta';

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

export default class EmoconBridgeExtension extends Extension {
    constructor(metadata) {
        super(metadata);
        this._dbusImpl = null;
        this._busNameId = 0;
        this._windowListenerId = 0;
        this._focusListenerId = 0;
        this._lastTargetWindow = null;
    }

    Ping() {
        return true;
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

    InsertText(text) {
        return this.InsertTextV2(text);
    }

    InsertTextV2(text) {
        if (!text)
            return false;

        // If Emocon currently has focus (e.g. after Search), return focus to
        // the previous writing window first without hiding Emocon.
        try {
            const cur = global.display.get_focus_window();
            if (this._isEmoconWindow(cur) && this._lastTargetWindow) {
                this._lastTargetWindow.activate(global.get_current_time());
            }
        } catch (_e) {
            // ignore
        }

        // Zero-clipboard atomic commit via Mutter's Clutter.InputMethod (text-input-v3).
        // Works instantaneously for native Wayland clients; returns false for Xwayland
        // clients so Emocon falls back to direct /dev/uinput typing (also zero-clipboard).
        try {
            const target = global.display.get_focus_window() || this._lastTargetWindow;
            if (!target || target.get_client_type() !== Meta.WindowClientType.WAYLAND)
                return false;
            const im = Clutter.get_default_backend().get_input_method();
            if (!im)
                return false;
            im.commit(text);
            return true;
        } catch (_e) {
            return false;
        }
    }

    _onWindowCreated(_display, window) {
        try {
            const actor = window.get_compositor_private();
            if (!actor)
                return;
            actor.connect('realize', () => {
                try {
                    if (this._isEmoconWindow(window))
                        window.make_above();
                } catch (_e) {
                    // ignore
                }
            });
        } catch (_e) {
            // ignore
        }
    }

    enable() {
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
    }
}
