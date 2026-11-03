/* backdrop@goetia.works -- the shared canvas as the wallpaper, on GNOME Wayland.
 *
 * Three mechanisms, each the one GNOME itself uses for the job, so there is nothing to retry:
 *
 *  1. The window. frame is started as a client of the shell (Meta.WaylandClient), so the shell
 *     knows its window for certain (owns_window). At window-created, before mutter places it, the
 *     window is typed DESKTOP: mutter's own meaning of "the desktop" -- the bottom layer, every
 *     workspace, never focused, never in alt-tab or the overview, never maximized on placement.
 *     Its actor stays where mutter put it. Mutter owns window actors and their stacking; this
 *     extension never restacks or reparents one, so there is no restack to answer.
 *
 *  2. The picture. What shows under the icons is a Clutter.Clone of frame's window actor, placed
 *     in the shell's background group above the wallpaper actors -- the way the overview, alt-tab
 *     and the workspace thumbnails show a window's contents somewhere else. The clone is ours:
 *     mutter never restacks it, and it paints the source wherever the source is and whatever its
 *     opacity. The only thing that adds actors to that group is the shell's own wallpaper manager
 *     (on a wallpaper change), and then the clone is raised above the newcomer: one event, one
 *     answer. The real window actor is made fully transparent, so where it sits among the other
 *     desktop-layer windows (the icons') no longer matters; its opacity is ours to set, since the
 *     shell animates only normal windows and dialogs. A mapped clone keeps its source un-obscured
 *     in mutter's eyes, so frame keeps getting frame callbacks under everything.
 *
 *  3. Input. frame -w sets an empty input region on its surface -- Wayland protocol, the client's
 *     side -- so clicks pass through to whatever is below: the icons' window, the shell.
 *
 * What is version-bound is in one place, probe(), checked once at enable: how a client is spawned
 * (GNOME 49 and later new_subprocess; 45 to 48 new + spawnv), how the window is typed
 * (make_desktop where mutter has it, else Meta.Window.set_type), and the background group, the
 * one private name used (Main.layoutManager._backgroundGroup, where the shell has kept the
 * wallpaper actors since GNOME 3). A missing piece is one error line and no extension: not a
 * fallback, not a retry.
 *
 * The writer is not this extension's business. It is a systemd user service,
 * backdrop/systemd/backdrop.service: started at login by systemd, restarted by systemd, read with
 * `systemctl --user status backdrop`. The order does not matter: a writer draws into whatever
 * canvas is there and follows the one frame makes.
 *
 * frame itself is this extension's charge, because only the shell can spawn it as its client. So
 * the extension is its custodian the way systemd is the writer's, with systemd's policy: a frame
 * that fails (a nonzero exit or a signal) is started again after a short delay, a few times, each
 * time said in the journal; a frame that exits cleanly stays down, and so does one that has used
 * its restarts. No operation is ever retried; only a dead process is replaced.
 *
 * Settings: $BACKDROP_FRAME names the frame binary, else ~/code/spellbook/bin/frame. frame runs
 * windowed (-w) at buffer scale 1 (-S 1): on a 2x output the canvas is the logical size and the
 * compositor upscales, so a writer pays for a quarter of the pixels. Drop the -S for native
 * pixels. */
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

const FRAME_ARGS = ['-w', '-S', '1'];
const RESTART_DELAYS_MS = [1000, 2000, 4000];   /* after a failed frame: restarts 1, 2 and 3 */
const HEALTHY_US = 60 * 1000000;                /* a frame that ran this long resets the count */

function fail(why) {
    console.error(`backdrop: ${why}; the extension does nothing`);
    return null;
}

/* The version-bound pieces, found once. Null, having said why, if one is missing. */
function probe() {
    const group = Main.layoutManager._backgroundGroup;
    if (!group) return fail('no Main.layoutManager._backgroundGroup in this shell');
    const WC = Meta.WaylandClient;
    const spawn = typeof WC.new_subprocess === 'function' ? 'new_subprocess'
        : typeof WC.new === 'function' ? 'new' : null;
    if (!spawn) return fail('Meta.WaylandClient cannot start a client in this mutter');
    const desktop = typeof WC.prototype.make_desktop === 'function' ? 'make_desktop'
        : typeof Meta.Window.prototype.set_type === 'function' ? 'set_type' : null;
    if (!desktop)
        return fail('this mutter has neither WaylandClient.make_desktop nor Window.set_type');
    return {group, spawn, desktop};
}

