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

## Optional four-depth per-shape mode

The original `0ee2c11` avatar remains the default `-m rings`, unchanged. The
optional `-m layers` baseline is retained in local commit `ceefbaa`; the slower,
shuffled revision described here is new work on top and awaits review.

```
./pfp -m rings -s 256 -n 120 -d 5 -o exports/original.gif
./pfp -m layers -s 256 -n 240 -d 5 -o exports/layers.gif
```

Layers defaults to 240 frames at 5 centiseconds, a 12-second common loop: the
duration doubles relative to the prior 120-frame/6-second sample. The shuffled
per-shape rates differ from `ceefbaa`. Half-speed phase equivalence compares
120 versus 240 frames using the SAME new tables, not per-shape equality to the
old tables. Rings still defaults to 120 frames/6 seconds. Explicit `-n` and `-d`
remain available in either mode; the mode default applies only if `-n` is absent.

Each of four nested depths contains one circle, triangle, square and pentagon,
with radii halving inward. Each primitive remains rigid; the four shapes do not
share a common rotation phase. All turns are equally spaced speeds 1,2,3,4,
shuffled in the requested noncyclic balanced Latin square, not exponential:

| Depth (outside to inside) | Circle | Triangle | Square | Pentagon |
| --- | --- | --- | --- | --- |
| 1 | 4 | 3 | 2 | 1 |
| 2 | 2 | 1 | 4 | 3 |
| 3 | 1 | 4 | 3 | 2 |
| 4 | 3 | 2 | 1 | 4 |

Every speed occurs once per row and per column. Each shape therefore uses all
four speeds across the depths, without duplicate nominal speeds within a depth.
Modulo frame sampling preserves exact closure at the full 240-frame period.

Design note (unreviewed by Solomon): shuffle axes per shape using the following
balanced Latin category square. X is horizontal folding, Y vertical folding,
Z in-plane spin, and N the non-folding Z category. N is physically Z, not a fourth
spatial axis. There are only three physical axes; no diagonal axes are used.

| Depth | Circle | Triangle | Square | Pentagon |
| --- | --- | --- | --- | --- |
| 1 | Z | Y | X | N |
| 2 | X | N | Z | Y |
| 3 | Y | X | N | Z |
| 4 | N | Z | Y | X |

This preserves the requested outer-circle Z and outer-triangle Y. Each category
occurs once per row and column. The earlier desire for an entirely non-folding
innermost depth is incompatible with a Latin row containing X and Y. The explicit
tradeoff is to preserve non-folding circle and triangle there, while square and
pentagon fold about Y and X. Full per-cell balance takes priority in this revision;
this is not a claim that axes are unique globally or that all inner shapes remain
non-folding.

Rotations use orthographic camera z toward the viewer about each depth's centre.
There is no extra static outer circle, construction, dial or vertex dots in layers
mode. Back portions of folding cells render first, all Z/N cells in the middle,
then front portions of folding cells. Polygon edges split at exact z=0 crossings.
Within each pass, depths retain inner-to-outer painter priority, then shapes use
circle/square/pentagon/triangle priority. This is an explicit back/middle/front
model, not a general per-fragment z-buffer between every coloured intersection.

Each primitive's same-colour strokes merge by max coverage. The established
single union-opacity budget prevents coincident back/front edges from darkening
twice. Different-colour crossings retain painter priority. Design note (unreviewed
by Solomon): max-union round polygon endpoints/joins keep collapsed edges finite
and continuous without an angle/length cutoff. Palette, alphas and circular safe
padding are retained; allocation and stroke errors propagate to the CLI.

Uniform Z/N circles have no observable rotation: nominal outer-circle speed 4
and innermost-circle speed 3 cannot be seen without adding markers. They retain
analytic circle rasterization to avoid artificial AA shimmer. The X/Y circles
have half-turn visual symmetry. Their physical turn counts are still the table
values; no new colours or markers were added to force visual distinction.

