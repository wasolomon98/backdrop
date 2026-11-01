# HANDOFF — the direct route: backdrop -> shared canvas -> frame -> desktop window

Staged 2026-11-01 from a Cowork session. Built on the book line and run here: backdrop's
`make test` (232, was 199) and `make sanitize` green; frame compiled clean against
libwayland 1.22 and its sheet (14, was 8) green. What was NOT run is the extension on
GNOME — no shell here. That is yours; README "The direct route" says what to expect.

## The ceiling, and the fix

The wallpaper route pays, per frame: `backdrop` and `p6png` process starts, a PNG, a file
write, two `gsettings` round trips, and gnome-shell's reload (gdk-pixbuf decode, texture
upload, a one-second crossfade). The draw itself is about 7 ms here and 15 on the P16;
everything else is the ceiling. The fix is the one from the 2026-10-11 session: present
directly, through a window at the desktop layer, and let the canvas be the only thing
between the writer and the screen. On GNOME Wayland that window can only come from the
shell's side, so a small extension starts `frame` and marks its window desktop.

Per frame now: the draw, and one `wl_surface.attach` when seq moves. No file, no PNG, no
gsettings, no process.

## What changed

backdrop (`~/code/backdrop`)

    backdrop.c      -o HINT (a sigl surface: ppm:-, ppm:PATH, shm:, shm:PATH; default ppm:-)
                    -r RATE (1..240: keep going at RATE a second from -n FRAME)
                    -c COUNT (with -r: that many frames, then exit 0)
                    A run follows a canvas replaced under it by rename (frame does that when
                    the screen size differs), so frame and backdrop start in either order.
                    SIGINT/SIGTERM end a run after the frame in hand, exit 0.
                    One frame, no -r: byte-identical to before (checked: same sha256).
    test.sh         +33 lines: the refusals, three frames on a pipe, into a fresh canvas,
                    adopting one at its size, pixel identity shm vs ppm, SIGTERM, the rename.
    README.md       the two routes; "The direct route"; the program table.
    scene.h         one stale comment (the period was described at 3 a second).
    extension/backdrop@goetia.works/{metadata.json,extension.js}   NEW

spellbook (`~/code/spellbook`)

    spells/frame/main.c   -w: windowed (no fullscreen request; the shell sizes it)
                          -S SCALE: pin the buffer scale (1..8); -S 1 on a 2x output draws
                          logical pixels and the compositor upscales
    spells/frame/test.sh  the new usage; -S refusals (0, 9, x, 1.5, empty; no value)
    spells/frame/MANIFEST usage line

Nothing is committed to git in either repo; `git diff` is the review. Nothing pushed.

## Run

    cd ~/code/spellbook && make                 # bin/frame with -w and -S
    cd ~/code/backdrop  && make test            # 232 green
    mkdir -p ~/.local/share/gnome-shell/extensions
    ln -s ~/code/backdrop/extension/backdrop@goetia.works ~/.local/share/gnome-shell/extensions/
    # log out and in (Wayland loads extensions at login)
    gnome-extensions enable backdrop@goetia.works
    # nothing more: the extension starts the writer (~/.config/backdrop/app swaps the command)
    ./backdrop -r 30 -o shm:                    # by hand: Ctrl-C stops; the last frame stays on screen

Without the extension, `frame -w -S 1 &` then `./backdrop -r 30 -o shm:` shows the same
thing in an undecorated window — the way to see it work before the login round trip.

## If it does not

- `journalctl --user -b | grep backdrop` has the extension's complaints: frame not built,
  or a mutter with neither `make_desktop` nor `Meta.Window.set_type`. (GNOME 50 has no
  `make_desktop`; the extension uses `set_type(DESKTOP)` there, and sticks the window to all
  workspaces.) The latter means the fallback the wallpaperengine
  prototype used (a Clutter.Clone of frame's window actor in `Main.layoutManager
  ._backgroundGroup`, the window minimized) — but a minimized window gets no frame
  callbacks, so frame would stop presenting; it would need a `-t` that ticks on its own
  clock. Not written; ask if the journal says so.
- The picture is behind the desktop icons but not the windows: the `frame` actor lives in
  `_backgroundGroup` (journal: `moved the frame window actor into the background group`; `stack (...)`
  lines show the order). Behind nothing: the extension did not claim the window; `-v` on
  frame in `FRAME_ARGS` narrates its configures in the journal.
- Tearing at 30: lower the rate or cache the ground (half the draw); at 60 it is the
  two-page protocol's turn (the header fields are reserved; frame's canvas_setup comment
  says what it would do).
