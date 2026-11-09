/* scene.c -- the sacred-geometry backdrop: a frame of it, from a seed and a frame number.
 *
 * The composition, read off the original wallpaper (a 3840x2400 still): a flat off-white ground,
 * the house paper (GRAPHITE_BG); a circle, with a triangle, a square (a diamond: a vertex at
 * each of north, east, south, west) and a pentagon inscribed in it, every one standing on a vertex
 * at the top; the same figure again at half the size, and again, six levels deep, each fainter than
 * the last; green circles, a dark triangle, a blue square, a red pentagon; grey dots on the outer
 * vertices; and, fainter still, the construction lines: a pentagram, the opposite triangle, the
 * tangent square, rays from the centre, two dashed circles, the two axes with ticks, and a thin
 * dial ring with ticks.
 *
 * The motion: every polygon at every level turns about the centre, the triangle and the pentagon
 * one way and the square the other, odd levels reversed and deeper levels faster, so the figure
 * unscrews and re-aligns. The dial ring turns. Nothing else moves: a level's circle has one fixed
 * radius (level_radius) and every vertex of every strong polygon of that level stays on it, so a
 * polygon traces its circle exactly. (There used to be a breath, a swell and shrink of each shape
 * at its own rate; it pulled the vertices off their circle and the circles in and out, and was
 * taken out.) All rates are whole numbers of turns or symmetry steps per loop, so frame
 * period_frames is frame 0 again.
 *
 * The seed: seed 0 is the original, with every shape standing on its vertex at frame 0. Any other
 * seed gives each shape its own starting turn, a fixed function of the seed. Assumes: see scene.h.
 * Angles in radians, counter-clockwise, as in the maths; the canvas has y down. */
#include "scene.h"

#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The house paper: Graphite's bg, a near-white (garden docs/VISUAL.md, section 3, ruled by
 * Solomon; sigl has no palette header yet, so the value is named here, as sigl's frames2ppm
 * example does). */
#define GRAPHITE_BG 0xFAFAFAu

#define SCENE_TAU 6.28318530717958647692
#define SCENE_PI  3.14159265358979323846

enum shape { SHAPE_CIRCLE, SHAPE_TRIANGLE, SHAPE_SQUARE, SHAPE_PENTAGON, SHAPE_COUNT };

static const int      sides[SHAPE_COUNT]     = { 0, 3, 4, 5 };
// triangle and pentagon one way, square the other
static const int      turn_dir[SHAPE_COUNT]  = { 0, 1, -1, 1 };
static const uint32_t colour[SHAPE_COUNT]    = { 0x18ff18, 0x303030, 0x3838d6, 0xff3030 };
static const double   level_alpha[SCENE_LEVELS] = { 0.95, 0.80, 0.62, 0.50, 0.42, 0.36 };

// faint construction lines on the two outer levels only: deeper in they are mud
#define CONSTRUCTION_LEVELS 2

struct phases {
    double turn[SCENE_LEVELS][SHAPE_COUNT];     // the starting turn of each shape
};