Tests verify both speed and category Latin-square row/column uniqueness, the
actual per-shape axes, expected transforms, rigid 3D radius, exact mask and frame
closure, near-face-on union-coverage bounds, signed depth occlusion and in-plane
circle invariance. CLI tests check both-mode decoding, unchanged default/explicit
rings bytes, and 240-frame versus 120-frame mode defaults. Historical-source
comparisons separately verify original rings and desktop byte identity.

## Layers review caveats and future work

Audit passed the optional layers baseline `ceefbaa` without blockers; the
subsequent slower per-cell shuffle remains pending review. At S=16384, layers
peak memory is approximately 4 GiB before rasterizer temporaries. Coverage
workspace reused across frames is a future improvement; no workspace reuse
or other functional change is included in this review follow-up.

Test gaps remain: independent polygon-crossing and degenerate-pixel fixtures,
adjacent-angle continuity checks, and allocation-failure injection. Current
self-mask union references verify compositing arithmetic but are not an
independent proof of the depth-clipping implementation. The passing suites
do not close these gaps; retain them as explicit follow-ups.

## Optional phase choreography

Design note (unreviewed by Solomon). `-m layers` stays the approved baseline.
`-m phases` is an optional pose from an offline search in `choreograph`. It
keeps the same radii, stroke weights, colours, rates, axes, 240-frame loop and
back/middle/front single-coverage compositing. It does not replace layers, and
it does not change rings or the desktop.

The search does not simulate bodies or test 3D collision. It scores painted
stroke overlap. For each sample, each cell's union coverage is rasterized with
the same masks the avatar uses. E is the sum over cell pairs of
`weight * sum(min(coverage)) / 255`. The weight is 4 for two cells at the same
depth, 2 for neighboring depths, and 1 otherwise. The score of a grid is
`sum E(i)^2 + sum E(i)*E(next)`, with the last sample neighboring the first.
A lower score means less piled, less persistent overlap. It is not a promise
that strokes never cross.

Some crossings cannot be removed by a phase. An in-plane polygon stays
inscribed in its circle, so its vertices meet that circle on every frame.
A folding cell still passes through edge-on and its stroke crosses the
interior. Uniform Z and N circles have no visible spin, so their phase is
fixed at zero. There is no universal constant that avoids coincidence, and
none is claimed.

`./choreograph` is deterministic. Seed `20261108`, lattice 12, two passes,
two starts (all-zero, then a seeded stagger), 20 visible knobs. Folding
polygons also get an in-plane orient before the fold; that second phase is
part of this search, not a new axis. The search grid is 60 frames of the
240-frame loop at 128 px. Finalists are then scored on a disjoint 120-frame
grid at 192 px and, separately, on all 240 frames at 256 px. A candidate is
kept only when both of those grids beat the zero-phase baseline by more than
0.5 percent. The denser grids are not the ones that chose the steps.

Measured on this machine, one run, `cpu_s 57.222` (about 57.2 seconds of CPU).
Search evaluations: 960 pose scores. Dense evaluations: 3. Confirm evaluations: 3.
The zero-start descent won the 192 px grid and also won the 256 px grid. The
stagger start scored slightly better on the coarse search grid and worse on
both holdouts, so it was not adopted.

| Grid | Baseline score | Candidate score | Baseline mass | Candidate mass |
| --- | --- | --- | --- | --- |
| search 128 px, 60 frames | 188371360.65285656 | 171601268.92336792 | 74900.4156862745 | 71572.690196078416 |
| dense 192 px, 120 frames | 396629488.56685877 | 352427555.45883882 | 153430.27450980389 | 145121.35294117648 |
| confirm 256 px, 240 frames | 792002866.16716635 | 714664297.21862376 | 306518.57254901924 | 292184.64705882355 |

That is 8.9027 percent lower on the search score, 11.1444 percent lower on the
dense score, and 9.7649 percent lower on the full 256 px loop. Overlap mass on
that full loop is 4.6764 percent lower. Scores from different grids are not
comparable with each other. Rates and axes are untouched, so the Latin
row/column uniqueness stands and no speed is repeated.

