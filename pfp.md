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

## Second rotating ring

The avatar-only second green circle rotates continuously through 360 degrees
about the horizontal axis once per loop. It is face-on at 0/180 degrees and
exactly edge-on at 90/270. Camera z points toward the viewer:
`(R cos(a), R sin(a) cos(t), -R sin(a) sin(t))`, with `t = 2*pi*frame/period`.
Geometric quarter midpoint z<0 draws before the middle-space shapes, z>=0
after them. The outer frame draws last. Quarters remain monotonic in x at
edge-on, avoiding a self-retracing stroke; they have no separate identities.

Per Solomon's revision, R equals the outer green frame radius, and both rings
use exactly its colour, stroke width and alpha. There are no quarter shades,
markers or back-half dimming. The face-on circle exactly coincides with the
frame; the physical revolution still takes a full loop, but the uniform circle
has half-turn visual symmetry where foreground occlusion does not distinguish it.

Design note (unreviewed by Solomon): each circle/overlay pair is rasterized to
cropped byte-coverage masks. Static-circle and back-arc coverage combine by max;
front quarters combine by max separately. Their final union is max, not summed
alpha. There is no face-on cutoff, dimming, or angle-dependent fade.

To preserve foreground occlusion while avoiding double coverage, let
`f = alpha*front_coverage` and `u = alpha*max(back_union,front_coverage)`.
The back pass uses `(u-f)/(1-f)` before middle-space art, and the front pass uses
`f` after it. The total ring opacity is exactly `f+(1-f)*(u-f)/(1-f) = u`.
Thus these two ordered passes spend one union-coverage budget, rather than
independently blending two overlapping full strokes. With no intervening art,
the result equals one union blend to within one 8-bit code from intermediate
rounding. An opaque middle shape erases the back portion; only actual front
coverage can then overlay that shape. Static base circles are no longer drawn
independently in the avatar (the union includes them). Desktop calls are unchanged.

Coverage arrays and scratch canvases are per-frame allocations. The avatar API
now reports allocation/stroke failure to the exporter, which refuses and reports
a possibly partial output rather than silently dropping ring layers.

Tests include angles 0/pi plus or minus tiny angles and one animation frame at
each ring's own rate. They compare both ordered passes to a single max-union
reference (at most one byte of rounding error), enforce the single-opacity
maximum-darkening bound, and check depth occlusion, exact edge-on states, rigid
3D radius, signed rate identity and exact per-ring modulo closure.

## Inner rotating overlays

Solomon requested matching rotating overlays on all the inner circles as well.
The outer frame remains level 0; levels 1 through 5 use exactly their base
circle's radius, green, alpha and stroke width (including its one-pixel minimum
before the circle's 1.4 width factor). The same overlap-aware union coverage applies at every level, including
face-on and arbitrarily near-face-on geometry.

Design note (unreviewed by Solomon): signed revolutions per common GIF loop are
`+1, +2, +3, -4, +5, -6` from outermost to innermost after the middle-ring
inversion below. Integer rates preserve exact loop closure without new colours. All back arcs draw before middle-space art and all front arcs after.
Within each pass, rings retain the original inner-to-outer painter order; this
is explicit two-layer occlusion around the artwork, not a general 3D z-buffer.
Tests check rate identity, exact per-ring loop closure, continuous max-union coverage near face-on,
and depth occlusion for each signed rate/alpha.

## Audit follow-ups (deferred)

Audit passed the current rings and single-coverage compositor. Only its LOW
spacing cleanup is included before this commit. LOW item (1), reusable coverage
workspace to avoid per-frame allocations, and LOW item (2), additional tests,
remain follow-ups; neither changes the current rendering in this slice.

## Middle-ring inversion

Solomon requested reversing the visually middle ring. Design note (unreviewed
by Solomon): there are six circles, so no unique ordinal median. Select level 1,
the second circle from outside: at 256px its radius is 59.9px, nearest the middle
of the visible radial span (outer frame 122.3px, innermost 3.74375px; midpoint
63.021875px). This is the conspicuous half-size circle, not one of the tiny
ordinal-middle circles crowded near the centre. Its rate changes from -2 to +2
physical revolutions per loop. Every other ring's rate is unchanged, and all
rates remain integers. Tests assert the complete signed rate table and retain
per-ring loop closure, near-face-on coverage bounds and signed depth ordering.

