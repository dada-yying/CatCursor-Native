// CatCursor Bridge: loader
//
// GNOME Shell reads the code of an extension only once per session, so an update would need a new login. This file
// therefore does nothing but load the bridge, and load it again when CatCursor says that it may have been updated.
// bridge.js is installed as bridge-<checksum>.js, and the file "current" names it.
// Changes to this file itself do need a new login: keep it small and leave it alone.

import Gio from 'gi://Gio';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

const PATH = '/io/github/nemotutu/CatCursor/Loader';
const IFACE = `
<node>
  <interface name="io.github.nemotutu.CatCursor.Loader">
    <method name="Refresh"/>
  </interface>
</node>`;

export default class CatCursorLoader extends Extension {
    enable() {
        this._enabled = true;
        this._bridge = null;
        this._name = '';
        this._dbus = Gio.DBusExportedObject.wrapJSObject(IFACE, this);
        this._dbus.export(Gio.DBus.session, PATH);
        this._load();
    }

    disable() {
        this._enabled = false;
        this._dbus.unexport();
        this._dbus = null;
        this._bridge?.disable();
        this._bridge = null;
    }

    // D-Bus: CatCursor calls this when it starts.
    RefreshAsync(_params, invocation) {
        this._load().then(() => invocation.return_value(null));
    }

    async _load() {
        try {
            // Modules are cached by file name, so every version of the bridge comes under a name of its own.
            const [, bytes] = this.dir.get_child('current').load_contents(null);
            const name = new TextDecoder().decode(bytes).trim();
            if (name === this._name || !/^bridge-[0-9a-f]+\.js$/.test(name))
                return;
            this._name = name;
            const {default: Bridge} = await import(this.dir.get_child(name).get_uri());
            if (!this._enabled || name !== this._name)
                return;
            this._bridge?.disable();
            this._bridge = null;
            const bridge = new Bridge();
            bridge.enable();
            this._bridge = bridge;
        } catch (e) { // a broken file leaves the running version in place
            console.error(`CatCursor: ${e}`);
        }
    }
}
