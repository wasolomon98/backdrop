# Scrim

Tiller is the input router (Grounds: control that cannot draw). Scrim is
this nested compositor (Stage: layered over the backdrop). The registers
are naming guidance, not binding law.

Proprietary. Workstream owned by Pkin, approved by Solomon. This program is a
client of whatever display is already running. It does not replace GNOME, and
nothing in this tree activates it on a session.

The core is ISO C99 (`-std=c99 -pedantic`), the garden rule for portable code.
A backend that must include wlroots or another C11 library is a separate
translation unit, built only when that backend is selected, and it is reached
through the C99 header below. This slice does not use wlroots. The host side
is libwayland-client (we are an xdg-shell client of GNOME). Our own server
side, when it exists, is libwayland-server. Both libraries are usable from C99.
Neither is linked in this slice, and no display is opened.

## What it is

sigl and prims turn draw requests into span-based ARGB8888 buffers. Programs
keep running on their own. Scrim holds one background layer (the
backdrop) and composites each client's frame into a panel above it. One input
path delivers events to the focused panel. Presenting that frame, and receiving
the host's input, is a backend. GNOME/Wayland-host, DRM/KMS, and X11 are each
one backend of the same core. Headless is the backend the tests use.

```
programs (independent)
    |  ARGB spans, via sigl / prims
    v
scrim
    panels, z-order, damage, composite, input routing
    |
    |  present(frame) / input events / buffer import
    v
backend:  wayland-host (nested, now) | drm/kms (garden box, later) | x11 | headless
```

Draws stay batched. Dispatch in the core is an X-macro switch, the same shape
prims uses for its command kinds, so a new blit or input kind is one list entry.

## Core

Backend-agnostic. It includes no Wayland, DRM, or X11 header.

- Surfaces. A client buffer is ARGB8888, stride in pixels, borrowed by the
  core until the caller replaces it. The core does not free it.
- The backdrop. One held layer the size of the output. It is not a panel.
  Its id is 0. It stays up for the life of the scene.
- Panels. A rectangle, a z (larger is nearer), and either a solid colour or a
  borrowed buffer. Slice 1 caps the scene at 8 panels.
- Z-order. The composite paints the backdrop, then panels from far to near.
  Equal z paints the lower id first.
- Damage. One rectangle. `comp_composite` writes only that rectangle and
  leaves every other destination pixel alone. A full-frame damage is the
  whole output. A second damage call replaces the first (one rect, not a
  region, in this slice).
- Composite. For each damaged row, copy the backdrop span, then each panel's
  intersection as a horizontal span. A solid panel is `prims_span_fill_opaque`.
  A buffer panel is a span copy of its pixels. Both go through one X-macro
  switch (`COMP_BLITS`). Clipping is to the output and to the damage rect.
- Input. The `tiller` package walks the panel stack. `comp_input` is that
  walk on the scene: motion hit-tests the topmost mapped panel and does not
  change focus; a button press focuses the hit, including the backdrop
  (id 0) when nothing is hit; a key goes to the focused panel. The same
  package delivers the event in the panel's local coordinates, sends focus
  enter and leave, and recurses into a panel that holds nested buffers.
  See Input.

Origin is the top left. Y grows down. Spans are half-open `[x0, x1)`.

## Backend interface

`scrim/include/comp_backend.h`, C99. A backend is a small struct of
function pointers plus the buffer it presents into:

- `present` copies one finished frame to the host (or, headless, into a
  caller buffer).
- `close` releases the backend's own resources and accepts a zeroed struct.
  It does not free the caller's frame.
- Buffer import is the same struct's destination today (a CPU pointer, stride,
  width, height). A later field will carry a dma-buf fd and modifier. The
  core does not know which.

The core calls `present` after `comp_composite`. It never calls a Wayland or
DRM function itself.

## Backends

| Backend | When | This slice |
| --- | --- | --- |
| headless | tests, PNG dumps | built and used |
| wayland-host | nested under GNOME, ordinary xdg-shell window | stub: `comp_backend_wayland_open` returns -1, `errno` `ENOTSUP`. It does not connect |
| drm/kms + libinput | the garden box, later | not built |
| x11 | only if a host has no Wayland | not built |