Depth-major twelfths of a turn, then circle, triangle, square, pentagon.
Fold phase (the existing angle): `0 3 9 6 / 0 0 0 11 / 0 9 1 10 / 0 11 0 0`.
In-plane orient, used only by folding polygons: `0 2 2 0 / 0 0 0 7 / 0 1 0 0 / 0 0 1 11`.
`./choreograph` reprints this report. `./pfp -m phases -s 256 -n 240 -d 5 -o
/tmp/scry-pfp-256-tuned.gif` draws the candidate. `-m layers` remains the
baseline those numbers were measured against.

## Optional motif timing

Design note (unreviewed by Solomon). Solomon asked for recognizable geometric
motifs with a real dwell, then cleaner passes between them. `-m motifs` is
that optional pose. `-m layers` and `-m phases` are unchanged comparison poses.
Nothing here is merged to the desktop.

### What the fixed geometry cannot do

Every shape is concentric. Radii halve: 1, 1/2, 1/4, 1/8. There is one circle,
one triangle, one square and one pentagon at each depth. Phase and in-plane
orient are the only free timing. No shape is translated, and no new edge is drawn.

- A vesica needs two equal circles whose centres are one radius apart. These
  centres coincide and no two circles share a radius, so a vesica is impossible.
- A hexagram needs two equal triangles. The only folding triangles are depths
  0 and 2, circumradius ratio 4. The inner one sits inside the outer inradius
  (`R/4 < R/2`), so the edges never meet. Opposing apexes are a nested pair,
  not a hexagram.
- An eight-pointed star needs two equal squares. The folding squares are depths
  0 and 3, ratio 8, and the inner square is inside the outer inradius. A 45°
  offset is a nested diamond, not an octagram.
- A pentagram is the diagonals of a pentagon. Layers draws the outline only.
  The radius ratio is 2, not the golden ratio (about 1.618), and the pentagram's
  inner pentagon is about 0.382 of the outer circumradius, not 1/2 or 1/8.
  A 36° nested pair is not a pentagram and not a golden-ratio figure.

### What was searched

`./choreograph --objective motif` keeps the overlap search available as the
default. The motif objective, unreviewed, is lexicographic:

1. On the even frames of the 240-frame loop, maximize the sum of four open-pose
   qualities. A folding polygon counts as open only while every vertex stays
   near its circumradius. Nested pairs score the half-step (60°, 45°, 36°).
   The outer triangle and square score minimum vertex separation, saturating
   at 12°. Quality is multiplied by the fourth power of each fold's `|cos|`,
   so the credit sits on the face-on dwell and dies when a shape is edge-on.
2. Then one refinement pass may change a phase only when that even-frame sum
   stays at least 98% of the motif result and the painted overlap that falls
   outside those open poses goes down. Overlap is the same weighted
   min-coverage mass as the phase search.

A mirrored face-on later in the same turn does not have to repeat the pointing,
so a pair may dwell once per loop. The loop brings it back. A run shorter than
6 frames above quality 0.5 is not accepted. Odd frames are held out of the
search. Adoption required the odd-frame motif sum to beat both the zero pose
and the phase pose by more than 0.08, and each of the three nested terms to
hold a run of at least 6 frames with mean quality at least 0.025 on all 240
frames. Overlap is reported beside that, including when it competes.

Measured on this machine, seed `20261109`, lattice 120, two passes, two starts.
Motif evaluations: 9600. Refinement evaluations: 2380. `cpu_s 42.015`.
Confirm raster: 160 px, all 240 frames.

| Pose | Odd-frame motif sum | Confirm overlap mass | Overlap outside open poses |
| --- | --- | --- | --- |
| layers baseline | 0.10193062119133761 | 302763.2156862744 | 285556.41512718447 |
| phases | 0.10646441395414277 | 290996.8156862742 | 263925.85720122611 |
| motifs | 0.37448984659690709 | 292479.11764705903 | 192435.07879710922 |

