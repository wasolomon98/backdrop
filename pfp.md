# Offline Scry profile GIF

## Design note (unreviewed by Solomon)

`pfp` lives beside the backdrop rather than inside sigl: it reuses `scene.c`
(the source of the actual wallpaper artwork), without making sigl depend on a
scene. Its GIF encoder is private to this first caller. Nothing is installed,
no subprocesses are spawned, and no Wayland, GNOME, shared canvas or display is
opened. The normal desktop `scene_draw_frame` path is unchanged.

The avatar variant keeps the original six nested green circles, dark triangles, blue
squares, red pentagons, interior construction lines and vertex dots, using seed zero.
Per Solomon's circular-frame request, the tangent construction squares, long axes and
exterior dial are omitted from the avatar only. The rotating blue square remains one of
the interior shapes. The outermost green circle is now the avatar frame rather than a
circle squeezed inside an enclosing square. Every radius is fixed. Triangle/pentagon and
square counter-rotate, with alternate nested levels reversed, exactly like the backdrop.
One loop is a complete symmetry period (not necessarily a physical 360-degree turn of
every polygon). Frames are sampled at `i/N`, `0 <= i < N`; no repeated end frame creates
a pause. The existing backdrop already has no breathing pulse.

A square, heap-owned sigl canvas is the buffer. Its stride is honored by the encoder.
The outer green frame is inset four pixels plus one pixel of coverage margin from the
inscribed circle, allowing for half its stroke width. Polygon vertices and dots are
inset from that frame by their maximum stroke/dot extent plus one pixel. The final
safety mask leaves pixels outside the padded circle as paper. Corners are opaque
Graphite paper, not transparent; Discord's circular crop is safe. Small sizes sacrifice
fine detail. The fitting and stroke-weight choices are provisional. Enlarging the
interior artwork after removing the tangent square makes the 256px version more legible.
The existing AA rendering and palette are retained: no supersampling or new palette is
needed for this slice; that remains a possible follow-up.

## Build and use

```
make pfp
mkdir -p exports
./pfp -s 256 -n 120 -d 5 -o exports/scry-pfp-256.gif
./pfp -s 512 -n 120 -d 5 -o exports/scry-pfp-512.gif
```

`-s`: square side, 16..16384 (default 128). `-n`: frames, 1..10000
(default 120). `-d`: delay in GIF centiseconds, 1..65535 (default 5).
`-o` is required: creates or overwrites the named file; its directory must
already exist. Default timing is 120 frames x 50 ms = 6 seconds, looping forever.
One frame gives a still. No stdout on success; errors on stderr, exit 1.
Arguments are strict decimal integers. `-h`/`--help` prints usage, exit 0.

Larger sizes/frame counts cost proportionally more CPU, output and time; the
tool holds only one frame, not the entire animation. A failed write is reported
but may leave a partial output. Export to a new path if an old file matters.
There is no automatic size-budget enforcement or Discord account integration;
whether Discord animates the upload depends on the account's capabilities.

The GIF89a writer uses an infinite NETSCAPE2.0 loop extension, full opaque
frames with disposal 1, and a deterministic 256-entry global palette (a 6x6x6
RGB cube plus a 40-step gray ramp ending in exact Graphite paper). Colors are
quantized without temporal dithering. LZW uses nine-bit dictionary codes,
clearing at next-code 510, safely before ten-bit growth. This is compressed LZW,
not raw literals, but intentionally trades ratio for simplicity. No runtime
codec dependencies: libc, libm, sigl only. Pillow is test-only.

## Tests

`make test` includes `make pfp-test`, which runs CLI refusals, deterministic repeated
export, full Pillow decode, frame count, per-frame delay, infinite-loop metadata,
motion, safe-circle pixels, continuous green frame samples around the circle, seam-step
comparison and a 17px odd-stride single-frame export. `make test` also checks exact
frame-zero/period equality for the avatar API, and the scene's existing fixed-radius/no-
breathing geometric properties. Tests clear DISPLAY and WAYLAND_DISPLAY. They are
buffer/decoder tests, not Discord upload or real-compositor tests. Sample files in /tmp
are disposable review artifacts requested for this task, not the default export
location.

`make pfp-sanitize-test` compiles the exporter, scene and sigl sources together
under ASan/UBSan and reruns the GIF sheet without replacing ordinary binaries.
The bitstream latches write errors and aborts the current frame immediately;
close-time errors are also reported. Synthetic LZW vectors remain follow-up work.
