/* Emocon Bridge — permanent hot-reloading loader for GNOME Shell 45+ Wayland.
 * Dynamically imports bridge_impl.js?v=<timestamp> on startup, on Reload() D-Bus
 * calls, and automatically whenever bridge_impl.js changes on disk. */
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';

import { Extension } from 'resource:///org/gnome/shell/extensions/extension.js';

const DBUS_IFACE = `
<node>
  <interface name="io.github.reneromero08.Emocon.Bridge">
    <method name="Ping">
      <arg type="b" direction="out" name="ok"/>
    </method>
    <method name="Capabilities">
      <arg type="b" direction="out" name="has_text_input"/>
      <arg type="b" direction="out" name="has_virtual_keyboard"/>
    </method>
    <method name="ProtocolVersion">
      <arg type="u" direction="out" name="version"/>
    </method>
    <method name="Reload">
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
    <method name="InsertTextForTarget">
      <arg type="s" direction="in" name="text"/>
      <arg type="t" direction="in" name="target_token"/>
      <arg type="i" direction="out" name="status"/>
    </method>
    <method name="CaptureAndFocusTarget">
      <arg type="t" direction="out" name="target_token"/>
    </method>
    <method name="CaptureTarget">
      <arg type="t" direction="out" name="target_token"/>
    </method>
    <method name="VerifyTargetActive">
      <arg type="t" direction="in" name="target_token"/>
      <arg type="b" direction="out" name="active"/>
    </method>
    <method name="PasteClipboard">
      <arg type="b" direction="out" name="ok"/>
    </method>
    <method name="CopySelection">
        <arg type="b" direction="out" name="ok"/>
    </method>
    <method name="PasteClipboardForTarget">
      <arg type="t" direction="in" name="target_token"/>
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

const DBUS_NAME = 'io.github.reneromero08.Emocon.Bridge';
const DBUS_PATH = '/io/github/reneromero08/Emocon/Bridge';

export default class EmoconBridgeExtension extends Extension {
    constructor(metadata) {
        super(metadata);
        this._dbusImpl = null;
        this._busNameId = 0;
        this._impl = null;
        this._monitor = null;
        this._monitorId = 0;
        this._reloadTimerId = 0;
        this._reloadSeq = 0;
        this._enabled = false;
    }

    async _loadImpl() {
        if (!this._enabled)
            return false;
        const seq = ++this._reloadSeq;
        const implPath = `${this.path}/bridge_impl.js`;
        const url = `file://${implPath}?v=${Date.now()}_${seq}`;
        try {
            const mod = await import(url);
            /* Reject stale completions if disable() or a newer reload ran during await import()! */
            if (!this._enabled || seq !== this._reloadSeq)
                return false;
            if (!mod || !mod.EmoconBridgeImpl)
                return false;
            const prev = this._impl;
            this._impl = new mod.EmoconBridgeImpl(seq);
            if (prev) {
                try {
                    prev.destroy();
                } catch (_e) {
                    // ignore
                }
            }
            return true;
        } catch (e) {
            logError(e, '[emocon-bridge] Failed to load bridge_impl.js');
            return false;
        }
    }

    _scheduleReload() {
        if (this._reloadTimerId) {
            GLib.source_remove(this._reloadTimerId);
            this._reloadTimerId = 0;
        }
        this._reloadTimerId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 200, () => {
            this._reloadTimerId = 0;
            this._loadImpl();
            return GLib.SOURCE_REMOVE;
        });
    }

    Ping() {
        return this._impl ? this._impl.Ping() : false;
    }

    Capabilities() {
        return this._impl ? this._impl.Capabilities() : [false, false];
    }

    ProtocolVersion() {
        return (this._impl && typeof this._impl.ProtocolVersion === 'function')
            ? this._impl.ProtocolVersion()
            : 0;
    }

    Reload() {
        this._loadImpl();
        return true;
    }

    FocusLastWindow() {
        return this._impl ? this._impl.FocusLastWindow() : false;
    }

    GetPointerMonitor() {
        return this._impl ? this._impl.GetPointerMonitor() : [0, 0, 0, 0, 0, 0];
    }

    InsertText(text) {
        return this._impl ? this._impl.InsertText(text) : false;
    }

    InsertTextV2(text) {
        return this._impl ? this._impl.InsertTextV2(text) : false;
    }

    InsertTextForTarget(text, targetToken) {
        return this._impl ? this._impl.InsertTextForTarget(text, targetToken) : 0;
    }

    CaptureAndFocusTarget() {
        return this._impl ? this._impl.CaptureAndFocusTarget() : 0;
    }

    CaptureTarget() {
        return this._impl ? this._impl.CaptureTarget() : 0;
    }

    VerifyTargetActive(targetToken) {
        return this._impl ? this._impl.VerifyTargetActive(targetToken) : false;
    }

    PasteClipboardAsync(_params, invocation) {
        if (!this._impl) {
            invocation.return_value(new GLib.Variant('(b)', [false]));
            return;
        }
        this._impl.PasteClipboardForTargetAsync(0, invocation);
    }

    CopySelectionAsync(_params, invocation) {
        const done = ok => invocation.return_value(new GLib.Variant('(b)', [ok]));
        if (typeof this._impl?.CopySelectionAsync !== 'function') {
            done(false);
            return;
        }
        this._impl.CopySelectionAsync(done);
    }

    PasteClipboardForTargetAsync(params, invocation) {
        if (!this._impl) {
            invocation.return_value(new GLib.Variant('(b)', [false]));
            return;
        }
        const [targetToken] = params;
        this._impl.PasteClipboardForTargetAsync(targetToken, invocation);
    }

    enable() {
        this._enabled = true;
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

        this._loadImpl();

        try {
            const implFile = Gio.File.new_for_path(`${this.path}/bridge_impl.js`);
            this._monitor = implFile.monitor_file(Gio.FileMonitorFlags.NONE, null);
            this._monitorId = this._monitor.connect('changed', (_m, _f, _o, evType) => {
                if (
                    evType === Gio.FileMonitorEvent.CHANGED
                    || evType === Gio.FileMonitorEvent.CHANGES_DONE_HINT
                    || evType === Gio.FileMonitorEvent.CREATED
                    || evType === Gio.FileMonitorEvent.MOVED_IN
                ) {
                    this._scheduleReload();
                }
            });
        } catch (_e) {
            // ignore monitor errors
        }
    }

    disable() {
        /* Invalidate any in-flight async _loadImpl() BEFORE cleanup so it can never resurrect _impl! */
        this._enabled = false;
        this._reloadSeq++;
        if (this._reloadTimerId) {
            GLib.source_remove(this._reloadTimerId);
            this._reloadTimerId = 0;
        }
        if (this._monitor) {
            if (this._monitorId) {
                this._monitor.disconnect(this._monitorId);
                this._monitorId = 0;
            }
            this._monitor.cancel();
            this._monitor = null;
        }
        if (this._impl) {
            try {
                this._impl.destroy();
            } catch (_e) {
                // ignore
            }
            this._impl = null;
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