static uint64_t splitmix(uint64_t *state)
{
    uint64_t z = (*state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static double unit_draw(uint64_t *state)
{
    return (double)(splitmix(state) >> 11) * (1.0 / 9007199254740992.0);   // [0, 1)
}

/* Always draws in the same order, so adding a level never changes the levels before it.
 * Seed 0 draws and discards: the original has no offsets. Each shape still draws a second
 * number, the old breath phase, and drops it: so every seed keeps the turns it always had. */
static void phases_from_seed(uint64_t seed, struct phases *p)
{
    uint64_t state = seed;
    for (int level = 0; level < SCENE_LEVELS; level++)
        for (int k = 0; k < SHAPE_COUNT; k++) {
            double turn = unit_draw(&state);
            (void)unit_draw(&state);                             // the dropped breath phase
            // one symmetry step: the figure looks the same after it
            double step = sides[k] ? SCENE_TAU / sides[k] : 0;
            p->turn[level][k] = seed ? turn * step : 0;
        }
}

struct view {
    sigl_canvas *canvas;
    double cx, cy, radius, unit;    // centre, outer circle radius, and 1 for a 1920-wide canvas
};

/* The vertex j of a regular n-gon: apex up at turn 0, then
 * counter-clockwise, y flipped for the screen. */
static void vertex(const struct view *v, double r, int n, double turn, int j, double *x, double *y)
{
    double a = SCENE_PI / 2 + turn + SCENE_TAU * j / n;
    *x = v->cx + r * cos(a);
    *y = v->cy - r * sin(a);
}

static double turn_angle(int k, int level, double loop_pos, const struct phases *p)
{
    if (sides[k] == 0) return p->turn[level][k];  // a circle has no sides to turn by
    double step = SCENE_TAU / sides[k];
    int dir = (level & 1) ? -turn_dir[k] : turn_dir[k];
    return p->turn[level][k] + dir * step * (1 + level) * loop_pos;
}

/* The radius of a level's circle, and of the circle its strong polygons are inscribed in: one
 * number per level, never a function of the frame, so no vertex can leave its circle. */
static double level_radius(const struct view *v, int level)
{
    return v->radius / (double)(1L << level);
}

/* The vertices of shape k's polygon at a level, at factor times the level's radius and turned
 * extra radians beyond turn_angle: factor 1 and extra 0 is the strong polygon, inscribed. */
static void figure_vertices(const struct view *v, int level, int k, double loop_pos,
                            const struct phases *p, double factor, double extra,
                            double *x, double *y)
{
    double r = level_radius(v, level) * factor, t = turn_angle(k, level, loop_pos, p) + extra;
    for (int j = 0; j < sides[k]; j++) vertex(v, r, sides[k], t, j, &x[j], &y[j]);
}

// The ground: one flat house paper colour, painted over the whole canvas first.
static void draw_ground(sigl_canvas *canvas)
{
    sigl_fill(canvas, GRAPHITE_BG);
}

static void draw_axes_and_dial(const struct view *v, double loop_pos)
{
    sigl_canvas *c = v->canvas;
    double u = v->unit, r = v->radius;
    sigl_line_aa(c, 0, v->cy, c->w, v->cy, u, 0x9a9aa8, 0.20);
    sigl_line_aa(c, v->cx, 0, v->cx, c->h, u, 0x9a9aa8, 0.20);
    for (int i = -12; i <= 12; i++) {  // ticks on both axes, every eighth of the radius
        if (i == 0) continue;
        double len = (i % 8 == 0) ? 9 * u : 4 * u;
        double off = r * i / 8.0;
        sigl_line_aa(c, v->cx + off, v->cy - len / 2, v->cx + off,
                     v->cy + len / 2, u, 0x7a7a8c, 0.30);
        sigl_line_aa(c, v->cx - len / 2, v->cy + off, v->cx + len / 2,
                     v->cy + off, u, 0x7a7a8c, 0.30);
    }
    double dial = r * 1.04;
    sigl_ring_aa(c, v->cx, v->cy, dial, u, 0xa8a8b0, 0.55, 0, 0);
    // a twelfth of a turn per loop: the 6-degree ticks line up again
    double spin = SCENE_TAU / 12 * loop_pos;
    for (int i = 0; i < 60; i++) {  // a tick every 6 degrees; every fifth is long
        double a = SCENE_TAU * i / 60 + spin;
        double len = (i % 5 == 0) ? 14 * u : 6 * u;
        double x0 = v->cx + dial * cos(a), y0 = v->cy - dial * sin(a);
        double x1 = v->cx + (dial + len) * cos(a), y1 = v->cy - (dial + len) * sin(a);
        sigl_line_aa(c, x0, y0, x1, y1, u, 0x8a8a98, (i % 5 == 0) ? 0.55 : 0.38);
    }
}

/* The closed outline of n vertices as one stroke with its corners joined (sigl_stroke_poly_aa). */
static void outline(sigl_canvas *canvas, const double *x, const double *y, int n, double width,
                    uint32_t rgb, double alpha)
{
    sigl_pt pts[5];  // the most sides any shape here has
    for (int j = 0; j < n; j++) pts[j] = (sigl_pt){ x[j], y[j] };
    sigl_stroke_poly_aa(canvas, pts, (size_t)n, 1, width, rgb, alpha);
}

/* The faint construction lines of one level, drawn under the strong ones. */
static void draw_construction_parts(const struct view *v, int level,
                                    double loop_pos, const struct phases *p, int tangent_square)
{
    sigl_canvas *c = v->canvas;
    double u = v->unit;
    double x[5], y[5], x2[5], y2[5];

    figure_vertices(v, level, SHAPE_PENTAGON, loop_pos, p, 1, 0, x, y);
    for (int j = 0; j < 5; j++)  // the pentagram: every second vertex
        sigl_line_aa(c, x[j], y[j], x[(j + 2) % 5], y[(j + 2) % 5], u,
                     colour[SHAPE_PENTAGON], 0.22);

    // pointing the other way
    figure_vertices(v, level, SHAPE_TRIANGLE, loop_pos, p, 1, SCENE_PI, x2, y2);
    outline(c, x2, y2, 3, u, colour[SHAPE_TRIANGLE], 0.16);

    // the square standing on its side, tangent to the circle: its corners are sqrt(2) out
    if (tangent_square) {
        figure_vertices(v, level, SHAPE_SQUARE, loop_pos, p, sqrt(2.0), SCENE_PI / 4, x2, y2);
        outline(c, x2, y2, 4, u, colour[SHAPE_SQUARE], 0.24);
    }

    if (level == 0) {  // rays and dashed circles: the outer figure only
        double rc = level_radius(v, level);
        for (int j = 0; j < 5; j++) sigl_line_aa(c, v->cx, v->cy, x[j], y[j], u, 0x969698, 0.26);
        sigl_ring_aa(c, v->cx, v->cy, rc * 0.62, u, colour[SHAPE_PENTAGON], 0.45, 7 * u, 6 * u);
        sigl_ring_aa(c, v->cx, v->cy, rc * 0.55, u, colour[SHAPE_SQUARE], 0.45, 7 * u, 6 * u);
    }
}

/* Desktop path retains its complete construction unchanged. */
static void draw_construction(const struct view *v, int level,
                              double loop_pos, const struct phases *p)
{
    draw_construction_parts(v, level, loop_pos, p, 1);
}

/* The strong figure of one level: circle, square, pentagon,
 * triangle, in that order (the triangle on top). */
static void draw_level_parts(const struct view *v, int level, double loop_pos,
                             const struct phases *p, int circle)
{
    sigl_canvas *c = v->canvas;
    double u = v->unit;
    double alpha = level_alpha[level];
    double width = u * (1.5 - 0.1 * level);
    if (width < 1.0) width = 1.0;  // a hairline is a pixel at least, on any canvas size
    double x[5], y[5];

    if (circle)
        sigl_ring_aa(c, v->cx, v->cy, level_radius(v, level), width * 1.4,
                     colour[SHAPE_CIRCLE], alpha, 0, 0);

    static const enum shape order[3] = { SHAPE_SQUARE, SHAPE_PENTAGON, SHAPE_TRIANGLE };
    for (int o = 0; o < 3; o++) {
        enum shape k = order[o];
        figure_vertices(v, level, k, loop_pos, p, 1, 0, x, y);
        outline(c, x, y, sides[k], width, colour[k], alpha);
    }
}

static void draw_level(const struct view *v, int level, double loop_pos, const struct phases *p)
{
    draw_level_parts(v, level, loop_pos, p, 1);
}

/* Grey dots on the outer vertices, hollow marks on the next level's. */
static void draw_vertices(const struct view *v, double loop_pos, const struct phases *p)
{
    double u = v->unit;
    double dot = 4.5 * u;
    for (int k = SHAPE_TRIANGLE; k < SHAPE_COUNT; k++) {
        double x[5], y[5];
        figure_vertices(v, 0, k, loop_pos, p, 1, 0, x, y);
        for (int j = 0; j < sides[k]; j++) sigl_disc_aa(v->canvas, x[j], y[j], dot, 0x73767e, 0.95);
        figure_vertices(v, 1, k, loop_pos, p, 1, 0, x, y);
        for (int j = 0; j < sides[k]; j++) {
            sigl_disc_aa(v->canvas, x[j], y[j], 2.5 * u, 0xf6f6f6, 0.9);
            sigl_ring_aa(v->canvas, x[j], y[j], 2.5 * u, u, colour[k], 0.8, 0, 0);
        }
    }
}

/* The position in the loop, in [0, 1): the shape functions take whole turns of it, so frame_no
 * and frame_no + period are the same picture, and only the remainder matters. */
static double loop_position(long frame_no, long period_frames)
{
    return (double)(frame_no % period_frames) / (double)period_frames;
}

static struct view view_of(sigl_canvas *canvas)
{
    struct view v;
    v.canvas = canvas;
    v.cx = canvas->w / 2.0;
    v.cy = canvas->h / 2.0;
    double by_width = 0.225 * canvas->w, by_height = 0.36 * canvas->h;
    v.radius = by_width < by_height ? by_width : by_height;
    v.unit = canvas->w / 1920.0;
    return v;
}

void scene_draw_frame(sigl_canvas *canvas, uint64_t seed, long frame_no, long period_frames)
{
    struct phases p;
    phases_from_seed(seed, &p);
    struct view v = view_of(canvas);

    double loop_pos = loop_position(frame_no, period_frames);

    draw_ground(canvas);
    draw_axes_and_dial(&v, loop_pos);
    for (int level = 0; level < CONSTRUCTION_LEVELS; level++)
        draw_construction(&v, level, loop_pos, &p);
    for (int level = SCENE_LEVELS - 1; level >= 0; level--) draw_level(&v, level, loop_pos, &p);
    draw_vertices(&v, loop_pos, &p);
}


/* A rigid circle in camera space; z is positive toward the viewer. */
struct avatar_ring_point {
    double x, y, z;
};

static struct avatar_ring_point avatar_ring_vertex(double radius, double tilt, double angle)
{
    double y = radius * sin(angle);
    return (struct avatar_ring_point){ radius * cos(angle), y * cos(tilt), -y * sin(tilt) };
}

/* Right-hand fold about the upward axis. Positive tilt sends +X toward -Z,
 * and -Z is the half drawn behind the shapes. */
static struct avatar_ring_point avatar_ring_vertex_y(double radius, double tilt, double angle)
{
    double x = radius * cos(angle);
    double c = cos(tilt), s = sin(tilt);
    return (struct avatar_ring_point){ x * c, radius * sin(angle), -x * s };
}

/* One continuous physical revolution about the horizontal axis per loop. */
static double avatar_ring_tilt(double loop_pos)
{
    return SCENE_TAU * loop_pos;
}

/* Owns two cropped byte-coverage planes: B=max(static circle, back arc),
 * F=front arc. The union is U=max(B,F), never the sum of coincident strokes. */
struct avatar_ring_mask {
    int x, y, w, h;
    unsigned char *coverage;
};

static void avatar_ring_mask_free(struct avatar_ring_mask *mask)
{
    free(mask->coverage);
    mask->coverage = NULL;
}

/* flat_incoming: at the exact flat pose (every sample z = 0), keep the half
 * that was in front on the way in, instead of painting the whole ring in
 * front. Zero leaves the historical rule, z = 0 counts as front. */
static int avatar_ring_mask_create(struct avatar_ring_mask *mask, const struct view *v,
                                   double radius, double tilt, double width,
                                   int flat_incoming, int axis_y, int moving_only)
{
    double extent = radius + width + 2;
    int x0 = (int)floor(v->cx - extent), y0 = (int)floor(v->cy - extent);
    int x1 = (int)ceil(v->cx + extent), y1 = (int)ceil(v->cy + extent);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > v->canvas->w) x1 = v->canvas->w;
    if (y1 > v->canvas->h) y1 = v->canvas->h;
    mask->x = x0; mask->y = y0; mask->w = x1 - x0; mask->h = y1 - y0;
    size_t count = (size_t)mask->w * mask->h;
    mask->coverage = calloc(count, 2);
    if (!mask->coverage) return -1;
    sigl_canvas *scratch = sigl_canvas_alloc(mask->w, mask->h);
    if (!scratch) {
        int saved = errno;
        avatar_ring_mask_free(mask);
        errno = saved;
        return -1;
    }
    double cx = v->cx - x0, cy = v->cy - y0;
    /* The round outline lives in the back plane. Leaving it there keeps the
     * whole silhouette behind the shapes once the folded arc peels inward.
     * moving_only draws just the folded ring, so near and far follow z. */
    if (!moving_only) {
        sigl_fill(scratch, 0);
        sigl_ring_aa(scratch, cx, cy, radius, width, 0xffffff, 1, 0, 0);
        for (int y = 0; y < mask->h; y++)
            for (int x = 0; x < mask->w; x++)
                mask->coverage[(size_t)y * mask->w + x] =
                    (unsigned char)(*sigl_px(scratch, x, y) & 255);
    }
    for (int quarter = 0; quarter < 4; quarter++) {
        sigl_pt points[129];
        double start = quarter * SCENE_PI / 2;
        struct avatar_ring_point mid = axis_y
            ? avatar_ring_vertex_y(radius, tilt, start + SCENE_PI / 4)
            : avatar_ring_vertex(radius, tilt, start + SCENE_PI / 4);
        int in_front = mid.z > 0.0 || (mid.z == 0.0 && (!flat_incoming
            || (axis_y ? mid.x >= 0.0 : mid.y >= 0.0)));
        size_t plane = in_front ? count : 0;
        for (int i = 0; i <= 128; i++) {
            struct avatar_ring_point p = axis_y
                ? avatar_ring_vertex_y(radius, tilt, start + SCENE_PI / 2 * i / 128)
                : avatar_ring_vertex(radius, tilt, start + SCENE_PI / 2 * i / 128);
            points[i] = (sigl_pt){ cx + p.x, cy - p.y };
        }
        sigl_fill(scratch, 0);
        if (sigl_stroke_poly_aa(scratch, points, 129, 0, width, 0xffffff, 1) < 0) {
            int saved = errno;
            sigl_canvas_free(scratch);
            avatar_ring_mask_free(mask);
            errno = saved;
            return -1;
        }
        for (int y = 0; y < mask->h; y++)
            for (int x = 0; x < mask->w; x++) {
                size_t j = plane + (size_t)y * mask->w + x;
                unsigned char cover = (unsigned char)(*sigl_px(scratch, x, y) & 255);
                if (cover > mask->coverage[j]) mask->coverage[j] = cover;
            }
    }
    sigl_canvas_free(scratch);
    return 0;
}

/* Split one union-opacity budget around middle-space art, not two complete
 * strokes. With f=alpha*F and u=alpha*max(B,F), back opacity is (u-f)/(1-f).
 * The front pass uses f, so f+(1-f)*back == u exactly: no double coverage,
 * cutoff or fade. If art overwrites the back, only the physical front covers
 * that art. Two byte-rounded passes differ from one union blend by <=1 code.
 * Design note (unreviewed by Solomon): this is a coverage-budget compositing
 * identity, not a general 3D z-buffer or an angle-dependent opacity effect. */
static void avatar_mask_composite(sigl_canvas *canvas, const struct avatar_ring_mask *mask,
                                  uint32_t rgb, double alpha, int front)
{
    size_t count=(size_t)mask->w*mask->h;
    for(int y=0;y<mask->h;y++)
        for(int x=0;x<mask->w;x++) {
            size_t j=(size_t)y*mask->w+x;
            unsigned b=mask->coverage[j], f=mask->coverage[count+j];
            double af=alpha*f/255.0;
            double opacity=af;
            if(!front) {
                double au=alpha*(b>f?b:f)/255.0;
                opacity=(au-af)/(1-af);
            }
            if(opacity>0) sigl_blend(canvas,mask->x+x,mask->y+y,rgb,opacity);
        }
}

static void avatar_ring_composite(sigl_canvas *canvas, const struct avatar_ring_mask *mask,
                                  double alpha, int front)
{
    avatar_mask_composite(canvas, mask, colour[SHAPE_CIRCLE], alpha, front);
}

/* Design note (unreviewed by Solomon): integer physical turns per common loop;
 * the visually middle ring's direction is inverted without breaking closure. */
static int avatar_ring_turns(int level)
{
    // Six circles: level 1 lies nearest the middle of the visible radial span.
    // Solomon requested that visually middle ring's direction be inverted.
    if (level == 1) return 2;
    return (level & 1) ? -(level + 1) : level + 1;
}

/* Inner levels only. Level 0 keeps the faithful stroke. Unreviewed. */
static const double depth_scale[SCENE_LEVELS] = {
    1.0, 0.90, 0.76, 0.62, 0.50, 0.40
};
static const double depth_alpha[SCENE_LEVELS] = {
    0.95, 0.72, 0.52, 0.36, 0.24, 0.16
};

static double depth_shape_width(const struct view *v, int level)
{
    double width = v->unit * (1.5 - 0.1 * level);
    if (width < 1.0) width = 1.0;
    width *= depth_scale[level];
    if (width < 0.55) width = 0.55;
    return width;
}

/* Px on a 512 master, scaled with the canvas. A 512 file shown at 32 px is
 * 16:1 and at 100 px is about 5:1, so one weight cannot be a hairline at both.
 * full[] is the square-fold candidate: outer ring still a line at 32, inner
 * lines near 1 px at a 100 px profile. bold[] is the optional comparison.
 * Unreviewed. */
static double squares_stroke_floor(const struct view *v, int level, int legible)
{
    static const double full[6] = { 14.0, 10.0, 8.0, 6.0, 5.0, 3.5 };
    static const double bold[3] = { 20.0, 13.0, 9.0 };
    double at = legible ? bold[level] : full[level];
    return at * ((double)v->canvas->w / 512.0);
}

static double squares_ink_alpha(int level, int legible)
{
    static const double full[6] = { 0.95, 0.82, 0.68, 0.56, 0.46, 0.38 };
    static const double bold[3] = { 0.98, 0.86, 0.72 };
    return legible ? bold[level] : full[level];
}

static double cap_stroke(double width, double floor, double radius)
{
    if (width < floor) width = floor;
    if (radius * 0.42 > 1.0 && width > radius * 0.42) width = radius * 0.42;
    return width;
}

/* Polygons at a depth, without the rotating ring. The ring is the mask.
 * kind 0 is the white depth picture. kind 1 skips the spinning square.
 * kind 2 also drops triangle and pentagon inside the outer two depths. */
static void draw_depth_level(const struct view *v, int level, double loop_pos,
                             const struct phases *p, int kind)
{
    int legible = kind == 2;
    double width = kind ? cap_stroke(depth_shape_width(v, level),
                                     squares_stroke_floor(v, level, legible),
                                     level_radius(v, level))
                        : depth_shape_width(v, level);
    double alpha = kind ? squares_ink_alpha(level, legible) : depth_alpha[level];
    double x[5], y[5];
    static const enum shape order[3] = { SHAPE_SQUARE, SHAPE_PENTAGON, SHAPE_TRIANGLE };
    for (int o = 0; o < 3; o++) {
        enum shape k = order[o];
        if (kind && k == SHAPE_SQUARE) continue;
        if (legible && level >= 2) continue;
        figure_vertices(v, level, k, loop_pos, p, 1, 0, x, y);
        outline(v->canvas, x, y, sides[k], width, colour[k], alpha);
    }
}

/* Even depth: vertex up (diamond). Odd depth: side up, half a square's symmetry.
 * That is an in-plane pose, not a fold about a diagonal. */
static double square_pose(int level)
{
    return (level & 1) ? SCENE_PI / 4.0 : 0.0;
}

/* Magnitudes 1..6 match the ring steps per loop. Signs alternate, and level 0
 * is opposite the outer circle's +1, so the two folds do not share a sign. */
static int square_fold_turns(int level)
{
    int mag = level + 1;
    return (level & 1) ? mag : -mag;
}

static void square_plane(const struct view *v, int level, double orient,
                         double *x, double *y)
{
    double r = level_radius(v, level);
    for (int j = 0; j < 4; j++) {
        double a = SCENE_PI / 2.0 + orient + SCENE_TAU * j / 4.0;
        x[j] = v->cx + r * cos(a);
        y[j] = v->cy - r * sin(a);
    }
}

/* Six static generators, off the cardinal axes, from an open centre to just
 * inside the outer ring. One grey, one weight: not a camera and not a rear-half
 * dim. Unreviewed. */
static void draw_depth_guides(const struct view *v, double outer, double inner)
{
    double width = v->unit * 0.7;
    double r0 = inner * 1.8;
    double r1 = outer * 0.96;
    if (width < 0.55) width = 0.55;
    if (width > 0.85) width = 0.85;
    if (!(r1 > r0)) return;
    for (int k = 0; k < 6; k++) {
        double a = SCENE_PI / 6.0 + k * SCENE_PI / 3.0;
        sigl_line_aa(v->canvas, v->cx + r0 * cos(a), v->cy - r0 * sin(a),
                     v->cx + r1 * cos(a), v->cy - r1 * sin(a),
                     width, 0xB0B0B8, 0.22);
    }
}

static int square_fold_mask(struct avatar_ring_mask *mask, const struct view *v,
                            int level, double angle, double width, int flat_incoming,
                            int axis_x);
static int triangle_fold_mask(struct avatar_ring_mask *mask, const struct view *v,
                              double radius, double angle, double width,
                              int flat_incoming, int axis_x);

/* Circle strokes shrink by 3/4 each depth, anchored at canvas/64.
 * A shape stroke is 2/3 of that circle. Depth alphas are 15/16, 3/4, 5/8. */
static double nested_circle_stroke(int width, int depth)
{
    double s = (double)width / 64.0;
    for (int i = 0; i < depth; i++) s *= 0.75;
    return s;
}

static double nested_shape_stroke(int width, int depth)
{
    return nested_circle_stroke(width, depth) * (2.0 / 3.0);
}

static double nested_alpha(int depth)
{
    static const double a[3] = { 15.0 / 16.0, 0.75, 0.625 };
    return a[depth];
}

static int heart_nested_paint(sigl_canvas *canvas, struct view *v, double loop_pos,
                              const struct phases *p, struct avatar_ring_mask *rings,
                              struct avatar_ring_mask *y_plane,
                              struct avatar_ring_mask *x_plane,
                              struct avatar_ring_mask *trifold, double frame_radius,
                              double safe, uint32_t ground, int pyramid_dark);

/* heart-tri and heart-pyramid. Apex up, no turn. The side sits 4 px outside the inner
 * circle's 5 px stroke (both numbers are the 512 size, then scaled).
 * An equilateral triangle's vertices are twice as far out as its sides, so
 * the tips pass the middle ring. The middle ring is painted afterwards. */
static void heart_enclose_triangle(const struct view *v, uint32_t rgb, double alpha)
{
    double scale = (double)v->canvas->w / 512.0;
    double in_r = level_radius(v, 2) + 6.5 * scale;
    double x[3], y[3];
    for (int j = 0; j < 3; j++) vertex(v, in_r * 2.0, 3, 0.0, j, &x[j], &y[j]);
    outline(v->canvas, x, y, 3, 2.0 * scale, rgb, alpha);
}

/* heart 4 only. Level 0 keeps the full ink. Level 1 is 30% of #A0A0A0.
 * Level 2 is 45% of #B4B4B4. Order is circle, triangle, square, pentagon. */
static uint32_t heart_rgb(int variant, int level, int shape)
{
    static const uint32_t tone[2][4] = {
        { 0x41E341u, 0x575757u, 0x5757C6u, 0xE35252u },
        { 0x5EDD5Eu, 0x6B6B6Bu, 0x7070C7u, 0xDD6B6Bu }
    };
    if (variant != 4 || level <= 0) return colour[shape];
    return tone[level > 1 ? 1 : 0][shape];
}

/* In-plane square of one heart depth. spinning draws the outer two at full
 * strength, turned by the usual square rate. Otherwise the square is the
 * quiet fixed outline. rgb 0 uses the square blue. */
static void heart_plane_square(const struct view *v, int level, double loop_pos,
                               const struct phases *p, int spinning, uint32_t rgb)
{
    static const double shape512[3] = { 6.0, 4.5, 4.0 };
    static const double ink[3] = { 0.94, 0.80, 0.68 };
    double sw = shape512[level] * ((double)v->canvas->w / 512.0);
    double sx[4], sy[4];
    uint32_t c = rgb ? rgb : colour[SHAPE_SQUARE];
    if (spinning && level < 2) {
        figure_vertices(v, level, SHAPE_SQUARE, loop_pos, p, 1, square_pose(level), sx, sy);
        outline(v->canvas, sx, sy, 4, sw, c, ink[level]);
    } else {
        square_plane(v, level, square_pose(level), sx, sy);
        outline(v->canvas, sx, sy, 4, sw, c, 0.40 * ink[level]);
    }
}

/* Diamond, vertex up. axis_x 0 folds about Y; axis_x 1 folds about X. */
static void heart_diamond_points(int axis_x, double radius, double angle,
                                 struct avatar_ring_point *pts)
{
    double c = cos(angle), s = sin(angle);
    for (int i = 0; i < 4; i++) {
        double th = SCENE_PI / 2.0 + SCENE_TAU * i / 4.0;
        double x = radius * cos(th), y = radius * sin(th);
        pts[i] = axis_x ? (struct avatar_ring_point){ x, y * c, -y * s }
                        : (struct avatar_ring_point){ x * c, y, x * s };
    }
}

/* depth 0 is the faithful rings picture. depth 1 only changes stroke weight,
 * per-ring alpha, guide lines and whatever ground the caller passed.
 * squares 1 adds the square treatment. legible 1 is the smaller-display
 * comparison and implies squares. heart 1 is the later optional picture:
 * three circles, only the inner square folds, and the flat pose keeps the
 * incoming half in front. */
static int avatar_draw(sigl_canvas *canvas, long frame_no, long period_frames,
                       uint32_t ground, int depth, int squares, int legible,
                       int heart)
{
    assert(canvas && canvas->w == canvas->h && canvas->w >= 16);
    assert(frame_no >= 0 && period_frames > 0);
    struct phases p;
    phases_from_seed(0, &p);
    struct view v = view_of(canvas);
    double safe = canvas->w / 2.0 - 4.0;
    v.unit = canvas->w / 960.0;
    double width = fmax(1.0, v.unit * 1.5);
    double frame_radius = safe - 1.0 - width * 0.7;
    double inset = fmax(4.5 * v.unit, width * 1.5) + 1.0;
    v.radius = fmax(0.5, frame_radius - inset);
    if (heart) {
        /* Strokes below are sized at 512 and scaled. Pull the figure in so
         * those strokes end inside the circular crop. The crop, not the mask
         * box, is what cut the thick outer square. */
        double outer_w = 9.0 * ((double)canvas->w / 512.0);
        double shape_w = 6.0 * ((double)canvas->w / 512.0);
        /* heart 2 spins the outer squares. A square corner is mitred, so the
         * ink reaches (stroke/2)*sqrt(2) past the vertex, not stroke/2. */
        double shape_pad = heart >= 2 ? shape_w * 0.5 * sqrt(2.0) + 1.5
                                      : shape_w * 0.5 + 1.0;
        double need_c = frame_radius + outer_w * 0.5 + 1.0;
        double need_s = v.radius + shape_pad;
        double need = need_c > need_s ? need_c : need_s;
        if (need > safe) {
            double shift = need - safe;
            frame_radius -= shift;
            v.radius -= shift;
            if (v.radius < 2.0) v.radius = 2.0;
        }
    }
    double loop_pos = loop_position(frame_no, period_frames);
    struct avatar_ring_mask masks[SCENE_LEVELS]={{0}};
    struct avatar_ring_mask square_masks[SCENE_LEVELS]={{0}};
    struct avatar_ring_mask gem = {0};
    struct avatar_ring_mask hoop = {0};
    struct avatar_ring_mask trifold = {0};
    for(int level=0;level<SCENE_LEVELS;level++) {
        double radius=level ? level_radius(&v,level) : frame_radius;
        double ring_width=fmax(1.0,v.unit*(1.5-0.1*level))*1.4;
        double tilt=avatar_ring_tilt(loop_pos)*avatar_ring_turns(level);
        if ((legible || heart) && level > 2) continue;
        if (depth) {
            ring_width *= depth_scale[level];
            if (ring_width < 0.55) ring_width = 0.55;
        }
        if (squares)
            ring_width = cap_stroke(ring_width, squares_stroke_floor(&v, level, legible), radius);
        if (heart) {
            static const double at512[3] = { 9.0, 6.5, 5.0 };
            ring_width = at512[level] * ((double)canvas->w / 512.0);
            if (ring_width > radius * 0.36) ring_width = radius * 0.36;
        }
        if(avatar_ring_mask_create(&masks[level],&v,radius,tilt,ring_width,heart,
                                   heart >= 7 && level == 1,
                                   (heart == 8 || heart == 9) && level == 0)<0) {
            int saved = errno;
            for (int i = 0; i < SCENE_LEVELS; i++) {
                avatar_ring_mask_free(&masks[i]);
                avatar_ring_mask_free(&square_masks[i]);
            }
            errno = saved;
            return -1;
        }
        if (heart == 9 && level == 0) {
            /* Companion outer ring: same radius and stroke, about the upward
             * axis, a quarter turn ahead. No second fixed outline. */
            if (avatar_ring_mask_create(&hoop, &v, radius, tilt + SCENE_PI / 2.0,
                                        ring_width, 1, 1, 1) < 0) {
                int saved = errno;
                for (int i = 0; i < SCENE_LEVELS; i++) {
                    avatar_ring_mask_free(&masks[i]);
                    avatar_ring_mask_free(&square_masks[i]);
                }
                avatar_ring_mask_free(&hoop);
                avatar_ring_mask_free(&trifold);
                errno = saved;
                return -1;
            }
        }
        if (squares) {
            double fold = SCENE_TAU * loop_pos * square_fold_turns(level);
            double sw = cap_stroke(depth_shape_width(&v, level),
                                   squares_stroke_floor(&v, level, legible),
                                   level_radius(&v, level));
            if (square_fold_mask(&square_masks[level], &v, level, fold, sw, 0, 0) < 0) {
                int saved = errno;
                for (int i = 0; i < SCENE_LEVELS; i++) {
                    avatar_ring_mask_free(&masks[i]);
                    avatar_ring_mask_free(&square_masks[i]);
                }
                avatar_ring_mask_free(&gem);
                avatar_ring_mask_free(&hoop);
                avatar_ring_mask_free(&trifold);
                errno = saved;
                return -1;
            }
        }
        if (heart && level == 2) {
            double sw = (heart == 14 || heart == 15) ? nested_shape_stroke(canvas->w, 2)
                                    : 4.0 * ((double)canvas->w / 512.0);
            double fold = -SCENE_TAU * loop_pos;
            if (square_fold_mask(&square_masks[level], &v, level, fold, sw, 1, 0) < 0) {
                int saved = errno;
                for (int i = 0; i < SCENE_LEVELS; i++) {
                    avatar_ring_mask_free(&masks[i]);
                    avatar_ring_mask_free(&square_masks[i]);
                }
                avatar_ring_mask_free(&gem);
                avatar_ring_mask_free(&hoop);
                avatar_ring_mask_free(&trifold);
                errno = saved;
                return -1;
            }
            if (heart >= 6) {
                double foldx = fold + SCENE_PI / 2.0;
                if (square_fold_mask(&gem, &v, level, foldx, sw, 1, 1) < 0) {
                    int saved = errno;
                    for (int i = 0; i < SCENE_LEVELS; i++) {
                        avatar_ring_mask_free(&masks[i]);
                        avatar_ring_mask_free(&square_masks[i]);
                    }
                    avatar_ring_mask_free(&gem);
                    avatar_ring_mask_free(&hoop);
                    avatar_ring_mask_free(&trifold);
                    errno = saved;
                    return -1;
                }
            }
        }
    }
    if (heart == 13 || heart == 14 || heart == 15) {
        /* First half-loop is one full turn about Y, second half-loop one full
         * turn about X. The sign matches the centre diamonds, so each handoff
         * is the flat upright triangle. */
        double sw = (heart == 14 || heart == 15) ? nested_shape_stroke(canvas->w, 1)
                                : 4.5 * ((double)canvas->w / 512.0);
        int axis_x = loop_pos <= 0.5 ? 0 : 1;
        double span = loop_pos <= 0.5 ? loop_pos * 2.0 : (loop_pos - 0.5) * 2.0;
        if (triangle_fold_mask(&trifold, &v, level_radius(&v, 1),
                               -SCENE_TAU * span, sw, 1, axis_x) < 0) {
            int saved = errno;
            for (int i = 0; i < SCENE_LEVELS; i++) {
                avatar_ring_mask_free(&masks[i]);
                avatar_ring_mask_free(&square_masks[i]);
            }
            avatar_ring_mask_free(&gem);
            avatar_ring_mask_free(&hoop);
            avatar_ring_mask_free(&trifold);
            errno = saved;
            return -1;
        }
    }
    if (heart == 14 || heart == 15) {
        if (heart_nested_paint(canvas, &v, loop_pos, &p, masks, &square_masks[2],
                               &gem, &trifold, frame_radius, safe, ground,
                               heart == 15) < 0) {
            int saved = errno;
            for (int i = 0; i < SCENE_LEVELS; i++) {
                avatar_ring_mask_free(&masks[i]);
                avatar_ring_mask_free(&square_masks[i]);
            }
            avatar_ring_mask_free(&gem);
            avatar_ring_mask_free(&hoop);
            avatar_ring_mask_free(&trifold);
            errno = saved;
            return -1;
        }
        for (int i = 0; i < SCENE_LEVELS; i++) {
            avatar_ring_mask_free(&masks[i]);
            avatar_ring_mask_free(&square_masks[i]);
        }
        avatar_ring_mask_free(&gem);
        avatar_ring_mask_free(&hoop);
        avatar_ring_mask_free(&trifold);
        return 0;
    }
    sigl_fill(canvas, ground);
    if (heart == 13) {
        /* Inscribed in the middle ring, behind every later stroke. */
        double x[3], y[3];
        double R = level_radius(&v, 1);
        for (int j = 0; j < 3; j++) vertex(&v, R, 3, 0.0, j, &x[j], &y[j]);
        outline(canvas, x, y, 3, 2.0 * ((double)canvas->w / 512.0), 0x545454u, 0.80);
    }
    for(int level=SCENE_LEVELS-1;level>=0;level--) {
        if ((legible || heart) && level > 2) continue;
        double ring_alpha = heart ? (level == 0 ? 0.94 : level == 1 ? 0.80 : 0.68)
                           : squares ? squares_ink_alpha(level, legible)
                           : depth ? depth_alpha[level] : level_alpha[level];
        /* heart 2: this depth's square is behind its own circle, and still
         * in front of the deeper circles already drawn. */
        if (heart >= 2) {
            /* Fixed square, then the turning square, then this depth's circle.
             * heart 3 uses the quiet stroke. heart 4 uses the pentagram's
             * unit line at alpha 0.22, and only on the outer two depths.
             * Level 2 already has one quiet diamond inside the turning call. */
            if (heart == 3 && level < 2)
                heart_plane_square(&v, level, loop_pos, &p, 0, 0);
            if (heart >= 4 && level < 2) {
                double sx[4], sy[4];
                square_plane(&v, level, square_pose(level), sx, sy);
                outline(canvas, sx, sy, 4, v.unit, heart_rgb(4, level, SHAPE_SQUARE), 0.22);
            }
            heart_plane_square(&v, level, loop_pos, &p, 1,
                               heart >= 4 ? heart_rgb(4, level, SHAPE_SQUARE) : 0);
        }
        if (heart >= 4) {
            uint32_t ink = heart_rgb(4, level, SHAPE_CIRCLE);
            /* Rear half of the outer forward ring only. No separate rear
             * green exists, so this reuses the middle ring's #41E341. */
            if (heart >= 5 && level == 0)
                ink = heart_rgb(4, 1, SHAPE_CIRCLE);
            avatar_mask_composite(canvas, &masks[level], ink, ring_alpha, 0);
            if (heart == 9 && level == 0)
                avatar_mask_composite(canvas, &hoop, ink, ring_alpha, 0);
        }
        else
            avatar_ring_composite(canvas,&masks[level],ring_alpha,0);
        if (squares)
            avatar_mask_composite(canvas, &square_masks[level], colour[SHAPE_SQUARE],
                                  squares_ink_alpha(level, legible), 0);
        if (heart && level == 2) {
            uint32_t fold_rgb = heart >= 4 ? heart_rgb(4, 2, SHAPE_SQUARE) : colour[SHAPE_SQUARE];
            avatar_mask_composite(canvas, &square_masks[level], fold_rgb, 0.68, 0);
            if (heart >= 6)
                avatar_mask_composite(canvas, &gem, fold_rgb, 0.68, 0);
        }
        if (heart == 13 && level == 1)
            avatar_mask_composite(canvas, &trifold, 0x909090u, 0.80, 0);
    }
    if (depth && !legible && !heart)
        draw_depth_guides(&v, frame_radius, level_radius(&v, SCENE_LEVELS - 1));
    if (!legible && !heart)
        for (int level = 0; level < CONSTRUCTION_LEVELS; level++)
            draw_construction_parts(&v, level, loop_pos, &p, 0);
    for (int level = SCENE_LEVELS - 1; level >= 0; level--) {
        if ((legible || heart) && level > 2) continue;
        /* Quiet outline under the pentagon and triangle, the depth stacking order. */
        if (squares) {
            double sx[4], sy[4];
            double sw = cap_stroke(depth_shape_width(&v, level),
                                   squares_stroke_floor(&v, level, legible),
                                   level_radius(&v, level));
            double quiet = (legible ? 0.48 : 0.34) * squares_ink_alpha(level, legible);
            square_plane(&v, level, square_pose(level), sx, sy);
            outline(canvas, sx, sy, 4, sw, colour[SHAPE_SQUARE], quiet);
        }
        if (heart == 1) {
            static const double shape512[3] = { 6.0, 4.5, 4.0 };
            static const double ink[3] = { 0.94, 0.80, 0.68 };
            double sw = shape512[level] * ((double)canvas->w / 512.0);
            double x[5], y[5];
            heart_plane_square(&v, level, loop_pos, &p, 0, 0);
            if (level < 2) {
                static const enum shape order[2] = { SHAPE_PENTAGON, SHAPE_TRIANGLE };
                for (int o = 0; o < 2; o++) {
                    figure_vertices(&v, level, order[o], loop_pos, &p, 1, 0, x, y);
                    outline(canvas, x, y, sides[order[o]], sw, colour[order[o]], ink[level]);
                }
            }
        } else if (heart >= 2) {
            if (level < 2) {
                static const double shape512[2] = { 6.0, 4.5 };
                static const double ink[2] = { 0.94, 0.80 };
                double sw = shape512[level] * ((double)canvas->w / 512.0);
                double x[5], y[5];
                static const enum shape order[2] = { SHAPE_PENTAGON, SHAPE_TRIANGLE };
                if (heart >= 3) {
                    /* The construction pentagram: every second vertex, unit weight, 0.22. */
                    uint32_t pc = heart >= 4 ? heart_rgb(4, level, SHAPE_PENTAGON)
                                             : colour[SHAPE_PENTAGON];
                    figure_vertices(&v, level, SHAPE_PENTAGON, loop_pos, &p, 1, 0, x, y);
                    for (int j = 0; j < 5; j++)
                        sigl_line_aa(canvas, x[j], y[j], x[(j + 2) % 5], y[(j + 2) % 5],
                                     v.unit, pc, 0.22);
                }
                for (int o = 0; o < 2; o++) {
                    uint32_t pc = heart >= 4 ? heart_rgb(4, level, order[o]) : colour[order[o]];
                    /* The inner of the two triangles, one step lighter. Stroke and alpha stay. */
                    if (heart == 13 && level == 1 && order[o] == SHAPE_TRIANGLE)
                        continue;
                    if ((heart == 11 || heart == 12) && level == 1 && order[o] == SHAPE_TRIANGLE)
                        pc = 0x909090u;
                    figure_vertices(&v, level, order[o], loop_pos, &p, 1, 0, x, y);
                    outline(canvas, x, y, sides[order[o]], sw, pc, ink[level]);
                }
            }
        } else if (depth) draw_depth_level(&v, level, loop_pos, &p, legible ? 2 : squares ? 1 : 0);
        else draw_level_parts(&v, level, loop_pos, &p, 0);
        if (heart >= 6 && level == 2) {
            struct avatar_ring_point ya[4], xa[4];
            double r = level_radius(&v, 2);
            double fold = -SCENE_TAU * loop_pos;
            uint32_t col = heart_rgb(4, 2, SHAPE_SQUARE);
            double len = 0.22 * r;
            heart_diamond_points(0, r, fold, ya);
            heart_diamond_points(1, r, fold + SCENE_PI / 2.0, xa);
            for (int i = 0; i < 4; i++)
                sigl_line_aa(canvas, v.cx + ya[i].x, v.cy - ya[i].y,
                             v.cx + xa[i].x, v.cy - xa[i].y, v.unit, col, 0.22);
            /* Small L: +X red, +Y green. +Z points away from the viewer and is not drawn.
             * heart-eye and heart-tri draw a wider L after the fronts. */
            if (heart < 10) {
                sigl_line_aa(canvas, v.cx, v.cy, v.cx + len, v.cy, v.unit, 0xFF3030, 0.45);
                sigl_line_aa(canvas, v.cx, v.cy, v.cx, v.cy - len, v.unit, 0x18FF18, 0.45);
            }
        }
    }
    if (squares && !legible) {
        double u = v.unit, dot = 4.5 * u;
        for (int k = SHAPE_TRIANGLE; k < SHAPE_COUNT; k++) {
            if (k == SHAPE_SQUARE) continue;
            double x[5], y[5];
            figure_vertices(&v, 0, k, loop_pos, &p, 1, 0, x, y);
            for (int j = 0; j < sides[k]; j++)
                sigl_disc_aa(canvas, x[j], y[j], dot, 0x73767e, 0.95);
            figure_vertices(&v, 1, k, loop_pos, &p, 1, 0, x, y);
            for (int j = 0; j < sides[k]; j++) {
                sigl_disc_aa(canvas, x[j], y[j], 2.5 * u, 0xf6f6f6, 0.9);
                sigl_ring_aa(canvas, x[j], y[j], 2.5 * u, u, colour[k], 0.8, 0, 0);
            }
        }
        {
            double x[4], y[4];
            square_plane(&v, 0, square_pose(0), x, y);
            for (int j = 0; j < 4; j++)
                sigl_disc_aa(canvas, x[j], y[j], dot, 0x73767e, 0.95);
            square_plane(&v, 1, square_pose(1), x, y);
            for (int j = 0; j < 4; j++) {
                sigl_disc_aa(canvas, x[j], y[j], 2.5 * u, 0xf6f6f6, 0.9);
                sigl_ring_aa(canvas, x[j], y[j], 2.5 * u, u, colour[SHAPE_SQUARE], 0.8, 0, 0);
            }
        }
    } else if (!legible && !heart) draw_vertices(&v, loop_pos, &p);
    for(int level=SCENE_LEVELS-1;level>=0;level--) {
        if ((legible || heart) && level > 2) continue;
        double ring_alpha = heart ? (level == 0 ? 0.94 : level == 1 ? 0.80 : 0.68)
                           : squares ? squares_ink_alpha(level, legible)
                           : depth ? depth_alpha[level] : level_alpha[level];
        if (squares)
            avatar_mask_composite(canvas, &square_masks[level], colour[SHAPE_SQUARE],
                                  squares_ink_alpha(level, legible), 1);
        if (heart && level == 2) {
            uint32_t fold_rgb = heart >= 4 ? heart_rgb(4, 2, SHAPE_SQUARE) : colour[SHAPE_SQUARE];
            avatar_mask_composite(canvas, &square_masks[level], fold_rgb, 0.68, 1);
            if (heart >= 6)
                avatar_mask_composite(canvas, &gem, fold_rgb, 0.68, 1);
        }
        if (heart == 13 && level == 1)
            avatar_mask_composite(canvas, &trifold, 0x909090u, 0.80, 1);
        if (heart >= 4)
            avatar_mask_composite(canvas, &masks[level], heart_rgb(4, level, SHAPE_CIRCLE),
                                  ring_alpha, 1);
        else
            avatar_ring_composite(canvas,&masks[level],ring_alpha,1);
        if (heart == 9 && level == 0)
            avatar_mask_composite(canvas, &hoop, heart_rgb(4, 0, SHAPE_CIRCLE),
                                  ring_alpha, 1);
        /* Before the middle ring. Its stroke covers the tips that pass it. */
        if (heart == 11 && level == 2) heart_enclose_triangle(&v, 0xB4B4B4u, 0.28);
        if (heart == 12 && level == 2) heart_enclose_triangle(&v, 0x747474u, 0.80);
        avatar_ring_mask_free(&masks[level]);
        avatar_ring_mask_free(&square_masks[level]);
    }
    avatar_ring_mask_free(&gem);
    avatar_ring_mask_free(&hoop);
    avatar_ring_mask_free(&trifold);
    if (heart == 10 || heart == 11 || heart == 12 || heart == 13) {
        /* Stationary eye, then the L on top of it. Both sit in front of the
         * inner fronts: at the flat pose the second diamond is a horizontal
         * line through the centre and would otherwise hide the marker.
         * heart-pyramid uses 0.34. heart-body uses 0.50. */
        double r = level_radius(&v, 2);
        double len = 0.22 * r;
        double eye_w = 1.5 * ((double)canvas->w / 512.0);
        double mark = 3.5 * ((double)canvas->w / 512.0);
        double eye_a = heart == 13 ? 0.50 : heart == 12 ? 0.34 : 0.16;
        double ex[4] = { v.cx + r, v.cx, v.cx - r, v.cx };
        double ey[4] = { v.cy, v.cy - r * 0.5, v.cy, v.cy + r * 0.5 };
        outline(canvas, ex, ey, 4, eye_w, heart_rgb(4, 2, SHAPE_SQUARE), eye_a);
        sigl_line_aa(canvas, v.cx, v.cy, v.cx + len, v.cy, mark, 0xFF3030, 0.45);
        sigl_line_aa(canvas, v.cx, v.cy, v.cx, v.cy - len, mark, 0x18FF18, 0.45);
    }
    for (int y = 0; y < canvas->h; y++)
        for (int x = 0; x < canvas->w; x++)
            if (hypot(x + 0.5 - v.cx, y + 0.5 - v.cy) > safe)
                *sigl_px(canvas, x, y) = ground;
    return 0;
}

/* Design note (unreviewed by Solomon): the existing outer green circle becomes
 * the avatar frame. No tangent construction squares, axes or exterior dial.
 * Inset polygon vertices/dots so all artwork stays inside the circular frame. */
int scene_draw_avatar(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, GRAPHITE_BG, 0, 0, 0, 0);
}