## Optional four-depth axial mode

The committed `0ee2c11` avatar remains the default `-m rings`. New work is
selected explicitly with `-m layers`; it does not alter the desktop or the
original rings path. Usage:

```
./pfp -m rings -s 256 -n 120 -d 5 -o exports/original.gif
./pfp -m layers -s 256 -n 120 -d 5 -o exports/layers.gif
```

Each of four nested depths contains exactly one circle, triangle, square and
pentagon, with radii halving inward. Axes outside to inside are X (horizontal
fold), Z (in-plane), Y (vertical fold), Z (non-folding in-plane). No diagonal
axes are used. Solomon's timing refinement replaces the initially requested
rigid shared-group timing: each primitive is rigid, but the four shapes at a
depth rotate at distinct rates around that depth's shared axis.

Rows are depths outside to inside; columns are circle/triangle/square/pentagon.
All entries are physical whole revolutions per common loop:

| Depth/axis | Circle | Triangle | Square | Pentagon |
| --- | --- | --- | --- | --- |
| 1 / X | 1 | 2 | 3 | 4 |
| 2 / Z | 2 | 3 | 4 | 1 |
| 3 / Y | 3 | 4 | 1 | 2 |
| 4 / Z | 4 | 1 | 2 | 3 |

This cyclic Latin square uses each of the equally spaced speeds 1,2,3,4 once
per depth and once per shape across depths. Modulo frame sampling makes the
complete loop exactly reproducible. These are not exponential rates.

Design note (unreviewed by Solomon): the duplicate Z axis on the fourth depth
is forced by its non-folding constraint plus nonzero shape rates; it is not a
fourth spatial axis, and axes are not globally unique in this refined mode.
All rotations are about each depth's centre, with orthographic camera z toward
the viewer. The X and Y signs follow the existing camera convention. There is
no extra static outer circle, independent vertex spin, construction, dial or
vertex dots in layers mode: the four projected primitive groups are the art.

Back portions of folding X/Y primitives render before the non-folding Z planes,
then front portions render afterward. Polygon edges are split at their exact
z=0 crossing. Depths retain inner-to-outer painter priority within each pass,
and shapes retain circle/square/pentagon/triangle priority. This is the existing
explicit back/middle/front model, not a per-fragment 3D z-buffer between every
coloured intersection. Coplanar points have a deterministic front/middle tie.
Each shape's same-colour strokes merge by max coverage, and the established
single union-opacity budget prevents coincident back/front edges from darkening
twice. Different-colour crossings use painter priority, not colour union.

Design note (unreviewed by Solomon): projected polygon edges have max-union
round endpoints/joins, so even exactly edge-on or collapsed edges have finite,
continuous coverage without an angle/length cutoff. The existing AA palette
and per-depth alphas are retained. The finished avatar retains circular safety
padding. Allocations and stroke errors propagate as before.

A uniform circle rotating about Z is visually invariant: nominal rates 2 and 4
on depths 2 and 4 cannot be observed without adding markers. Those two circles
use the analytic circle rasterizer to avoid artificial AA phase shimmer. Folded
uniform circles also have half-turn visual symmetry; their physical rate is
still the table rate. No distinguishing colours or markers were introduced.

Tests assert Latin-square row and column uniqueness, expected axis transforms,
rigid 3D radius, every shape's exact mask loop, near-face-on single-coverage bounds,
X/Y depth occlusion, in-plane circle invariance, whole-frame mode closure and
CLI mode selection. Both modes decode in the GIF sheet; explicit/default rings
must have identical bytes. Original committed rings and desktop byte identity
are checked separately against the historical sources during this change.

## Layers review caveats and future work

Audit passed the optional layers mode without blockers. At S=16384, layers
peak memory is approximately 4 GiB before rasterizer temporaries. Coverage
workspace reused across frames is a future improvement; no workspace reuse
or other functional change is included in this review follow-up.

Test gaps remain: independent polygon-crossing and degenerate-pixel fixtures,
adjacent-angle continuity checks, and allocation-failure injection. Current
self-mask union references verify compositing arithmetic but are not an
independent proof of the depth-clipping implementation. The passing suites
do not close these gaps; retain them as explicit follow-ups.