The motif sum is 3.67 times the baseline and 3.52 times the phase pose.
Total overlap mass is 3.397% below the baseline and 0.509% above the phase
pose, so the overlap-only pose remains the cleaner of the two tuned poses.
Overlap outside the open motifs is 32.610% below the baseline. The coincidence
score (`sum E^2 + sum E·E(next)`) is 771541256.79867709, 708833938.43249524
and 720483798.14983451 for baseline, phases and motifs. Goals compete: motifs
are much stronger here, and the phase pose still wins raw overlap.

| Moment | Frame | Time | What is actually there |
| --- | --- | --- | --- |
| outer triangle and square | 12 | 0.60 s | Same circle, both open (face 0.988 and 0.966). Minimum vertex gap 14.82°. Six edge crossings. Not a named star. |
| nested pentagons | 21 | 1.05 s | Depths 1 and 3, radii 1/2 and 1/8, offset 36°. Quality 0.966. Contained, zero crossings. Two runs, longest 9 frames (0.45 s). |
| nested triangles | 47 | 2.35 s | Depths 0 and 2, radii 1 and 1/4, opposing apexes at 60°. Quality 0.818. Contained, zero crossings. One run of 7 frames (0.35 s) per loop. |
| nested squares | 77 | 3.85 s | Depths 0 and 3, radii 1 and 1/8, offset 45°. Quality 0.999. Contained, zero crossings. Two runs, longest 20 frames (1.0 s). |

`./pfp -m motifs -s 256 -n 240 -d 5 -o /tmp/scry-pfp-256-motifs.gif` draws it.
Frame 160 (8.00 s) is a gap where all four qualities are about 0. The phase
candidate is still `./pfp -m phases`.

## Rings on white, and an optional depth pass

The kept avatar is `-m rings`: six circles folding about X, rates
`+1 +2 +3 -4 +5 -6`, level 1 reversed. That path still paints the house
offwhite `0xFAFAFA`. `-g white` is only for that mode and fills `#FFFFFF`
before the same strokes, so coverage blends onto white. It does not change
layers, phases, motifs, or the desktop.

`-m depth` is a separate picture on white. Radii, polygon turns and the six
ring rates stay the rings values. Level 0 keeps its stroke. Inner levels use
scales 0.90, 0.76, 0.62, 0.50, 0.40 and alphas 0.72, 0.52, 0.36, 0.24, 0.16,
the same alpha on the front and back of each ring. Six static grey lines,
0.55 to 0.85 px at alpha 0.22, run from an open centre to just inside the
outer ring, 30 degrees off the axes. They are a reading aid, not a camera
and not a claim about which way the cone points. Design note, unreviewed.
Default timing matches rings: 120 frames at 5 centiseconds.
The depth GIF uses its own palette: a coarse 4-level cube plus ramps from
white to each ink and to grey. The shared 6x6x6 cube maps a pale green
fringe to a grey step or to white, which opens gaps in a line the
full-color raster still draws continuously. Other modes keep that cube.
A 2x supersample fed through the old cube made the inner gaps worse,
because it diluted the stroke. Raising the thin strokes to a 1.05 px
floor did not close the remaining gaps. The innermost ring stays about
0.55 px at alpha 0.16. At a 64 px avatar that is about 0.07 px and
cannot stay a continuous outline.

## Optional squares

`-m squares` keeps the depth radii, circle folds about X, and the other
polygons' in-plane turns. The ground is exact `#FFFFFF`, and the GIF ramps
run from that white to each ink so the fringe does not open gaps. A Discord
Nitro frame can draw its own green ring around the avatar; that ring is not
part of this picture.

Squares are the exception to the in-plane turns. Each depth keeps a fixed
outline and adds a copy that folds about the vertical axis, left and right.
Even depths sit as a diamond (vertex up). Odd depths sit upright (side up).
That 45-degree change is which way the square is drawn, not a fold about a
diagonal. Fold counts per loop are -1, +2, -3, +4, -5, +6. The fixed outline
is drawn at 0.34 of that level's alpha, under the pentagon and triangle.
When the copy is face-on the two blends meet and the blue is a little
stronger than the copy alone. Front and back of the copy share one alpha.