int scene_draw_avatar_ground(sigl_canvas *canvas, long frame_no, long period_frames,
                             uint32_t ground)
{
    return avatar_draw(canvas, frame_no, period_frames, ground, 0, 0, 0, 0);
}

int scene_draw_avatar_depth(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, 0xFFFFFFu, 1, 0, 0, 0);
}

int scene_draw_avatar_squares(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 1, 1, 0, 0);
}

int scene_draw_avatar_squares_legible(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 1, 1, 1, 0);
}

int scene_draw_avatar_heart(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 1);
}

int scene_draw_avatar_heart_z(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 2);
}

int scene_draw_avatar_heart_soft(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 3);
}

int scene_draw_avatar_heart_tone(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 4);
}

int scene_draw_avatar_heart_back(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 5);
}

int scene_draw_avatar_heart_gem(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 6);
}

int scene_draw_avatar_heart_midy(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 7);
}

int scene_draw_avatar_heart_sphere(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 8);
}

int scene_draw_avatar_heart_hoop(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 9);
}

int scene_draw_avatar_heart_eye(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 10);
}

int scene_draw_avatar_heart_tri(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 11);
}

int scene_draw_avatar_heart_pyramid(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 12);
}

int scene_draw_avatar_heart_body(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 13);
}

int scene_draw_avatar_heart_nested(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 14);
}

int scene_draw_avatar_heart_final(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return avatar_draw(canvas, frame_no, period_frames, SCENE_SQUARES_BG, 0, 0, 0, 15);
}


/* Four depths remain optional; the committed rings mode stays unchanged.
 * Design note (unreviewed by Solomon): N is the non-folding Z category, not a
 * fourth spatial axis. A Latin category row necessarily contains X and Y, so
 * full balance cannot also make all four innermost shapes non-folding. Retain
 * non-folding circle/triangle inside and explicitly accept Y/X square/pentagon. */
enum layers_rotation { LAYERS_X, LAYERS_Z, LAYERS_Y, LAYERS_NONFOLDING_Z };
static const enum layers_rotation layers_axis[4][4] = {
    { LAYERS_Z, LAYERS_Y, LAYERS_X, LAYERS_NONFOLDING_Z },
    { LAYERS_X, LAYERS_NONFOLDING_Z, LAYERS_Z, LAYERS_Y },
    { LAYERS_Y, LAYERS_X, LAYERS_NONFOLDING_Z, LAYERS_Z },
    { LAYERS_NONFOLDING_Z, LAYERS_Z, LAYERS_Y, LAYERS_X }
};

static int layers_folding(enum layers_rotation axis)
{
    return axis == LAYERS_X || axis == LAYERS_Y;
}

static int layers_rate(int level, int shape)
{
    static const int rates[4][4] = {
        { 4, 3, 2, 1 }, { 2, 1, 4, 3 }, { 1, 4, 3, 2 }, { 3, 2, 1, 4 }
    };
    return rates[level][shape];
}

static struct avatar_ring_point layers_project(double x, double y,
                                                enum layers_rotation axis, double angle)
{
    double c = cos(angle), t = sin(angle);
    if (axis == LAYERS_X) return (struct avatar_ring_point){ x, y * c, -y * t };
    if (axis == LAYERS_Y) return (struct avatar_ring_point){ x * c, y, x * t };
    return (struct avatar_ring_point){ x * c - y * t, x * t + y * c, 0 };
}

static void layers_merge(struct avatar_ring_mask *mask, const sigl_canvas *scratch, int front)
{
    size_t plane = front ? (size_t)mask->w * mask->h : 0;
    for (int y = 0; y < mask->h; y++)
        for (int x = 0; x < mask->w; x++) {
            size_t j = plane + (size_t)y * mask->w + x;
            unsigned char cover = (unsigned char)(*sigl_px(scratch, x, y) & 255);
            if (cover > mask->coverage[j]) mask->coverage[j] = cover;
        }
}

/* Rasterize one depth-clipped edge into coverage, merging by max. Individual
 * segments stay well-defined at edge-on projection, unlike a retracing closed
 * polygon stroke. Zero-length projected edges retain one round endpoint. */
static int layers_edge(struct avatar_ring_mask *mask, sigl_canvas *scratch,
                        struct avatar_ring_point a, struct avatar_ring_point b,
                        double cx, double cy, double width, int front)
{
    sigl_fill(scratch, 0);
    if (sigl_line_aa(scratch, cx + a.x, cy - a.y,
                     cx + b.x, cy - b.y, width, 0xffffff, 1) < 0) return -1;
    layers_merge(mask, scratch, front);
    // Max-union round endpoints converge continuously as an edge collapses.
    sigl_fill(scratch, 0);
    sigl_disc_aa(scratch, cx + a.x, cy - a.y, width / 2, 0xffffff, 1);
    layers_merge(mask, scratch, front);
    sigl_fill(scratch, 0);
    sigl_disc_aa(scratch, cx + b.x, cy - b.y, width / 2, 0xffffff, 1);
    layers_merge(mask, scratch, front);
    return 0;
}

/* axis_x 0 folds about Y: x' = x cos, z' = x sin, y unchanged.
 * axis_x 1 folds about X: y' = y cos, z' = -y sin, x unchanged.
 * The X form matches the circle fold's depth sign. */
static int square_fold_mask(struct avatar_ring_mask *mask, const struct view *v,
                            int level, double angle, double width, int flat_incoming,
                            int axis_x)
{
    double radius = level_radius(v, level);
    double extent = radius + width + 2;
    int x0 = (int)floor(v->cx - extent), y0 = (int)floor(v->cy - extent);
    int x1 = (int)ceil(v->cx + extent), y1 = (int)ceil(v->cy + extent);
    struct avatar_ring_point pts[4];
    double orient = square_pose(level);
    double c = cos(angle), s = sin(angle);
    sigl_canvas *scratch;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > v->canvas->w) x1 = v->canvas->w;
    if (y1 > v->canvas->h) y1 = v->canvas->h;
    mask->x = x0; mask->y = y0; mask->w = x1 - x0; mask->h = y1 - y0;
    mask->coverage = calloc((size_t)mask->w * (size_t)mask->h, 2);
    if (!mask->coverage) return -1;
    scratch = sigl_canvas_alloc(mask->w, mask->h);
    if (!scratch) {
        int saved = errno;
        avatar_ring_mask_free(mask);
        errno = saved;
        return -1;
    }
    for (int i = 0; i < 4; i++) {
        double th = SCENE_PI / 2.0 + orient + SCENE_TAU * i / 4.0;
        double x = radius * cos(th), y = radius * sin(th);
        pts[i] = axis_x ? (struct avatar_ring_point){ x, y * c, -y * s }
                        : (struct avatar_ring_point){ x * c, y, x * s };
    }
    for (int i = 0; i < 4; i++) {
        struct avatar_ring_point a = pts[i], b = pts[(i + 1) % 4];
        double cx = v->cx - x0, cy = v->cy - y0;
        if (flat_incoming && a.z == 0.0 && b.z == 0.0) {
            /* Negative fold, the heart square: the side that was in front
             * on the way into the flat pose stays in front. */
            int front = axis_x ? 0.5 * (a.y + b.y) <= 0.0
                               : 0.5 * (a.x + b.x) >= 0.0;
            if (layers_edge(mask, scratch, a, b, cx, cy, width, front) < 0)
                goto failure;
        } else if ((a.z < 0) != (b.z < 0)) {
            double t = a.z / (a.z - b.z);
            struct avatar_ring_point cut = { a.x + t * (b.x - a.x),
                a.y + t * (b.y - a.y), 0 };
            if (layers_edge(mask, scratch, a, cut, cx, cy, width, a.z >= 0) < 0
                || layers_edge(mask, scratch, cut, b, cx, cy, width, b.z >= 0) < 0)
                goto failure;
        } else if (layers_edge(mask, scratch, a, b, cx, cy, width, a.z >= 0) < 0)
            goto failure;
    }
    sigl_canvas_free(scratch);
    return 0;
failure:
    {
        int saved = errno;
        sigl_canvas_free(scratch);
        avatar_ring_mask_free(mask);
        errno = saved;
        return -1;
    }
}

/* Upright triangle. The fold matches square_fold_mask, including the flat tie. */
static int triangle_fold_mask(struct avatar_ring_mask *mask, const struct view *v,
                              double radius, double angle, double width,
                              int flat_incoming, int axis_x)
{
    double extent = radius + width + 2;
    int x0 = (int)floor(v->cx - extent), y0 = (int)floor(v->cy - extent);
    int x1 = (int)ceil(v->cx + extent), y1 = (int)ceil(v->cy + extent);
    struct avatar_ring_point pts[3];
    double c = cos(angle), s = sin(angle);
    sigl_canvas *scratch;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > v->canvas->w) x1 = v->canvas->w;
    if (y1 > v->canvas->h) y1 = v->canvas->h;
    mask->x = x0; mask->y = y0; mask->w = x1 - x0; mask->h = y1 - y0;
    mask->coverage = calloc((size_t)mask->w * (size_t)mask->h, 2);
    if (!mask->coverage) return -1;
    scratch = sigl_canvas_alloc(mask->w, mask->h);
    if (!scratch) {
        int saved = errno;
        avatar_ring_mask_free(mask);
        errno = saved;
        return -1;
    }
    for (int i = 0; i < 3; i++) {
        double th = SCENE_PI / 2.0 + SCENE_TAU * i / 3.0;
        double x = radius * cos(th), y = radius * sin(th);
        pts[i] = axis_x ? (struct avatar_ring_point){ x, y * c, -y * s }
                        : (struct avatar_ring_point){ x * c, y, x * s };
    }
    for (int i = 0; i < 3; i++) {
        struct avatar_ring_point a = pts[i], b = pts[(i + 1) % 3];
        double cx = v->cx - x0, cy = v->cy - y0;
        if (flat_incoming && a.z == 0.0 && b.z == 0.0) {
            int front = axis_x ? 0.5 * (a.y + b.y) <= 0.0
                               : 0.5 * (a.x + b.x) >= 0.0;
            if (layers_edge(mask, scratch, a, b, cx, cy, width, front) < 0)
                goto tri_failure;
        } else if ((a.z < 0) != (b.z < 0)) {
            double t = a.z / (a.z - b.z);
            struct avatar_ring_point cut = { a.x + t * (b.x - a.x),
                a.y + t * (b.y - a.y), 0 };
            if (layers_edge(mask, scratch, a, cut, cx, cy, width, a.z >= 0) < 0
                || layers_edge(mask, scratch, cut, b, cx, cy, width, b.z >= 0) < 0)
                goto tri_failure;
        } else if (layers_edge(mask, scratch, a, b, cx, cy, width, a.z >= 0) < 0)
            goto tri_failure;
    }
    sigl_canvas_free(scratch);
    return 0;
tri_failure:
    {
        int saved = errno;
        sigl_canvas_free(scratch);
        avatar_ring_mask_free(mask);
        errno = saved;
        return -1;
    }
}

static uint32_t nested_mix(uint32_t a, uint32_t b, double t)
{
    int out[3];
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    for (int i = 0; i < 3; i++) {
        int shift = 16 - 8 * i;
        int av = (int)((a >> shift) & 255);
        int bv = (int)((b >> shift) & 255);
        out[i] = av + (int)((bv - av) * t + 0.5);
    }
    return ((uint32_t)out[0] << 16) | ((uint32_t)out[1] << 8) | (uint32_t)out[2];
}

static int nested_arc(sigl_canvas *canvas, const struct view *v, double radius, double tilt,
                      double width, int axis_y, double a0, double a1, int steps,
                      uint32_t rgb, double alpha)
{
    sigl_pt pts[65];
    if (steps < 1) steps = 1;
    if (steps > 63) steps = 63;
    for (int i = 0; i <= steps; i++) {
        double a = a0 + (a1 - a0) * (double)i / (double)steps;
        struct avatar_ring_point p = axis_y ? avatar_ring_vertex_y(radius, tilt, a)
                                           : avatar_ring_vertex(radius, tilt, a);
        pts[i] = (sigl_pt){ v->cx + p.x, v->cy - p.y };
    }
    return sigl_stroke_poly_aa(canvas, pts, (size_t)steps + 1, 0, width, rgb, alpha);
}

/* Semicircles meet at the fold-axis poles. Each half is stroked up to the
 * exact pole, the last bit of arc fades toward the other tone, and a round
 * cap of the midpoint colour covers the join. An edge-on ring is one stroke. */
static int nested_ring(sigl_canvas *canvas, const struct view *v, double radius, double tilt,
                       double width, int axis_y, int front_pass,
                       uint32_t front_rgb, uint32_t back_rgb, double alpha)
{
    double poles[2], window;
    uint32_t mid = nested_mix(back_rgb, front_rgb, 0.5);
    if (fabs(cos(tilt)) * 2.0 * radius < width) {
        struct avatar_ring_point a, b;
        sigl_pt seg[2];
        if (!front_pass) return 0;
        if (axis_y) {
            a = avatar_ring_vertex_y(radius, tilt, SCENE_PI / 2);
            b = avatar_ring_vertex_y(radius, tilt, 3 * SCENE_PI / 2);
        } else {
            a = avatar_ring_vertex(radius, tilt, 0);
            b = avatar_ring_vertex(radius, tilt, SCENE_PI);
        }
        seg[0] = (sigl_pt){ v->cx + a.x, v->cy - a.y };
        seg[1] = (sigl_pt){ v->cx + b.x, v->cy - b.y };
        if (sigl_stroke_poly_aa(canvas, seg, 2, 0, width, mid, alpha) < 0) return -1;
        sigl_disc_aa(canvas, seg[0].x, seg[0].y, width * 0.5, mid, alpha);
        sigl_disc_aa(canvas, seg[1].x, seg[1].y, width * 0.5, mid, alpha);
        return 0;
    }
    if (axis_y) {
        poles[0] = SCENE_PI / 2;
        poles[1] = 3 * SCENE_PI / 2;
    } else {
        poles[0] = 0;
        poles[1] = SCENE_PI;
    }
    window = 2.0 * width / radius;
    if (window < 0.08) window = 0.08;
    if (window > 0.4) window = 0.4;
    for (int half = 0; half < 2; half++) {
        double a0 = half == 0 ? poles[0] : poles[1];
        double a1 = half == 0 ? poles[1] : poles[0] + SCENE_TAU;
        double mid_a = 0.5 * (a0 + a1);
        struct avatar_ring_point m = axis_y ? avatar_ring_vertex_y(radius, tilt, mid_a)
                                           : avatar_ring_vertex(radius, tilt, mid_a);
        int is_front = fabs(m.z) > 1e-8 ? m.z > 0
                     : axis_y ? cos(mid_a) >= 0 : sin(mid_a) >= 0;
        uint32_t rgb;
        int blend_steps;
        if (is_front != front_pass) continue;
        rgb = is_front ? front_rgb : back_rgb;
        blend_steps = 3;
        for (int band = 0; band < 5; band++) {
            double u0 = (double)band / 5.0, u1 = (double)(band + 1) / 5.0;
            double tc = is_front ? 0.5 + 0.5 * (u0 + u1) * 0.5
                                 : 0.5 - 0.5 * (u0 + u1) * 0.5;
            uint32_t bc = nested_mix(back_rgb, front_rgb, tc);
            if (nested_arc(canvas, v, radius, tilt, width, axis_y,
                           a0 + window * u0, a0 + window * u1, blend_steps, bc, alpha) < 0)
                return -1;
            if (nested_arc(canvas, v, radius, tilt, width, axis_y,
                           a1 - window * u1, a1 - window * u0, blend_steps, bc, alpha) < 0)
                return -1;
        }
        if (nested_arc(canvas, v, radius, tilt, width, axis_y, a0 + window, a1 - window,
                       32, rgb, alpha) < 0) return -1;
    }
    if (front_pass)
        for (int i = 0; i < 2; i++) {
            struct avatar_ring_point p = axis_y ? avatar_ring_vertex_y(radius, tilt, poles[i])
                                               : avatar_ring_vertex(radius, tilt, poles[i]);
            sigl_disc_aa(canvas, v->cx + p.x, v->cy - p.y, width * 0.5, mid, alpha);
        }
    return 0;
}

