/* backdrop@goetia.works -- the shared canvas as the wallpaper, on GNOME Wayland.
 *
 * Mutter gives a native Wayland client no way to ask for the desktop layer, but it lets an
 * extension do two things to a client the shell itself started: tell which windows are that
 * client's (Meta.WaylandClient.owns_window) and make one of them a desktop window: below every
 * other window, above the wallpaper, on every workspace. That is the whole trick: this extension
 * starts the spellbook's `frame` as such a client and marks its window. frame then shows sigl's
 * shared canvas, and whatever draws into the canvas (backdrop -r, wipe, blit, a fighter renderer)
 * is the wallpaper at the drawing's own rate.
 *
 * Which call makes the desktop window depends on the mutter. Checked on this laptop's (GNOME Shell
 * 50.1, mutter 18): Meta.WaylandClient has new_subprocess, owns_window, get_pid and get_subprocess
 * and nothing else, and Meta.Window has set_type. So the window becomes a desktop window with
 * set_type(Meta.WindowType.DESKTOP), which mutter treats as always on every workspace, never in
 * the window list, with no focus. A mutter that has Meta.WaylandClient.make_desktop (and
 * hide_from_window_list) gets those instead. The window is also stuck (stick()) to every workspace
 * explicitly, and put back if anything unsticks it, because a frame on one workspace only is the
 * failure to avoid. Every step says in the journal what it did and what it found.
 *
 * The desktop icons (Desktop Icons NG, ding@rastersoft.com) are a second desktop-type window in
 * the same layer, and they lower() themselves under whatever is there (on 'raised', on every
 * workspace change, whenever they refresh). Whoever lowered last was at the bottom, and that was
 * often not us: the wallpaper window sat on top of the icons and hid them. So this extension
 * watches the stack: whenever it changes (display 'restacked'), a desktop window of anyone else is
 * below ours, and ours is not the lowest of them, ours is lowered again. Ours is the bottom, the
 * icons are above it, and every other window is above both. Nothing is raised or reparented, and
 * the icons window keeps all the clicks (it is on top of ours and covers the screen). Once a
 * second of fighting is the most it will do; past that it logs and gives up for a while.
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

/* Starts frame as a client of the shell. Returns {client, subprocess}. GNOME 49 and later have
 * Meta.WaylandClient.new_subprocess; 45 to 48 had new(context, launcher) and spawnv; 42 to 44
 * took the launcher alone. */
function startFrame(argv) {
    const launcher = new Gio.SubprocessLauncher({flags: Gio.SubprocessFlags.NONE});
    if (typeof Meta.WaylandClient.new_subprocess === 'function') {
        const client = Meta.WaylandClient.new_subprocess(global.context, launcher, argv);
        return {client, subprocess: client.get_subprocess()};
    }
    let client;
    try {
        client = Meta.WaylandClient.new(global.context, launcher);
    } catch (e) {
        client = Meta.WaylandClient.new(launcher);
    }
    return {client, subprocess: client.spawnv(global.display, argv)};
}

export default class BackdropExtension extends Extension {
    enable() {
        const frame = GLib.getenv('BACKDROP_FRAME') ||
            GLib.build_filenamev([GLib.get_home_dir(), 'code', 'spellbook', 'bin', 'frame']);
        if (!GLib.file_test(frame, GLib.FileTest.IS_EXECUTABLE)) {
            console.error(`backdrop: ${frame} is not executable (build the spellbook, or set BACKDROP_FRAME)`);
            return;
        }
        const canDesktop = typeof Meta.WaylandClient.prototype.make_desktop === 'function' ||
            typeof Meta.Window.prototype.set_type === 'function';
        if (!canDesktop) {
            console.error('backdrop: this mutter can neither make_desktop nor set_type; see HANDOFF-direct.md');
            return;
        }

        this._window = null;
        this._windowIds = [];
        this._mapId = global.window_manager.connect('map', (_wm, actor) => this._onMap(actor));
        this._monitorsId = Main.layoutManager.connect('monitors-changed', () => this._refit('monitors changed'));
        this._workspaceId = global.workspace_manager.connect('active-workspace-changed',
            () => this._refit('workspace changed'));
        this._restackedId = global.display.connect('restacked', () => this._keepBelow('restacked'));
        this._lowerTimes = [];
        try {
            const started = startFrame([frame, ...FRAME_ARGS]);
            this._client = started.client;
            this._subprocess = started.subprocess;
            console.log(`backdrop: started ${frame} ${FRAME_ARGS.join(' ')}`);
        } catch (e) {
            console.error(`backdrop: cannot start ${frame}: ${e.message}`);
            this.disable();
        }
    }