A 512 file shown at 32 px is scaled 16:1, and the same file at about 100 px
(the enlarged profile view) is scaled about 5:1. One hairline cannot survive
both. Stroke floors on a 512 master, scaled with the canvas, are 14, 10, 8,
6, 5, 3.5 px from the outside in, and never more than 0.42 of that level's
radius. Alphas are 0.95, 0.82, 0.68, 0.56, 0.46, 0.38. The outer ring is the
part meant to stay a ring at 32 and 40. Inner levels stay nearer a 1 px line
at a 100 px profile, so the larger view keeps the nested wheel. Drawing the
same mode directly at 32 or 40 is not the same pixels as scaling the 512
file down. The GIF palette's first entry is `#FFFFFF` exactly. Design note,
unreviewed. Default
timing is the rings loop, 120 frames at 5 centiseconds.

`-m squares-legible` is a separate comparison, not a replacement. It keeps
three depths instead of six, drops the guide lines, construction, and vertex
dots, and drops the triangle and pentagon on the innermost of those three.
Floors are 20, 13, 9 px at 512. Alphas are 0.98, 0.86, 0.72. The fixed
square is 0.48 of the level alpha. It is heavier at 32 px and still has the
outer wheel when opened near 100 px. Same ground, folds, orientations, and
loop.

## Optional heart

`-m heart` starts from that three-circle picture and changes four things.
The moving squares on the outer two depths are gone. Only the innermost
square folds, one turn per loop, about the vertical axis, opposite the outer
circle. Quiet fixed squares remain on all three depths, at 0.40 of the level
alpha. Circle strokes at a 512 master are 9, 6.5 and 5 px. Polygon strokes
are 6, 4.5 and 4 px. The figure is pulled in so those strokes end inside the
circular crop.

The crop is a disc of radius `width/2 - 4`. On the legible picture the outer
square's vertex sits near radius 247 and the 20 px stroke reaches about 257,
five pixels past the crop, so the corners are erased after they are drawn.
The mask box is large enough; it is clamped to the canvas, not to that disc.
Deleting the moving outer squares does not move that crop. The heart picture
fits the strokes inside it instead.

The loop stays 120 frames at 5 centiseconds, 6 seconds, the same angular
speed. One full turn already brings every circle back to the same angle.
A second turn would pass through the same flat pose and would not close the
picture any better. The seam on the legible file is that flat pose. At frame
0 every sample has depth 0 and the old rule paints the whole ring in front.
Frame 119, one step before the repeat, still has one half in front and the
other half behind the polygons. A whole-picture average of those two frames
looks like ordinary motion (about the same size as the step from frame 0 to
frame 1). The upper and lower thirds do not: on the legible file the lower
third jumps about twice as hard as the upper third across the repeat. Along
the inner circle the missing green is other ink, red, blue or dark, not
white, so that break is coverage by the shapes, not the GIF palette opening
holes. Heart keeps the half that was already in front when the ring arrives
at the flat pose, so frame 119 and frame 0 show the same half. The swap is
the next step, when the ring actually leaves the plane. Design note,
unreviewed. The back of a folded circle is still the round outline, and
shapes in front of it still cover it. Thinning the strokes makes those
crossings smaller. It does not remove them.

## Optional heart-z

`-m heart-z` is the heart picture with the outer two squares turning in the
picture plane. It does not replace `-m heart`. Level 0 starts as a diamond
and turns one square-step per loop, the opposite way from the triangle.
Level 1 starts upright and turns the other way, two square-steps per loop.
Those are the rates already used for squares in the avatar. The innermost
square still folds once per loop about the vertical axis. Strokes and the
white ground are the heart values.