wlroots is not a backend of this slice. If a later backend cannot be written
against libwayland alone, that one file may be C11, and the Makefile must
build it only when that backend is selected.

### Wayland-host

`make host` builds `./comp_host`. `make test` does not. The binary is a
client of the current session (`wl_display_connect(NULL)`), one xdg-shell
toplevel, `wl_shm` buffers, XRGB8888. `--dmabuf` records the request and this
build still uses `wl_shm`; the dma-buf source is `sigl/gpu/egl_gbm.c`, not
linked here. Closing the window exits. Nothing in the test suite runs it.
`wl_pointer` and `wl_keyboard` are pushed into the tiller queue; see Input.

Solomon runs it by hand, from a terminal inside the GNOME session:

```
cd ~/code/backdrop/scrim
make host
./comp_host
```

`libwayland-dev` and `wayland-protocols` are required (xdg-shell and
xdg-decoration). The window is 480 by 270. The first frame is the full
scene plus the house grid. Later frames copy only the panel rectangle
into the shm pool and damage that rectangle. No modifier is required. Close
the window to stop. Do not start it from a unit, and do not point it at a
different seat. GNOME keeps compositing every other window.

### DRM/KMS, later

Same `present` and the same input structs. The backend opens a DRM device and
a libinput seat on the garden box, a separate Debian machine. Not this
machine, and not this slice. The seat side of that source is declared in
`tiller/include/tiller_libinput.h` and returns `ENOTSUP`.

## The grid

The preview and `./comp_host` use one grid. Marks are the cell-20 ruler and
they stay that size in pixels on every frame: stroke 1, arms 6, 5 and 3.
A small arm of 3 is not under three strokes, so the smalls are crosses.
The ink is `#969698`, blended at coverages 66, 56 and 41, which are the
construction alphas 0.26, 0.22 and 0.16. The scene ground is `#FAFAFA`.
Rank is 4:2:1 on the lattice: large where both indices are multiples of 4,
medium where both are multiples of 2, small on the rest.

Spacing is separate from the mark. At 960×540 it is 30. On another frame
the target is `30 * min(w/960, h/540)`. The legal steps are the divisors of
`gcd(w, h)`, the same ladder the cell picker walks, and the spacing is the
step nearest that target. A tie takes the wider step. The cell picker's
preference for a power of two is not applied here: it would pull the
480×270 preview from 15 down to 2. That preview lands on 15. A 1920×1080
frame lands on 60. If the nearest step is so small that a large arm and a
neighbouring small arm would meet, the next larger rung is used.
`comp_slice2_open` draws this.

The earlier styles stay on `comp_slice2_open_grid`: `-1` the arm-clamped
overlay, `0` the opaque ruler, `1` that ruler without small marks, `2` the
cell-10 construction blend.

## Buffer path

Now: `wl_shm`, CPU spans. The core's frame is ARGB8888. The wayland-host
backend copies each damaged span into a shared-memory pool and attaches that
`wl_buffer`. Headless present does the same copy into a caller buffer, with
no pool.

Later: dma-buf, no extra copy on the present path. sigl already has the
research notes and the code for a single-plane GBM buffer, with no display
connection of its own:

- `sigl/include/sigl_gpu.h`
- `sigl/gpu/egl_gbm.c`
- `sigl/test/gpu.c`

`export()` there returns a CLOEXEC dma-buf fd. A wayland-host backend would
import it through `linux-dmabuf` (`zwp_linux_dmabuf_v1`) and attach that
`wl_buffer`. The host samples the same memory. The core still speaks spans
when it composites on the CPU. A GPU composite is a later backend choice, not
a core change.

## The backdrop is the source

Settled (Solomon, this slice). The backdrop is the live sigl canvas, not a
copy kept beside it. GNOME, a Wayland host, and DRM are interpreters that
the same frame is served to. The core stores the canvas pointer and its
stride and reads those pixels when it composites. It does not snapshot them
into a second backdrop buffer.

The assembled frame is that result, read as-is:

- Preferred export: a GPU buffer handed off by dma-buf. When the window is
  fullscreen and the format and modifier match, the host can scan that buffer
  out directly. The handoff is the fd plus a fence (`sigl_gpu` already waits
  on `EGL_ANDROID_native_fence_sync` when the extension exists, else
  `EGL_KHR_fence_sync`, else `glFinish`). There is no body copy on this path.
- Fallback: `wl_shm` and `WL_SHM_FORMAT_XRGB8888`, which matches sigl's
  `0x00RRGGBB` (the top byte is reserved). A shm pool cannot alias the canvas,
  so this path copies the damaged spans into the pool. That copy is the
  fallback's cost. The host may then upload the pool to a texture.

Per frame, honestly:

| Step | dma-buf | wl_shm |
| --- | --- | --- |
| Read the backdrop | pointer and stride, no copy | same |
| Composite | damaged spans written into the export buffer | same |
| Handoff | attach the fd, signal the fence | copy those spans into the pool, attach the wl_buffer |
| Host | may scan out the same buffer | samples its copy |

The composite's own writes are the frame, not an extra copy of a snapshot.
Nesting still means the host composites that window onto the desktop, about
one frame later (we commit, then the host commits; about 16 ms at 60 Hz).
Nesting does not lock the session. The failure mode is a window that does
not appear.

## Focus and the host window

Settled as the default, and Solomon may revise it. Focus is click-to-focus:
a button press focuses the panel under the pointer, or the backdrop (id 0)
when the press hits no panel. Motion does not move focus. Keys go to the
focused panel. The host window is undecorated and plain: client-side
decorations when `zxdg_decoration_manager_v1` is present, and no title bar
drawn by us.

## Input

`tiller/` is its own package. Scrim calls it. A later control-routing
program can replace that package; a panel still receives one `tiller_event`,
in its own coordinates, through the same deliver function. Nothing in `tiller`
includes a Wayland, libinput, or DRM header. The header is the contract:
`tiller/include/tiller.h`. Kinds are an X-macro, `TILLER_KINDS`, the same shape as
`COMP_INPUTS`.

Events are host-agnostic.

- Motion, button, and axis. The pointer position is in the coordinate space
  the source used. After the walk it is the panel's: origin at the panel's
  top left. Axis value is a signed 24.8 fixed point, 256 per surface pixel,
  the `wl_fixed_t` the host already has. `discrete` is the click count, or 0.
- Key. The evdev keycode, press or release, and a modifier mask: Shift, Control,
  Alt, Logo. This slice tracks the mask from those eight keys. A repeat does
  not stick, and releasing one Shift leaves the other down. xkbcommon is not
  linked. The keymap file the host receives is closed and discarded.
- Focus enter and leave. The router sends these when a button press moves
  focus. A source may also send one, for the host window gaining or losing
  the keyboard. That does not change which panel is focused.

A source is a pull function on a fixed queue. Two of them:

- The GNOME window, now. `comp_host` binds `wl_seat` (version 7 or lower) and
  pushes `wl_pointer` and `wl_keyboard` into the queue. The loop pulls it.
  The source is named `gnome-host`. The queue does not allocate. If it fills,
  the newest event is dropped and one line is printed.
- The garden box, later. `tiller_libinput.h` is the seat source. The function
  returns -1 and `errno` is `ENOTSUP`. It does not open a device. libinput is
  not included. That source will call the same `tiller_seat` translators and
  the same pull. It is written beside DRM/KMS, on the box, not on this machine.

Routing walks scrim's panels from the top down. `tiller_dispatch`
uses an index from `tiller_order` and stops at the first hit. The index is
rebuilt when the stack changes, not inside the walk. `comp_route` copies the
scene's panels into stack arrays and sorts them on each call, because a
panel may have moved. That is eight rectangles, and it does not allocate.
The first mapped panel that contains the pointer takes the event, and the
walk stops. Equal z: the higher id is nearer, as in the composite.
Coordinates are then that panel's.
A panel that holds nested buffers sets `nest` to `tiller_nest` and `kids` to a
child stack in the panel's local coordinates. The hook runs the same walk.
The test covers one level. Without the hook the panel keeps the event.
If nothing is hit, the backdrop (id 0) receives it in output coordinates.