/* In-plane polygons of one depth, farther shapes first: triangle, square, pentagon. */
static void nested_shapes(const struct view *v, int level, double loop_pos,
                          const struct phases *p, int triangle)
{
    double sw = nested_shape_stroke(v->canvas->w, level);
    double cw = sw * 0.25;
    double alpha = nested_alpha(level);
    double x[5], y[5];
    if (triangle) {
        figure_vertices(v, level, SHAPE_TRIANGLE, loop_pos, p, 1, 0, x, y);
        outline(v->canvas, x, y, 3, sw, heart_rgb(4, level, SHAPE_TRIANGLE), alpha);
    }
    square_plane(v, level, square_pose(level), x, y);
    outline(v->canvas, x, y, 4, cw, heart_rgb(4, level, SHAPE_SQUARE), 0.25);
    figure_vertices(v, level, SHAPE_SQUARE, loop_pos, p, 1, square_pose(level), x, y);
    outline(v->canvas, x, y, 4, sw, heart_rgb(4, level, SHAPE_SQUARE), alpha);
    figure_vertices(v, level, SHAPE_PENTAGON, loop_pos, p, 1, 0, x, y);
    for (int j = 0; j < 5; j++)
        sigl_line_aa(v->canvas, x[j], y[j], x[(j + 2) % 5], y[(j + 2) % 5],
                     cw, heart_rgb(4, level, SHAPE_PENTAGON), 0.25);
    outline(v->canvas, x, y, 5, sw, heart_rgb(4, level, SHAPE_PENTAGON), alpha);
}

static int heart_nested_paint(sigl_canvas *canvas, struct view *v, double loop_pos,
                              const struct phases *p, struct avatar_ring_mask *rings,
                              struct avatar_ring_mask *y_plane,
                              struct avatar_ring_mask *x_plane,
                              struct avatar_ring_mask *trifold, double frame_radius,
                              double safe, uint32_t ground, int pyramid_dark)
{
    double w0 = nested_circle_stroke(canvas->w, 0);
    double w1 = nested_circle_stroke(canvas->w, 1);
    double w2 = nested_circle_stroke(canvas->w, 2);
    double tilt0 = avatar_ring_tilt(loop_pos) * avatar_ring_turns(0);
    double tilt1 = avatar_ring_tilt(loop_pos) * avatar_ring_turns(1);
    double tilt2 = avatar_ring_tilt(loop_pos) * avatar_ring_turns(2);
    double r1 = level_radius(v, 1), r2 = level_radius(v, 2);
    uint32_t blue = heart_rgb(4, 2, SHAPE_SQUARE);
    uint32_t mid_g = heart_rgb(4, 1, SHAPE_CIRCLE);
    uint32_t in_g = heart_rgb(4, 2, SHAPE_CIRCLE);
    double tri_a = nested_alpha(1);
    (void)rings;
    sigl_fill(canvas, ground);
    /* Farthest first: outer back, inner back, inner contents, inner front,
     * pyramid, middle band, outer shapes, outer front. */
    if (nested_ring(canvas, v, frame_radius, tilt0, w0, 0, 0, 0x18FF18u, 0x41E341u,
                    nested_alpha(0)) < 0) return -1;
    if (nested_ring(canvas, v, r2, tilt2, w2, 0, 0, in_g, in_g, nested_alpha(2)) < 0)
        return -1;
    avatar_mask_composite(canvas, y_plane, blue, nested_alpha(2), 0);
    avatar_mask_composite(canvas, x_plane, blue, nested_alpha(2), 0);
    avatar_mask_composite(canvas, y_plane, blue, nested_alpha(2), 1);
    avatar_mask_composite(canvas, x_plane, blue, nested_alpha(2), 1);
    {
        double x[4], y[4];
        for (int j = 0; j < 4; j++) vertex(v, r2, 4, 0, j, &x[j], &y[j]);
        outline(canvas, x, y, 4, nested_shape_stroke(canvas->w, 2), blue, nested_alpha(2));
    }
    {
        double eye_w = nested_shape_stroke(canvas->w, 2) * 0.5;
        double mark = nested_shape_stroke(canvas->w, 2);
        double len = r2 * 0.25;
        double ex[4] = { v->cx + r2, v->cx, v->cx - r2, v->cx };
        double ey[4] = { v->cy, v->cy - r2 * 0.5, v->cy, v->cy + r2 * 0.5 };
        outline(canvas, ex, ey, 4, eye_w, blue, 0.5);
        sigl_line_aa(canvas, v->cx, v->cy, v->cx + len, v->cy, mark, 0xFF3030u, 0.5);
        sigl_line_aa(canvas, v->cx, v->cy, v->cx, v->cy - len, mark, 0x18FF18u, 0.5);
    }
    if (nested_ring(canvas, v, r2, tilt2, w2, 0, 1, in_g, in_g, nested_alpha(2)) < 0)
        return -1;
    {
        double x[3], y[3];
        for (int j = 0; j < 3; j++) vertex(v, r1, 3, 0, j, &x[j], &y[j]);
        /* heart-final: one ink step darker than the rotating triangle, same alpha. */
        uint32_t pyramid = pyramid_dark ? 0x303030u : 0x6B6B6Bu;
        double pyramid_a = pyramid_dark ? 0.75 : nested_alpha(2);
        outline(canvas, x, y, 3, nested_shape_stroke(canvas->w, 1), pyramid, pyramid_a);
    }
    if (nested_ring(canvas, v, r1, tilt1, w1, 1, 0, mid_g, mid_g, nested_alpha(1)) < 0)
        return -1;
    avatar_mask_composite(canvas, trifold, heart_rgb(4, 1, SHAPE_TRIANGLE), tri_a, 0);
    avatar_mask_composite(canvas, trifold, heart_rgb(4, 1, SHAPE_TRIANGLE), tri_a, 1);
    nested_shapes(v, 1, loop_pos, p, 0);
    if (nested_ring(canvas, v, r1, tilt1, w1, 1, 1, mid_g, mid_g, nested_alpha(1)) < 0)
        return -1;
    nested_shapes(v, 0, loop_pos, p, 1);
    if (nested_ring(canvas, v, frame_radius, tilt0, w0, 0, 1, 0x18FF18u, 0x41E341u,
                    nested_alpha(0)) < 0) return -1;
    for (int y = 0; y < canvas->h; y++)
        for (int x = 0; x < canvas->w; x++)
            if (hypot(x + 0.5 - v->cx, y + 0.5 - v->cy) > safe)
                *sigl_px(canvas, x, y) = ground;
    return 0;
}

static int layers_mask_create(struct avatar_ring_mask *mask, const struct view *v,
                              double radius, double angle, enum layers_rotation axis,
                              int shape, double width, double orient)
{
    double extent = radius + width + 2;
    int x0 = (int)floor(v->cx - extent), y0 = (int)floor(v->cy - extent);
    int x1 = (int)ceil(v->cx + extent), y1 = (int)ceil(v->cy + extent);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > v->canvas->w) x1 = v->canvas->w;
    if (y1 > v->canvas->h) y1 = v->canvas->h;
    mask->x = x0; mask->y = y0; mask->w = x1 - x0; mask->h = y1 - y0;
    mask->coverage = calloc((size_t)mask->w * mask->h, 2);
    if (!mask->coverage) return -1;
    sigl_canvas *scratch = sigl_canvas_alloc(mask->w, mask->h);
    if (!scratch) {
        int saved = errno;
        avatar_ring_mask_free(mask);
        errno = saved;
        return -1;
    }
    double cx = v->cx - x0, cy = v->cy - y0;
    if (shape == SHAPE_CIRCLE && !layers_folding(axis)) {
        // Uniform in-plane circles have no observable rotation: avoid AA phase shimmer.
        sigl_fill(scratch, 0);
        sigl_ring_aa(scratch, cx, cy, radius, width, 0xffffff, 1, 0, 0);
        layers_merge(mask, scratch, 1);
    } else if (shape == SHAPE_CIRCLE) {
        for (int quarter = 0; quarter < 4; quarter++) {
            sigl_pt points[129];
            double start = quarter * SCENE_PI / 2;
            double mid = start + SCENE_PI / 4;
            struct avatar_ring_point p = layers_project(radius * cos(mid), radius * sin(mid),
                                                         axis, angle);
            for (int i = 0; i <= 128; i++) {
                double theta = start + SCENE_PI / 2 * i / 128;
                struct avatar_ring_point q = layers_project(radius * cos(theta),
                                                             radius * sin(theta), axis, angle);
                points[i] = (sigl_pt){ cx + q.x, cy - q.y };
            }
            sigl_fill(scratch, 0);
            if (sigl_stroke_poly_aa(scratch, points, 129, 0, width, 0xffffff, 1) < 0)
                goto failure;
            layers_merge(mask, scratch, p.z >= 0);
        }
    } else {
        struct avatar_ring_point points[5];
        for (int i = 0; i < sides[shape]; i++) {
            double theta = SCENE_PI / 2 + SCENE_TAU * i / sides[shape];
            /* A zero orient keeps the approved vertex angle bit-for-bit. */
            if (orient != 0.0) theta += orient;
            points[i] = layers_project(radius * cos(theta), radius * sin(theta), axis, angle);
        }
        for (int i = 0; i < sides[shape]; i++) {
            struct avatar_ring_point a = points[i], b = points[(i + 1) % sides[shape]];
            if ((a.z < 0) != (b.z < 0)) {
                double t = a.z / (a.z - b.z);
                struct avatar_ring_point cut = { a.x + t * (b.x - a.x),
                    a.y + t * (b.y - a.y), 0 };
                if (layers_edge(mask, scratch, a, cut, cx, cy, width, a.z >= 0) < 0
                    || layers_edge(mask, scratch, cut, b, cx, cy, width, b.z >= 0) < 0)
                    goto failure;
            } else if (layers_edge(mask, scratch, a, b, cx, cy, width, a.z >= 0) < 0)
                goto failure;
        }
    }
    sigl_canvas_free(scratch);
    return 0;
failure:
    {
        int saved = errno;
        sigl_canvas_free(scratch);
        avatar_ring_mask_free(mask);
        errno = saved;
        return -1;
    }
}

/* Zero offsets return the same angle the approved layers loop has always used. */
static double layers_cell_angle(int level, int shape, double pos, const double *fold_phase)
{
    double angle = SCENE_TAU * pos * layers_rate(level, shape);
    if (!fold_phase) return angle;
    double turn = fold_phase[level * SHAPE_COUNT + shape];
    if (turn == 0.0) return angle;
    return angle + SCENE_TAU * turn;
}

/* In-plane orientation before a fold. Ignored for circles and for Z/N cells,
 * whose only phase is the spin already stored in fold_phase. */
static double layers_cell_orient(int level, int shape, const double *orient_phase)
{
    if (!orient_phase || shape == SHAPE_CIRCLE) return 0.0;
    if (!layers_folding(layers_axis[level][shape])) return 0.0;
    double turn = orient_phase[level * SHAPE_COUNT + shape];
    if (turn == 0.0) return 0.0;
    return SCENE_TAU * turn;
}

/* The approved layers fit: unit, safe inset, and outer radius, in that order. */
static double layers_fit(sigl_canvas *canvas, struct view *v)
{
    *v = view_of(canvas);
    v->unit = canvas->w / 960.0;
    double safe = canvas->w / 2.0 - 4;
    double outer_width = fmax(1.0, v->unit * 1.5);
    v->radius = fmax(0.5, safe - outer_width * 1.4 - 1);
    return safe;
}

static int layers_draw(sigl_canvas *canvas, long frame_no, long period_frames,
                       const double *fold_phase, const double *orient_phase)
{
    assert(canvas && canvas->w == canvas->h && canvas->w >= 16);
    assert(frame_no >= 0 && period_frames > 0);
    struct avatar_ring_mask masks[4][SHAPE_COUNT] = {{{0}}};
    struct view v;
    double safe = layers_fit(canvas, &v);
    double pos = loop_position(frame_no, period_frames);
    for (int level = 0; level < 4; level++)
        for (int shape = 0; shape < SHAPE_COUNT; shape++) {
            double width = fmax(1.0, v.unit * (1.5 - 0.1 * level));
            if (shape == SHAPE_CIRCLE) width *= 1.4;
            double angle = layers_cell_angle(level, shape, pos, fold_phase);
            double orient = layers_cell_orient(level, shape, orient_phase);
            if (layers_mask_create(&masks[level][shape], &v, level_radius(&v, level),
                                    angle, layers_axis[level][shape], shape, width,
                                    orient) < 0) goto failure;
        }
    draw_ground(canvas);
    static const int order[SHAPE_COUNT] = { SHAPE_CIRCLE, SHAPE_SQUARE,
                                           SHAPE_PENTAGON, SHAPE_TRIANGLE };
    // Back folds, then non-folding middle planes, then front folds.
    for (int pass = 0; pass < 3; pass++)
        for (int level = 3; level >= 0; level--) {
            for (int o = 0; o < SHAPE_COUNT; o++) {
                int shape = order[o];
                int folding = layers_folding(layers_axis[level][shape]);
                if ((pass == 1) == folding) continue;
                avatar_mask_composite(canvas, &masks[level][shape], colour[shape],
                                       level_alpha[level], pass != 0);
            }
        }
    for (int y = 0; y < canvas->h; y++)
        for (int x = 0; x < canvas->w; x++)
            if (hypot(x + 0.5 - v.cx, y + 0.5 - v.cy) > safe)
                *sigl_px(canvas, x, y) = GRAPHITE_BG;
    for (int level = 0; level < 4; level++)
        for (int shape = 0; shape < SHAPE_COUNT; shape++)
            avatar_ring_mask_free(&masks[level][shape]);
    return 0;
failure:
    {
        int saved = errno;
        for (int level = 0; level < 4; level++)
            for (int shape = 0; shape < SHAPE_COUNT; shape++)
                avatar_ring_mask_free(&masks[level][shape]);
        errno = saved;
        return -1;
    }
}

int scene_draw_avatar_layers(sigl_canvas *canvas, long frame_no, long period_frames)
{
    return layers_draw(canvas, frame_no, period_frames, NULL, NULL);
}

int scene_draw_avatar_layers_phased(sigl_canvas *canvas, long frame_no, long period_frames,
                                    const double fold_phase[16], const double orient[16])
{
    return layers_draw(canvas, frame_no, period_frames, fold_phase, orient);
}

/* Twelfths of a turn from choreograph seed 20261108. Zero entries keep the
 * approved angle. Orient applies only to folding polygons. */
static const int phases_fold_twelfths[16] = {
    0, 3, 9, 6, 0, 0, 0, 11, 0, 9, 1, 10, 0, 11, 0, 0
};
static const int phases_orient_twelfths[16] = {
    0, 2, 2, 0, 0, 0, 0, 7, 0, 1, 0, 0, 0, 0, 1, 11
};

void scene_layers_phases_offsets(double fold[16], double orient[16])
{
    for (int i = 0; i < 16; i++) {
        fold[i] = (double)phases_fold_twelfths[i] / 12.0;
        orient[i] = (double)phases_orient_twelfths[i] / 12.0;
    }
}

int scene_draw_avatar_phases(sigl_canvas *canvas, long frame_no, long period_frames)
{
    double fold[16], orient[16];
    scene_layers_phases_offsets(fold, orient);
    return layers_draw(canvas, frame_no, period_frames, fold, orient);
}

/* Sixtieths of a turn from choreograph --objective motif, seed 20261109.
 * The phase-only twelfths above are a different pose and stay as they are. */
static const int motifs_fold_steps[16] = {
    0, 105, 43, 24, 30, 10, 10, 30, 25, 30, 0, 7, 0, 19, 82, 16
};
static const int motifs_orient_steps[16] = {
    0, 5, 0, 0, 0, 0, 0, 18, 0, 15, 0, 0, 0, 0, 15, 42
};

void scene_layers_motifs_offsets(double fold[16], double orient[16])
{
    for (int i = 0; i < 16; i++) {
        fold[i] = (double)motifs_fold_steps[i] / 120.0;
        orient[i] = (double)motifs_orient_steps[i] / 120.0;
    }
}

int scene_draw_avatar_motifs(sigl_canvas *canvas, long frame_no, long period_frames)
{
    double fold[16], orient[16];
    scene_layers_motifs_offsets(fold, orient);
    return layers_draw(canvas, frame_no, period_frames, fold, orient);
}

/* Nested folding pairs, then the outer same-circle triangle and square.
 * Cells are depth-major, shape order circle, triangle, square, pentagon. */
static const int motif_cell[4][2] = {
    { 1, 9 }, { 2, 14 }, { 7, 15 }, { 1, 2 }
};

static double wrap_period(double a, double period)
{
    double x = fmod(a, period);
    if (x < 0) x += period;
    return x;
}

static double wrap_pi(double a)
{
    return wrap_period(a + SCENE_PI, SCENE_TAU) - SCENE_PI;
}

static void motif_points(int cell, double pos, const double *fold_phase,
                         const double *orient_phase, struct avatar_ring_point *pts,
                         double *radius, double *face)
{
    int level = cell / SHAPE_COUNT, shape = cell % SHAPE_COUNT;
    int n = sides[shape];
    double angle = layers_cell_angle(level, shape, pos, fold_phase);
    double orient = layers_cell_orient(level, shape, orient_phase);
    enum layers_rotation axis = layers_axis[level][shape];
    *radius = 1.0 / (double)(1 << level);
    *face = layers_folding(axis) ? fabs(cos(angle)) : 1.0;
    for (int i = 0; i < n; i++) {
        double theta = SCENE_PI / 2 + SCENE_TAU * i / n + orient;
        pts[i] = layers_project((*radius) * cos(theta), (*radius) * sin(theta), axis, angle);
    }
}

/* Screen pointing modulo one symmetry step. A mirror still lands on a vertex
 * of the same regular polygon, so the step is read from the vertex angles and
 * not from their original indices. 0 when any vertex has collapsed. */
static int motif_base(const struct avatar_ring_point *pts, int n, double radius, double *base)
{
    double step = SCENE_TAU / n;
    double sx = 0, sy = 0;
    double limit = 0.70 * radius;
    for (int i = 0; i < n; i++) {
        double a;
        if (hypot(pts[i].x, pts[i].y) < limit) return 0;
        a = atan2(pts[i].y, pts[i].x);
        sx += cos(n * a);
        sy += sin(n * a);
    }
    *base = wrap_period(atan2(sy, sx) / n, step);
    return 1;
}

static double half_step_quality(double base_a, double base_b, int n)
{
    double step = SCENE_TAU / n;
    double delta = wrap_period(base_a - base_b, step);
    double err = fabs(delta - step * 0.5);
    double tol = step * 0.25;
    if (err >= tol) return 0;
    return 1.0 - err / tol;
}

static int segments_cross(double ax, double ay, double bx, double by,
                          double cx, double cy, double dx, double dy)
{
    double abx = bx - ax, aby = by - ay, acx = cx - ax, acy = cy - ay;
    double adx = dx - ax, ady = dy - ay, cax = ax - cx, cay = ay - cy;
    double cdx = dx - cx, cdy = dy - cy, cbx = bx - cx, cby = by - cy;
    double d1 = acx * aby - acy * abx;
    double d2 = adx * aby - ady * abx;
    double d3 = cax * cdy - cay * cdx;
    double d4 = cbx * cdy - cby * cdx;
    return (d1 > 0) != (d2 > 0) && (d3 > 0) != (d4 > 0);
}

static int edge_crossings(const struct avatar_ring_point *a, int na,
                          const struct avatar_ring_point *b, int nb)
{
    int n = 0;
    for (int i = 0; i < na; i++)
        for (int j = 0; j < nb; j++)
            n += segments_cross(a[i].x, a[i].y, a[(i + 1) % na].x, a[(i + 1) % na].y,
                                b[j].x, b[j].y, b[(j + 1) % nb].x, b[(j + 1) % nb].y);
    return n;
}

static int motif_contained(int cell_a, int cell_b)
{
    int level_a = cell_a / SHAPE_COUNT, level_b = cell_b / SHAPE_COUNT;
    int shape = cell_a % SHAPE_COUNT;
    if (shape != cell_b % SHAPE_COUNT) return 0;
    double ra = 1.0 / (double)(1 << level_a);
    double rb = 1.0 / (double)(1 << level_b);
    double big = ra > rb ? ra : rb;
    double small = ra > rb ? rb : ra;
    return small < big * cos(SCENE_PI / sides[shape]) - 1e-12;
}

static double compound_sep(const struct avatar_ring_point *a, int na,
                           const struct avatar_ring_point *b, int nb, double *sep)
{
    double min_sep = SCENE_PI;
    for (int i = 0; i < na; i++) {
        double ai = atan2(a[i].y, a[i].x);
        for (int j = 0; j < nb; j++) {
            double d = fabs(wrap_pi(ai - atan2(b[j].y, b[j].x)));
            if (d < min_sep) min_sep = d;
        }
    }
    *sep = min_sep;
    double sat = 12.0 * SCENE_PI / 180.0;
    if (min_sep >= sat) return 1;
    return min_sep / sat;
}

void scene_layers_motif_term(int term, double loop_pos, const double fold_phase[16],
                             const double orient[16], double *quality, double *face_a,
                             double *face_b, double *offset_deg, double *target_deg,
                             int *crossings, int *contained)
{
    assert(term >= 0 && term < 4);
    assert(loop_pos >= 0.0 && loop_pos < 1.0);
    int ca = motif_cell[term][0], cb = motif_cell[term][1];
    int shape = ca % SHAPE_COUNT;
    int na = sides[shape], nb = sides[cb % SHAPE_COUNT];
    struct avatar_ring_point pa[5], pb[5];
    double ra, rb, fa, fb;
    motif_points(ca, loop_pos, fold_phase, orient, pa, &ra, &fa);
    motif_points(cb, loop_pos, fold_phase, orient, pb, &rb, &fb);
    double open = fa * fa * fa * fa * fb * fb * fb * fb;
    int hold = motif_contained(ca, cb);
    double base_a = 0, base_b = 0, q = 0, off = 0, target = 0;
    int cross = -1;
    int open_a = motif_base(pa, na, ra, &base_a);
    int open_b = motif_base(pb, nb, rb, &base_b);
    if (term < 3) {
        target = 180.0 / na;
        if (open_a && open_b) {
            double step = SCENE_TAU / na;
            off = wrap_period(base_a - base_b, step) * 180.0 / SCENE_PI;
            q = open * half_step_quality(base_a, base_b, na);
            cross = edge_crossings(pa, na, pb, nb);
        }
    } else {
        target = 12;
        if (open_a && open_b) {
            double sep = 0;
            q = open * compound_sep(pa, na, pb, nb, &sep);
            off = sep * 180.0 / SCENE_PI;
            cross = edge_crossings(pa, na, pb, nb);
        }
    }
    if (quality) *quality = q;
    if (face_a) *face_a = fa;
    if (face_b) *face_b = fb;
    if (offset_deg) *offset_deg = off;
    if (target_deg) *target_deg = target;
    if (crossings) *crossings = cross;
    if (contained) *contained = hold;
}