Each of those squares is drawn before the circle of its own depth, and
before that depth's triangle and pentagon. It stays in front of the deeper
circles already painted. The green ring of a depth is therefore not covered
by its own square. The folding square's front and back passes are unchanged:
its back is after its circle's back, and its front is before its circle's
front.

A square corner is mitred, so the ink reaches about `(stroke / 2) * sqrt(2)`
past the vertex. The heart inset already pulls the 9 px outer circle inside
the crop, and that pull is enough for a 6 px mitred corner as well. The crop
radius is still `width / 2 - 4`. Design note, unreviewed.

## Optional heart-soft

`-m heart-soft` keeps heart-z and adds three light pieces. A fixed diamond
sits under the turning outer square, and a fixed upright square sits under
the turning middle square. They use the same quiet weight as the heart
picture, 0.40 of that level's alpha, and the same stroke. The inner depth
already has that quiet square, so it is not drawn twice. Each fixed square
is painted before the turning square of the same depth, and both are painted
before that depth's circle, triangle, and pentagon. They are not placed
behind the deeper circles.

Each of the two outer pentagons also gets the construction pentagram: every
second vertex, the unit line, alpha 0.22, the same mark as the desktop
construction. It is drawn just before that pentagon's strong outline. The
circles, the folding inner square, the white ground, and the flat-pose rule
are unchanged. Design note, unreviewed.

## Optional heart-tone

`-m heart-tone` keeps heart-soft's motion and adds a quieter inner colour.
The fixed outer diamond and the fixed middle square stay, but they are drawn
like the pentagram: the unit line at alpha 0.22, not the 0.40 shape stroke.
They are painted before the turning square of the same depth, and before
that depth's circle. The innermost ring keeps its one quiet diamond, the
shape stroke at 0.40 of 0.68, in the level-2 blue. It is not drawn again.
The pentagram stays at alpha 0.22.

Depth is a change of ink, not of width. Level 0 keeps the full colours.
Level 1 is 30% `#A0A0A0`: green `#41E341`, blue `#5757C6`, red `#E35252`,
dark `#575757`. Level 2 is 45% `#B4B4B4`: green `#5EDD5E`, blue `#7070C7`,
red `#DD6B6B`, dark `#6B6B6B`. Circle and strong-shape alphas stay 0.94,
0.80 and 0.68. The GIF palette for this mode has a ramp from white to each
of those inks, so the paler green is not pulled back to the neon green.
Design note, unreviewed.

## Optional heart-back

`-m heart-back` is heart-tone with one change. The back half of the outer
circle, the one folding forward about the horizontal axis, is `#41E341` at
alpha 0.94. That is the middle ring's green. No separate rear colour was
defined. The front half stays `#18FF18` at 0.94. Inner circles, squares,
pentagrams, strokes, and the flat-pose rule are unchanged. Which half is
behind follows the fold, not the top or bottom of the picture. Design note,
unreviewed.

## Optional heart-gem

`-m heart-gem` keeps heart-back and adds a second diamond on the inner
ring. The first diamond folds about the vertical axis, one turn per loop.
The second uses the same four compass vertices and the same speed, but
folds about the horizontal axis and leads by a quarter turn, so its plane
stays square to the first. At the start the first diamond is flat to the
picture and the second is edge-on, a horizontal line. An in-plane turn of
90 degrees would have drawn the same diamond; this one does not.

Four unit lines at alpha 0.22 join each vertex of the first diamond to the
same vertex of the second. They stay inside the inner ring. A short L sits
on the centre: red along +X, green along +Y, each 0.22 of the inner radius,
unit width, alpha 0.45. Blue +Z is the local marker direction away from the viewer and is not drawn.
Design note, unreviewed.

## Optional heart-midy

`-m heart-midy` keeps heart-gem, except the middle circle folds about the
upward axis instead of the horizontal one. It still makes two full turns
per loop, and the round outline stays. Positive angle is the right-hand
rule with the thumb pointing up: counterclockwise when that axis points at
the eye. From the flat pose, the right side of the ring goes behind the
shapes and the left side comes in front. At the exact flat frame the half
that was in front on the way in stays in front, so the loop does not pop.
The outer and inner circles still fold about the horizontal axis. Design
note, unreviewed.

