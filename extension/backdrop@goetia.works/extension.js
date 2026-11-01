/* backdrop@goetia.works -- the shared canvas as the wallpaper, on GNOME Wayland.
 *
 * Mutter gives a native Wayland client no way to ask for the desktop layer, but it lets an
 * extension do two things to a client the shell itself started: tell which windows are that
 * client's (Meta.WaylandClient.owns_window) and mark one of them a desktop window
 * (make_desktop: below every other window, above the wallpaper, no focus). That is the whole
 * trick: this extension starts the spellbook's `frame` as such a client and marks its window.
 * frame then shows sigl's shared canvas, and whatever draws into the canvas (backdrop -r,
 * wipe, blit, a fighter renderer) is the wallpaper at the drawing's own rate.
 *
 * Nothing here touches the wallpaper settings, so there is nothing to restore. Disabling the
 * extension ends frame; the canvas file stays, as it does when frame closes any other way.
 *
 * Settings, in order: $BACKDROP_FRAME (the frame binary), else ~/code/spellbook/bin/frame.
 * frame runs windowed (-w) at buffer scale 1 (-S 1): on a 2x output the canvas is the logical
 * size and the compositor upscales, so a writer pays for a quarter of the pixels. Drop the -S
 * for native pixels. */
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

const FRAME_ARGS = ['-w', '-S', '1'];

export default class BackdropExtension extends Extension {
    enable() {
        const frame = GLib.getenv('BACKDROP_FRAME') ||
            GLib.build_filenamev([GLib.get_home_dir(), 'code', 'spellbook', 'bin', 'frame']);
        if (!GLib.file_test(frame, GLib.FileTest.IS_EXECUTABLE)) {
            console.error(`backdrop: ${frame} is not executable (build the spellbook, or set BACKDROP_FRAME)`);
            return;
        }
        if (typeof Meta.WaylandClient.prototype.make_desktop !== 'function') {
            console.error('backdrop: this mutter has no Meta.WaylandClient.make_desktop; see HANDOFF-direct.md');
            return;
        }

        const launcher = new Gio.SubprocessLauncher({flags: Gio.SubprocessFlags.NONE});
        /* GNOME 45 and later take the context first; 42 to 44 took the launcher alone */
        try {
            this._client = Meta.WaylandClient.new(global.context, launcher);
        } catch (e) {
            this._client = Meta.WaylandClient.new(launcher);
        }
        this._window = null;
        this._mapId = global.window_manager.connect('map', (_wm, actor) => this._onMap(actor));
        this._monitorsId = Main.layoutManager.connect('monitors-changed', () => this._fit());
        try {
            this._subprocess = this._client.spawnv(global.display, [frame, ...FRAME_ARGS]);
        } catch (e) {
            console.error(`backdrop: cannot start ${frame}: ${e.message}`);
            this.disable();
        }
    }

    /* The map of frame's toplevel: claim it as the desktop window and size it to the primary monitor. */
    _onMap(actor) {
        const win = actor.meta_window;
        if (!this._client || !this._client.owns_window(win)) return;
        this._window = win;
        this._client.hide_from_window_list(win);     /* not in the overview, not in alt-tab */
        this._client.make_desktop(win);              /* the desktop layer: below everything */
        this._fit();
    }

    /* The primary monitor's logical rectangle; frame answers the configure by resizing its canvas. */
    _fit() {
        const win = this._window;
        if (!win) return;
        const index = global.display.get_primary_monitor();
        const geo = global.display.get_monitor_geometry(index);
        win.move_to_monitor(index);
        win.move_resize_frame(false, geo.x, geo.y, geo.width, geo.height);
        win.lower();                                 /* under any other desktop window (desktop icons) */
    }

    disable() {
        if (this._mapId) { global.window_manager.disconnect(this._mapId); this._mapId = 0; }
        if (this._monitorsId) { Main.layoutManager.disconnect(this._monitorsId); this._monitorsId = 0; }
        if (this._subprocess) {
            this._subprocess.send_signal(15);        /* SIGTERM: frame's loop ends, the canvas stays */
            this._subprocess = null;
        }
        this._window = null;
        this._client = null;
    }
}
