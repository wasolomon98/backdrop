# backdrop

An animated desktop background: the sacred-geometry wallpaper (a circle with a
triangle, a square and a pentagon inscribed in it, six levels deep) redrawn in
code with sigl, with the shapes slowly turning and breathing against each other.
Each frame is a pure function of the seed and the frame number.

Local only. It is not installed, starts nothing at login, and never writes the
original wallpaper file.

## Start it

    cd ~/code/backdrop
    make                       # builds backdrop and p6png (and sigl, if needed)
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
`restore/original.settings`, which was recorded before anything was changed:

    picture-uri 'file:///home/jp7r/.config/background'
    picture-uri-dark 'file:///home/jp7r/.config/background'
    picture-options 'zoom'

The file those point at, `~/.config/background` (a 3840x2400 PNG), is never
written; `restore/original.sha256` holds its checksum, so `sha256sum
~/.config/background` proves it. The driver never changes `picture-options`.

## The programs

| Program | What it is |
| --- | --- |
| `backdrop [-S SEED] [-n FRAME] [-p PERIOD] [-s WxH]` | a source: one frame as a binary PPM (P6) on stdout. Default 1920x1200, frame 0, seed 0, loop of 1200 frames |
| `p6png [-z LEVEL]` | a filter: P6 on stdin to PNG on stdout (GNOME reads PNG, not PPM). Level 0, the default, is stored uncompressed: cheapest to write |
| `backdrop.sh` | the driver, in sh: `run`, `once`, `stop`, `restore` (see its header) |

`backdrop -n 300 | p6png > frame.png` is how to look at a frame.

## How the animation works

Frame `n` of a loop of `P` frames is the position `n mod P` in it. The triangle
and pentagon turn one way and the square the other, odd levels reversed, deeper
levels faster; every shape also breathes by 3 percent at its own rate, the
breath running inward level by level; the dial ring turns. Every rate is a whole
number of symmetry steps or breaths per loop, so the loop closes without a seam.
At 1 frame a second the 1200-frame loop takes 20 minutes; the outer triangle
turns 120 degrees in it, the innermost shapes 720.

The seed gives each shape its own starting turn and breath. Seed 0, frame 0 is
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

## Where it lives, and why

A new project, not part of athanor, sigl or Scry, so that no open decision
(Q78: athanor's own renderer or Scry's; Q79: who owns Scry) is settled by where
this code sits. It reads nothing from athanor. If Scry starts, `scene.c` is a
candidate to move there; `aa.[ch]` (antialiased lines, circles and dots on a sigl
canvas) is a candidate for sigl, which draws only 1-pixel opaque shapes, once a
second program wants it (STYLE M12). Nothing is moved until one does.

## Building and testing

`make test` builds, runs each module's test block (`aa`, `scene`) and then the
sheet `test.sh` (the programs and the driver, against a fake gsettings: the sheet
never touches the real desktop). `make sanitize` runs all of it again under
ASan and UBSan. Needs a C99 compiler, GNU make, zlib (for `p6png`) and sigl at
`../sigl`. The driver needs GNU date and `gsettings`.
