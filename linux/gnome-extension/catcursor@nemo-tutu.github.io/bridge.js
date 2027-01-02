// CatCursor Bridge
//
// Wayland deliberately hides the global pointer from ordinary clients. This bridge gives the native
// CatCursor process exactly what it needs and nothing else: pointer position, mouse button state,
// "is this monitor fullscreen", the outline of the current cursor (so the cat can fade over text), and the
// ability to hide the hardware cursor while the cat is running. While the cat roams it also gets the outlines of
// the windows on the current workspace (position and size only), because it likes to sit on them.
// It never touches the keyboard or the clipboard contents. As soon as CatCursor leaves the bus,
// polling stops and the cursor is shown again.
//
// Loaded by extension.js, which can replace it with a newer version while the session is running: disable() must
// leave nothing behind.

import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import St from 'gi://St';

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
    <method name="WatchWindows">
      <arg type="b" direction="in" name="on"/>
    </method>
    <signal name="Windows">
      <arg type="a(uiiii)" name="windows"/>
    </signal>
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
    <signal name="Cursor">
      <arg type="u" name="width"/>
      <arg type="u" name="height"/>
      <arg type="i" name="hotX"/>
      <arg type="i" name="hotY"/>
      <arg type="ay" name="alpha"/>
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
const CURSOR_MS = 40;  // animated cursors change every frame; that is more than anyone needs
const CURSOR_MAX = 256;

export default class CatCursorBridge {
    enable() {
        this._mode = MODE_OFF;
        this._wantHide = false;
        this._hidden = false;
        this._client = null;
        this._watchId = 0;
        this._timerId = 0;
        this._timerMs = 0;
        this._last = '';
        this._watchWindows = false;
        this._lastWindows = '';
        this._lastChangeUs = 0;

        this._tracker = global.backend.get_cursor_tracker?.() ??
            Meta.CursorTracker.get_for_display(global.display);

        // Up to GNOME 48 mutter shows the cursor again on every mouse event. Hide it in the same call, before it
        // can reach the screen; waiting for the next poll would make the arrow flicker whenever the mouse moves.
        this._visibilityId = this._tracker.connect('visibility-changed', () => {
            if (this._hidden && !this._tracker.inhibit_cursor_visibility && this._tracker.get_pointer_visible())
                this._tracker.set_pointer_visible(false);
        });

        this._cursorTimerId = 0;
        this._cursorSerial = 0;
        this._cursorId = this._tracker.connect('cursor-changed', () => this._queueCursor());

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
        this._tracker.disconnect(this._cursorId);
        this._tracker.disconnect(this._visibilityId);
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
            this._queueCursor();
        }
        invocation.return_value(null);
    }

    // D-Bus: called by the native process after SetMode.
    WatchWindowsAsync([on], invocation) {
        if (invocation.get_sender() === this._client) {
            this._watchWindows = on;
            this._lastWindows = '';
        }
        invocation.return_value(null);
    }

    _reset() {
        this._mode = MODE_OFF;
        this._watchWindows = false;
        this._cursorSerial++;
        if (this._cursorTimerId) {
            GLib.source_remove(this._cursorTimerId);
            this._cursorTimerId = 0;
        }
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

    _pollWindows() {
        const workspace = global.workspace_manager.get_active_workspace();
        const list = [];
        for (const actor of global.get_window_actors()) { // bottom to top
            const win = actor.meta_window;
            if (!win || win.is_override_redirect() || win.minimized || !win.located_on_workspace(workspace))
                continue;
            if (win.window_type !== Meta.WindowType.NORMAL && win.window_type !== Meta.WindowType.DIALOG)
                continue;
            const r = win.get_frame_rect();
            list.push([win.get_id() >>> 0, r.x, r.y, r.width, r.height]);
        }
        const key = list.join();
        if (key === this._lastWindows)
            return;
        this._lastWindows = key;
        this._lastChangeUs = GLib.get_monotonic_time();
        this._emit('Windows', new GLib.Variant('(a(uiiii))', [list]));
    }

    _poll() {
        if (this._watchWindows && this._mode === MODE_ACTIVE)
            this._pollWindows();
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

    _queueCursor() {
        if (this._mode !== MODE_ACTIVE || this._cursorTimerId)
            return;
        this._cursorTimerId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, CURSOR_MS, () => {
            this._cursorTimerId = 0;
            this._sendCursor().catch(e => console.warn(`CatCursor: ${e}`));
            return GLib.SOURCE_REMOVE;
        });
    }

    // Only the alpha channel leaves the shell: enough to tell an I-beam from an arrow.
    async _sendCursor() {
        const serial = ++this._cursorSerial;
        const texture = this._tracker.get_sprite();
        const w = texture?.get_width() ?? 0;
        const h = texture?.get_height() ?? 0;
        let args = [0, 0, 0, 0, new Uint8Array(0)];
        if (w > 0 && h > 0 && w <= CURSOR_MAX && h <= CURSOR_MAX) {
            const [hotX, hotY] = this._tracker.get_hot();
            const stream = Gio.MemoryOutputStream.new_resizable();
            const pixbuf = await new Promise((resolve, reject) => {
                Shell.Screenshot.composite_to_stream(texture, 0, 0, w, h, 1, null, 0, 0, 1, stream, (_o, res) => {
                    try {
                        resolve(Shell.Screenshot.composite_to_stream_finish(res));
                    } catch (e) {
                        reject(e);
                    }
                });
            });
            const alpha = new Uint8Array(w * h);
            if (pixbuf?.get_has_alpha()) {
                const pixels = pixbuf.get_pixels();
                const stride = pixbuf.get_rowstride();
                for (let y = 0; y < h; y++) {
                    for (let x = 0; x < w; x++)
                        alpha[y * w + x] = pixels[y * stride + x * 4 + 3];
                }
            }
            args = [w, h, hotX, hotY, alpha];
        }
        if (serial === this._cursorSerial && this._mode === MODE_ACTIVE)
            this._emit('Cursor', new GLib.Variant('(uuiiay)', args));
    }

    _syncCursor(hide) {
        // Hiding the cursor also drops pointer focus: windows would stop getting hover and clicks, and on
        // GNOME 50 the arrow returns with the next motion. Hold focus while hidden, as the shell's magnifier does.
        if (hide === this._hidden)
            return;
        this._hidden = hide; // first: the visibility-changed handler looks at it
        const seat = Clutter.get_default_backend().get_default_seat();
        if (hide)
            seat.inhibit_unfocus();
        if (!this._tracker.inhibit_cursor_visibility)
            this._tracker.set_pointer_visible(!hide);
        else if (hide) // GNOME 49+
            this._tracker.inhibit_cursor_visibility();
        else
            this._tracker.uninhibit_cursor_visibility();
        if (!hide)
            seat.uninhibit_unfocus();
    }

    _emit(name, args) {
        if (this._client)
            Gio.DBus.session.emit_signal(this._client, PATH, IFACE_NAME, name, args);
    }

    _broadcast(name) {
        Gio.DBus.session.emit_signal(null, PATH, IFACE_NAME, name, null);
    }
}