## Optional heart-sphere

The outer ring was two drawings. A fixed circle was stored in the back
plane, and the folded arc was split by depth. Once the fold peels inward,
the ellipse no longer covers that fixed circle, so the round silhouette
stays behind the shapes and only an inner arc comes forward. That is why
the outer ring reads as part of the back layer.

`-m heart-sphere` is heart-midy without that fixed outer circle. The folded
ring alone is drawn. Its near half is composited in front of the nested
shapes and its far half behind them, using the same front green `#18FF18`
and rear green `#41E341` as heart-back. Inner lightness, the diamond pair,
the links, and the red-green L are unchanged. At edge-on the outer ring is
a line. That is the fold, not a missing circle.

`-m heart-hoop` is a separate candidate, not a replacement. It adds one
companion outer ring of the same radius and stroke, folded about the upward
axis, a quarter turn ahead, also without a fixed outline. Whether that
second ring earns its place is a design choice, not a measured requirement.
Design note, unreviewed.

## Optional heart-eye

`-m heart-eye` is the reviewed heart-midy picture with two additions.
The centre L was a unit line, about 0.53 px on a 512 canvas, which
disappears at profile size. It is now 3.5 px wide on that canvas, still
0.22 of the inner radius long, alpha 0.45, red along +X and green along +Y.
+Z points away from the viewer and is not drawn.

Behind that L is one stationary diamond on the inner ring: the east and
west vertices keep the inner radius, and the north and south vertices are
at half that radius. Stroke 1.5 px on a 512 canvas, colour `#7070C7`, alpha
0.16. It does not fold and does not replace the two folding diamonds.

Both are drawn after the inner fronts. At the flat pose the second diamond
is a horizontal line through the centre, and that line was covering the
unit-width L. The eye is drawn first and the L second, so the marker stays
on top and the eye stays outside the short arms. Design note, unreviewed.

## Optional heart-tri

`-m heart-tri` is heart-eye with two further changes. The inner of the two
turning triangles, the one on the middle ring, changes from `#575757` to
`#909090`. Its 4.5 px stroke and alpha 0.80 stay. The outer triangle stays
`#303030`.

A second triangle stands still, apex up. Its sides are 6.5 px outside the
inner circle's centreline on a 512 canvas: half of that circle's 5 px
stroke, plus 4 px of air. The vertices of an equilateral triangle are twice
that far, so the tips pass the middle ring. The triangle is drawn before
the middle ring, and the ring covers the overlap. Stroke 2.0 px, colour
`#B4B4B4`, alpha 0.28. It does not turn. Design note, unreviewed.

## Optional heart-pyramid

`-m heart-pyramid` keeps heart-tri's geometry and motion. The inner
triangle, on the middle ring, is the one that turns clockwise: an odd
level negates the triangle's positive turn, so the apex leaves the top
toward the right. It still travels two sides of itself per loop. That
ink stays `#909090` at alpha 0.80, the lightened tone, on the 4.5 px
stroke.

The still triangle uses the same 2.0 px stroke and moves to `#747474`
at alpha 0.80, so its ink is a step darker than the clockwise triangle.
On white that is about grey 144 against the clockwise triangle's grey
166. The half-height eye stays `#7070C7` and rises from alpha 0.16 to
0.34. The L is unchanged and is still drawn after the eye. Design note,
unreviewed.

## Optional heart-body

`-m heart-body` keeps heart-pyramid except for the still triangle, the
eye, and the inner triangle's motion.

The still triangle is inscribed in the middle ring. Its vertices use that
ring's radius, apex up. An equilateral triangle's sides are then half as
far from the centre, which is the innermost circle's radius, so the sides
are tangent to that circle and the centre diamonds stay inside it. Stroke
2.0 px, colour `#545454`, alpha 0.80. On white that is about grey 118,
darker than the inner triangle's grey 166. It is drawn immediately after
the ground and before every ring's back and front.