void scene_layers_motif_at(double loop_pos, const double fold_phase[16],
                           const double orient[16], struct scene_layers_motif *out)
{
    double q = 0;
    assert(out);
    scene_layers_motif_term(0, loop_pos, fold_phase, orient, &q, NULL, NULL, NULL, NULL, NULL, NULL);
    out->triangle = q;
    scene_layers_motif_term(1, loop_pos, fold_phase, orient, &q, NULL, NULL, NULL, NULL, NULL, NULL);
    out->square = q;
    scene_layers_motif_term(2, loop_pos, fold_phase, orient, &q, NULL, NULL, NULL, NULL, NULL, NULL);
    out->pentagon = q;
    scene_layers_motif_term(3, loop_pos, fold_phase, orient, &q, NULL, NULL, NULL, NULL, NULL, NULL);
    out->compound = q;
}

int scene_layers_cell_folds(int cell)
{
    assert(cell >= 0 && cell < 4 * SHAPE_COUNT);
    return layers_folding(layers_axis[cell / SHAPE_COUNT][cell % SHAPE_COUNT]);
}

double scene_layers_pair_weight(int cell_a, int cell_b)
{
    assert(cell_a >= 0 && cell_a < 4 * SHAPE_COUNT);
    assert(cell_b >= 0 && cell_b < 4 * SHAPE_COUNT);
    int level_a = cell_a / SHAPE_COUNT, level_b = cell_b / SHAPE_COUNT;
    int gap = level_a > level_b ? level_a - level_b : level_b - level_a;
    if (gap == 0) return 4.0;
    if (gap == 1) return 2.0;
    return 1.0;
}

/* Union coverage of one cell, written over the whole square. A miss paints nothing. */
static int layers_paint_cell(const struct view *v, int size, int cell, double loop_pos,
                             const double *fold_phase, const double *orient_phase,
                             unsigned char *dst)
{
    int level = cell / SHAPE_COUNT, shape = cell % SHAPE_COUNT;
    struct avatar_ring_mask mask = {0};
    double width = fmax(1.0, v->unit * (1.5 - 0.1 * level));
    if (shape == SHAPE_CIRCLE) width *= 1.4;
    double angle = layers_cell_angle(level, shape, loop_pos, fold_phase);
    double orient = layers_cell_orient(level, shape, orient_phase);
    if (layers_mask_create(&mask, v, level_radius(v, level), angle,
                            layers_axis[level][shape], shape, width, orient) < 0)
        return -1;
    memset(dst, 0, (size_t)size * (size_t)size);
    size_t count = (size_t)mask.w * (size_t)mask.h;
    for (int y = 0; y < mask.h; y++)
        for (int x = 0; x < mask.w; x++) {
            size_t j = (size_t)y * (size_t)mask.w + (size_t)x;
            unsigned back = mask.coverage[j];
            unsigned front = mask.coverage[count + j];
            unsigned cover = back > front ? back : front;
            if (!cover) continue;
            size_t p = (size_t)(mask.y + y) * (size_t)size + (size_t)(mask.x + x);
            if (cover > dst[p]) dst[p] = (unsigned char)cover;
        }
    avatar_ring_mask_free(&mask);
    return 0;
}

int scene_layers_paint_cell(sigl_canvas *canvas, int cell, double loop_pos,
                            const double fold_phase[16], const double orient[16],
                            unsigned char *dst)
{
    assert(canvas && canvas->w == canvas->h && canvas->w >= 16 && canvas->w <= 512);
    assert(cell >= 0 && cell < 4 * SHAPE_COUNT);
    assert(loop_pos >= 0.0 && loop_pos < 1.0);
    assert(dst);
    struct view v;
    (void)layers_fit(canvas, &v);
    return layers_paint_cell(&v, canvas->w, cell, loop_pos, fold_phase, orient, dst);
}

int scene_layers_overlap_mass(int size, double loop_pos, const double fold_phase[16],
                              const double orient_phase[16], double *mass)
{
    assert(size >= 16 && size <= 512);
    assert(loop_pos >= 0.0 && loop_pos < 1.0);
    assert(mass);
    sigl_canvas *canvas = sigl_canvas_alloc(size, size);
    if (!canvas) return -1;
    struct view v;
    (void)layers_fit(canvas, &v);
    size_t n = (size_t)size * (size_t)size;
    unsigned char *plane = calloc(16, n);
    if (!plane) {
        int saved = errno;
        sigl_canvas_free(canvas);
        errno = saved;
        return -1;
    }
    for (int cell = 0; cell < 16; cell++) {
        if (layers_paint_cell(&v, size, cell, loop_pos, fold_phase, orient_phase,
                              plane + (size_t)cell * n) < 0) {
            int saved = errno;
            free(plane);
            sigl_canvas_free(canvas);
            errno = saved;
            return -1;
        }
    }
    double sum = 0.0;
    for (int a = 0; a < 16; a++) {
        const unsigned char *pa = plane + (size_t)a * n;
        for (int b = a + 1; b < 16; b++) {
            const unsigned char *pb = plane + (size_t)b * n;
            double overlap = 0.0;
            for (size_t i = 0; i < n; i++) {
                unsigned char m = pa[i] < pb[i] ? pa[i] : pb[i];
                overlap += (double)m;
            }
            sum += scene_layers_pair_weight(a, b) * (overlap / 255.0);
        }
    }
    free(plane);
    sigl_canvas_free(canvas);
    *mass = sum;
    return 0;
}

#ifdef SCENE_TEST
#include <stdio.h>

static int failures = 0;
#define CHECK(cond) \
    do { \
        if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } \
    } while (0)

static sigl_canvas *frame(int w, int h, uint64_t seed, long n, long period)
{
    sigl_canvas *f = sigl_canvas_alloc(w, h);
    if (!f) { puts("FAIL alloc"); exit(1); }
    scene_draw_frame(f, seed, n, period);
    return f;
}

static int same(const sigl_canvas *a, const sigl_canvas *b)
{
    for (int y = 0; y < a->h; y++)
        if (memcmp(sigl_px(a, 0, y), sigl_px(b, 0, y), (size_t)a->w * 4) != 0) return 0;
    return 1;
}

static long distance(const sigl_canvas *a, const sigl_canvas *b) // how many pixels differ
{
    long n = 0;
    for (int y = 0; y < a->h; y++)
        for (int x = 0; x < a->w; x++) if (*sigl_px(a, x, y) != *sigl_px(b, x, y)) n++;
    return n;
}

/* How many pixels changed a lot (a channel by more than 64):
 * a line that slid a hair does not count. */
static long distance_far(const sigl_canvas *a, const sigl_canvas *b)
{
    long n = 0;
    for (int y = 0; y < a->h; y++)
        for (int x = 0; x < a->w; x++)
            for (int shift = 0; shift < 24; shift += 8) {
                int d = (int)((*sigl_px(a, x, y) >> shift) & 0xff)
                        - (int)((*sigl_px(b, x, y) >> shift) & 0xff);
                if (d > 64 || d < -64) { n++; break; }
            }
    return n;
}

/* How much of each shape's colour a picture holds, counting only pixels the ground does not account
 * for: out[0] green (circles), out[1] dark (triangles), out[2] blue (squares), out[3] red
 * (pentagons), out[4] any. */
static void ink_classes(const sigl_canvas *f, const sigl_canvas *ground, long out[5])
{
    for (int i = 0; i < 5; i++) out[i] = 0;
    for (int y = 0; y < f->h; y++)
        for (int x = 0; x < f->w; x++) {
            uint32_t p = *sigl_px(f, x, y);
            if (p == *sigl_px(ground, x, y)) continue;
            int r = (int)((p >> 16) & 0xff), g = (int)((p >> 8) & 0xff), b = (int)(p & 0xff);
            out[4]++;
            if (g > r + 40 && g > b + 40) out[0]++;
            if (r < 130 && g < 130 && b < 130) out[1]++;
            if (b > r + 40 && b > g + 40) out[2]++;
            if (r > g + 40 && r > b + 40) out[3]++;
        }
}

static int by_long(const void *a, const void *b)
{
    long x = *(const long *)a, y = *(const long *)b;
    return (x > y) - (x < y);
}

static int by_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static int px_channel(const sigl_canvas *f, int x, int y, int shift)
{
    return (int)((*sigl_px(f, x, y) >> shift) & 0xff);
}

/* A green circle's radius: walk in from hi to lo pixels out from the centre along several rays in
 * the upper right quadrant and report the median of the first green pixel on each, in pixels from
 * the centre. (A line or a vertex mark may lie across the circle on one ray, hiding it there; not
 * on most.) 0 if fewer than three rays find it. */
static double green_radius(const sigl_canvas *f, double hi, double lo)
{
    static const double degrees[7] = { 45, 37, 53, 29, 61, 21, 69 };
    double cx = f->w / 2.0, cy = f->h / 2.0, found[7];
    int n = 0;
    for (int k = 0; k < 7; k++) {
        double c = cos(degrees[k] * SCENE_PI / 180), s = sin(degrees[k] * SCENE_PI / 180);
        for (double r = hi; r > lo; r -= 0.25) {
            int x = (int)floor(cx + r * c), y = (int)floor(cy - r * s);
            if (px_channel(f, x, y, 8) > 190 && px_channel(f, x, y, 16) < 150
                && px_channel(f, x, y, 0) < 150) {
                found[n++] = r;
                break;
            }
        }
    }
    if (n < 3) return 0;
    qsort(found, (size_t)n, sizeof *found, by_double);
    return found[n / 2];
}