Focus is click-to-focus. A button press moves focus to the hit panel, or to
the backdrop when the press hits no panel. The route then sends focus leave
to the old id, focus enter to the new one, and then the button. A second
press on the same panel sends the button only. Motion, axis, and button
release do not move focus. A release is delivered to the panel under the
pointer, not to the focused panel. A key goes to the focused panel and is
not hit-tested. `comp_input` is these rules on the scene, reporting the id.
`comp_route` is the same call with the deliver function, so the host and a
test see the local event. The scene's own panels are a flat stack in this
slice. Nesting is on the `tiller_target`.

The route does not allocate per event. Targets, the order index, and the
queue are caller storage. `make -C tiller test` drives a synthetic stream
(hit-testing, z-order, local coordinates, click-to-focus, keys, one nested
level, the queue, the libinput stub) and prints the cost of one event
across 64 panels. It does not open a display.

The host window feeds the seat into that route. Solomon runs it by hand.
Buttons, keys, axes, and focus are printed. Motion is routed and not
printed. Closing the keymap fd is required; compiling it is not.

## Milestones

Each slice is one branch of work, with a check that does not need the next
slice.

1. Headless core. Backdrop plus one panel, composited through prims spans into
   a buffer, PNG, unit tests. Success: the panel pixel, the backdrop pixel,
   z-order, damage, and input routing match the tests; the process opens no
   display. Done.
2. Live canvas. `scene_draw_frame` plus the white-style `+` grid stay in the
   sigl canvas. The core borrows that pointer. One panel's buffer changes
   each step. Frame 0 damages the whole output; later frames damage the
   panel only. Success: the backdrop pointer is the canvas pixels, an
   undamaged pixel is identical across frames, and the panel mark moves.
   Done in this run. PNGs: `comp-slice2-f0.png`, `comp-slice2-f3.png`.
3. Wayland-host window. `make host`, `wl_shm`, undecorated xdg-shell, not
   run by the tests. Success: the binary links, and Solomon can run
   `./comp_host` by hand. The seat is wired through the tiller package; see
   Input.
4. Several panels. Add, raise, and damage more than one client. Success: the
   tests cover overlap, clipping at the frame edge, and a damage rect that
   does not touch the rest of the destination.
5. Clients. A small libwayland-server, private protocol, one `wl_shm` buffer
   per client. Success: a second process submits a frame and it appears in a
   panel. Still nested.
6. dma-buf present. Import the sigl GBM export. Success: present does not copy
   the frame body; a `wl_shm` fallback remains when the host has no
   `linux-dmabuf`.
7. Garden box. DRM/KMS plus libinput, same core. Success: the box shows the
   same scene with no GNOME underneath. Not this machine.

## This run

Slice 2, the host binary, and the tiller package. `comp_backend_wayland_open`
is still the stub the tests call, so a test cannot open a socket.
`comp_host` is the real client and is not executed here. The route tests
are synthetic and open no display. No wlroots. No DRM. No live activation.

## Settled

- The backdrop is the live sigl canvas. Backends are interpreters.
- Export the assembled frame as-is: dma-buf when the format and modifier
  match, `wl_shm` otherwise. Handoff cost is fences and, only on shm, a
  damaged-span copy.
- Click-to-focus. The route is the tiller package. Panels receive a
  `tiller_event` in local coordinates.
- The host window is undecorated and plain. Solomon may revise this.
- The default grid is the s30 house grid: cell-20 marks in pixels, spacing
  30 at 960×540, scaled on the gcd ladder for other frames.

## Still open

- Clients of our server: a private protocol, or ordinary xdg-shell clients
  that we place as panels?
- Damage: stay on one rectangle, or a region list, once clients are real?
- Alpha: a per-panel constant, or the alpha already stored in each pixel?
- On the garden box, does the DRM backend own the seat from boot, or run
  beside a getty until the picture is trusted?
- Keymap: stay on evdev codes and the four modifier bits, or compile the
  host keymap with xkbcommon once a panel needs keysyms?
