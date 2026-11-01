/* scene.c -- the sacred-geometry backdrop: a frame of it, from a seed and a frame number.
 *
 * The composition, read off the original wallpaper (a 3840x2400 still): an off-white ground that
 * darkens a little toward the corners; a circle, with a triangle, a square (a diamond: a vertex at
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

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef SCENE_TEST
/* The test makes one allocation fail: the next malloc of exactly fail_size bytes returns NULL. */
static size_t fail_size;
static void *failing_malloc(size_t n)
{
    if (fail_size && n == fail_size) { fail_size = 0; return NULL; }
    return malloc(n);
}
#define malloc failing_malloc
#endif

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
    sigl_fb *canvas;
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

// Paints the ground into canvas from scratch: the slow part of a frame (half of it, 3 ms of 6.5).
// Returns 0, or -1 when it could not get its scratch memory and painted a flat ground instead.
static int paint_ground(sigl_fb *canvas)
{
    double cx = canvas->w / 2.0, cy = canvas->h / 2.0;
    double per_dist2 = 7.0 / (cx * cx + cy * cy);  // 250 at the centre, 243 at the corners
    // the squared distance across, once per column
    double *dx2 = malloc((size_t)canvas->w * sizeof *dx2);
    // out of memory: a flat ground, not a crash
    if (!dx2) { sigl_fill(canvas, sigl_rgb(247, 247, 248)); return -1; }
    for (int x = 0; x < canvas->w; x++) {
        double dx = x + 0.5 - cx;
        dx2[x] = dx * dx * per_dist2;
    }
    for (int y = 0; y < canvas->h; y++) {
        double dy = y + 0.5 - cy;
        // the 0.5 rounds when the sum is cut to an int
        double row_part = 250.5 - dy * dy * per_dist2;
        uint32_t *row = sigl_px(canvas, 0, y);
        for (int x = 0; x < canvas->w; x++) {
            int lum = (int)(row_part - dx2[x]);
            row[x] = sigl_rgb((uint8_t)lum, (uint8_t)lum, (uint8_t)(lum < 254 ? lum + 1 : lum));
        }
    }
    free(dx2);
    return 0;
}

// The ground depends on the canvas size and nothing else, so it is painted once per size and each
// frame copies it. One size at a time: a run that changes size repaints once. Kept for the life of
// the process (not freed: it is the next frame's ground), and not shared between threads. An
// allocation that fails leaves it empty, so the frame paints directly and the next one tries again.
static sigl_fb *ground_cache;

static void draw_ground(sigl_fb *canvas)
{
    if (!ground_cache || ground_cache->w != canvas->w || ground_cache->h != canvas->h) {
        sigl_fb_free(ground_cache);
        ground_cache = sigl_fb_alloc(canvas->w, canvas->h);
        if (ground_cache && paint_ground(ground_cache) != 0) {
            // a flat stand-in is not the ground: do not keep it
            sigl_fb_free(ground_cache);
            ground_cache = NULL;
        }
    }
    if (!ground_cache) { paint_ground(canvas); return; }  // out of memory: paint it directly
    for (int y = 0; y < canvas->h; y++)
        memcpy(sigl_px(canvas, 0, y), sigl_px(ground_cache, 0, y), (size_t)canvas->w * 4);
}

