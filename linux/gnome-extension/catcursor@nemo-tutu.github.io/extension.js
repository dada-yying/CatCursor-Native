// CatCursor Bridge
//
// Wayland deliberately hides the global pointer from ordinary clients. This bridge gives the native
// CatCursor process exactly what it needs and nothing else: pointer position, mouse button state,
// "is this monitor fullscreen", and the ability to hide the hardware cursor while the cat is running.
// It never touches the keyboard or the clipboard contents. As soon as CatCursor leaves the bus,
// polling stops and the cursor is shown again.

import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import St from 'gi://St';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

const PATH = '/io/github/nemotutu/CatCursor/Shell';
const IFACE_NAME = 'io.github.nemotutu.CatCursor.Shell';
const IFACE = `
<node>
  <interface name="${IFACE_NAME}">
    <method name="SetMode">
      <arg type="u" direction="in" name="mode"/>
      <arg type="b" direction="in" name="hideCursor"/>
    </method>
    <signal name="Ready"/>
    <signal name="Gone"/>
    <signal name="State">
      <arg type="d" name="x"/>
      <arg type="d" name="y"/>
      <arg type="u" name="buttons"/>
      <arg type="d" name="stageWidth"/>
      <arg type="d" name="stageHeight"/>
      <arg type="d" name="scale"/>
      <arg type="b" name="fullscreen"/>
      <arg type="b" name="shellUi"/>
    </signal>
    <signal name="Selection">
      <arg type="u" name="kind"/>
    </signal>
  </interface>
</node>`;

const MODE_OFF = 0;     // no polling at all
const MODE_IDLE = 1;    // cat paused: only watch for fullscreen changes
const MODE_ACTIVE = 2;  // follow the pointer

const BUTTON_MASK = (1 << 8) | (1 << 9) | (1 << 10);
const FAST_MS = 8;
const CALM_MS = 33;
const IDLE_MS = 500;
const CALM_AFTER_US = 700 * 1000;

export default class CatCursorBridge extends Extension {
    enable() {
        this._mode = MODE_OFF;
        this._wantHide = false;
        this._hidden = false;
        this._client = null;
        this._watchId = 0;
        this._timerId = 0;
        this._timerMs = 0;
        this._last = '';
        this._lastChangeUs = 0;

        this._tracker = global.backend.get_cursor_tracker?.() ??
            Meta.CursorTracker.get_for_display(global.display);

        this._selection = global.display.get_selection();
        this._selectionId = this._selection.connect('owner-changed', (_s, type, source) => {
            if (this._mode !== MODE_ACTIVE || !source)
                return;
            if (type === Meta.SelectionType.SELECTION_CLIPBOARD)
                this._emit('Selection', new GLib.Variant('(u)', [0]));
            else if (type === Meta.SelectionType.SELECTION_DND)
                this._emit('Selection', new GLib.Variant('(u)', [1]));
        });

        this._dbus = Gio.DBusExportedObject.wrapJSObject(IFACE, this);
        this._dbus.export(Gio.DBus.session, PATH);
        this._broadcast('Ready');
    }

    disable() {
        this._broadcast('Gone');
        this._reset();
        this._selection.disconnect(this._selectionId);
        this._selection = null;
        this._dbus.unexport();
        this._dbus = null;
        this._tracker = null;
    }

    // D-Bus: called by the native process.
    SetModeAsync([mode, hideCursor], invocation) {
        const sender = invocation.get_sender();
        if (sender !== this._client) {
            this._reset();
            this._client = sender;
            this._watchId = Gio.bus_watch_name_on_connection(
                Gio.DBus.session, sender, Gio.BusNameWatcherFlags.NONE, null, () => this._reset());
        }
        this._mode = Math.min(mode, MODE_ACTIVE);
        this._wantHide = hideCursor && this._mode === MODE_ACTIVE;
        this._last = '';
        this._lastChangeUs = GLib.get_monotonic_time();
        if (this._mode === MODE_OFF) {
            this._setTimer(0);
            this._syncCursor(false);
        } else {
            this._poll();
            this._setTimer(this._mode === MODE_ACTIVE ? FAST_MS : IDLE_MS);
        }
        invocation.return_value(null);
    }

    _reset() {
        this._mode = MODE_OFF;
        this._wantHide = false;
        this._setTimer(0);
        this._syncCursor(false);
        if (this._watchId) {
            Gio.bus_unwatch_name(this._watchId);
            this._watchId = 0;
        }
        this._client = null;
    }

    _setTimer(ms) {
        if (this._timerId && this._timerMs === ms)
            return;
        if (this._timerId) {
            GLib.source_remove(this._timerId);
            this._timerId = 0;
        }
        this._timerMs = ms;
        if (ms === 0)
            return;
        this._timerId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => {
            this._poll();
            // Relax the poll rate while the mouse rests so an idle desktop stays idle.
            if (this._mode === MODE_ACTIVE) {
                const calm = GLib.get_monotonic_time() - this._lastChangeUs > CALM_AFTER_US;
                const want = calm ? CALM_MS : FAST_MS;
                if (want !== this._timerMs) {
                    this._timerId = 0;
                    this._setTimer(want);
                    return GLib.SOURCE_REMOVE;
                }
            }
            return GLib.SOURCE_CONTINUE;
        });
    }

    _poll() {
        const [x, y, mods] = global.get_pointer();
        const index = global.display.get_current_monitor();
        // UI scale in stage coordinates: 1 when mutter lays monitors out in logical pixels.
        const scale = St.ThemeContext.get_for_stage(global.stage).scale_factor;
        const fullscreen = index >= 0 && global.display.get_monitor_in_fullscreen(index);
        // Shell menus and the overview stack above every client window, so our pointer sprite would vanish there.
        const shellUi = Main.actionMode !== Shell.ActionMode.NORMAL;
        this._syncCursor(this._wantHide && !shellUi);

        const [w, h] = global.display.get_size();
        const state = [x, y, mods & BUTTON_MASK, w, h, scale, fullscreen, shellUi];
        const key = state.join();
        if (key === this._last)
            return;
        this._last = key;
        this._lastChangeUs = GLib.get_monotonic_time();
        this._emit('State', new GLib.Variant('(ddudddbb)', state));
    }

    _syncCursor(hide) {
        // Hiding the cursor also drops pointer focus: windows would stop getting hover and clicks, and on
        // GNOME 50 the arrow returns with the next motion. Hold focus while hidden, as the shell's magnifier does.
        const seat = Clutter.get_default_backend().get_default_seat();
        if (hide && !this._hidden)
            seat.inhibit_unfocus();
        if (this._tracker.inhibit_cursor_visibility) { // GNOME 48+
            if (hide && !this._hidden)
                this._tracker.inhibit_cursor_visibility();
            else if (!hide && this._hidden)
                this._tracker.uninhibit_cursor_visibility();
        } else if (hide) {
            // Other shell code may re-show the cursor (touch, magnifier...), so re-assert while hidden.
            if (!this._hidden || this._tracker.get_pointer_visible())
                this._tracker.set_pointer_visible(false);
        } else if (this._hidden) {
            this._tracker.set_pointer_visible(true);
        }
        if (!hide && this._hidden)
            seat.uninhibit_unfocus();
        this._hidden = hide;
    }

    _emit(name, args) {
        if (this._client)
            Gio.DBus.session.emit_signal(this._client, PATH, IFACE_NAME, name, args);
    }

    _broadcast(name) {
        Gio.DBus.session.emit_signal(null, PATH, IFACE_NAME, name, null);
    }
}
