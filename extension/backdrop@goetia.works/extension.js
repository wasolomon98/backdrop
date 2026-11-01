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
 * The desktop icons (Desktop Icons NG, ding@rastersoft.com) are drawn by windows of their own that
 * lower() themselves under whatever is there (on 'raised', on every workspace change, whenever
 * they refresh), so no choice of type or lower() of ours reliably stays under them: on the real
 * session the frame window covered the icons even with a restack watcher (which never found the
 * icons window to be a desktop-type window below ours, so never acted). So the frame's window
 * actor is not left in the window stack at all. It is moved into Main.layoutManager._backgroundGroup,
 * above the wallpaper actors and below the whole of window_group's windows, icons included, and
 * stays there no matter what DING does. Mutter's restack code (sync_actor_stacking) lowers the
 * window actor to the bottom of ITS parent, i.e. under the wallpaper, whenever the stack changes,
 * so the actor is raised back above the wallpaper after every 'restacked'. Disabling puts the
 * actor back in window_group. The window itself stays a desktop-type, sticky, unfocusable
 * window, so it takes no focus, is not in the window list, and is on every workspace.
 *
 * The first fit after the map did nothing on the real session (the window stayed 1280x720 in the
 * middle of the monitor until a workspace change): mutter places a new window after the map
 * signal, so the geometry set in the map handler is overwritten. The fit is therefore repeated
 * (idle, then 50, 200, 500, 1500 ms, and whenever the window's size or position changes while it
 * is not the monitor's rectangle), each time only if the rectangle is wrong, a few tries at most.
 *
 * The extension also runs the writer, so the wallpaper animates from login with nothing else to
 * start: once frame's window is up and the shared canvas file exists, it spawns the app command
 * (default `~/code/backdrop/backdrop -r 30 -o shm:`, working directory ~/code/backdrop). The command
 * is the first line of ~/.config/backdrop/app that is not blank or a # comment, split like a shell
 * would (quotes work, no expansion beyond a leading ~/ in the program), and its program must be an
 * absolute path; swap the file's contents to run another writer. The writer inherits the shell's
 * environment (so $SIGL_CANVAS, or the default $XDG_RUNTIME_DIR/sigl/canvas, is the same canvas
 * frame makes) and its output goes to the journal. Exit 0: the writer is done, the last frame stays
 * up, one log line. Exit nonzero (or killed by a signal that was not ours): respawned after 1, 2
 * and 4 seconds, three times at most (a writer that then ran a minute clears the count); then it
 * says it gives up. disable() sends SIGTERM to the writer, then to frame.
 *
 * frame gets the same treatment: if it dies it is started again after 1, 2 and 4 seconds, three times
 * at most, and the writer keeps running (the new frame adopts the canvas file). A command already
 * running (same program name and arguments, found in /proc: an earlier life's writer, one started by
 * hand) is not started a second time. The window handlers are dropped when frame's window starts to
 * be unmanaged ('unmanaging'): a stick() while mutter unmanages it aborts the shell. The journal gets
 * a line when something happens (start, map, a fit that changes the window, a writer exit), not for a
 * workspace switch that changes nothing.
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
const RESPAWN_DELAYS = [1000, 2000, 4000];     /* ms before the 1st, 2nd and 3rd respawn of a failing writer */
const WRITER_HEALTHY_US = 60 * 1000000;        /* a writer that ran this long was fine: its crashes start the count over */
const CANVAS_WAIT_MS = 5000;                   /* start the writer anyway after this long without a canvas file */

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
        this._restackedId = global.display.connect('restacked', () => this._raiseActor('restacked'));
        this._actor = null;
        this._home = null;
        this._timeouts = [];
        this._fitTries = 0;
        this._dumps = 0;
        this._gen = (this._gen || 0) + 1;      /* a new life: callbacks of an earlier one see a different number */
        this._writer = null;
        this._writerStarted = false;
        this._respawns = 0;
        this._bgAddedId = Main.layoutManager._backgroundGroup.connect('child-added', () => this._raiseActor('wallpaper added'));
        this._frame = frame;
        this._frameRespawns = 0;
        this._spawnFrame();
    }

    /* Starts frame (again, after it died: same backoff as the writer). */
    _spawnFrame() {
        const gen = this._gen;
        let started;
        try {
            started = startFrame([this._frame, ...FRAME_ARGS]);
        } catch (e) {
            console.error(`backdrop: cannot start ${this._frame}: ${e.message}`);
            this._frameFailed(gen, 0);
            return;
        }
        const proc = started.subprocess;
        this._client = started.client;
        this._subprocess = proc;
        const t0 = GLib.get_monotonic_time();
        console.log(`backdrop: started ${this._frame} ${FRAME_ARGS.join(' ')} (pid ${proc.get_identifier()})`);
        proc.wait_async(null, (p, res) => {
            try { p.wait_finish(res); } catch (e) { /* the status below says */ }
            if (gen !== this._gen) return;          /* disabled meanwhile: that was our SIGTERM */
            if (this._subprocess === p) this._subprocess = null;
            const exited = p.get_if_exited();
            const status = exited ? p.get_exit_status() : 128 + p.get_term_sig();
            const ranUs = GLib.get_monotonic_time() - t0;
            console.error(`backdrop: frame ${exited ? `exited ${status}` : `was killed by signal ${status - 128}`} ` +
                          `after ${(ranUs / 1000000).toFixed(1)} s`);
            this._frameFailed(gen, ranUs);
        });
    }

    /* frame is gone (its window with it): start it again after a backoff, three times at most. The
     * writer, if any, keeps running: the new frame adopts the same canvas file. */
    _frameFailed(gen, ranUs) {
        if (gen !== this._gen) return;
        if (ranUs >= WRITER_HEALTHY_US) this._frameRespawns = 0;
        if (this._frameRespawns >= RESPAWN_DELAYS.length) {
            console.error(`backdrop: frame failed ${RESPAWN_DELAYS.length} respawns in a row; giving up ` +
                          '(the desktop shows no wallpaper; fix frame, then disable and enable the extension)');
            return;
        }
        const delay = RESPAWN_DELAYS[this._frameRespawns++];
        console.log(`backdrop: respawning frame in ${delay} ms (respawn ${this._frameRespawns} of ${RESPAWN_DELAYS.length})`);
        this._later(delay, () => this._spawnFrame());
    }

    /* The map of frame's toplevel: make it the desktop window, on every workspace, sized to the primary monitor. */
    _onMap(actor) {
        const win = actor.meta_window;
        if (!this._client || this._window || !this._client.owns_window(win)) return;
        this._window = win;
        this._dumps = 0;
        this._fitTries = 0;
        if (typeof this._client.hide_from_window_list === 'function')
            this._client.hide_from_window_list(win);         /* not in the overview, not in alt-tab */
        if (typeof this._client.make_desktop === 'function')
            this._client.make_desktop(win);                  /* the desktop layer: below everything */
        else
            win.set_type(Meta.WindowType.DESKTOP);           /* the same, by type; also never in the window list */
        /* Forget the window the moment it starts to go: while it is unmanaged, mutter takes it off its
         * workspaces, and a stick() then (our own 'put it back') puts it back on one and mutter dies on
         * an assertion in meta_window_unmanage. frame dying must not take the shell down. */
        this._connectWindow('unmanaging', () => this._forgetWindow());
        /* Put it back on every workspace whenever anything takes it off. */
        for (const name of ['notify::on-all-workspaces', 'workspace-changed'])
            this._connectWindow(name, () => this._stick('window changed'));
        this._connectWindow('unmanaged', () => this._forgetWindow());
        for (const name of ['size-changed', 'position-changed'])
            this._connectWindow(name, () => this._settle(name));
        this._stick('mapped');
        this._fit();
        this._moveToBackground(actor);
        this._fitTries = 0;
        for (const ms of [0, 50, 200, 500, 1500])
            this._later(ms, () => this._settle(`map +${ms}ms`));
        this._startWriterWhenCanvas(0);
        this._later(1000, () => this._dump('1s after map'));
        this._later(8000, () => this._dump('8s after map'));
    }

    /* ---- the writer ---- */

    /* The app command: first useful line of ~/.config/backdrop/app, else the default. Null if unusable. */
    _writerCommand() {
        const home = GLib.get_home_dir();
        const cwd = GLib.build_filenamev([home, 'code', 'backdrop']);
        let line = `${GLib.build_filenamev([cwd, 'backdrop'])} -r 30 -o shm:`;
        const cfg = GLib.build_filenamev([GLib.get_user_config_dir(), 'backdrop', 'app']);
        try {
            const [, bytes] = GLib.file_get_contents(cfg);
            const found = new TextDecoder().decode(bytes).split('\n').map(l => l.trim())
                .find(l => l !== '' && !l.startsWith('#'));
            if (found) {
                line = found;
                console.log(`backdrop: app command from ${cfg}: ${line}`);
            } else {
                console.log(`backdrop: ${cfg} has no command; using the default: ${line}`);
            }
        } catch (e) {
            if (!e.matches || !e.matches(GLib.FileError, GLib.FileError.NOENT))
                console.error(`backdrop: cannot read ${cfg}: ${e.message}; using the default`);
        }
        let argv;
        try {
            argv = GLib.shell_parse_argv(line)[1];
        } catch (e) {
            console.error(`backdrop: cannot parse the app command "${line}": ${e.message}`);
            return null;
        }
        if (argv[0].startsWith('~/')) argv[0] = GLib.build_filenamev([home, argv[0].slice(2)]);
        if (!argv[0].startsWith('/')) {
            console.error(`backdrop: the app command's program must be an absolute path, not "${argv[0]}"`);
            return null;
        }
        return {argv, cwd};
    }

    /* Waits for the shared canvas file (frame makes it before its window maps, so usually it is there),
     * then starts the writer once. */
    _startWriterWhenCanvas(waited) {
        if (this._writerStarted || !this._window) return;
        const canvas = GLib.getenv('SIGL_CANVAS') ||
            GLib.build_filenamev([GLib.get_user_runtime_dir(), 'sigl', 'canvas']);
        if (!GLib.file_test(canvas, GLib.FileTest.EXISTS) && waited < CANVAS_WAIT_MS) {
            this._later(100, () => this._startWriterWhenCanvas(waited + 100));
            return;
        }
        if (!GLib.file_test(canvas, GLib.FileTest.EXISTS))
            console.error(`backdrop: no canvas at ${canvas} after ${CANVAS_WAIT_MS} ms; starting the writer anyway`);
        else
            console.log(`backdrop: the canvas is there (${canvas}) and the window is up; starting the writer`);
        this._writerStarted = true;
        this._spawnWriter();
    }

    /* The pid of a process of ours already running this very command (same program name, same
     * arguments), 0 if none. Read from /proc: a writer from an earlier life of the extension, or one
     * started by hand. Zombies have no command line and do not count; a process of someone else
     * has an exe link we cannot read and does not count. */
    _findRunning(argv) {
        const want = GLib.path_get_basename(argv[0]);
        const decoder = new TextDecoder();
        const own = this._writer ? parseInt(this._writer.get_identifier()) : 0;
        let dir;
        try {
            dir = Gio.File.new_for_path('/proc').enumerate_children('standard::name', Gio.FileQueryInfoFlags.NONE, null);
        } catch (e) {
            return 0;
        }
        let info;
        while ((info = dir.next_file(null)) !== null) {
            const name = info.get_name();
            if (!/^[0-9]+$/.test(name) || parseInt(name) === own) continue;
            try {
                const [, bytes] = GLib.file_get_contents(`/proc/${name}/cmdline`);
                const parts = decoder.decode(bytes).split('\0');
                if (parts[parts.length - 1] === '') parts.pop();
                if (parts.length !== argv.length || GLib.path_get_basename(parts[0]) !== want) continue;
                if (!parts.slice(1).every((a, i) => a === argv[i + 1])) continue;
                GLib.file_read_link(`/proc/${name}/exe`);
                dir.close(null);
                return parseInt(name);
            } catch (e) {
                continue;
            }
        }
        dir.close(null);
        return 0;
    }

    /* Starts the writer unless one is already running. A writer that is just ending (the last life's
     * got SIGTERM) gets three seconds to go before we decide there is a second one. */
    _spawnWriter(known = null, waited = 0) {
        const cmd = known || this._writerCommand();
        if (!cmd) return;
        const running = this._findRunning(cmd.argv);
        if (running) {
            if (waited < 3000) {
                if (waited === 0)
                    console.log(`backdrop: the app command is already running (pid ${running}); waiting up to 3 s in case it is ending`);
                this._later(500, () => this._spawnWriter(cmd, waited + 500));
                return;
            }
            console.log(`backdrop: the app command is already running (pid ${running}); not starting a second writer`);
            return;
        }
        const gen = this._gen;
        let proc;
        try {
            const launcher = new Gio.SubprocessLauncher({flags: Gio.SubprocessFlags.NONE});
            launcher.set_cwd(cmd.cwd);
            proc = launcher.spawnv(cmd.argv);
        } catch (e) {
            console.error(`backdrop: cannot start the writer ${cmd.argv.join(' ')} in ${cmd.cwd}: ${e.message}`);
            this._writerFailed(gen, -1, 0);
            return;
        }
        this._writer = proc;
        const started = GLib.get_monotonic_time();
        console.log(`backdrop: started the writer ${cmd.argv.join(' ')} in ${cmd.cwd} (pid ${proc.get_identifier()})`);
        proc.wait_async(null, (p, res) => {
            try { p.wait_finish(res); } catch (e) { /* cancelled or gone: the status below says */ }
            if (gen !== this._gen) return;          /* disabled meanwhile: nothing to say or do */
            if (this._writer === p) this._writer = null;
            const exited = p.get_if_exited();
            const status = exited ? p.get_exit_status() : 128 + p.get_term_sig();
            const ranUs = GLib.get_monotonic_time() - started;
            if (exited && status === 0) {
                console.log('backdrop: the writer exited 0; leaving the last frame up');
                return;
            }
            console.error(`backdrop: the writer ${exited ? `exited ${status}` : `was killed by signal ${status - 128}`} ` +
                          `after ${(ranUs / 1000000).toFixed(1)} s`);
            this._writerFailed(gen, status, ranUs);
        });
    }

    /* A writer that failed: respawn after a backoff, three times at most. */
    _writerFailed(gen, status, ranUs) {
        if (gen !== this._gen) return;
        if (ranUs >= WRITER_HEALTHY_US) this._respawns = 0;
        if (this._respawns >= RESPAWN_DELAYS.length) {
            console.error(`backdrop: the writer failed ${RESPAWN_DELAYS.length} respawns in a row; giving up ` +
                          '(the last frame stays up; fix ~/.config/backdrop/app or the writer, then disable and enable the extension)');
            return;
        }
        const delay = RESPAWN_DELAYS[this._respawns++];
        console.log(`backdrop: respawning the writer in ${delay} ms (respawn ${this._respawns} of ${RESPAWN_DELAYS.length})`);
        this._later(delay, () => this._spawnWriter());
    }

    _forgetWindow() {
        if (!this._window) return;
        console.log('backdrop: the frame window is going away');
        for (const id of this._windowIds) {
            try { this._window.disconnect(id); } catch (e) { /* already gone */ }
        }
        this._windowIds = [];
        this._window = null;
    }

    _later(ms, fn) {
        const id = GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => {
            this._timeouts = this._timeouts.filter(t => t !== id);
            fn();
            return GLib.SOURCE_REMOVE;
        });
        this._timeouts.push(id);
    }

    /* Refits while the window is not the monitor's rectangle. Bounded: a window that will not
     * take the size (or a compositor that keeps moving it) is logged once and left alone. */
    _settle(why) {
        const win = this._window;
        if (!win || this._fitting) return;
        const geo = global.display.get_monitor_geometry(global.display.get_primary_monitor());
        const r = win.get_frame_rect();
        if (r.x === geo.x && r.y === geo.y && r.width === geo.width && r.height === geo.height) return;
        if (this._fitTries >= 12) {
            if (this._fitTries === 12) {
                console.error(`backdrop: the frame window is ${r.x},${r.y} ${r.width}x${r.height}, not the monitor's ` +
                              `${geo.width}x${geo.height}, and refitting does not hold; leaving it`);
                this._fitTries++;
            }
            return;
        }
        this._fitTries++;
        this._fitting = true;
        try {
            this._fit(why);
        } finally {
            this._fitting = false;
        }
    }

    /* The frame's window actor goes out of the window stack into the background group, above the
     * wallpaper actors, so every window (the icons included) is above it whatever they do. */
    _moveToBackground(actor) {
        const group = Main.layoutManager._backgroundGroup;
        const parent = actor.get_parent();
        if (!group || !parent) {
            console.error('backdrop: no background group or no parent for the frame actor; it stays in the window stack');
            return;
        }
        if (parent !== group) {
            this._home = parent;
            parent.remove_child(actor);
            group.add_child(actor);
        }
        this._actor = actor;
        this._destroyId = actor.connect('destroy', () => { this._actor = null; this._home = null; });
        actor.set_reactive(false);                   /* clicks fall through to the shell's desktop menu or the icons */
        this._raiseActor('moved');
        console.log(`backdrop: moved the frame window actor into the background group (was in ${this._home ? this._home.constructor.name : 'it already'}, ` +
                    `${group.get_n_children()} children there)`);
    }

    /* Above every wallpaper actor in the background group (mutter lowers it to the bottom on a restack). */
    _raiseActor(why) {
        const actor = this._actor, group = Main.layoutManager._backgroundGroup;
        if (!actor || this._raising || actor.get_parent() !== group || group.get_last_child() === actor) return;
        this._raising = true;
        try {
            group.set_child_above_sibling(actor, null);
        } finally {
            this._raising = false;
        }
    }

    /* The journal's picture of the stack: every window, bottom to top, type and class, for the real session. */
    _dump(why) {
        if (!this._window || this._dumps >= 12) return;
        this._dumps++;
        const wins = global.get_window_actors().map(a => a.meta_window);
        const order = global.display.sort_windows_by_stacking(wins);
        const mine = this._actor, group = Main.layoutManager._backgroundGroup;
        console.log(`backdrop: stack (${why}), bottom to top: ` + order.map(w =>
            `${w === this._window ? 'FRAME' : (w.get_wm_class() || '?')}[${w === this._window ? (r => `${r.x},${r.y} ${r.width}x${r.height}`)(w.get_frame_rect()) + ' ' : ''}type ${w.get_window_type()} "${(w.get_title() || '').slice(0, 24)}"]`).join(' < ') +
            `; window_group: ` + global.window_group.get_children().map(c =>
                c === group ? `[background group: ${group.get_children().map(g => g === mine ? 'FRAME' : g.constructor.name).join(',')}]` :
                (c.meta_window ? `${c.meta_window.get_wm_class() || '?'}[type ${c.meta_window.get_window_type()} "${(c.meta_window.get_title() || '').slice(0, 24)}" ${c.visible ? 'shown' : 'hidden'} ${c.meta_window.is_hidden() ? 'win-hidden' : ''} ${c.meta_window.get_frame_rect().width}x${c.meta_window.get_frame_rect().height} in-list:${global.get_window_actors().includes(c)}]` : c.constructor.name)).join(' < ') +
            `; frame actor in ${mine && mine.get_parent() === group ? 'the background group' : 'the window group'}, ` +
            `last of ${group.get_n_children()}: ${mine && group.get_last_child() === mine}`);
    }

    _connectWindow(name, handler) {
        try {
            this._windowIds.push(this._window.connect(name, handler));
        } catch (e) {
            console.error(`backdrop: cannot watch '${name}' on the window: ${e.message}`);
        }
    }

    /* On every workspace, now and after any change. Says what mutter reports when mapped and when
     * it had to put the window back; a workspace switch that changes nothing says nothing. */
    _stick(why) {
        const win = this._window;
        if (!win) return;
        const was = win.is_on_all_workspaces();
        if (!was) win.stick();
        if (why === 'mapped' || !was)
            console.log(`backdrop: ${why}: window type ${win.get_window_type()} (desktop is ${Meta.WindowType.DESKTOP}), ` +
                        `on all workspaces: ${win.is_on_all_workspaces()}${was ? '' : ' (was not: stuck again)'}`);
        if (!win.is_on_all_workspaces())
            console.error('backdrop: the frame window is NOT on all workspaces; it will show on one only');
    }

    /* After a monitor or workspace change: still stuck, still the right size, still at the bottom. */
    _refit(why) {
        if (!this._window) return;
        this._stick(why);
        this._fitTries = 0;
        this._fit(why);
        this._raiseActor(why);
        this._later(300, () => this._settle(why));
        if (why === 'monitors changed') this._dump(why);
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
    _fit(why = 'map') {
        const win = this._window;
        if (!win) return;
        const index = global.display.get_primary_monitor();
        const geo = global.display.get_monitor_geometry(index);
        const before = win.get_frame_rect();
        this._unmaximize(win);
        win.move_to_monitor(index);
        win.move_resize_frame(false, geo.x, geo.y, geo.width, geo.height);
        const after = win.get_frame_rect();
        const changed = before.x !== geo.x || before.y !== geo.y || before.width !== geo.width || before.height !== geo.height;
        if (changed)                                  /* a fit that finds it already right says nothing */
            console.log(`backdrop: fit (${why}): ${before.x},${before.y} ${before.width}x${before.height} -> ` +
                        `asked ${geo.x},${geo.y} ${geo.width}x${geo.height}, now ${after.x},${after.y} ${after.width}x${after.height}`);
    }

    disable() {
        if (this._mapId) { global.window_manager.disconnect(this._mapId); this._mapId = 0; }
        if (this._monitorsId) { Main.layoutManager.disconnect(this._monitorsId); this._monitorsId = 0; }
        if (this._workspaceId) { global.workspace_manager.disconnect(this._workspaceId); this._workspaceId = 0; }
        if (this._restackedId) { global.display.disconnect(this._restackedId); this._restackedId = 0; }
        if (this._bgAddedId) { Main.layoutManager._backgroundGroup.disconnect(this._bgAddedId); this._bgAddedId = 0; }
        for (const id of this._timeouts || []) GLib.source_remove(id);
        this._timeouts = [];
        if (this._actor) {
            if (this._destroyId) this._actor.disconnect(this._destroyId);
            const parent = this._actor.get_parent();
            if (this._home && parent && parent !== this._home) {
                parent.remove_child(this._actor);
                this._home.add_child(this._actor);
            }
        }
        this._actor = null;
        this._home = null;
        if (this._window)
            for (const id of this._windowIds) this._window.disconnect(id);
        this._windowIds = [];
        this._gen = (this._gen || 0) + 1;            /* callbacks of this life stop here */
        if (this._writer) {
            console.log(`backdrop: stopping the writer (pid ${this._writer.get_identifier()})`);
            this._writer.send_signal(15);            /* SIGTERM first: the writer's loop ends, the last frame stays */
            this._writer = null;
        }
        if (this._subprocess) {
            this._subprocess.send_signal(15);        /* SIGTERM: frame's loop ends, the canvas stays */
            this._subprocess = null;
        }
        this._window = null;
        this._client = null;
    }
}