The inner triangle no longer turns in the picture plane. Over the first
half of the loop it folds once about Y, angle `-τ` times twice the loop
position. Over the second half it folds once about X, angle `-τ` times
twice the time since the halfway frame. That is the centre diamonds'
sign, so the flat pose keeps the incoming half in front. Frame 0 and
frame 60 are the flat upright triangle, where the axis changes. The
stroke stays 4.5 px, `#909090`, alpha 0.80. Its back is painted with the
middle ring's back and its front before that ring's front.

The eye stays `#7070C7` at 1.5 px and rises from alpha 0.34 to 0.50.
Design note, unreviewed.

## Optional heart-nested

`-m heart-nested` keeps heart-body's motion and retunes depth, stroke, and
the fold seam. Depth 0 is the outer sphere, nearest the viewer. The viewer
is outside it. Painter's order, farthest first:

1. depth 0 back, the outer circle's far hemisphere
2. depth 1 back, empty, because the middle circle folds about Y
3. depth 2 back, the inner circle's far hemisphere
4. depth 2 contents: the octahedron, the eye, the L
5. depth 2 front, the inner circle's near hemisphere
6. the still pyramid
7. depth 1 contents: middle circle back, folding triangle, square, pentagon, middle circle front
8. depth 1 front, empty
9. depth 0 contents: triangle, then square, then pentagon
10. depth 0 front, the outer circle's near hemisphere

Within a layer's contents the polygons go triangle, square, pentagon, the
same way every frame. A circle that folds about X puts its back in that
depth's back slot and its front in the front slot. The middle circle folds
about Y, so both of its halves stay in the depth 1 band, back then front,
with the shapes between them. The middle triangle alternates one full turn
about Y and one about X, and it stays in that same band so the handoff
does not jump layers. The pyramid is behind all of depth 1 and in front of
the inner sphere. It is a closed equilateral triangle inscribed in the
middle ring, so its sides are tangent to the inner circle.

The octahedron is three planes at the inner radius. Two are the existing
diamonds, one folded about Y and one about X a quarter turn ahead. The
third is the face-on diamond already implied by the quiet inner square,
now drawn at the same stroke and alpha as the other two.

Circle strokes are `canvas/64`, then three quarters of that at each deeper
sphere. A shape stroke is two thirds of its circle. Construction lines are
a quarter of the shape stroke at alpha 1/4. Layer alphas are 15/16, 3/4
and 5/8. On a 512 canvas that is circle strokes 8, 6 and 4.5, where
heart-body used 9, 6.5 and 5, and shape strokes about 5.33, 4 and 3, where
heart-body used 6, 4.5 and 4. The pyramid uses the middle shape stroke
instead of 2 px, colour `#6B6B6B`, alpha 5/8. The eye is half the inner
shape stroke, `#7070C7`, alpha 1/2. The L is a quarter of the inner radius,
the inner shape stroke wide, alpha 1/2.

A ring used to be four open quarters with flat ends, so the poles, where
the fold crosses the picture plane, met as a hard cut and the outer green
stepped from `#18FF18` to `#41E341`. Each half is now cut at the exact
pole, the nearby arc fades between those inks, and a round cap of the
midpoint colour covers the join. An edge-on ring is one stroke, so the two
halves are not drawn twice. Design note, unreviewed.

## Optional heart-final

`-m heart-final` and `--pfp heart-final` are heart-nested with one change.
The still pyramid uses the full triangle ink `#303030` at alpha 3/4, the
middle layer's alpha, instead of `#6B6B6B` at 5/8. On white that is grey
100. The rotating inner triangle stays `#575757` at 3/4, grey 129. The
pyramid is one ink step darker. Nothing else moves.

`pfp` is an arbitrary canvas write, not the backdrop program. `make pfp-panel`
builds it. The desktop backdrop is unchanged. Design note, unreviewed.
