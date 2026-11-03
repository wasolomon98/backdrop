# backdrop

An animated desktop background: the sacred-geometry wallpaper (a circle with a
triangle, a square and a pentagon inscribed in it, six levels deep) redrawn in
code with sigl, with the shapes slowly turning against each other.
Each frame is a pure function of the seed and the frame number.

Local only, and it never writes the original wallpaper file. It does start at login,
by two statements you can read and undo: the GNOME extension (enabled with
`gnome-extensions enable`, it starts `frame`, the presenter) and a systemd user service
(`systemd/backdrop.service`, enabled with `systemctl --user enable`, it runs the writer).
Nothing else is installed: no autostart file, no hook, no command read from a config file.

## Start it

Two routes. The direct one draws into sigl's shared canvas and the spellbook's `frame`
shows it as the desktop window (see "The direct route" below; needs the extension once):

    cd ~/code/backdrop
    make                       # builds backdrop and p6png (and sigl, if needed)
    ./backdrop -r 30 -o shm:   # 30 frames a second into the canvas, until Ctrl-C

The wallpaper route rewrites the wallpaper file and tells GNOME each time; it needs no
extension and is capped by GNOME's reload at a few frames a second with a dissolve:

    sh backdrop.sh run         # one frame a second; Ctrl-C stops it and restores
    sh backdrop.sh run -r 2    # up to 4 frames a second
    sh backdrop.sh stop        # from another terminal: the same as Ctrl-C

To keep it running after the terminal closes: `nohup sh backdrop.sh run >/dev/null 2>&1 &`
and later `sh backdrop.sh stop`. Nothing restarts it: after a reboot the
original wallpaper is what you see.

## Put the original back

Stopping the driver (Ctrl-C, `stop`, or a count running out) restores it. If the
driver was killed hard (`kill -9`, a crash, power off) or was run with `-k`:

    sh ~/code/backdrop/restore/restore.sh

That one line sets `picture-uri`, `picture-uri-dark` and `picture-options` from
`restore/original.settings`, which was recorded before anything was changed (`$HOME` stands for
the home directory it was recorded in):

    picture-uri 'file://$HOME/.config/background'
    picture-uri-dark 'file://$HOME/.config/background'
    picture-options 'zoom'

The file those point at, `~/.config/background` (a 3840x2400 PNG), is never
written; `restore/original.sha256` holds its checksum, so `sha256sum
~/.config/background` proves it. The driver never changes `picture-options`.

## The programs

| Program | What it is |
| --- | --- |
| `backdrop [-S SEED] [-n FRAME] [-p PERIOD] [-s WxH] [-o HINT] [-r RATE] [-c COUNT]` | a source: one frame as a binary PPM (P6) on stdout. Default 1920x1200, frame 0, seed 0, loop of 1200 frames. `-o` names a sigl surface (`ppm:-`, `ppm:PATH`, `shm:` or `shm:PATH`); `-r` keeps going at RATE frames a second from frame FRAME, `-c` for COUNT frames, else until SIGINT or SIGTERM. On a pipe the frames are P6 pictures back to back |
| `p6png [-z LEVEL]` | a filter: P6 on stdin to PNG on stdout (GNOME reads PNG, not PPM). Level 0, the default, is stored uncompressed: cheapest to write |
| `backdrop.sh` | the driver, in sh: `run`, `once`, `stop`, `restore` (see its header) |

`backdrop -n 300 | p6png > frame.png` is how to look at a frame.

## The direct route

