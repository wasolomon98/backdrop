# HANDOFF — the direct route: backdrop -> shared canvas -> frame -> desktop window

Staged 2026-11-01 from a Cowork session; checked 2026-11-02. On the book line: backdrop's
`make test` is 241 green plus the scene test, and frame's sheet is 20 green (the spellbook's
`make test` passes whole). The extension was run in a private headless gnome-shell
(`extension/headless-test/run.sh`, also with DISABLE_TEST=1 and FRAME_KILL=1); the real
session is Solomon's check. README "The direct route" says what to expect.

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

    spells/frame/main.c   -w: windowed, no input (no fullscreen request, the shell places it;
                          an empty input region, so clicks fall through)
                          -S SCALE: pin the buffer scale (1..8); -S 1 on a 2x output draws
                          logical pixels and the compositor upscales
    spells/frame/test.sh  the new usage; -S refusals (0, 9, x, 1.5, empty; no value)
    spells/frame/MANIFEST usage line

Committed locally in both repos, one change per commit; nothing is pushed anywhere.

## Run

    cd ~/code/spellbook && make                 # bin/frame with -w and -S
    cd ~/code/backdrop  && make test            # 241 green
    mkdir -p ~/.local/share/gnome-shell/extensions
    ln -s ~/code/backdrop/extension/backdrop@goetia.works ~/.local/share/gnome-shell/extensions/
    # log out and in (Wayland loads extensions at login)
    gnome-extensions enable backdrop@goetia.works
    systemctl --user enable --now ~/code/backdrop/systemd/backdrop.service   # the writer, at login
    # or by hand: Ctrl-C stops; the last frame stays on screen
    ./backdrop -r 30 -o shm:

Without the extension, `frame -w -S 1 &` then `./backdrop -r 30 -o shm:` shows the same
thing in an undecorated window — the way to see it work before the login round trip.

## If it does not

- `journalctl --user -b | grep backdrop`: an error names the missing piece of mutter (how a
  client is spawned, how a window is typed, the background group); the "shown" line (info:
  it is said before the resize) and the "size changed" line show the rectangle the window got
  against the monitor's, and only a "size changed" mismatch is an error. No operation is
  retried: a wrong line is the finding. A frame that fails is started again by the extension,
  its custodian, after 1, 2 and 4 seconds and then left down, each time said in the journal
  (Solomon's ruling of Nov 1: an externally supervised restart of a failed process is right
  when the caller does it; an internal re-attempt is not); a clean exit stays down.
- The picture is behind the windows but freezes when fully covered: frame stopped getting
  frame callbacks, which would mean a mapped clone no longer keeps its source un-obscured in
  this mutter. The harness (`extension/headless-test/run.sh`) shows the canvas seq moving
  (the writer) but not whether frame attached; `frame -v` in `FRAME_ARGS` narrates configures,
  and `WAYLAND_DEBUG=1` on frame narrates every attach.
- Tearing at 30: the off-screen copy makes it a seam between two whole frames, a millisecond
  wide; at 60 it is the two-page protocol's turn (the header fields are reserved; frame's
  canvas_setup comment says what it would do).

## 2026-11-01, later: the extension rewritten to the pattern

Pkin's first extension worked on the real session by fighting mutter: the window actor
reparented into the background group and re-raised on every restack, five refit timers after
the map, twelve stack dumps to the journal, and a writer supervisor reading
`~/.config/backdrop/app`. The rewrite keeps what it found (GNOME 50 has `set_type`, not
`make_desktop`; DING is a desktop-type window that lowers itself) and replaces each bandage
with the mechanism GNOME uses for the job: the type is set at window-created, before
placement (no refits); the picture is a Clutter.Clone in the background group (no restack
to answer); input is an empty wl_surface region (protocol, not reactivity); the writer is a
systemd user unit (`systemd/backdrop.service`), which is the statement that it starts at
login; a failed frame is restarted by the extension with systemd's policy (on failure,
bounded, never on a clean exit). The harness starts the writer itself and FRAME_KILL expects
one restart. Run the harness, then the real session; a clean start logs three lines
(started, shown, size changed).

## 2026-11-02: guardrails and the lock screen

The writer runs with limits that live outside the repo, in a systemd drop-in
(`~/.config/systemd/user/backdrop.service.d/limits.conf`), so the unit here is unchanged:

    -r 8 (the unit says 15)   CPUQuota=15%   Nice=10   MemoryMax=128M
    CPUSchedulingPolicy=batch

They were added after a rare slowdown that stopped when backdrop was halted; no memory
grew (the writer held about 21 MB), so the suspect is the full-canvas upload and double
composite in gnome-shell, which the limits do not reduce. To remove them: delete that file,
then `systemctl --user daemon-reload && systemctl --user restart backdrop`.

Locking the screen disables the extension (its metadata has no `session-modes`), so `frame`
is stopped by `disable()`. The writer is a separate unit and keeps drawing into the canvas
while locked. Unlocking enables the extension and starts `frame` again.
