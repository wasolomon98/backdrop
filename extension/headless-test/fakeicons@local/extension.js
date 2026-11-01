/* fakeicons@local -- a stand-in for Desktop Icons NG, for the headless test only.
 * DING starts a Wayland client of the shell, and for its window (emulateX11WindowType.js) calls
 * set_type(DESKTOP) and lower(), again on 'raised' (connect_after) and whenever the workspace changes
 * (refreshState). This does the same with a second `frame` on its own canvas, so the test has an
 * icons window to stack against. */
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

export default class FakeIcons extends Extension {
    enable() {
        const frame = GLib.getenv('BACKDROP_FRAME');
        const canvas = GLib.getenv('FAKEICONS_CANVAS');
        const launcher = new Gio.SubprocessLauncher({flags: Gio.SubprocessFlags.NONE});
        this._client = Meta.WaylandClient.new_subprocess(global.context, launcher, [frame, '-w', '-S', '1', '-c', canvas]);
        this._window = null;
        this._mapId = global.window_manager.connect('map', (_wm, actor) => {
            const w = actor.meta_window;
            if (this._window || !this._client.owns_window(w)) return;
            this._window = w;
            if (w.maximized_horizontally || w.maximized_vertically) w.unmaximize();
            w.set_type(Meta.WindowType.DESKTOP);
            w.lower();
            w.connect_after('raised', () => w.lower());
            console.log(`fakeicons: window up, pid ${this._client.get_pid()}`);
        });
        this._wsId = global.workspace_manager.connect('active-workspace-changed', () => {
            if (this._window) this._window.lower();
        });
        /* DING lowers itself again whenever it is told to refresh; do it once a second too */
        this._tick = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 1, () => {
            if (this._window) this._window.lower();
            return GLib.SOURCE_CONTINUE;
        });
    }

    disable() {
        if (this._mapId) global.window_manager.disconnect(this._mapId);
        if (this._wsId) global.workspace_manager.disconnect(this._wsId);
        if (this._tick) GLib.source_remove(this._tick);
        this._client?.get_subprocess()?.send_signal(15);
        this._window = null;
    }
}