The wallpaper route costs a PNG, a file write, two `gsettings` calls and a gnome-shell
reload with a one-second dissolve per frame, which is why it tops out at a few frames a
second. The direct route has none of that: `backdrop -r RATE -o shm:` draws straight
into sigl's shared canvas (`$XDG_RUNTIME_DIR/sigl/canvas`, the one `frame`, `wipe` and
`blit` use) and bumps its seq; `frame` hands that same file to the compositor as a
`wl_shm` pool and re-attaches it whenever seq moves; the extension in
`extension/backdrop@goetia.works` starts `frame -w -S 1` as a Wayland client of the
shell and marks its window the desktop window, so it sits below every window and above
the wallpaper. The cost of a frame is then the drawing: about 15 ms at 1920x1200 on this
laptop; the ground is now one flat fill, so the frame is the strokes. 30 a second costs
about 18 percent of a core for the writer and 12 for gnome-shell's upload of the canvas;
15 is the unit's default for a wallpaper whose slowest shape turns 1.5 degrees a second,
and the live setting is 8 (see "Guardrails" below).

Install the two statements once (Wayland loads extensions at login, so log out and in
after the link):

    mkdir -p ~/.local/share/gnome-shell/extensions
    ln -s ~/code/backdrop/extension/backdrop@goetia.works ~/.local/share/gnome-shell/extensions/
    # log out, log in
    gnome-extensions enable backdrop@goetia.works                           # frame, the presenter
    # the writer, backdrop -r 15 (the drop-in below lowers it to 8)
    systemctl --user enable --now ~/code/backdrop/systemd/backdrop.service

`systemctl --user stop backdrop` stops the animation (the last frame stays on screen),
`wipe` clears the canvas, `gnome-extensions disable backdrop@goetia.works` takes the
window down, and the two `disable`s undo the login. Nothing touches the wallpaper settings
on this route, so there is nothing to restore. `-p 36000` in the unit's `ExecStart` makes
the loop 20 minutes at 30 a second, as the wallpaper route's 1200 frames are at 1. The
order does not matter: the writer draws into whatever canvas is there and follows the one
`frame` makes (by inode), and systemd restarts it if it fails.