int main(void)
{
    enum { W = 480, H = 300, P = 60, CW = 1920, CH = 1200 };

    // the original composition at frame 0 on a 1920x1200 canvas: radius = min(0.225 * 1920, 0.36 *
    // 1200) = 432, centre (960, 600). The ground first: flat house paper, 250 everywhere.
    sigl_canvas *big = frame(CW, CH, 0, 0, SCENE_PERIOD);
    CHECK(*sigl_px(big, 3, 3) == GRAPHITE_BG);
    CHECK(*sigl_px(big, 2, CH - 3) == GRAPHITE_BG);
    CHECK(*sigl_px(big, CW - 3, 3) == GRAPHITE_BG);
    CHECK(*sigl_px(big, CW - 3, CH - 3) == GRAPHITE_BG);
    CHECK(*sigl_px(big, 240, 160) == GRAPHITE_BG);
    // the top vertex is a grey dot, where the triangle, the pentagon and the square all stand
    CHECK(abs(px_channel(big, 960, 600 - 432, 16) - 0x73) < 12);
    CHECK(abs(px_channel(big, 960, 600 - 432, 0) - 0x7e) < 12);
    // the east and west vertices of the square, and the south one, are grey dots too
    CHECK(abs(px_channel(big, 960 + 432, 600, 16) - 0x73) < 12);
    CHECK(abs(px_channel(big, 960 - 432, 600, 16) - 0x73) < 12);
    CHECK(abs(px_channel(big, 960, 600 + 432, 16) - 0x73) < 12);
    // the pentagon's lower-right vertex: angle 90 - 144 = -54 degrees
    CHECK(abs(px_channel(big, 960 + (int)(432 * 0.58778525),
                         600 + (int)(432 * 0.80901699), 16) - 0x73) < 12);
    // the outer circle is green at 45 degrees: green high, red and blue low
    int found = 0;
    for (int d = -3; d <= 3; d++) {
        int x = 960 + (int)(432.0 * 0.70710678) + d, y = 600 - (int)(432.0 * 0.70710678);
        if (px_channel(big, x, y, 8) > 190 && px_channel(big, x, y, 16) < 140
            && px_channel(big, x, y, 0) < 140)
            found = 1;
    }
    CHECK(found);
    // the diamond's edge, half way from the top to the east vertex, is blue
    found = 0;
    for (int d = -3; d <= 3; d++) {
        int x = 960 + 216 + d, y = 600 - 216;
        if (px_channel(big, x, y, 0) > px_channel(big, x, y, 16) + 40) found = 1;
    }
    CHECK(found);
    // the pentagon's upper-right edge is red somewhere between its apex and its next vertex
    found = 0;
    for (int x = 1000; x < 1330 && !found; x++)
        for (int y = 170; y < 360 && !found; y++)
            if (px_channel(big, x, y, 16) > 220 && px_channel(big, x, y, 8) < 130
                && px_channel(big, x, y, 0) < 130)
                found = 1;
    CHECK(found);
    // the triangle is dark: its base, at y = centre + radius / 2 = 816, between its two lower
    // vertices (x = 900)
    found = 0;
    for (int d = -3; d <= 3; d++)
        if (px_channel(big, 900, 816 + d, 16) < 130 && px_channel(big, 900, 816 + d, 8) < 130 &&
            px_channel(big, 900, 816 + d, 0) < 130) found = 1;
    CHECK(found);
    // the second level at frame 0 is exactly half the size: its green circle sits at radius 216,
    // not a hair off
    found = 0;
    int near_ring = 0;
    for (int d = -1; d <= 1; d++) {
        int x = 960 + (int)(216.0 * 0.70710678) + d, y = 600 - (int)(216.0 * 0.70710678);
        if (px_channel(big, x, y, 8) > 190 && px_channel(big, x, y, 16) < 160
            && px_channel(big, x, y, 0) < 160)
            found = 1;
    }
    for (int d = -1; d <= 1; d++) {  // 4 px either side of it, no green
        int xin = 960 + (int)(212.0 * 0.70710678) + d, yin = 600 - (int)(212.0 * 0.70710678);
        int xout = 960 + (int)(220.0 * 0.70710678) + d, yout = 600 - (int)(220.0 * 0.70710678);
        if (px_channel(big, xin, yin, 8) > 190 && px_channel(big, xin, yin, 16) < 160)
            near_ring = 1;
        if (px_channel(big, xout, yout, 8) > 190 && px_channel(big, xout, yout, 16) < 160)
            near_ring = 1;
    }
    CHECK(found && !near_ring);

    // the faint construction: the tangent square's right side, x = 960 + 432, is a pale blue line
    found = 0;
    for (int d = -1; d <= 1; d++)
        if (px_channel(big, 960 + 432 + d, 400, 16) < 238
            && px_channel(big, 960 + 432 + d, 400, 0)
               > px_channel(big, 960 + 432 + d, 400, 16) + 10)
            found = 1;
    CHECK(found);
    // the dial's long ticks, every 30 degrees from east: the one at 30 degrees, 456 px out (the
    // dial is 449.28 and a long tick is 14 px), is a grey mark on the ground; 60 equal ticks put
    // one there, 59 do not
    found = 0;
    for (int d = -1; d <= 1; d++) {
        int x = 960 + (int)floor(456.0 * cos(30.0 * SCENE_PI / 180) + 0.5) + d,
            y = 600 - (int)floor(456.0 * sin(30.0 * SCENE_PI / 180) + 0.5);
        if (px_channel(big, x, y, 16) < 240) found = 1;
    }
    CHECK(found);
    // and the last of the sixty, a short one at 354 degrees, 3 px out
    found = 0;
    for (int d = -1; d <= 1; d++) {
        int x = 960 + (int)floor(452.3 * cos(354.0 * SCENE_PI / 180) + 0.5),
            y = 600 - (int)floor(452.3 * sin(354.0 * SCENE_PI / 180) + 0.5) + d;
        if (px_channel(big, x, y, 16) < 238) found = 1;
    }
    CHECK(found);
    // the first, a long one pointing east along the axis, 449 to 463 px out: darker than the axis
    // alone
    CHECK(px_channel(big, 960 + 456, 599, 16) < 228 || px_channel(big, 960 + 456, 600, 16) < 228);
    // the horizontal axis, far from every shape, is darker than the ground a few rows away
    found = 0;
    for (int d = -1; d <= 0; d++)
        if (px_channel(big, 100, 600 + d, 16) < px_channel(big, 100, 580, 16) - 5)
            found = 1;
    CHECK(found);
    // the dial ring at 45 degrees, radius 1.04 * 432 = 449.28: grey, over the ground
    found = 0;
    for (int d = -2; d <= 2; d++) {
        int x = 960 + (int)(449.28 * 0.70710678) + d, y = 600 - (int)(449.28 * 0.70710678);
        if (px_channel(big, x, y, 16) < 225) found = 1;
    }
    CHECK(found);
    // the vertical axis, high above every shape
    CHECK(px_channel(big, 959, 100, 16) < px_channel(big, 940, 100, 16) - 5
          || px_channel(big, 960, 100, 16) < px_channel(big, 940, 100, 16) - 5);
    // axis ticks, every eighth of the radius (54 px): the third, on each side, is a short mark
    // above the axis, from row 598 to 602 (ends square at the endpoints, as sigl_line_aa's are)
    CHECK(px_channel(big, 960 + 162, 598, 16) <= px_channel(big, 960 + 166, 598, 16) - 3);
    CHECK(px_channel(big, 960 - 162, 598, 16) <= px_channel(big, 960 - 166, 598, 16) - 3);
    // and none beyond its end
    CHECK(px_channel(big, 960 + 162, 597, 16) == px_channel(big, 960 + 166, 597, 16));
    // six levels deep: the fifth level's circle is 432 / 32 = 13.5 px, faint green
    found = 0;
    for (int d = -1; d <= 1; d++) {
        int x = 960 + (int)(13.5 * 0.70710678) + d, y = 600 - (int)(13.5 * 0.70710678);
        if (px_channel(big, x, y, 8) > px_channel(big, x, y, 16) + 40) found = 1;
    }
    CHECK(found);
    // the pentagram: the faint red line from the apex (960, 168) to the third vertex (706, 949), at
    // its middle
    found = 0;
    for (int d = -1; d <= 1; d++) {
        int x = 833 + d, y = 558;
        if (px_channel(big, x, y, 16) > px_channel(big, x, y, 8) + 15
            && px_channel(big, x, y, 8) < 225)
            found = 1;
    }
    CHECK(found);
    // the opposite triangle: its right side runs from the bottom (960, 1032) to (1334, 384); a
    // third of the way up it passes about (1072, 838), a faint grey line well clear of the strong
    // figure
    found = 0;
    for (int x = 1070; x <= 1074; x++)
        if (px_channel(big, x, 838, 16) < 236
            && abs(px_channel(big, x, 838, 16) - px_channel(big, x, 838, 0)) < 4)
            found = 1;
    CHECK(found);
    // the rays from the centre to the pentagon's vertices: the one to the second vertex, two thirds
    // out
    found = 0;
    for (int d = -1; d <= 1; d++) if (px_channel(big, 686 + d, 511, 16) < 241) found = 1;
    CHECK(found);
    // a line is as thick as it should be: the triangle's base, y = 816, x = 1100, covers rows 815
    // and 816 and not 813 or 818
    CHECK(px_channel(big, 1100, 815, 16) < 130 && px_channel(big, 1100, 816, 16) < 130);
    CHECK(px_channel(big, 1100, 813, 16) > 235 && px_channel(big, 1100, 818, 16) > 235);
    // the outer level is drawn over the inner: the triangle's left side touches the second circle
    // at its middle, (773, 491), and there the dark line lies over the green ring, not under it
    CHECK(px_channel(big, 773, 491, 16) < 80
          && px_channel(big, 773, 491, 8) - px_channel(big, 773, 491, 16) < 40);
    sigl_canvas_free(big);

    // the outer circle's radius, found by walking in from outside along the 45 degree ray
    {
        sigl_canvas *q = frame(CW, CH, 0, SCENE_PERIOD / 4, SCENE_PERIOD);
        // at a quarter loop the circle is still 432 (nothing breathes) and so is every polygon's
        // circumradius; the polygons turned 30, -22.5 and 18 degrees
        CHECK(fabs(green_radius(q, 520, 300) - 432.0) < 1.6);
        double tri = 432.0, sq = 432.0, pent = 432.0;
        double ta = (90.0 + 30.0) * SCENE_PI / 180, sa = (90.0 - 22.5) * SCENE_PI / 180,
            pa = (90.0 + 18.0) * SCENE_PI / 180;
        CHECK(abs(px_channel(q, 960 + (int)floor(tri * cos(ta) + 0.5),
                             600 - (int)floor(tri * sin(ta) + 0.5), 16) - 0x73) < 14);
        CHECK(abs(px_channel(q, 960 + (int)floor(sq * cos(sa) + 0.5),
                             600 - (int)floor(sq * sin(sa) + 0.5), 16) - 0x73) < 14);
        CHECK(abs(px_channel(q, 960 + (int)floor(pent * cos(pa) + 0.5),
                             600 - (int)floor(pent * sin(pa) + 0.5), 16) - 0x73) < 14);
        sigl_canvas_free(q);
    }

    // the seed moves the turn, not the size: the circle is 432 at an eighth of a loop for any seed,
    // and the second level's is 216. (Circles do not turn, so nothing could move them.)
    {
        uint64_t seeds[] = { 0, 7, 9 };
        for (int k = 0; k < 3; k++) {
            sigl_canvas *z = frame(CW, CH, seeds[k], SCENE_PERIOD / 8, SCENE_PERIOD);
            CHECK(fabs(green_radius(z, 520, 300) - 432.0) < 1.6);
            CHECK(fabs(green_radius(z, 240, 195) - 216.0) < 1.6);
            sigl_canvas_free(z);
        }
        sigl_canvas *z0 = frame(CW, CH, 0, SCENE_PERIOD / 8, SCENE_PERIOD);
        sigl_canvas *z7 = frame(CW, CH, 7, SCENE_PERIOD / 8, SCENE_PERIOD);
        CHECK(distance_far(z0, z7) > 1000);  // but the polygons stand elsewhere
        sigl_canvas_free(z0); sigl_canvas_free(z7);
    }

    // the seam: the last frame of the loop and the first of the next are one frame apart, like any
    // two neighbours: nothing jumps. (A rate that is not a whole number per loop would jump here,
    // and the jump is tens of thousands of pixels, against the few thousand a strong line shifting
    // by under a pixel moves.)
    {
        long seeds[] = { 0, 7, 12345 };
        for (int k = 0; k < 3; k++) {
            sigl_canvas *last = frame(CW, CH, (uint64_t)seeds[k], SCENE_PERIOD - 1, SCENE_PERIOD);
            sigl_canvas *first = frame(CW, CH, (uint64_t)seeds[k], SCENE_PERIOD, SCENE_PERIOD);
            sigl_canvas *second = frame(CW, CH, (uint64_t)seeds[k], SCENE_PERIOD + 1, SCENE_PERIOD);
            long across = distance_far(last, first), along = distance_far(first, second);
            CHECK(across < along + along / 2 + 500);
            sigl_canvas_free(last); sigl_canvas_free(first); sigl_canvas_free(second);
        }
    }

    // other shapes of canvas: the radius is the smaller of 0.225 wide and 0.36 high, and lines grow
    // with the width
    {
        sigl_canvas *wide = frame(1000, 400, 0, 0, SCENE_PERIOD);  // 225 vs 144: the height rules
        CHECK(abs(px_channel(wide, 500, 200 - 144, 16) - 0x73) < 14);
        CHECK(abs(px_channel(wide, 500 + 144, 200, 16) - 0x73) < 14);
        sigl_canvas *tall = frame(400, 1000, 0, 0, SCENE_PERIOD);  // 90 vs 360: the width rules
        CHECK(abs(px_channel(tall, 200, 500 - 90, 16) - 0x73) < 14);
        // twice the width: dots twice the size
        sigl_canvas *huge = frame(3840, 2400, 0, 0, SCENE_PERIOD);
        CHECK(abs(px_channel(huge, 1920 + 7, 2400 / 2 - 864, 16) - 0x73) < 14);
        CHECK(abs(px_channel(huge, 1920 + 7, 2400 / 2 - 864, 0) - 0x7e) < 14);
        // lines never thinner than a pixel
        sigl_canvas *thin = frame(480, 300, 0, 0, SCENE_PERIOD);
        int base_ink = 255;
        for (int d = 0; d <= 1; d++) {
            int v = px_channel(thin, 225, 150 + 54 + d - 1, 16);
            if (v < base_ink) base_ink = v;
        }
        CHECK(base_ink < 190);
        sigl_canvas_free(wide); sigl_canvas_free(tall); sigl_canvas_free(huge);
        sigl_canvas_free(thin);
    }

    // an eighth of the way round the loop, the grey dots stand where the rotation puts them, all on
    // the 432 circle. Turns are counter-clockwise for the triangle and the pentagon, clockwise for
    // the square, by one symmetry step a loop: 15, 9 and -11.25 degrees.
    sigl_canvas *eighth = frame(CW, CH, 0, SCENE_PERIOD / 8, SCENE_PERIOD);
    {
        double rt = 432.0, rs = 432.0, rp = 432.0;
        double ta = (90.0 + 15.0) * SCENE_PI / 180, sa = (90.0 - 11.25) * SCENE_PI / 180,
            pa = (90.0 + 9.0) * SCENE_PI / 180;
        CHECK(abs(px_channel(eighth, 960 + (int)floor(rt * cos(ta) + 0.5),
                             600 - (int)floor(rt * sin(ta) + 0.5), 16) - 0x73) < 14);
        CHECK(abs(px_channel(eighth, 960 + (int)floor(rs * cos(sa) + 0.5),
                             600 - (int)floor(rs * sin(sa) + 0.5), 16) - 0x73) < 14);
        CHECK(abs(px_channel(eighth, 960 + (int)floor(rp * cos(pa) + 0.5),
                             600 - (int)floor(rp * sin(pa) + 0.5), 16) - 0x73) < 14);
        // and not where they stood at frame 0
        CHECK(abs(px_channel(eighth, 960, 600 - 432, 16) - 0x73) > 14);
        // the next level in turns the other way: its triangle (c = 2, reversed) is at -30 degrees,
        // so its apex at 60 degrees, on the 216 circle. A light mark sits there.
        double r1 = 216.0, a1 = 60.0 * SCENE_PI / 180;
        int mx = 960 + (int)floor(r1 * cos(a1) + 0.5), my = 600 - (int)floor(r1 * sin(a1) + 0.5);
        int light = 0, ring = 0;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
                if (px_channel(eighth, mx + dx, my + dy, 16) > 215)
                    light = 1;
        // and a dark outline (or the lines meeting there) round it
        for (int dy = -3; dy <= 3; dy++)
            for (int dx = -3; dx <= 3; dx++)
                if (dx * dx + dy * dy >= 3 && dx * dx + dy * dy <= 10
                    && px_channel(eighth, mx + dx, my + dy, 16) < 170)
                    ring = 1;
        CHECK(light && ring);
        // the dial has turned 3.75 degrees (a twelfth of 30, an eighth of the way round): the long
        // tick that was at 30 degrees is at 33.75, and no tick is left where it was
        int moved = 0, stayed = 0;
        for (int d = -1; d <= 1; d++) {
            int x = 960 + (int)floor(456.0 * cos(33.75 * SCENE_PI / 180) + 0.5) + d,
                y = 600 - (int)floor(456.0 * sin(33.75 * SCENE_PI / 180) + 0.5);
            if (px_channel(eighth, x, y, 16) < 240) moved = 1;
            int xo = 960 + (int)floor(456.0 * cos(30.0 * SCENE_PI / 180) + 0.5) + d,
                yo = 600 - (int)floor(456.0 * sin(30.0 * SCENE_PI / 180) + 0.5);
            if (px_channel(eighth, xo, yo, 16) < 240) stayed = 1;
        }
        CHECK(moved && !stayed);
    }
    sigl_canvas_free(eighth);

    // Every vertex of every strong polygon stays on its level's circle for the whole loop and past
    // the seam: the distance from the centre is the circle's radius (432 / 2^level), not a function
    // of the frame, for the triangle, square and pentagon, at every level, for the original and for
    // seeds. The construction polygons keep theirs too: the opposite triangle's corners at the
    // radius, the tangent square's at the radius times sqrt(2).
    {
        sigl_canvas *geometry = sigl_canvas_alloc(CW, CH);
        CHECK(geometry != NULL);
        struct view v = view_of(geometry);
        CHECK(fabs(v.radius - 432.0) < 1e-9);
        uint64_t seeds[] = { 0, 7, 12345 };
        long off_circle = 0, checked = 0;
        for (int sk = 0; sk < 3; sk++) {
            struct phases p;
            phases_from_seed(seeds[sk], &p);
            for (long n = 0; n <= 2 * SCENE_PERIOD; n++) {
                double pos = loop_position(n, SCENE_PERIOD);
                for (int level = 0; level < SCENE_LEVELS; level++)
                    for (int k = SHAPE_TRIANGLE; k < SHAPE_COUNT; k++) {
                        double x[5], y[5], want = 432.0 / (double)(1L << level);
                        figure_vertices(&v, level, k, pos, &p, 1, 0, x, y);
                        for (int j = 0; j < sides[k]; j++, checked++)
                            if (fabs(hypot(x[j] - v.cx, y[j] - v.cy) - want) > 1e-9) off_circle++;
                        if (k == SHAPE_TRIANGLE) {
                            figure_vertices(&v, level, k, pos, &p, 1, SCENE_PI, x, y);
                            for (int j = 0; j < 3; j++, checked++)
                                if (fabs(hypot(x[j] - v.cx, y[j] - v.cy) - want) > 1e-9)
                                    off_circle++;
                        }
                        if (k == SHAPE_SQUARE) {
                            figure_vertices(&v, level, k, pos, &p, sqrt(2.0), SCENE_PI / 4, x, y);
                            for (int j = 0; j < 4; j++, checked++)
                                if (fabs(hypot(x[j] - v.cx, y[j] - v.cy) - want * sqrt(2.0)) > 1e-9)
                                    off_circle++;
                        }
                    }
            }
        }
        CHECK(checked > 100000);
        CHECK(off_circle == 0);
        sigl_canvas_free(geometry);

        // and the drawn circles agree: the green outer ring and the second level's measure 432 and
        // 216 from the pixels, every fiftieth frame of the loop (they used to swell and shrink by 3
        // percent)
        long drawn_off = 0, seen = 0;
        for (long n = 0; n < SCENE_PERIOD; n += 50) {
            sigl_canvas *g = frame(CW, CH, 0, n, SCENE_PERIOD);
            if (fabs(green_radius(g, 520, 300) - 432.0) > 1.6) drawn_off++;
            if (fabs(green_radius(g, 240, 195) - 216.0) > 1.6) drawn_off++;
            seen++;
            sigl_canvas_free(g);
        }
        CHECK(seen == 24 && drawn_off == 0);
    }

    // No frame of the loop loses its shapes: every frame from 0 to the period, and the frames
    // either side of the seam (period - 1, period, period + 1, twice the period), is inked in every
    // shape's colour, within half of the median frame. The seed 0 sweep is every frame; seed 7
    // every seventh.
    {
        sigl_canvas *ground = sigl_canvas_alloc(W, H);
        sigl_canvas *g = sigl_canvas_alloc(W, H);
        long *all[5];
        long count = 0, cap = 4 * SCENE_PERIOD + 16;
        for (int i = 0; i < 5; i++) all[i] = malloc((size_t)cap * sizeof **all);
        CHECK(ground && g && all[0] && all[1] && all[2] && all[3] && all[4]);
        draw_ground(ground);
        long floor_hit[5] = { 1L << 40, 1L << 40, 1L << 40, 1L << 40, 1L << 40 };
        long seam[5] = { SCENE_PERIOD - 1, SCENE_PERIOD, SCENE_PERIOD + 1,
                         2 * SCENE_PERIOD - 1, 2 * SCENE_PERIOD };
        for (int sk = 0; sk < 2; sk++) {
            uint64_t seed = sk ? 7 : 0;
            long step = sk ? 7 : 1;
            for (long i = 0; i <= 2 * SCENE_PERIOD + 5; i++) {
                long n = i;
                // the five seam frames, after the sweep
                if (i > 2 * SCENE_PERIOD) n = seam[i - 2 * SCENE_PERIOD - 1];
                else if (i % step != 0) continue;
                scene_draw_frame(g, seed, n, SCENE_PERIOD);
                long ink[5];
                ink_classes(g, ground, ink);
                for (int c = 0; c < 5; c++) {
                    all[c][count] = ink[c];
                    if (ink[c] < floor_hit[c]) floor_hit[c] = ink[c];
                }
                count++;
            }
        }
        CHECK(count > SCENE_PERIOD);
        for (int i = 0; i < 5; i++) {
            qsort(all[i], (size_t)count, sizeof **all, by_long);
            long median = all[i][count / 2];
            CHECK(median >= 30);  // there is something of every colour
            CHECK(floor_hit[i] * 2 >= median);  // and no frame is far below the usual
            free(all[i]);
        }
        sigl_canvas_free(ground); sigl_canvas_free(g);
    }

    sigl_canvas *f0 = frame(W, H, 0, 0, P);

    // Per-ring union coverage: continuous through both face-on states, with
    // a single opacity budget even when static/rotating strokes coincide.
    {
        sigl_canvas *a = sigl_canvas_alloc(256, 256);
        sigl_canvas *b = sigl_canvas_alloc(256, 256);
        CHECK(a && b);
        struct view v = view_of(a);
        v.radius = 118;
        double angles[] = { -1e-13, 0, 1e-13, -SCENE_TAU/120, SCENE_TAU/120,
            SCENE_PI-1e-13, SCENE_PI, SCENE_PI+1e-13,
            SCENE_PI-SCENE_TAU/120, SCENE_PI+SCENE_TAU/120,
            SCENE_PI/2, 3*SCENE_PI/2 };
        for (int level = 0; level < SCENE_LEVELS; level++) {
            int turns = avatar_ring_turns(level);
            CHECK(abs(turns) == level + 1);
            static const int expected_turns[SCENE_LEVELS] = { 1, 2, 3, -4, 5, -6 };
            CHECK(turns == expected_turns[level]);
            double radius = level ? level_radius(&v, level) : 122;
            double width = fmax(1, v.unit*(1.5-0.1*level))*1.4;
            for (size_t k = 0; k < sizeof angles/sizeof angles[0]; k++) {
                struct avatar_ring_mask mask = {0};
                double angle=angles[k], step=SCENE_TAU/120*abs(turns);
                if(k==3) angle=-step;
                if(k==4) angle=step;
                if(k==8) angle=SCENE_PI-step;
                if(k==9) angle=SCENE_PI+step;
                CHECK(avatar_ring_mask_create(&mask, &v, radius, angle, width, 0, 0, 0) == 0);
                draw_ground(a);
                draw_ground(b);
                avatar_ring_composite(a, &mask, level_alpha[level], 0);
                avatar_ring_composite(a, &mask, level_alpha[level], 1);
                size_t count = (size_t)mask.w*mask.h;
                int worst = 0;
                for (int y = 0; y < mask.h; y++)
                    for (int x = 0; x < mask.w; x++) {
                        size_t j = (size_t)y*mask.w+x;
                        unsigned cover = mask.coverage[j] > mask.coverage[count+j]
                            ? mask.coverage[j] : mask.coverage[count+j];
                        sigl_blend(b, mask.x+x, mask.y+y, colour[SHAPE_CIRCLE],
                            level_alpha[level]*cover/255.0);
                        uint32_t pa=*sigl_px(a,mask.x+x,mask.y+y);
                        uint32_t pb=*sigl_px(b,mask.x+x,mask.y+y);
                        CHECK((int)((pa>>16)&255) >=
                            (int)floor(250*(1-level_alpha[level])+24*level_alpha[level])-1);
                        for (int shift=0; shift<24; shift+=8) {
                            int delta=abs((int)((pa>>shift)&255)-(int)((pb>>shift)&255));
                            if (delta>worst) worst=delta;
                        }
                    }
                CHECK(worst <= 1);  // only byte-rounding, never double-darkening
                avatar_ring_mask_free(&mask);
            }
            struct avatar_ring_mask first={0}, next={0};
            CHECK(avatar_ring_mask_create(&first,&v,radius,
                avatar_ring_tilt(loop_position(7,120))*turns,width,0,0,0)==0);
            CHECK(avatar_ring_mask_create(&next,&v,radius,
                avatar_ring_tilt(loop_position(127,120))*turns,width,0,0,0)==0);
            CHECK(first.w==next.w && first.h==next.h);
            CHECK(memcmp(first.coverage,next.coverage,(size_t)first.w*first.h*2)==0);
            avatar_ring_mask_free(&first); avatar_ring_mask_free(&next);
            // Scaled known-answer depth fixture for each signed rate and alpha.
            double tilt = avatar_ring_tilt(1.0/(6*abs(turns)))*turns;
            struct avatar_ring_mask depth={0};
            CHECK(avatar_ring_mask_create(&depth,&v,40,tilt,2,0,0,0)==0);
            draw_ground(a);
            avatar_ring_composite(a,&depth,level_alpha[level],0);
            sigl_rect(a,124,106,8,4,0xff0000);
            sigl_rect(a,124,146,8,4,0xff0000);
            avatar_ring_composite(a,&depth,level_alpha[level],1);
            int by=turns>0?108:148, fy=turns>0?148:108;
            CHECK(*sigl_px(a,128,by)==0xff0000);
            CHECK(px_channel(a,128,fy,8)>40);
            CHECK(px_channel(a,128,fy,16)<240);
            avatar_ring_mask_free(&depth);
            // Physical circle remains rigid and every quarter swaps depth.
            for(int j=0;j<100;j++) {
                double angle=SCENE_TAU*j/100;
                struct avatar_ring_point p=avatar_ring_vertex(radius,tilt,angle);
                struct avatar_ring_point q=avatar_ring_vertex(radius,tilt+SCENE_PI,angle);
                CHECK(fabs(p.x*p.x+p.y*p.y+p.z*p.z-radius*radius)<1e-8);
                if(j%50) CHECK(p.z*q.z<0);
            }
        }
        sigl_canvas_free(a); sigl_canvas_free(b);
    }

    // Optional layers: balanced per-cell axis categories and shuffled speed Latin square.
    {
        static const int want_axis[4][4] = {
            {LAYERS_Z, LAYERS_Y, LAYERS_X, LAYERS_NONFOLDING_Z},
            {LAYERS_X, LAYERS_NONFOLDING_Z, LAYERS_Z, LAYERS_Y},
            {LAYERS_Y, LAYERS_X, LAYERS_NONFOLDING_Z, LAYERS_Z},
            {LAYERS_NONFOLDING_Z, LAYERS_Z, LAYERS_Y, LAYERS_X}
        };
        static const int want_rates[4][4] = {
            {4,3,2,1}, {2,1,4,3}, {1,4,3,2}, {3,2,1,4}
        };
        for (int row = 0; row < 4; row++) {
            int seen_row[5] = {0}, seen_col[5] = {0};
            int axis_row[4] = {0}, axis_col[4] = {0};
            for (int col = 0; col < 4; col++) {
                int r = layers_rate(row,col), c = layers_rate(col,row);
                CHECK(r >= 1 && r <= 4 && c >= 1 && c <= 4);
                CHECK(!seen_row[r]++ && !seen_col[c]++);
                CHECK(r == want_rates[row][col]);
                int ar = layers_axis[row][col], ac = layers_axis[col][row];
                CHECK(ar >= 0 && ar < 4 && ac >= 0 && ac < 4);
                CHECK(!axis_row[ar]++ && !axis_col[ac]++);
                CHECK(ar == want_axis[row][col]);
            }
        }
        sigl_canvas *a = sigl_canvas_alloc(256, 256), *b = sigl_canvas_alloc(256, 256);
        CHECK(a && b);
        struct view v = view_of(a);
        for (int level = 0; level < 4; level++) {
            double radius = 120.0 / (1 << level);
            for (int shape = 0; shape < SHAPE_COUNT; shape++) {
                enum layers_rotation axis = layers_axis[level][shape];
                struct avatar_ring_point p = layers_project(2, 3, axis, SCENE_PI / 2);
                double expected[4][3] = { {2,0,-3}, {-3,2,0}, {0,3,2}, {-3,2,0} };
                CHECK(fabs(p.x-expected[axis][0]) < 1e-12);
                CHECK(fabs(p.y-expected[axis][1]) < 1e-12);
                CHECK(fabs(p.z-expected[axis][2]) < 1e-12);
                CHECK(fabs(p.x*p.x+p.y*p.y+p.z*p.z-13) < 1e-12);
                struct avatar_ring_mask m = {0}, n = {0};
                double t = SCENE_TAU * loop_position(7,240) * layers_rate(level,shape);
                double u = SCENE_TAU * loop_position(247,240) * layers_rate(level,shape);
                CHECK(layers_mask_create(&m,&v,radius,t,axis,shape,1.4,0.0)==0);
                CHECK(layers_mask_create(&n,&v,radius,u,axis,shape,1.4,0.0)==0);
                CHECK(m.w==n.w && m.h==n.h);
                CHECK(memcmp(m.coverage,n.coverage,(size_t)m.w*m.h*2)==0);
                avatar_ring_mask_free(&m); avatar_ring_mask_free(&n);
                if (shape == SHAPE_CIRCLE && !layers_folding(axis)) {
                    CHECK(layers_mask_create(&m,&v,radius,0,axis,shape,1.4,0.0)==0);
                    CHECK(layers_mask_create(&n,&v,radius,0.371,axis,shape,1.4,0.0)==0);
                    CHECK(memcmp(m.coverage,n.coverage,(size_t)m.w*m.h*2)==0);
                    avatar_ring_mask_free(&m); avatar_ring_mask_free(&n);
                }
                double angles[] = { -1e-13, 0, 1e-13, SCENE_PI-1e-13,
                    SCENE_PI, SCENE_PI+1e-13, SCENE_TAU/240, -SCENE_TAU/240 };
                for (size_t k=0;k<sizeof angles/sizeof angles[0];k++) {
                    double angle=angles[k];
                    if(k==6 || k==7) angle*=layers_rate(level,shape);
                    CHECK(layers_mask_create(&m,&v,radius,angle,axis,shape,1.4,0.0)==0);
                    draw_ground(a); draw_ground(b);
                    avatar_mask_composite(a,&m,colour[shape],level_alpha[level],0);
                    avatar_mask_composite(a,&m,colour[shape],level_alpha[level],1);
                    size_t count=(size_t)m.w*m.h;
                    int worst=0;
                    for(int y=0;y<m.h;y++) for(int x=0;x<m.w;x++) {
                        size_t j=(size_t)y*m.w+x;
                        unsigned cover=m.coverage[j]>m.coverage[count+j]
                            ?m.coverage[j]:m.coverage[count+j];
                        sigl_blend(b,m.x+x,m.y+y,colour[shape],level_alpha[level]*cover/255.0);
                        uint32_t pa=*sigl_px(a,m.x+x,m.y+y), pb=*sigl_px(b,m.x+x,m.y+y);
                        for(int shift=0;shift<24;shift+=8) {
                            int d=abs((int)((pa>>shift)&255)-(int)((pb>>shift)&255));
                            if(d>worst)worst=d;
                        }
                    }
                    CHECK(worst<=1);
                    avatar_ring_mask_free(&m);
                }
            if (layers_folding(axis)) {
                struct avatar_ring_mask m={0};
                CHECK(layers_mask_create(&m,&v,40,SCENE_PI/3,axis,0,2,0.0)==0);
                int bx=128,by=108,fx=128,fy=148;
                if(axis==LAYERS_Y) { bx=108;by=128;fx=148;fy=128; }
                draw_ground(a);
                avatar_mask_composite(a,&m,colour[0],level_alpha[level],0);
                sigl_rect(a,bx-2,by-2,4,4,0xff0000);
                sigl_rect(a,fx-2,fy-2,4,4,0xff0000);
                avatar_mask_composite(a,&m,colour[0],level_alpha[level],1);
                CHECK(*sigl_px(a,bx,by)==0xff0000);
                CHECK(px_channel(a,fx,fy,8)>40);
                avatar_ring_mask_free(&m);
            } else CHECK(p.z==0);
            }
        }
        CHECK(scene_draw_avatar_layers(a,0,240)==0);
        CHECK(scene_draw_avatar_layers(b,240,240)==0);
        CHECK(same(a,b));
        CHECK(scene_draw_avatar_layers(b,1,240)==0);
        CHECK(!same(a,b));
        CHECK(scene_draw_avatar_layers(a,7,120)==0);
        CHECK(scene_draw_avatar_layers(b,14,240)==0);
        CHECK(same(a,b));  // twice as many frames, same turns, half playback speed
        // Zero phase offsets are the approved layers picture, including invisible circle phases.
        {
            double fold[16] = {0}, orient[16] = {0};
            CHECK(scene_draw_avatar_layers(a, 3, 240) == 0);
            CHECK(scene_draw_avatar_layers_phased(b, 3, 240, NULL, NULL) == 0);
            CHECK(same(a, b));
            CHECK(scene_draw_avatar_layers_phased(b, 3, 240, fold, orient) == 0);
            CHECK(same(a, b));
            fold[0] = 0.3;
            fold[12] = 0.4;
            CHECK(scene_draw_avatar_layers_phased(b, 5, 240, fold, NULL) == 0);
            CHECK(scene_draw_avatar_layers(a, 5, 240) == 0);
            CHECK(same(a, b));
            fold[0] = 0.0;
            fold[12] = 0.0;
            fold[1] = 1.0 / 12.0;
            CHECK(scene_draw_avatar_layers_phased(b, 3, 240, fold, NULL) == 0);
            CHECK(scene_draw_avatar_layers(a, 3, 240) == 0);
            CHECK(!same(a, b));
            CHECK(scene_draw_avatar_layers_phased(a, 0, 240, fold, NULL) == 0);
            CHECK(scene_draw_avatar_layers_phased(b, 240, 240, fold, NULL) == 0);
            CHECK(same(a, b));
            CHECK(scene_draw_avatar_layers_phased(a, 7, 120, fold, NULL) == 0);
            CHECK(scene_draw_avatar_layers_phased(b, 14, 240, fold, NULL) == 0);
            CHECK(same(a, b));
            double mass = 0.0, again = 0.0;
            CHECK(scene_layers_overlap_mass(48, 0.0, NULL, NULL, &mass) == 0);
            CHECK(scene_layers_overlap_mass(48, 0.0, NULL, NULL, &again) == 0);
            CHECK(mass > 0.0 && mass == again);
            CHECK(scene_layers_cell_folds(0) == 0);
            CHECK(scene_layers_cell_folds(1) == 1);
            CHECK(scene_layers_cell_folds(4) == 1);
            CHECK(scene_layers_cell_folds(12) == 0);
        }
        sigl_canvas_free(a); sigl_canvas_free(b);
    }

    /* Optional phases candidate: not the approved layers picture, and it still closes. */
    {
        sigl_canvas *a = sigl_canvas_alloc(64, 64);
        sigl_canvas *b = sigl_canvas_alloc(64, 64);
        CHECK(a && b);
        CHECK(scene_draw_avatar_layers(a, 0, 240) == 0);
        CHECK(scene_draw_avatar_phases(b, 0, 240) == 0);
        CHECK(!same(a, b));
        CHECK(scene_draw_avatar_phases(a, 240, 240) == 0);
        CHECK(same(b, a));
        CHECK(scene_draw_avatar_phases(a, 7, 120) == 0);
        CHECK(scene_draw_avatar_phases(b, 14, 240) == 0);
        CHECK(same(a, b));
        CHECK(scene_draw_avatar_phases(b, 1, 240) == 0);
        CHECK(!same(a, b));
        sigl_canvas_free(a);
        sigl_canvas_free(b);
    }

    /* Motif detector: aligned open polygons are not the half-step poses.
     * A hand-set orient is. Nested pairs are contained, so they are not stars. */
    {
        struct scene_layers_motif aligned, opposed;
        double fold[16] = {0}, orient[16] = {0};
        double q, fa, fb, off, target;
        int cross, contained, best_cross = 0;
        double best = 0;
        scene_layers_motif_at(0, NULL, NULL, &aligned);
        CHECK(aligned.triangle < 0.05 && aligned.square < 0.05);
        CHECK(aligned.pentagon < 0.05 && aligned.compound < 0.05);
        orient[9] = 1.0 / 6.0;
        orient[14] = 45.0 / 360.0;
        orient[15] = 36.0 / 360.0;
        scene_layers_motif_at(0, fold, orient, &opposed);
        CHECK(opposed.triangle > 0.95);
        CHECK(opposed.square > 0.95);
        CHECK(opposed.pentagon > 0.95);
        scene_layers_motif_at(0.25, fold, orient, &aligned);
        CHECK(aligned.triangle < 0.05);
        scene_layers_motif_term(0, 0, fold, orient, &q, &fa, &fb, &off, &target,
                                &cross, &contained);
        CHECK(contained == 1 && cross == 0);
        CHECK(fabs(target - 60) < 1e-9 && fabs(off - 60) < 0.05);
        CHECK(fa > 0.99 && fb > 0.99);
        scene_layers_motif_term(1, 0, fold, orient, &q, NULL, NULL, &off, &target,
                                &cross, &contained);
        CHECK(contained == 1 && cross == 0 && fabs(target - 45) < 1e-9);
        scene_layers_motif_term(2, 0, fold, orient, &q, NULL, NULL, &off, &target,
                                &cross, &contained);
        CHECK(contained == 1 && cross == 0 && fabs(target - 36) < 1e-9);
        for (int deg = 0; deg < 90; deg++) {
            double trial = 0;
            orient[2] = deg / 360.0;
            scene_layers_motif_term(3, 0, fold, orient, &trial, NULL, NULL, NULL, NULL,
                                    &cross, &contained);
            CHECK(contained == 0);
            if (trial > best) { best = trial; best_cross = cross; }
        }
        CHECK(best > 0.5 && best_cross > 0);
        orient[2] = 0;
        scene_layers_motif_term(3, 0, fold, orient, &q, NULL, NULL, NULL, NULL, &cross, NULL);
        CHECK(q < 0.05);
        {
            double got_fold[16], got_orient[16];
            sigl_canvas *pa = sigl_canvas_alloc(48, 48);
            sigl_canvas *pb = sigl_canvas_alloc(48, 48);
            CHECK(pa && pb);
            scene_layers_phases_offsets(got_fold, got_orient);
            CHECK(scene_draw_avatar_phases(pa, 4, 240) == 0);
            CHECK(scene_draw_avatar_layers_phased(pb, 4, 240, got_fold, got_orient) == 0);
            CHECK(same(pa, pb));
            sigl_canvas_free(pa);
            sigl_canvas_free(pb);
        }
        {
            double fold[16], orient[16];
            struct scene_layers_motif m;
            double q, off;
            int cross, contained;
            sigl_canvas *ma = sigl_canvas_alloc(48, 48);
            sigl_canvas *mb = sigl_canvas_alloc(48, 48);
            CHECK(ma && mb);
            scene_layers_motifs_offsets(fold, orient);
            scene_layers_motif_at(77.0 / 240.0, fold, orient, &m);
            CHECK(m.square > 0.99);
            scene_layers_motif_at(47.0 / 240.0, fold, orient, &m);
            CHECK(m.triangle > 0.80);
            scene_layers_motif_at(21.0 / 240.0, fold, orient, &m);
            CHECK(m.pentagon > 0.95);
            scene_layers_motif_term(3, 12.0 / 240.0, fold, orient, &q, NULL, NULL, &off,
                                    NULL, &cross, &contained);
            CHECK(q > 0.80 && cross == 6 && contained == 0 && off > 12.0);
            CHECK(scene_draw_avatar_motifs(ma, 0, 240) == 0);
            CHECK(scene_draw_avatar_layers(mb, 0, 240) == 0);
            CHECK(!same(ma, mb));
            CHECK(scene_draw_avatar_phases(mb, 0, 240) == 0);
            CHECK(!same(ma, mb));
            CHECK(scene_draw_avatar_motifs(mb, 240, 240) == 0);
            CHECK(same(ma, mb));
            CHECK(scene_draw_avatar_motifs(ma, 7, 120) == 0);
            CHECK(scene_draw_avatar_motifs(mb, 14, 240) == 0);
            CHECK(same(ma, mb));
            sigl_canvas_free(ma);
            sigl_canvas_free(mb);
        }
    }

    // Avatar: exact modulo closure, motion, square/odd-stride buffers, circle-safe crop.
    {
        sigl_canvas *av = sigl_canvas_alloc(129, 129);
        sigl_canvas *end = sigl_canvas_alloc(129, 129);
        CHECK(av && end);
        CHECK(scene_draw_avatar(av, 0, 60)==0);
        CHECK(scene_draw_avatar(end, 60, 60)==0);
        CHECK(same(av, end));
        CHECK(scene_draw_avatar(end, 1, 60)==0);
        CHECK(!same(av, end));
        for (int y = 0; y < av->h; y++)
            for (int x = 0; x < av->w; x++)
                if (hypot(x + 0.5 - 64.5, y + 0.5 - 64.5) > 60.5)
                    CHECK(*sigl_px(av, x, y) == GRAPHITE_BG);
        sigl_canvas_free(av);
        sigl_canvas_free(end);
        sigl_canvas *paper = sigl_canvas_alloc(64, 64);
        sigl_canvas *white = sigl_canvas_alloc(64, 64);
        sigl_canvas *depth = sigl_canvas_alloc(64, 64);
        CHECK(paper && white && depth);
        CHECK(scene_draw_avatar(paper, 3, 120) == 0);
        CHECK(scene_draw_avatar_ground(white, 3, 120, GRAPHITE_BG) == 0);
        CHECK(same(paper, white));
        CHECK(scene_draw_avatar_ground(white, 3, 120, 0xFFFFFFu) == 0);
        CHECK(!same(paper, white));
        CHECK(*sigl_px(white, 0, 0) == 0xFFFFFFu);
        CHECK(scene_draw_avatar_depth(depth, 0, 120) == 0);
        CHECK(scene_draw_avatar_depth(paper, 120, 120) == 0);
        CHECK(same(depth, paper));
        CHECK(scene_draw_avatar_depth(paper, 7, 120) == 0);
        CHECK(scene_draw_avatar_depth(white, 14, 240) == 0);
        CHECK(same(paper, white));
        CHECK(scene_draw_avatar_ground(white, 0, 120, 0xFFFFFFu) == 0);
        CHECK(!same(depth, white));
        CHECK(*sigl_px(depth, 0, 0) == 0xFFFFFFu);
        {
            sigl_canvas *sq = sigl_canvas_alloc(64, 64);
            sigl_canvas *sq2 = sigl_canvas_alloc(64, 64);
            CHECK(sq && sq2);
            CHECK(square_fold_turns(0) == -1 && square_fold_turns(1) == 2);
            CHECK(square_fold_turns(2) == -3 && square_fold_turns(5) == 6);
            CHECK(square_pose(0) == 0.0 && fabs(square_pose(1) - SCENE_PI / 4.0) < 1e-12);
            CHECK(scene_draw_avatar_squares(sq, 0, 120) == 0);
            CHECK(*sigl_px(sq, 0, 0) == SCENE_SQUARES_BG);
            CHECK(!same(sq, depth));
            CHECK(scene_draw_avatar_squares(sq2, 120, 120) == 0);
            CHECK(same(sq, sq2));
            CHECK(scene_draw_avatar_squares(sq, 7, 120) == 0);
            CHECK(scene_draw_avatar_squares(sq2, 14, 240) == 0);
            CHECK(same(sq, sq2));
            sigl_canvas_free(sq);
            sigl_canvas_free(sq2);
        }
        {
            sigl_canvas *leg = sigl_canvas_alloc(128, 128);
            sigl_canvas *full = sigl_canvas_alloc(128, 128);
            sigl_canvas *tiny = sigl_canvas_alloc(32, 32);
            sigl_canvas *tiny2 = sigl_canvas_alloc(32, 32);
            sigl_canvas *mid = sigl_canvas_alloc(40, 40);
            int run_full = 0, run_leg = 0, x;
            CHECK(leg && full && tiny && tiny2 && mid);
            CHECK(scene_draw_avatar_squares(full, 0, 120) == 0);
            CHECK(scene_draw_avatar_squares_legible(leg, 0, 120) == 0);
            CHECK(!same(full, leg));
            CHECK(*sigl_px(leg, 0, 0) == SCENE_SQUARES_BG);
            CHECK(scene_draw_avatar_squares_legible(tiny, 0, 120) == 0);
            CHECK(*sigl_px(tiny, 0, 0) == SCENE_SQUARES_BG);
            /* At 32 the inner strokes meet the centre. The hole is asserted at 40. */
            CHECK(scene_draw_avatar_squares_legible(tiny2, 120, 120) == 0);
            CHECK(same(tiny, tiny2));
            CHECK(scene_draw_avatar_squares_legible(tiny, 7, 120) == 0);
            CHECK(scene_draw_avatar_squares_legible(tiny2, 14, 240) == 0);
            CHECK(same(tiny, tiny2));
            CHECK(scene_draw_avatar_squares_legible(mid, 0, 120) == 0);
            CHECK(*sigl_px(mid, 0, 0) == SCENE_SQUARES_BG);
            CHECK(*sigl_px(mid, 20, 20) == SCENE_SQUARES_BG);
            for (x = 0; x < full->w && *sigl_px(full, x, full->h / 2) == SCENE_SQUARES_BG; x++)
                ;
            for (; x < full->w && *sigl_px(full, x, full->h / 2) != SCENE_SQUARES_BG; x++)
                run_full++;
            for (x = 0; x < leg->w && *sigl_px(leg, x, leg->h / 2) == SCENE_SQUARES_BG; x++)
                ;
            for (; x < leg->w && *sigl_px(leg, x, leg->h / 2) != SCENE_SQUARES_BG; x++)
                run_leg++;
            CHECK(run_leg > run_full && run_full > 0);
            sigl_canvas_free(leg);
            sigl_canvas_free(full);
            sigl_canvas_free(tiny);
            sigl_canvas_free(tiny2);
            sigl_canvas_free(mid);
        }
        {
            sigl_canvas *a = sigl_canvas_alloc(160, 160);
            sigl_canvas *b = sigl_canvas_alloc(160, 160);
            sigl_canvas *c = sigl_canvas_alloc(160, 160);
            sigl_canvas *leg = sigl_canvas_alloc(160, 160);
            int u0 = 0, d0 = 0, u119 = 0, d119 = 0, u1 = 0, d1 = 0;
            CHECK(a && b && c && leg);
            CHECK(scene_draw_avatar_heart(a, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart(b, 120, 120) == 0);
            CHECK(same(a, b));
            CHECK(*sigl_px(a, 0, 0) == SCENE_SQUARES_BG);
            CHECK(scene_draw_avatar_heart(b, 119, 120) == 0);
            CHECK(scene_draw_avatar_heart(c, 1, 120) == 0);
            CHECK(scene_draw_avatar_squares_legible(leg, 0, 120) == 0);
            CHECK(!same(a, leg));
            for (int y = 0; y < a->h; y++)
                for (int x = 0; x < a->w; x++) {
                    double cx = a->w / 2.0, cy = a->h / 2.0;
                    double rr = hypot(x + 0.5 - cx, y + 0.5 - cy);
                    uint32_t p;
                    int r, g, bl;
                    if (rr > a->w * 0.34 || rr < a->w * 0.08) continue;
                    p = *sigl_px(a, x, y);
                    r = (int)((p >> 16) & 255); g = (int)((p >> 8) & 255); bl = (int)(p & 255);
                    if (g > r + 20 && g > bl + 10 && g > 70) {
                        if (y + 0.5 < cy) u0++; else d0++;
                    }
                    p = *sigl_px(b, x, y);
                    r = (int)((p >> 16) & 255); g = (int)((p >> 8) & 255); bl = (int)(p & 255);
                    if (g > r + 20 && g > bl + 10 && g > 70) {
                        if (y + 0.5 < cy) u119++; else d119++;
                    }
                    p = *sigl_px(c, x, y);
                    r = (int)((p >> 16) & 255); g = (int)((p >> 8) & 255); bl = (int)(p & 255);
                    if (g > r + 20 && g > bl + 10 && g > 70) {
                        if (y + 0.5 < cy) u1++; else d1++;
                    }
                }
            /* Frame 0 and frame 119 keep the same half in front. Frame 1 has
             * crossed the plane, so that half swaps. An average of the whole
             * picture does not show this. */
            CHECK(u0 > d0 && u119 > d119);
            CHECK(d1 > u1);
            CHECK(scene_draw_avatar_heart(c, 7, 120) == 0);
            CHECK(scene_draw_avatar_heart(b, 14, 240) == 0);
            CHECK(same(c, b));
            sigl_canvas_free(a);
            sigl_canvas_free(b);
            sigl_canvas_free(c);
            sigl_canvas_free(leg);
        }
        {
            sigl_canvas *z0 = sigl_canvas_alloc(160, 160);
            sigl_canvas *z30 = sigl_canvas_alloc(160, 160);
            sigl_canvas *z60 = sigl_canvas_alloc(160, 160);
            sigl_canvas *z120 = sigl_canvas_alloc(160, 160);
            sigl_canvas *plain = sigl_canvas_alloc(160, 160);
            int frame, outside = 0;
            CHECK(z0 && z30 && z60 && z120 && plain);
            CHECK(scene_draw_avatar_heart_z(z0, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_z(z120, 120, 120) == 0);
            CHECK(same(z0, z120));
            CHECK(scene_draw_avatar_heart(plain, 0, 120) == 0);
            CHECK(!same(z0, plain));
            CHECK(*sigl_px(z0, 0, 0) == SCENE_SQUARES_BG);
            CHECK(scene_draw_avatar_heart_z(z30, 30, 120) == 0);
            CHECK(scene_draw_avatar_heart_z(z60, 60, 120) == 0);
            CHECK(!same(z0, z30) && !same(z30, z60));
            for (frame = 0; frame < 120; frame += 15) {
                sigl_canvas *f = frame == 0 ? z0 : frame == 30 ? z30 : frame == 60 ? z60 : z120;
                if (frame != 0 && frame != 30 && frame != 60) {
                    CHECK(scene_draw_avatar_heart_z(z120, frame, 120) == 0);
                    f = z120;
                }
                double cx = f->w / 2.0, cy = f->h / 2.0, safe = f->w / 2.0 - 4.0;
                double max_b = 0, max_g = 0;
                for (int y = 0; y < f->h; y++)
                    for (int x = 0; x < f->w; x++) {
                        uint32_t p = *sigl_px(f, x, y);
                        int r = (int)((p >> 16) & 255), g = (int)((p >> 8) & 255);
                        int b = (int)(p & 255);
                        double rr = hypot(x + 0.5 - cx, y + 0.5 - cy);
                        if (rr > safe && (r != 255 || g != 255 || b != 255)) outside++;
                        if (b > r + 15 && b > g + 8 && b > 40 && rr > max_b) max_b = rr;
                        if (g > r + 20 && g > b + 10 && g > 70 && rr > max_g) max_g = rr;
                    }
                /* The framing circle reaches farther out than the square. */
                CHECK(max_g > max_b && max_b > 0);
            }
            CHECK(outside == 0);
            {
                sigl_canvas *soft = sigl_canvas_alloc(160, 160);
                sigl_canvas *soft2 = sigl_canvas_alloc(160, 160);
                int red_z = 0, red_s = 0, soft_out = 0;
                CHECK(soft && soft2);
                CHECK(scene_draw_avatar_heart_soft(soft, 0, 120) == 0);
                CHECK(!same(soft, z0));
                CHECK(scene_draw_avatar_heart_soft(soft2, 120, 120) == 0);
                CHECK(same(soft, soft2));
                CHECK(scene_draw_avatar_heart_soft(soft2, 30, 120) == 0);
                CHECK(!same(soft, soft2));
                for (int y = 0; y < soft->h; y++)
                    for (int x = 0; x < soft->w; x++) {
                        uint32_t pz = *sigl_px(z0, x, y), ps = *sigl_px(soft, x, y);
                        int rz = (int)((pz >> 16) & 255), gz = (int)((pz >> 8) & 255), bz = (int)(pz & 255);
                        int rs = (int)((ps >> 16) & 255), gs = (int)((ps >> 8) & 255), bs = (int)(ps & 255);
                        double cx = soft->w / 2.0, cy = soft->h / 2.0;
                        double rr = hypot(x + 0.5 - cx, y + 0.5 - cy);
                        double safe = soft->w / 2.0 - 4.0;
                        if (rr > safe && (rs != 255 || gs != 255 || bs != 255)) soft_out++;
                        if (rz > gz + 12 && rz > bz + 8 && rz > 40) red_z++;
                        if (rs > gs + 12 && rs > bs + 8 && rs > 40) red_s++;
                    }
                CHECK(red_s > red_z); /* the pentagram adds red inside the pentagon */
                CHECK(soft_out == 0);
                sigl_canvas_free(soft);
                sigl_canvas_free(soft2);
            }
            sigl_canvas_free(z0);
            sigl_canvas_free(z30);
            sigl_canvas_free(z60);
            sigl_canvas_free(z120);
            sigl_canvas_free(plain);
        }
        {
            sigl_canvas *tone = sigl_canvas_alloc(128, 128);
            sigl_canvas *tone2 = sigl_canvas_alloc(128, 128);
            sigl_canvas *hz = sigl_canvas_alloc(128, 128);
            sigl_canvas *hs = sigl_canvas_alloc(128, 128);
            int outside = 0;
            CHECK(tone && tone2 && hz && hs);
            CHECK(scene_draw_avatar_heart_tone(tone, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_z(hz, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_soft(hs, 0, 120) == 0);
            CHECK(!same(tone, hz) && !same(tone, hs));
            CHECK(*sigl_px(tone, 0, 0) == SCENE_SQUARES_BG);
            CHECK(scene_draw_avatar_heart_tone(tone2, 120, 120) == 0);
            CHECK(same(tone, tone2));
            CHECK(scene_draw_avatar_heart_tone(tone2, 30, 120) == 0);
            CHECK(!same(tone, tone2));
            for (int y = 0; y < tone->h; y++)
                for (int x = 0; x < tone->w; x++) {
                    uint32_t pt = *sigl_px(tone, x, y);
                    int rt = (int)((pt >> 16) & 255), gt = (int)((pt >> 8) & 255), bt = (int)(pt & 255);
                    double rr = hypot(x + 0.5 - tone->w / 2.0, y + 0.5 - tone->h / 2.0);
                    if (rr > tone->w / 2.0 - 4.0 && (rt != 255 || gt != 255 || bt != 255)) outside++;
                }
            CHECK(outside == 0);
            CHECK(scene_draw_avatar_heart_tone(tone, 7, 120) == 0);
            CHECK(scene_draw_avatar_heart_tone(tone2, 14, 240) == 0);
            CHECK(same(tone, tone2));
            sigl_canvas_free(tone);
            sigl_canvas_free(tone2);
            sigl_canvas_free(hz);
            sigl_canvas_free(hs);
        }
        {
            sigl_canvas *a = sigl_canvas_alloc(160, 160);
            sigl_canvas *b = sigl_canvas_alloc(160, 160);
            sigl_canvas *tone = sigl_canvas_alloc(160, 160);
            double ru0 = 0, rl0 = 0, ru1 = 0, rl1 = 0;
            int nu0 = 0, nl0 = 0, nu1 = 0, nl1 = 0, outside = 0;
            CHECK(a && b && tone);
            CHECK(scene_draw_avatar_heart_back(a, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_back(b, 120, 120) == 0);
            CHECK(same(a, b));
            CHECK(scene_draw_avatar_heart_tone(tone, 0, 120) == 0);
            CHECK(!same(a, tone));
            CHECK(*sigl_px(a, 0, 0) == SCENE_SQUARES_BG);
            CHECK(scene_draw_avatar_heart_back(b, 1, 120) == 0);
            for (int pass = 0; pass < 2; pass++) {
                sigl_canvas *f = pass ? b : a;
                double cx = f->w / 2.0, cy = f->h / 2.0, safe = f->w / 2.0 - 4.0;
                for (int y = 0; y < f->h; y++)
                    for (int x = 0; x < f->w; x++) {
                        uint32_t p = *sigl_px(f, x, y);
                        int r = (int)((p >> 16) & 255), g = (int)((p >> 8) & 255);
                        int bl = (int)(p & 255);
                        double rr = hypot(x + 0.5 - cx, y + 0.5 - cy);
                        if (rr > safe && (r != 255 || g != 255 || bl != 255)) outside++;
                        if (rr < f->w * 0.36) continue;
                        if (!(g > r + 20 && g > bl + 10 && g > 80)) continue;
                        if (y + 0.5 < cy) {
                            if (pass) { ru1 += r; nu1++; } else { ru0 += r; nu0++; }
                        } else {
                            if (pass) { rl1 += r; nl1++; } else { rl0 += r; nl0++; }
                        }
                    }
            }
            CHECK(nu0 > 15 && nl0 > 15 && nu1 > 15 && nl1 > 15);
            /* Frame 0: lower half is behind, so its green is lighter (higher red).
             * Frame 1 has crossed the plane, so the lighter green is above. */
            CHECK(rl0 / nl0 > ru0 / nu0 + 8.0);
            CHECK(ru1 / nu1 > rl1 / nl1 + 8.0);
            CHECK(outside == 0);
            sigl_canvas_free(a);
            sigl_canvas_free(b);
            sigl_canvas_free(tone);
        }
        {
            struct avatar_ring_point ypt[4], xpt[4];
            sigl_canvas *g0 = sigl_canvas_alloc(160, 160);
            sigl_canvas *g30 = sigl_canvas_alloc(160, 160);
            sigl_canvas *g120 = sigl_canvas_alloc(160, 160);
            sigl_canvas *back = sigl_canvas_alloc(160, 160);
            heart_diamond_points(0, 10, 0, ypt);
            heart_diamond_points(1, 10, SCENE_PI / 2.0, xpt);
            CHECK(fabs(ypt[0].z) < 1e-9 && fabs(ypt[0].y - 10) < 1e-9);
            CHECK(fabs(xpt[0].z + 10) < 1e-9 && fabs(xpt[0].y) < 1e-9);
            CHECK(g0 && g30 && g120 && back);
            CHECK(scene_draw_avatar_heart_gem(g0, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_gem(g120, 120, 120) == 0);
            CHECK(same(g0, g120));
            CHECK(scene_draw_avatar_heart_back(back, 0, 120) == 0);
            CHECK(!same(g0, back));
            CHECK(scene_draw_avatar_heart_gem(g30, 30, 120) == 0);
            CHECK(!same(g0, g30));
            CHECK(*sigl_px(g0, 0, 0) == SCENE_SQUARES_BG);
            sigl_canvas_free(g0);
            sigl_canvas_free(g30);
            sigl_canvas_free(g120);
            sigl_canvas_free(back);
        }
        {
            struct avatar_ring_point right, left, edge;
            sigl_canvas *m0 = sigl_canvas_alloc(160, 160);
            sigl_canvas *m15 = sigl_canvas_alloc(160, 160);
            sigl_canvas *m120 = sigl_canvas_alloc(160, 160);
            sigl_canvas *gem = sigl_canvas_alloc(160, 160);
            right = avatar_ring_vertex_y(10, 0.2, 0);
            left = avatar_ring_vertex_y(10, 0.2, SCENE_PI);
            edge = avatar_ring_vertex_y(10, SCENE_PI / 2.0, 0);
            CHECK(right.z < 0 && left.z > 0);
            CHECK(fabs(edge.x) < 1e-8 && fabs(edge.z + 10) < 1e-8);
            CHECK(m0 && m15 && m120 && gem);
            CHECK(scene_draw_avatar_heart_midy(m0, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_midy(m120, 120, 120) == 0);
            CHECK(same(m0, m120));
            CHECK(scene_draw_avatar_heart_gem(gem, 15, 120) == 0);
            CHECK(scene_draw_avatar_heart_midy(m15, 15, 120) == 0);
            CHECK(!same(m15, gem));
            CHECK(*sigl_px(m0, 0, 0) == SCENE_SQUARES_BG);
            sigl_canvas_free(m0);
            sigl_canvas_free(m15);
            sigl_canvas_free(m120);
            sigl_canvas_free(gem);
        }
        {
            sigl_canvas *canvas = sigl_canvas_alloc(128, 128);
            struct view v = view_of(canvas);
            struct avatar_ring_mask full = {0}, moving = {0};
            long sf = 0, sm = 0;
            CHECK(canvas);
            CHECK(avatar_ring_mask_create(&full, &v, 40, SCENE_PI / 2.0, 3, 1, 0, 0) == 0);
            CHECK(avatar_ring_mask_create(&moving, &v, 40, SCENE_PI / 2.0, 3, 1, 0, 1) == 0);
            for (int i = 0; i < full.w * full.h * 2; i++) sf += full.coverage[i];
            for (int i = 0; i < moving.w * moving.h * 2; i++) sm += moving.coverage[i];
            CHECK(sm > 0 && sm * 2 < sf);
            avatar_ring_mask_free(&full);
            avatar_ring_mask_free(&moving);
            sigl_canvas_free(canvas);
            {
                sigl_canvas *sp = sigl_canvas_alloc(160, 160);
                sigl_canvas *sp2 = sigl_canvas_alloc(160, 160);
                sigl_canvas *mid = sigl_canvas_alloc(160, 160);
                sigl_canvas *ho = sigl_canvas_alloc(160, 160);
                CHECK(sp && sp2 && mid && ho);
                CHECK(scene_draw_avatar_heart_sphere(sp, 30, 120) == 0);
                CHECK(scene_draw_avatar_heart_midy(mid, 30, 120) == 0);
                CHECK(!same(sp, mid));
                CHECK(scene_draw_avatar_heart_sphere(sp2, 150, 120) == 0);
                CHECK(same(sp, sp2));
                CHECK(scene_draw_avatar_heart_hoop(ho, 30, 120) == 0);
                CHECK(!same(ho, sp));
                CHECK(*sigl_px(sp, 0, 0) == SCENE_SQUARES_BG);
                sigl_canvas_free(sp);
                sigl_canvas_free(sp2);
                sigl_canvas_free(mid);
                sigl_canvas_free(ho);
            }
        }
        {
            sigl_canvas *eye = sigl_canvas_alloc(256, 256);
            sigl_canvas *eye2 = sigl_canvas_alloc(256, 256);
            sigl_canvas *midp = sigl_canvas_alloc(256, 256);
            int cx, cy, right_r, left_r, up_r, up_g, down_r, down_g;
            uint32_t up, down;
            CHECK(eye && eye2 && midp);
            CHECK(scene_draw_avatar_heart_eye(eye, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_eye(eye2, 120, 120) == 0);
            CHECK(same(eye, eye2));
            CHECK(scene_draw_avatar_heart_midy(midp, 0, 120) == 0);
            CHECK(!same(eye, midp));
            CHECK(*sigl_px(eye, 0, 0) == SCENE_SQUARES_BG);
            cx = eye->w / 2;
            cy = eye->h / 2;
            right_r = (int)((*sigl_px(eye, cx + 4, cy) >> 16) & 255);
            left_r = (int)((*sigl_px(eye, cx - 4, cy) >> 16) & 255);
            up = *sigl_px(eye, cx, cy - 4);
            down = *sigl_px(eye, cx, cy + 4);
            up_r = (int)((up >> 16) & 255);
            up_g = (int)((up >> 8) & 255);
            down_r = (int)((down >> 16) & 255);
            down_g = (int)((down >> 8) & 255);
            CHECK(right_r > left_r + 8);
            CHECK(up_g > up_r + 30);
            CHECK(up_g - up_r > down_g - down_r + 20);
            sigl_canvas_free(eye);
            sigl_canvas_free(eye2);
            sigl_canvas_free(midp);
        }
        {
            sigl_canvas *eye = sigl_canvas_alloc(256, 256);
            sigl_canvas *tri = sigl_canvas_alloc(256, 256);
            sigl_canvas *tri2 = sigl_canvas_alloc(256, 256);
            int cx, cy, y0, lighter, outside;
            CHECK(eye && tri && tri2);
            CHECK(scene_draw_avatar_heart_eye(eye, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_tri(tri, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_tri(tri2, 120, 120) == 0);
            CHECK(same(tri, tri2));
            CHECK(!same(tri, eye));
            cx = tri->w / 2;
            cy = tri->h / 2;
            y0 = -1;
            for (int y = 0; y < cy; y++) {
                uint32_t a = *sigl_px(eye, cx, y);
                uint32_t b = *sigl_px(tri, cx, y);
                if (a == SCENE_SQUARES_BG && b != SCENE_SQUARES_BG) { y0 = y; break; }
            }
            CHECK(y0 > 0);
            {
                uint32_t b = *sigl_px(tri, cx, y0);
                int br = (int)((b >> 16) & 255);
                int bg = (int)((b >> 8) & 255);
                int bb = (int)(b & 255);
                CHECK(br > 180 && bg > 180 && bb > 180);
            }
            CHECK(scene_draw_avatar_heart_tri(tri2, 40, 120) == 0);
            CHECK(*sigl_px(tri, cx, y0) == *sigl_px(tri2, cx, y0));
            lighter = 0;
            for (int y = 0; y < tri->h; y++) {
                uint32_t a = *sigl_px(eye, cx, y);
                uint32_t b = *sigl_px(tri, cx, y);
                int sa, sb;
                if (a == b || a == SCENE_SQUARES_BG || b == SCENE_SQUARES_BG) continue;
                sa = (int)((a >> 16) & 255) + (int)((a >> 8) & 255) + (int)(a & 255);
                sb = (int)((b >> 16) & 255) + (int)((b >> 8) & 255) + (int)(b & 255);
                if (sb > sa + 20) { lighter = 1; break; }
            }
            CHECK(lighter);
            outside = 0;
            for (int y = 0; y < tri->h; y++)
                for (int x = 0; x < tri->w; x++)
                    if (hypot(x + 0.5 - cx, y + 0.5 - cy) > tri->w / 2.0 - 4.0 &&
                        *sigl_px(tri, x, y) != SCENE_SQUARES_BG)
                        outside++;
            CHECK(outside == 0);
            sigl_canvas_free(eye);
            sigl_canvas_free(tri);
            sigl_canvas_free(tri2);
        }
        {
            sigl_canvas *tri = sigl_canvas_alloc(256, 256);
            sigl_canvas *py = sigl_canvas_alloc(256, 256);
            sigl_canvas *py2 = sigl_canvas_alloc(256, 256);
            int cx, cy, y0, static_sum, turn_sum, eye_sum, tri_eye;
            CHECK(tri && py && py2);
            CHECK(scene_draw_avatar_heart_tri(tri, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_pyramid(py, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_pyramid(py2, 120, 120) == 0);
            CHECK(same(py, py2));
            CHECK(!same(py, tri));
            cx = py->w / 2;
            cy = py->h / 2;
            y0 = -1;
            static_sum = 0;
            turn_sum = 0;
            for (int y = 0; y < cy; y++) {
                uint32_t s = *sigl_px(py, cx, y);
                uint32_t t = *sigl_px(tri, cx, y);
                int ss = (int)((s >> 16) & 255) + (int)((s >> 8) & 255) + (int)(s & 255);
                int ts = (int)((t >> 16) & 255) + (int)((t >> 8) & 255) + (int)(t & 255);
                if (ts > ss + 40) { y0 = y; static_sum = ss; turn_sum = ts; break; }
            }
            CHECK(y0 > 0 && y0 < cy - 8);
            CHECK(static_sum + 40 < turn_sum);
            eye_sum = 0;
            tri_eye = 0;
            for (int y = cy - 4; y > cy / 2; y--) {
                uint32_t a = *sigl_px(tri, cx, y);
                uint32_t b = *sigl_px(py, cx, y);
                int ba, bb;
                if (a == b) continue;
                ba = (int)((a >> 16) & 255);
                bb = (int)((b >> 16) & 255);
                if (ba > 180 && bb > 140 && ba > bb + 8) {
                    tri_eye = ba;
                    eye_sum = bb;
                    break;
                }
            }
            CHECK(tri_eye > eye_sum + 8);
            {
                uint32_t up = *sigl_px(py, cx, cy - 4);
                int ur = (int)((up >> 16) & 255);
                int ug = (int)((up >> 8) & 255);
                CHECK(ug > ur + 30);
            }
            sigl_canvas_free(tri);
            sigl_canvas_free(py);
            sigl_canvas_free(py2);
        }
        {
            sigl_canvas *body = sigl_canvas_alloc(256, 256);
            sigl_canvas *body2 = sigl_canvas_alloc(256, 256);
            sigl_canvas *py = sigl_canvas_alloc(256, 256);
            int cx, cy, y_ring, covered, body_grey;
            CHECK(body && body2 && py);
            CHECK(scene_draw_avatar_heart_body(body, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_body(body2, 120, 120) == 0);
            CHECK(same(body, body2));
            CHECK(scene_draw_avatar_heart_pyramid(py, 15, 120) == 0);
            CHECK(scene_draw_avatar_heart_body(body2, 15, 120) == 0);
            CHECK(!same(body2, py));
            CHECK(scene_draw_avatar_heart_body(body, 60, 120) == 0);
            CHECK(!same(body, body2));
            cx = body2->w / 2;
            cy = body2->h / 2;
            y_ring = -1;
            for (int y = 0; y < cy; y++) {
                uint32_t px = *sigl_px(body2, cx, y);
                int g = (int)((px >> 8) & 255);
                int r = (int)((px >> 16) & 255);
                if (g > r + 40 && y > cy / 5) { y_ring = y; break; }
            }
            CHECK(y_ring > 0);
            covered = 0;
            {
                uint32_t px = *sigl_px(body2, cx, y_ring + 2);
                int r = (int)((px >> 16) & 255);
                int g = (int)((px >> 8) & 255);
                int b = (int)(px & 255);
                if (g > r + 20 && g > b + 20) covered = 1;
            }
            CHECK(covered);
            body_grey = 0;
            for (int x = cx + 12; x < cx + 40; x++)
                for (int y = cy + 8; y < cy + 36; y++) {
                    uint32_t px = *sigl_px(body2, x, y);
                    int r = (int)((px >> 16) & 255);
                    int g = (int)((px >> 8) & 255);
                    int b = (int)(px & 255);
                    if (abs(r - g) < 8 && abs(g - b) < 8 && r > 90 && r < 150) {
                        body_grey = 1;
                        break;
                    }
                }
            CHECK(body_grey);
            sigl_canvas_free(body);
            sigl_canvas_free(body2);
            sigl_canvas_free(py);
        }
        {
            sigl_canvas *nest = sigl_canvas_alloc(256, 256);
            sigl_canvas *nest2 = sigl_canvas_alloc(256, 256);
            sigl_canvas *body = sigl_canvas_alloc(256, 256);
            int cx, outside = 0;
            CHECK(nest && nest2 && body);
            CHECK(scene_draw_avatar_heart_nested(nest, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_nested(nest2, 120, 120) == 0);
            CHECK(same(nest, nest2));
            CHECK(scene_draw_avatar_heart_body(body, 0, 120) == 0);
            CHECK(!same(nest, body));
            CHECK(scene_draw_avatar_heart_nested(nest2, 20, 120) == 0);
            cx = nest2->w / 2;
            {
                int green = 0;
                for (int y = cx - 20; y <= cx + 20; y++) {
                    uint32_t px = *sigl_px(nest2, nest2->w - 8, y);
                    int r = (int)((px >> 16) & 255), g = (int)((px >> 8) & 255);
                    int b = (int)(px & 255);
                    if (g > r + 40 && g > b + 40) green = 1;
                }
                CHECK(green);
            }
            for (int y = 0; y < nest->h; y++)
                for (int x = 0; x < nest->w; x++)
                    if (hypot(x + 0.5 - cx, y + 0.5 - cx) > nest->w / 2.0 - 4.0 &&
                        *sigl_px(nest, x, y) != SCENE_SQUARES_BG)
                        outside++;
            CHECK(outside == 0);
            sigl_canvas_free(nest);
            sigl_canvas_free(nest2);
            sigl_canvas_free(body);
        }
        {
            sigl_canvas *fin = sigl_canvas_alloc(256, 256);
            sigl_canvas *fin2 = sigl_canvas_alloc(256, 256);
            sigl_canvas *nest = sigl_canvas_alloc(256, 256);
            int darker = 0;
            CHECK(fin && fin2 && nest);
            CHECK(scene_draw_avatar_heart_final(fin, 0, 120) == 0);
            CHECK(scene_draw_avatar_heart_final(fin2, 120, 120) == 0);
            CHECK(same(fin, fin2));
            CHECK(scene_draw_avatar_heart_nested(nest, 15, 120) == 0);
            CHECK(scene_draw_avatar_heart_final(fin2, 15, 120) == 0);
            CHECK(!same(fin2, nest));
            for (int y = 0; y < fin2->h && !darker; y++)
                for (int x = 0; x < fin2->w; x++) {
                    uint32_t a = *sigl_px(nest, x, y);
                    uint32_t b = *sigl_px(fin2, x, y);
                    int sa, sb;
                    if (a == b) continue;
                    sa = (int)((a >> 16) & 255) + (int)((a >> 8) & 255) + (int)(a & 255);
                    sb = (int)((b >> 16) & 255) + (int)((b >> 8) & 255) + (int)(b & 255);
                    if (sb + 12 < sa) darker = 1;
                }
            CHECK(darker);
            sigl_canvas_free(fin);
            sigl_canvas_free(fin2);
            sigl_canvas_free(nest);
        }
        {
            int blended = 0;
            for (int y = 0; y < white->h && !blended; y++)
                for (int x = 0; x < white->w; x++) {
                    uint32_t px = *sigl_px(white, x, y);
                    int r = (int)((px >> 16) & 255), g = (int)((px >> 8) & 255);
                    int b = (int)(px & 255);
                    if (r > 250 && g > r && r == b) { blended = 1; break; }
                }
            CHECK(blended); /* green coverage blended onto 255, not the 250 matte */
        }
        sigl_canvas_free(paper);
        sigl_canvas_free(white);
        sigl_canvas_free(depth);
    }

    // determinism: the same seed and frame draw the same bytes, however many other frames came
    // between
    sigl_canvas *a = frame(W, H, 7, 13, P);
    sigl_canvas *skip = frame(W, H, 7, 29, P);
    sigl_canvas *b = frame(W, H, 7, 13, P);
    CHECK(same(a, b));
    CHECK(!same(a, skip));
    sigl_canvas_free(skip);

    // a different seed or a different frame is a different picture, by a wide margin
    sigl_canvas *other = frame(W, H, 8, 13, P);
    CHECK(distance(a, other) > 500);
    sigl_canvas *later = frame(W, H, 7, 14, P);
    CHECK(distance(a, later) > 50);
    sigl_canvas *seed0 = frame(W, H, 0, 13, P);
    CHECK(distance(a, seed0) > 500);
    // frame 0 for seed 7 is not the original (offsets), but frame 0 of seed 0 is the same however
    // it is asked
    sigl_canvas *s7 = frame(W, H, 7, 0, P);
    CHECK(distance(s7, f0) > 500);
    sigl_canvas *zero_again = frame(W, H, 0, 0, P);
    CHECK(same(f0, zero_again));

    // the loop closes: frame P and frame 2P are frame 0, for the original and for a seed
    sigl_canvas *loop1 = frame(W, H, 0, P, P), *loop2 = frame(W, H, 0, 2 * P, P);
    CHECK(same(f0, loop1) && same(f0, loop2));
    sigl_canvas *s7p = frame(W, H, 7, P, P), *s7pp = frame(W, H, 7, 3 * P + 0, P);
    CHECK(same(s7, s7p) && same(s7, s7pp));
    sigl_canvas *s7mid = frame(W, H, 7, 3 * P + 13, P);
    CHECK(same(a, s7mid));

    // it moves, but slowly: a frame later is nearly the same picture, half a loop later is far from
    // it
    sigl_canvas *slow0 = frame(W, H, 0, 0, SCENE_PERIOD);
    sigl_canvas *next = frame(W, H, 0, 1, SCENE_PERIOD),
        *half = frame(W, H, 0, SCENE_PERIOD / 2, SCENE_PERIOD);
    CHECK(distance(slow0, next) > 0);
    CHECK(distance_far(slow0, next) < 50);
    CHECK(distance_far(slow0, half) > 1000);

    // a one-frame loop is a still picture
    sigl_canvas *still0 = frame(W, H, 0, 0, 1), *still5 = frame(W, H, 0, 5, 1);
    CHECK(same(still0, still5));

    // small and odd canvases do not fault (the real check is the sanitizer)
    sigl_canvas *tiny = frame(1, 1, 3, 4, P), *thin = frame(3, 1000, 3, 4, P),
        *wide = frame(1000, 3, 3, 4, P);
    sigl_canvas_free(tiny); sigl_canvas_free(thin); sigl_canvas_free(wide);

    // the ground is the same at every size, and a canvas full of other pixels must come out the
    // same as a fresh one
    sigl_canvas *sz1 = frame(200, 120, 2, 9, P), *sz2 = frame(120, 200, 2, 9, P),
        *sz3 = frame(200, 120, 2, 9, P);
    CHECK(same(sz1, sz3));
    sigl_canvas *dirty = sigl_canvas_alloc(200, 120);
    CHECK(dirty != NULL);
    sigl_fill(dirty, 0x00123456);
    scene_draw_frame(dirty, 2, 9, P);
    CHECK(same(sz1, dirty));
    sigl_canvas_free(sz1); sigl_canvas_free(sz2); sigl_canvas_free(sz3); sigl_canvas_free(dirty);

    sigl_canvas_free(f0); sigl_canvas_free(a); sigl_canvas_free(b); sigl_canvas_free(other);
    sigl_canvas_free(later);
    sigl_canvas_free(seed0); sigl_canvas_free(s7); sigl_canvas_free(zero_again);
    sigl_canvas_free(loop1);
    sigl_canvas_free(loop2);
    sigl_canvas_free(s7p); sigl_canvas_free(s7pp); sigl_canvas_free(s7mid); sigl_canvas_free(next);
    sigl_canvas_free(half); sigl_canvas_free(slow0);
    sigl_canvas_free(still0); sigl_canvas_free(still5);
    if (failures) { printf("scene: %d failed\n", failures); return 1; }
    puts("scene: all ok");
    return 0;
}
#endif
