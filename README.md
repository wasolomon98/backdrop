# backdrop

An animated desktop background: the sacred-geometry wallpaper (a circle with a
triangle, a square and a pentagon inscribed in it, six levels deep) redrawn in
code with sigl, with the shapes slowly turning against each other.
Each frame is a pure function of the seed and the frame number.

Local only. It is not installed, starts nothing at login, and never writes the
original wallpaper file.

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
laptop, so 30 a second is comfortable and 60 is within reach once the ground is cached
(it is half the frame; see sigl's review notes).

Install the extension once (Wayland loads extensions at login, so log out and in after
the link):

    mkdir -p ~/.local/share/gnome-shell/extensions
    ln -s ~/code/backdrop/extension/backdrop@goetia.works ~/.local/share/gnome-shell/extensions/
    # log out, log in
    gnome-extensions enable backdrop@goetia.works

The extension also starts the writer, once frame's window is up and the canvas exists: by
default `~/code/backdrop/backdrop -r 30 -o shm:` in `~/code/backdrop`, or the first line of
`~/.config/backdrop/app` that is not blank or a `#` comment (split like a shell, the program an
absolute path), so another writer is one file away. Exit 0 leaves the last frame up; a nonzero
exit is respawned after 1, 2 and 4 seconds, three times, then logged and left. A command that is already running (same program and arguments, say one started by hand) is not started a
second time. If `frame` dies it is started again the same way. Disabling the
extension sends SIGTERM to the writer, then to `frame`. To run the writer by hand instead, put
a command that exits at once in the app file (`/bin/true`) and run
`./backdrop -r 30 -o shm:` in a terminal (or under `nohup`), Ctrl-C to stop. The
picture stays on the canvas when the writer stops; `wipe` clears it; disabling the
extension ends `frame`. Nothing touches the wallpaper settings on this route, so there is
nothing to restore. `-p 36000` makes the loop 20 minutes at 30 a second, as the
wallpaper route's 1200 frames are at 1.

What to expect, and what is not settled by a sheet:

- `frame` needs the spellbook built (`make` in `~/code/spellbook`) and the extension looks
  for it at `~/code/spellbook/bin/frame` (or `$BACKDROP_FRAME`).
- The extension makes frame's window the desktop window with `Meta.Window.set_type(DESKTOP)`
  (GNOME Shell 50, mutter 18: that mutter has no `make_desktop`; one that does gets that
  call instead). A desktop window is on every workspace, below every other window, out of
  alt-tab and focus; the extension also sticks it to all workspaces and puts it back if
  anything unsticks it, un-maximizes it (mutter maximizes a window the size of the screen,
  which would keep it under the top bar) and sizes it to the primary monitor. Each step is
  logged: `journalctl --user -b | grep backdrop` shows "window type 1 (desktop is 1), on all
  workspaces: true" when it worked. Tried in a headless gnome-shell 50.1 with two workspaces
  and a switch: type 1, all workspaces, layer 0 (desktop), 0,0 at the full monitor size, on
  both. Not tried: a second monitor plugged in, or the real session.
- Ubuntu's desktop icons (Desktop Icons NG, `ding@rastersoft.com`) are a desktop-type window too, and
  DING lowers itself under whatever is there each time it refreshes. Lowering `frame` after it did not
  hold on the real session, and the restack watcher never acted: the real DING window ("Desktop Icons
  1", type 1, gjs) is in `window_group` but NOT in `global.get_window_actors()`, so a watcher built on
  that list never saw it. The extension now moves `frame`'s window actor out of the window stack into
  `Main.layoutManager._backgroundGroup`, above the wallpaper actor and under every window, DING's
  included, so DING's stacking no longer matters. Mutter lowers the actor to the bottom of its parent
  on a restack (under the wallpaper), so it is raised again after each `restacked` and when a wallpaper
  actor is added. The actor is made non-reactive, so clicks fall through. Checked in the headless shell
  with the real DING (`WITH_DING=1`), which does map a window there ("Received notification for
  window"; the first runs mistook it for not mapping because the probe lists only
  `get_window_actors()`), and with the stand-in (`FAKE_ICONS=before|after`). The journal line
  `backdrop: stack (...)` lists `window_group` bottom to top with each window's type and size.
- The first fit after the map did nothing on the real session: mutter places the window after the map
  signal. The fit is repeated (idle, 50, 200, 500, 1500 ms, and on size or position changes) until the
  window is the monitor's rectangle; headless it is full size one second after the map.
- One page: the compositor can read the canvas at any moment. A run draws each frame off
  to the side and copies it in (about a millisecond), so a read that lands in the copy sees
  two whole pictures a frame apart, never the bare ground (it used to draw in place, ground
  first, and a read between the two showed the wallpaper with no shapes: the stutter). The
  copy can still show a seam; at 60 a second that is what the canvas's reserved second page
  is for.
- `-S 1` draws logical pixels on a 2x output and the GPU upscales; drop it in the
  extension's `FRAME_ARGS` for native pixels (four times the drawing).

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