How the extension does it, and why it has no timers and no restack watcher: `frame` is
started as a client of the shell, its window is typed DESKTOP before mutter places it
(mutter's own meaning of the desktop: bottom layer, every workspace, no focus, no
auto-maximize), and what you see is a `Clutter.Clone` of its window actor in the shell's
background group above the wallpaper actors -- the way the overview shows a window
somewhere else. Mutter owns window actors and their stacking and the extension never
touches either; the clone is the extension's own and nothing restacks it. The real window
actor is fully transparent, so its place among the desktop icons' windows does not matter,
and `frame -w` gives its surface an empty input region so clicks fall through to the icons.
The version-bound calls (how a client is spawned, how a window is typed, the background
group's name) are probed once at enable, and a missing one is a single error line, not a
fallback. The headless harness (`extension/headless-test/run.sh`) is the regression test to
run after every GNOME update.

What to expect, and what is not settled by a sheet:

- `frame` needs the spellbook built (`make` in `~/code/spellbook`) and the extension looks
  for it at `~/code/spellbook/bin/frame` (or `$BACKDROP_FRAME`).
- `journalctl --user -b | grep backdrop` is the extension's whole voice. A clean start
  logs three lines: `frame` started, `shown` (its window and the monitor's rectangle, an
  info line: it is said before the resize), and `size changed` (the rectangle it ended
  with, an error only if it is not the monitor's). After that it is quiet unless `frame`
  dies (one line per restart) or a piece of mutter is missing (an error naming it).
  `systemctl --user status backdrop` is the writer's.
- Locking the screen disables the extension (its metadata has no `session-modes`), which
  stops `frame`; the writer is its own unit and keeps drawing into the canvas while the
  screen is locked. Unlocking enables the extension again and `frame` starts afresh.
- The picture does not animate in the overview (the overview shows the wallpaper, not the
  background group); it keeps animating under every window and on every workspace. If it
  froze while covered, `frame` stopped getting frame callbacks: that is the one assumption
  made of mutter here (a mapped clone keeps its source un-obscured), and the harness is
  where to look.
- One page: the compositor can read the canvas at any moment. A run draws each frame off
  to the side and copies it in (about a millisecond), so a read that lands in the copy sees
  two whole pictures a frame apart, never the bare ground (it used to draw in place, ground
  first, and a read between the two showed the wallpaper with no shapes: the stutter). The
  copy can still show a seam; at 60 a second that is what the canvas's reserved second page
  is for.
- `-S 1` draws logical pixels on a 2x output and the GPU upscales; drop it in the
  extension's `FRAME_ARGS` for native pixels (four times the drawing).

## Guardrails

The writer runs under limits that are not in this repo: a systemd drop-in,
`~/.config/systemd/user/backdrop.service.d/limits.conf`, added 2026-11-02:

    [Service]
    ExecStart=
    ExecStart=%h/code/backdrop/backdrop -r 8 -o shm:
    CPUQuota=15%
    Nice=10
    MemoryMax=128M
    CPUSchedulingPolicy=batch

So the live writer draws 8 frames a second (the unit file says 15) and cannot take more
than 15 percent of a core or 128 MB; measured, it holds about 5 percent and 10 MB. The
limits keep the writer from starving the desktop; they do not reduce what gnome-shell does
to upload and composite each frame. To remove them, delete the file and run
`systemctl --user daemon-reload && systemctl --user restart backdrop`; the unit's own
`-r 15` applies again.

## How the animation works

Frame `n` of a loop of `P` frames is the position `n mod P` in it. The triangle
and pentagon turn one way and the square the other, odd levels reversed, deeper
levels faster; the dial ring turns. Every rate is a whole number of symmetry
steps per loop, so the loop closes without a seam. Nothing changes size: each
level's circle has one fixed radius and every vertex of its polygons stays on
it, so a polygon traces its circle exactly (the sheet checks the distance of
every vertex from the centre at every frame of the loop).
At 1 frame a second the 1200-frame loop takes 20 minutes; the outer triangle
turns 120 degrees in it, the innermost shapes 720.

The seed gives each shape its own starting turn. Seed 0, frame 0 is
the original composition. Same seed and frame, same bytes, any day, any order.

## Cost

Measured on this laptop, 1920x1200, default PNG level, over 20 seconds (CPU
seconds, user plus system, of the driver and what it starts, and of gnome-shell
above its idle load of about 3 percent of one core):

| Rate | Driver | gnome-shell, extra | Of one core, together |
| --- | --- | --- | --- |
| 1 a second | about 0.9 s | about 0.5 s | about 7 percent |
| 2 a second | 1.8 s | 1.0 s | about 14 percent |
| 4 a second | 3.7 s | 2.0 s | about 29 percent |

One frame costs about 15 ms of drawing, 10 ms of PNG and 20 ms of process starts
and file writing. `-s 1280x800` is about 45 percent cheaper (GNOME scales it up).

The drawing alone, `scene_draw_frame` in a loop of 300 frames at 1920x1200, same laptop:
3.9 ms with the ground painted every frame, 2.1 ms with it cached per canvas size, 4.2 ms
with the strokes drawn by sigl's coverage model (3840x2400 is about four times that).

## Where it lives, and why

A new project, not part of athanor, sigl or Scry, so that no open decision
(Q78: athanor's own renderer or Scry's; Q79: who owns Scry) is settled by where
this code sits. It reads nothing from athanor. If Scry starts, `scene.c` is a
candidate to move there. The antialiased strokes it needs (rings, dashed rings, joined
outlines) live in sigl (`sigl_ring_aa`, `sigl_stroke_poly_aa`, with `sigl_line_aa` and
`sigl_disc_aa`), so sigl has one antialiasing model, by coverage; backdrop draws only
through it.

## Building and testing

`make test` builds, runs each module's test block (`aa`, `scene`) and then the
sheet `test.sh` (the programs and the driver, against a fake gsettings: the sheet
never touches the real desktop). `make sanitize` runs all of it again under
ASan and UBSan. Needs a C99 compiler, GNU make, zlib (for `p6png`) and sigl at
`../sigl`. The driver needs GNU date and `gsettings`.