export default class BackdropExtension extends Extension {
    enable() {
        const frame = GLib.getenv('BACKDROP_FRAME') ||
            GLib.build_filenamev([GLib.get_home_dir(), 'code', 'spellbook', 'bin', 'frame']);
        if (!GLib.file_test(frame, GLib.FileTest.IS_EXECUTABLE)) {
            fail(`${frame} is not executable (build the spellbook, or set BACKDROP_FRAME)`);
            return;
        }
        const have = probe();
        if (!have) return;
        this._have = have;
        this._window = null;
        this._actor = null;
        this._clone = null;
        this._ids = [];                                  /* [object, handler id] to disconnect */

        this._argv = [frame, ...FRAME_ARGS];
        this._gen = (this._gen || 0) + 1;                /* a new life; old callbacks notice */
        this._restarts = 0;
        this._restartId = 0;
        this._connect(global.display, 'window-created', (_d, win) => this._onCreated(win));
        this._connect(have.group, 'child-added', () => this._raiseClone());
        if (!this._spawn()) this.disable();
    }

    /* frame as a client of the shell, watched to its exit. False, having said why, if it cannot
     * start. */
    _spawn() {
        const argv = this._argv;
        const launcher = new Gio.SubprocessLauncher({flags: Gio.SubprocessFlags.NONE});
        try {
            if (this._have.spawn === 'new_subprocess') {
                this._client = Meta.WaylandClient.new_subprocess(global.context, launcher, argv);
                this._subprocess = this._client.get_subprocess();
            } else {
                this._client = Meta.WaylandClient.new(global.context, launcher);
                this._subprocess = this._client.spawnv(global.display, argv);
            }
        } catch (e) {
            fail(`cannot start ${argv.join(' ')}: ${e.message}`);
            return false;
        }
        const pid = this._subprocess.get_identifier();
        console.log(`backdrop: started ${argv.join(' ')} (pid ${pid}); `
                    + `the window will be typed by ${this._have.desktop}`);
        const gen = this._gen, proc = this._subprocess, started = GLib.get_monotonic_time();
        proc.wait_async(null, (p, res) => {
            try { p.wait_finish(res); } catch (e) { /* the status below says what happened */ }
            if (gen !== this._gen || p !== this._subprocess) return;   /* disabled, or replaced */
            this._subprocess = null;
            this._client = null;
            this._onExit(p.get_if_exited() ? p.get_exit_status() : 128 + p.get_term_sig(),
                         GLib.get_monotonic_time() - started);
        });
        return true;
    }