static void draw_axes_and_dial(const struct view *v, double loop_pos)
{
    sigl_fb *c = v->canvas;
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
static void outline(sigl_fb *canvas, const double *x, const double *y, int n, double width,
                    uint32_t rgb, double alpha)
{
    sigl_pt pts[5];  // the most sides any shape here has
    for (int j = 0; j < n; j++) pts[j] = (sigl_pt){ x[j], y[j] };
    sigl_stroke_poly_aa(canvas, pts, (size_t)n, 1, width, rgb, alpha);
}

/* The faint construction lines of one level, drawn under the strong ones. */
static void draw_construction(const struct view *v, int level,
                              double loop_pos, const struct phases *p)
{
    sigl_fb *c = v->canvas;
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
    figure_vertices(v, level, SHAPE_SQUARE, loop_pos, p, sqrt(2.0), SCENE_PI / 4, x2, y2);
    outline(c, x2, y2, 4, u, colour[SHAPE_SQUARE], 0.24);

    if (level == 0) {  // rays and dashed circles: the outer figure only
        double rc = level_radius(v, level);
        for (int j = 0; j < 5; j++) sigl_line_aa(c, v->cx, v->cy, x[j], y[j], u, 0x969698, 0.26);
        sigl_ring_aa(c, v->cx, v->cy, rc * 0.62, u, colour[SHAPE_PENTAGON], 0.45, 7 * u, 6 * u);
        sigl_ring_aa(c, v->cx, v->cy, rc * 0.55, u, colour[SHAPE_SQUARE], 0.45, 7 * u, 6 * u);
    }
}

/* The strong figure of one level: circle, square, pentagon,
 * triangle, in that order (the triangle on top). */
static void draw_level(const struct view *v, int level, double loop_pos, const struct phases *p)
{
    sigl_fb *c = v->canvas;
    double u = v->unit;
    double alpha = level_alpha[level];
    double width = u * (1.5 - 0.1 * level);
    if (width < 1.0) width = 1.0;  // a hairline is a pixel at least, on any canvas size
    double x[5], y[5];

    sigl_ring_aa(c, v->cx, v->cy, level_radius(v, level), width * 1.4,
                 colour[SHAPE_CIRCLE], alpha, 0, 0);

    static const enum shape order[3] = { SHAPE_SQUARE, SHAPE_PENTAGON, SHAPE_TRIANGLE };
    for (int o = 0; o < 3; o++) {
        enum shape k = order[o];
        figure_vertices(v, level, k, loop_pos, p, 1, 0, x, y);
        outline(c, x, y, sides[k], width, colour[k], alpha);
    }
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

static struct view view_of(sigl_fb *canvas)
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

void scene_draw_frame(sigl_fb *canvas, uint64_t seed, long frame_no, long period_frames)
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

#ifdef SCENE_TEST
#include <stdio.h>

static int failures = 0;
#define CHECK(cond) \
    do { \
        if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } \
    } while (0)

static sigl_fb *frame(int w, int h, uint64_t seed, long n, long period)
{
    sigl_fb *f = sigl_fb_alloc(w, h);
    if (!f) { puts("FAIL alloc"); exit(1); }
    scene_draw_frame(f, seed, n, period);
    return f;
}

static int same(const sigl_fb *a, const sigl_fb *b)
{
    for (int y = 0; y < a->h; y++)
        if (memcmp(sigl_px(a, 0, y), sigl_px(b, 0, y), (size_t)a->w * 4) != 0) return 0;
    return 1;
}

static long distance(const sigl_fb *a, const sigl_fb *b)     // how many pixels differ
{
    long n = 0;
    for (int y = 0; y < a->h; y++)
        for (int x = 0; x < a->w; x++) if (*sigl_px(a, x, y) != *sigl_px(b, x, y)) n++;
    return n;
}

/* How many pixels changed a lot (a channel by more than 64):
 * a line that slid a hair does not count. */
static long distance_far(const sigl_fb *a, const sigl_fb *b)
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
static void ink_classes(const sigl_fb *f, const sigl_fb *ground, long out[5])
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

static int px_channel(const sigl_fb *f, int x, int y, int shift)
{
    return (int)((*sigl_px(f, x, y) >> shift) & 0xff);
}

/* A green circle's radius: walk in from hi to lo pixels out from the centre along several rays in
 * the upper right quadrant and report the median of the first green pixel on each, in pixels from
 * the centre. (A line or a vertex mark may lie across the circle on one ray, hiding it there; not
 * on most.) 0 if fewer than three rays find it. */
static double green_radius(const sigl_fb *f, double hi, double lo)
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
    // 1200) = 432, centre (960, 600). The ground first: 250 in the middle, darker toward the
    // corners.
    sigl_fb *big = frame(CW, CH, 0, 0, SCENE_PERIOD);
    CHECK(px_channel(big, 3, 3, 16) >= 242 && px_channel(big, 3, 3, 16) <= 245);
    CHECK(px_channel(big, 2, CH - 3, 16) >= 242 && px_channel(big, 2, CH - 3, 16) <= 245);
    CHECK(px_channel(big, 3, 3, 16) < px_channel(big, 240, 160, 16));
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
    // the ground's blue runs one above its red, in the corners
    CHECK(px_channel(big, 3, 3, 0) == px_channel(big, 3, 3, 16) + 1);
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
    sigl_fb_free(big);

    // the outer circle's radius, found by walking in from outside along the 45 degree ray
    {
        sigl_fb *q = frame(CW, CH, 0, SCENE_PERIOD / 4, SCENE_PERIOD);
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
        sigl_fb_free(q);
    }

    // the seed moves the turn, not the size: the circle is 432 at an eighth of a loop for any seed,
    // and the second level's is 216. (Circles do not turn, so nothing could move them.)
    {
        uint64_t seeds[] = { 0, 7, 9 };
        for (int k = 0; k < 3; k++) {
            sigl_fb *z = frame(CW, CH, seeds[k], SCENE_PERIOD / 8, SCENE_PERIOD);
            CHECK(fabs(green_radius(z, 520, 300) - 432.0) < 1.6);
            CHECK(fabs(green_radius(z, 240, 195) - 216.0) < 1.6);
            sigl_fb_free(z);
        }
        sigl_fb *z0 = frame(CW, CH, 0, SCENE_PERIOD / 8, SCENE_PERIOD);
        sigl_fb *z7 = frame(CW, CH, 7, SCENE_PERIOD / 8, SCENE_PERIOD);
        CHECK(distance_far(z0, z7) > 1000);  // but the polygons stand elsewhere
        sigl_fb_free(z0); sigl_fb_free(z7);
    }

    // the seam: the last frame of the loop and the first of the next are one frame apart, like any
    // two neighbours: nothing jumps. (A rate that is not a whole number per loop would jump here,
    // and the jump is tens of thousands of pixels, against the few thousand a strong line shifting
    // by under a pixel moves.)
    {
        long seeds[] = { 0, 7, 12345 };
        for (int k = 0; k < 3; k++) {
            sigl_fb *last = frame(CW, CH, (uint64_t)seeds[k], SCENE_PERIOD - 1, SCENE_PERIOD);
            sigl_fb *first = frame(CW, CH, (uint64_t)seeds[k], SCENE_PERIOD, SCENE_PERIOD);
            sigl_fb *second = frame(CW, CH, (uint64_t)seeds[k], SCENE_PERIOD + 1, SCENE_PERIOD);
            long across = distance_far(last, first), along = distance_far(first, second);
            CHECK(across < along + along / 2 + 500);
            sigl_fb_free(last); sigl_fb_free(first); sigl_fb_free(second);
        }
    }

    // other shapes of canvas: the radius is the smaller of 0.225 wide and 0.36 high, and lines grow
    // with the width
    {
        sigl_fb *wide = frame(1000, 400, 0, 0, SCENE_PERIOD);  // 225 vs 144: the height rules
        CHECK(abs(px_channel(wide, 500, 200 - 144, 16) - 0x73) < 14);
        CHECK(abs(px_channel(wide, 500 + 144, 200, 16) - 0x73) < 14);
        sigl_fb *tall = frame(400, 1000, 0, 0, SCENE_PERIOD);  // 90 vs 360: the width rules
        CHECK(abs(px_channel(tall, 200, 500 - 90, 16) - 0x73) < 14);
        // twice the width: dots twice the size
        sigl_fb *huge = frame(3840, 2400, 0, 0, SCENE_PERIOD);
        CHECK(abs(px_channel(huge, 1920 + 7, 2400 / 2 - 864, 16) - 0x73) < 14);
        CHECK(abs(px_channel(huge, 1920 + 7, 2400 / 2 - 864, 0) - 0x7e) < 14);
        sigl_fb *thin = frame(480, 300, 0, 0, SCENE_PERIOD);  // lines never thinner than a pixel
        int base_ink = 255;
        for (int d = 0; d <= 1; d++) {
            int v = px_channel(thin, 225, 150 + 54 + d - 1, 16);
            if (v < base_ink) base_ink = v;
        }
        CHECK(base_ink < 190);
        sigl_fb_free(wide); sigl_fb_free(tall); sigl_fb_free(huge); sigl_fb_free(thin);
    }

    // an eighth of the way round the loop, the grey dots stand where the rotation puts them, all on
    // the 432 circle. Turns are counter-clockwise for the triangle and the pentagon, clockwise for
    // the square, by one symmetry step a loop: 15, 9 and -11.25 degrees.
    sigl_fb *eighth = frame(CW, CH, 0, SCENE_PERIOD / 8, SCENE_PERIOD);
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
    sigl_fb_free(eighth);

    // Every vertex of every strong polygon stays on its level's circle for the whole loop and past
    // the seam: the distance from the centre is the circle's radius (432 / 2^level), not a function
    // of the frame, for the triangle, square and pentagon, at every level, for the original and for
    // seeds. The construction polygons keep theirs too: the opposite triangle's corners at the
    // radius, the tangent square's at the radius times sqrt(2).
    {
        sigl_fb *geometry = sigl_fb_alloc(CW, CH);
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
        sigl_fb_free(geometry);

        // and the drawn circles agree: the green outer ring and the second level's measure 432 and
        // 216 from the pixels, every fiftieth frame of the loop (they used to swell and shrink by 3
        // percent)
        long drawn_off = 0, seen = 0;
        for (long n = 0; n < SCENE_PERIOD; n += 50) {
            sigl_fb *g = frame(CW, CH, 0, n, SCENE_PERIOD);
            if (fabs(green_radius(g, 520, 300) - 432.0) > 1.6) drawn_off++;
            if (fabs(green_radius(g, 240, 195) - 216.0) > 1.6) drawn_off++;
            seen++;
            sigl_fb_free(g);
        }
        CHECK(seen == 24 && drawn_off == 0);
    }

    // No frame of the loop loses its shapes: every frame from 0 to the period, and the frames
    // either side of the seam (period - 1, period, period + 1, twice the period), is inked in every
    // shape's colour, within half of the median frame. The seed 0 sweep is every frame; seed 7
    // every seventh.
    {
        sigl_fb *ground = sigl_fb_alloc(W, H);
        sigl_fb *g = sigl_fb_alloc(W, H);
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
        sigl_fb_free(ground); sigl_fb_free(g);
    }

    sigl_fb *f0 = frame(W, H, 0, 0, P);

    // determinism: the same seed and frame draw the same bytes, however many other frames came
    // between
    sigl_fb *a = frame(W, H, 7, 13, P);
    sigl_fb *skip = frame(W, H, 7, 29, P);
    sigl_fb *b = frame(W, H, 7, 13, P);
    CHECK(same(a, b));
    CHECK(!same(a, skip));
    sigl_fb_free(skip);

    // a different seed or a different frame is a different picture, by a wide margin
    sigl_fb *other = frame(W, H, 8, 13, P);
    CHECK(distance(a, other) > 500);
    sigl_fb *later = frame(W, H, 7, 14, P);
    CHECK(distance(a, later) > 50);
    sigl_fb *seed0 = frame(W, H, 0, 13, P);
    CHECK(distance(a, seed0) > 500);
    // frame 0 for seed 7 is not the original (offsets), but frame 0 of seed 0 is the same however
    // it is asked
    sigl_fb *s7 = frame(W, H, 7, 0, P);
    CHECK(distance(s7, f0) > 500);
    sigl_fb *zero_again = frame(W, H, 0, 0, P);
    CHECK(same(f0, zero_again));

    // the loop closes: frame P and frame 2P are frame 0, for the original and for a seed
    sigl_fb *loop1 = frame(W, H, 0, P, P), *loop2 = frame(W, H, 0, 2 * P, P);
    CHECK(same(f0, loop1) && same(f0, loop2));
    sigl_fb *s7p = frame(W, H, 7, P, P), *s7pp = frame(W, H, 7, 3 * P + 0, P);
    CHECK(same(s7, s7p) && same(s7, s7pp));
    sigl_fb *s7mid = frame(W, H, 7, 3 * P + 13, P);
    CHECK(same(a, s7mid));

    // it moves, but slowly: a frame later is nearly the same picture, half a loop later is far from
    // it
    sigl_fb *slow0 = frame(W, H, 0, 0, SCENE_PERIOD);
    sigl_fb *next = frame(W, H, 0, 1, SCENE_PERIOD),
        *half = frame(W, H, 0, SCENE_PERIOD / 2, SCENE_PERIOD);
    CHECK(distance(slow0, next) > 0);
    CHECK(distance_far(slow0, next) < 50);
    CHECK(distance_far(slow0, half) > 1000);

    // a one-frame loop is a still picture
    sigl_fb *still0 = frame(W, H, 0, 0, 1), *still5 = frame(W, H, 0, 5, 1);
    CHECK(same(still0, still5));

    // small and odd canvases do not fault (the real check is the sanitizer)
    sigl_fb *tiny = frame(1, 1, 3, 4, P), *thin = frame(3, 1000, 3, 4, P),
        *wide = frame(1000, 3, 3, 4, P);
    sigl_fb_free(tiny); sigl_fb_free(thin); sigl_fb_free(wide);

    // the ground is cached per canvas size: one size, another, and back must give the first
    // picture again, and a canvas full of other pixels must come out the same as a fresh one
    sigl_fb *sz1 = frame(200, 120, 2, 9, P), *sz2 = frame(120, 200, 2, 9, P),
        *sz3 = frame(200, 120, 2, 9, P);
    CHECK(same(sz1, sz3));
    sigl_fb *dirty = sigl_fb_alloc(200, 120);
    CHECK(dirty != NULL);
    sigl_fill(dirty, 0x00123456);
    scene_draw_frame(dirty, 2, 9, P);
    CHECK(same(sz1, dirty));
    sigl_fb_free(sz1); sigl_fb_free(sz2); sigl_fb_free(sz3); sigl_fb_free(dirty);

    // out of memory while painting the ground (its column table is 8 bytes a column): that frame
    // gets a flat ground, and the flat one is not kept: the cache is empty or the true ground
    // afterwards
    {
        enum { GW = 44, GH = 26 };
        sigl_fb *truth = sigl_fb_alloc(GW, GH);
        CHECK(truth != NULL);
        paint_ground(truth);
        fail_size = GW * 8;
        sigl_fb *flat = frame(GW, GH, 2, 9, P);
        CHECK(fail_size == 0);                                 // the allocation did fail
        CHECK(ground_cache == NULL || same(ground_cache, truth));
        sigl_fb *next_frame = frame(GW, GH, 2, 9, P);
        CHECK(ground_cache != NULL && same(ground_cache, truth));
        sigl_fb_free(truth); sigl_fb_free(flat); sigl_fb_free(next_frame);
    }

    sigl_fb_free(f0); sigl_fb_free(a); sigl_fb_free(b); sigl_fb_free(other); sigl_fb_free(later);
    sigl_fb_free(seed0); sigl_fb_free(s7); sigl_fb_free(zero_again); sigl_fb_free(loop1);
    sigl_fb_free(loop2);
    sigl_fb_free(s7p); sigl_fb_free(s7pp); sigl_fb_free(s7mid); sigl_fb_free(next);
    sigl_fb_free(half); sigl_fb_free(slow0);
    sigl_fb_free(still0); sigl_fb_free(still5);
    if (failures) { printf("scene: %d failed\n", failures); return 1; }
    puts("scene: all ok");
    return 0;
}
#endif