    /* The map of frame's toplevel: make it the desktop window, on every workspace, sized to the primary monitor. */
    _onMap(actor) {
        const win = actor.meta_window;
        if (!this._client || this._window || !this._client.owns_window(win)) return;
        this._window = win;
        if (typeof this._client.hide_from_window_list === 'function')
            this._client.hide_from_window_list(win);         /* not in the overview, not in alt-tab */
        if (typeof this._client.make_desktop === 'function')
            this._client.make_desktop(win);                  /* the desktop layer: below everything */
        else
            win.set_type(Meta.WindowType.DESKTOP);           /* the same, by type; also never in the window list */
        /* Put it back on every workspace whenever anything takes it off, and forget it when it goes. */
        for (const name of ['notify::on-all-workspaces', 'workspace-changed'])
            this._connectWindow(name, () => this._stick('window changed'));
        this._connectWindow('unmanaged', () => {
            console.log('backdrop: the frame window is gone');
            this._windowIds = [];
            this._window = null;
        });
        this._stick('mapped');
        this._fit();
    }

    _connectWindow(name, handler) {
        try {
            this._windowIds.push(this._window.connect(name, handler));
        } catch (e) {
            console.error(`backdrop: cannot watch '${name}' on the window: ${e.message}`);
        }
    }

    /* On every workspace, now and after any change; says what mutter reports. */
    _stick(why) {
        const win = this._window;
        if (!win) return;
        if (!win.is_on_all_workspaces()) win.stick();
        console.log(`backdrop: ${why}: window type ${win.get_window_type()} (desktop is ${Meta.WindowType.DESKTOP}), ` +
                    `on all workspaces: ${win.is_on_all_workspaces()}`);
        if (!win.is_on_all_workspaces())
            console.error('backdrop: the frame window is NOT on all workspaces; it will show on one only');
    }

    /* After a monitor or workspace change: still stuck, still the right size, still at the bottom. */
    _refit(why) {
        if (!this._window) return;
        this._stick(why);
        this._fit();
        this._keepBelow(why);
    }

    /* Below every other desktop window (the icons), above the wallpaper. Lowers ours only when
     * another desktop window is under it. Lowering restacks, which calls this again; the second
     * time ours is already at the bottom and nothing happens. */
    _keepBelow(why) {
        const win = this._window;
        if (!win || this._lowering) return;
        const others = global.get_window_actors().map(a => a.meta_window)
            .filter(w => w !== win && w.get_window_type() === Meta.WindowType.DESKTOP);
        if (others.length === 0) return;
        const order = global.display.sort_windows_by_stacking([win, ...others]);
        if (order[0] === win) return;
        const now = GLib.get_monotonic_time();
        this._lowerTimes = this._lowerTimes.filter(t => now - t < 1000000);
        if (this._lowerTimes.length >= 20) {          /* a fight: something re-lowers itself as fast as we do */
            if (!this._gaveUp) console.error('backdrop: another desktop window keeps lowering itself under ours; waiting');
            this._gaveUp = true;
            return;
        }
        this._gaveUp = false;
        this._lowerTimes.push(now);
        this._lowering = true;
        try {
            win.lower();
        } finally {
            this._lowering = false;
        }
        console.log(`backdrop: ${why}: lowered the frame window under ${others.length} other desktop window(s) ` +
                    `(${others.map(w => w.get_wm_class() || w.get_title()).join(', ')})`);
    }

    /* Mutter maximizes a new window that is about the size of the screen, and a maximized window
     * is kept to the work area (under the top bar, beside the dock) and cannot be resized. The
     * wallpaper wants the whole monitor. GNOME 49 and later take no flags; earlier ones take them. */
    _unmaximize(win) {
        if (!win.maximized_horizontally && !win.maximized_vertically) return;
        try {
            win.unmaximize();
        } catch (e) {
            win.unmaximize(Meta.MaximizeFlags.BOTH);
        }
        console.log(`backdrop: unmaximized the frame window (maximized now: ` +
                    `${win.maximized_horizontally}/${win.maximized_vertically})`);
    }

    /* The primary monitor's logical rectangle; frame answers the configure by resizing its canvas. */
    _fit() {
        const win = this._window;
        if (!win) return;
        const index = global.display.get_primary_monitor();
        const geo = global.display.get_monitor_geometry(index);
        const before = win.get_frame_rect();
        this._unmaximize(win);
        win.move_to_monitor(index);
        win.move_resize_frame(false, geo.x, geo.y, geo.width, geo.height);
        win.lower();                                 /* under any other desktop window (desktop icons) */
        const after = win.get_frame_rect();
        console.log(`backdrop: fit: ${before.x},${before.y} ${before.width}x${before.height} -> ` +
                    `${after.x},${after.y} ${after.width}x${after.height} (monitor ${geo.x},${geo.y} ${geo.width}x${geo.height})`);
    }

    disable() {
        if (this._mapId) { global.window_manager.disconnect(this._mapId); this._mapId = 0; }
        if (this._monitorsId) { Main.layoutManager.disconnect(this._monitorsId); this._monitorsId = 0; }
        if (this._workspaceId) { global.workspace_manager.disconnect(this._workspaceId); this._workspaceId = 0; }
        if (this._restackedId) { global.display.disconnect(this._restackedId); this._restackedId = 0; }
        if (this._window)
            for (const id of this._windowIds) this._window.disconnect(id);
        this._windowIds = [];
        if (this._subprocess) {
            this._subprocess.send_signal(15);        /* SIGTERM: frame's loop ends, the canvas stays */
            this._subprocess = null;
        }
        this._window = null;
        this._client = null;
    }
}