    /* frame has exited. Clean: it stays down. Failed: started again after a delay,
     * RESTART_DELAYS_MS times at most; a frame that lived HEALTHY_US starts the count over. The
     * custodian's policy, as systemd's Restart=on-failure is the writer's; nothing here retries
     * an operation. */
    _onExit(status, ranUs) {
        const how = status < 128 ? `exited ${status}` : `was killed by signal ${status - 128}`;
        if (status === 0) {
            console.log('backdrop: frame exited 0; it stays down (disable, enable to restart)');
            return;
        }
        if (ranUs >= HEALTHY_US) this._restarts = 0;
        if (this._restarts >= RESTART_DELAYS_MS.length) {
            console.error(`backdrop: frame ${how} after ${(ranUs / 1000000).toFixed(1)} s; ` +
                          `${RESTART_DELAYS_MS.length} restarts used, not starting it again`);
            return;
        }
        const delay = RESTART_DELAYS_MS[this._restarts++];
        console.error(`backdrop: frame ${how} after ${(ranUs / 1000000).toFixed(1)} s; ` +
                      `restart ${this._restarts} of ${RESTART_DELAYS_MS.length} in ${delay} ms`);
        const gen = this._gen;
        this._restartId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, delay, () => {
            this._restartId = 0;
            if (gen === this._gen) this._spawn();
            return GLib.SOURCE_REMOVE;
        });
    }

    _connect(obj, name, handler) {
        this._ids.push([obj, obj.connect(name, handler)]);
    }

    /* frame's toplevel, before mutter places it: the desktop window, on every workspace. */
    _onCreated(win) {
        if (this._window || !this._client || !this._client.owns_window(win)) return;
        this._window = win;
        if (this._have.desktop === 'make_desktop') this._client.make_desktop(win);
        else win.set_type(Meta.WindowType.DESKTOP);
        if (typeof this._client.hide_from_window_list === 'function')
            this._client.hide_from_window_list(win);
        if (!win.is_on_all_workspaces()) win.stick();
        this._connect(win, 'shown', () => this._onShown(win));
        this._connect(win, 'unmanaged', () => this._onGone());
    }

    /* Placed and showing: sized to the primary monitor once, made transparent, and cloned into the
     * background group. Said once, with the rectangle that resulted, so a wrong size is in the
     * journal. */
    _onShown(win) {
        if (win !== this._window || this._clone) return;
        const index = global.display.get_primary_monitor();
        const geo = global.display.get_monitor_geometry(index);
        win.move_to_monitor(index);
        win.move_resize_frame(false, geo.x, geo.y, geo.width, geo.height);
        const actor = win.get_compositor_private();
        if (!actor) {
            fail('the frame window has no actor');
            return;
        }
        this._actor = actor;
        actor.opacity = 0;                              /* the picture shows through the clone */
        this._clone = new Clutter.Clone({source: actor, reactive: false, x: geo.x, y: geo.y});
        this._have.group.add_child(this._clone);        /* last child: above the wallpapers */
        this._connect(win, 'size-changed', () => this._report('size changed', true));
        this._report('shown', false);
    }

    /* The frame rectangle against the monitor's, once per event; no second attempt. 'shown' is
     * reported before the resize has landed, so it is info only; a mismatch is an error only when
     * judged (size-changed). */
    _report(why, judged) {
        const win = this._window;
        if (!win) return;
        const geo = global.display.get_monitor_geometry(global.display.get_primary_monitor());
        const r = win.get_frame_rect();
        const fits = r.x === geo.x && r.y === geo.y
            && r.width === geo.width && r.height === geo.height;
        const line = `backdrop: ${why}: frame window ${r.x},${r.y} ${r.width}x${r.height}, `
            + `monitor ${geo.x},${geo.y} ${geo.width}x${geo.height}, `
            + `type ${win.get_window_type()}, `
            + `on all workspaces ${win.is_on_all_workspaces()}`;
        if (fits || !judged) console.log(line);
        else console.error(`${line} -- NOT the monitor's rectangle`);
    }

    /* A wallpaper change adds a new background actor on top of the group: the clone goes back
     * above it. */
    _raiseClone() {
        const clone = this._clone, group = this._have && this._have.group;
        if (!clone || !group || clone.get_parent() !== group) return;
        if (group.get_last_child() === clone) return;
        group.set_child_above_sibling(clone, null);
    }

    /* frame's window went away: stop showing it and forget it, so a restarted frame's window is
     * claimed afresh at window-created. Whether frame is started again is _onExit's decision. */
    _onGone() {
        this._actor = null;                              /* mutter disposed it: do not touch it */
        this._dropClone();
        for (const [obj, id] of this._ids.filter(([o]) => o === this._window)) {
            try { obj.disconnect(id); } catch (e) { /* already gone */ }
        }
        this._ids = this._ids.filter(([o]) => o !== this._window);
        this._window = null;
    }

    _dropClone() {
        if (this._clone) {
            this._clone.destroy();
            this._clone = null;
        }
    }

    disable() {
        for (const [obj, id] of this._ids || []) {
            try { obj.disconnect(id); } catch (e) { /* the window may already be gone */ }
        }
        this._ids = [];
        this._gen = (this._gen || 0) + 1;                /* this life's exit callbacks stop here */
        if (this._restartId) { GLib.source_remove(this._restartId); this._restartId = 0; }
        if (this._actor) {                               /* the only place opacity is restored */
            try { this._actor.opacity = 255; } catch (e) { /* the actor may be disposed */ }
        }
        this._dropClone();
        if (this._subprocess) {
            this._subprocess.send_signal(15);           /* SIGTERM; the canvas file stays */
            this._subprocess = null;
        }
        this._window = null;
        this._actor = null;
        this._client = null;
        this._have = null;
    }
}
