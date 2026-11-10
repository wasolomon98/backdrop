#ifndef PRIMS_H
#define PRIMS_H

/* A recorded 2D/3D draw list that rasterises to ARGB8888 spans.
 * This is an arbitrary canvas write. It is not the backdrop program.
 * Backdrop links it only when BACKDROP_PRIMS is set, and the overlay
 * stays off unless PRIMS_GRID names a cell size. */

#include <stddef.h>
#include <stdint.h>

#define PRIMS_KINDS(X) \
    X(LINE)            \
    X(RECT)            \
    X(ELLIPSE)         \
    X(POLYGON)         \
    X(CUBE)            \
    X(OCTAHEDRON)      \
    X(BRUSH)

typedef enum prims_kind {
#define PRIMS_KIND_X(name) PRIMS_##name,
    PRIMS_KINDS(PRIMS_KIND_X)
#undef PRIMS_KIND_X
    PRIMS_KIND_COUNT
} prims_kind;

typedef struct prims_cmd {
    unsigned char kind;
    unsigned char brush; /* BRUSH only: which primitive is stamped */
    unsigned short z;    /* larger is nearer; the drawer sorts, then paints */
    int x0, y0, x1, y1;
    unsigned pi, pn;     /* side-array index and count, or brush step */
    int aux;             /* brush stamp size */
    uint32_t argb;
} prims_cmd;

typedef struct prims_pt {
    int x, y;
} prims_pt;

typedef struct prims_solid {
    float yaw, pitch, size;
} prims_solid;

typedef struct prims_frame {
    prims_cmd *cmds;
    size_t n, cap;
    prims_pt *pts;
    size_t pt_n, pt_cap;
    prims_solid *solids;
    size_t solid_n, solid_cap;
    uint32_t *px;
    int w, h, stride;
    int grid_on; /* off unless a caller sets it */
    int grid_cell;
    int grid_major; /* 0: minor marks only */
    uint32_t grid_argb;
    uint32_t grid_major_argb;
} prims_frame;

/* Sorted divisors of gcd(w, h). index selects the minor cell.
 * major_rungs is how many rungs coarser the major marks are. */
typedef struct prims_ladder {
    int *rungs;
    int n;
    int index;
    int major_rungs;
} prims_ladder;

enum { PRIMS_VBOX = 0, PRIMS_HBOX = 1, PRIMS_GRIDBOX = 2 };

typedef struct prims_node {
    unsigned char kind;
    int x, y, w, h;
    int cell;
    int cols;
    struct prims_node *kids;
    int nkids;
} prims_node;

int prims_frame_init(prims_frame *f, uint32_t *px, int w, int h);
void prims_frame_reset(prims_frame *f);
void prims_frame_free(prims_frame *f);
void prims_clear(prims_frame *f, uint32_t argb);
void prims_frame_draw(prims_frame *f);

int prims_line(prims_frame *f, int x0, int y0, int x1, int y1, uint32_t argb, unsigned z);
int prims_rect(prims_frame *f, int x, int y, int w, int h, uint32_t argb, unsigned z);
int prims_square(prims_frame *f, int x, int y, int side, uint32_t argb, unsigned z);
int prims_ellipse(prims_frame *f, int cx, int cy, int rx, int ry, uint32_t argb, unsigned z);
int prims_circle(prims_frame *f, int cx, int cy, int r, uint32_t argb, unsigned z);
int prims_polygon(prims_frame *f, const prims_pt *pts, int n, uint32_t argb, unsigned z);
int prims_cube(prims_frame *f, int cx, int cy, float size, float yaw, float pitch,
               uint32_t argb, unsigned z);
int prims_octahedron(prims_frame *f, int cx, int cy, float size, float yaw, float pitch,
                     uint32_t argb, unsigned z);
/* Place `brush` (RECT or ELLIPSE) every `step` pixels from (x0,y0) to (x1,y1). */
int prims_brush(prims_frame *f, prims_kind brush, int x0, int y0, int x1, int y1,
                int step, int size, uint32_t argb, unsigned z);

/* Opaque run: no per-pixel branch. x1 is exclusive. */
static inline void prims_span_fill_opaque(uint32_t *row, int x0, int x1, uint32_t src)
{
    uint32_t *p = row + x0;
    uint32_t *end = row + x1;
    while (p < end) {
        *p = src;
        ++p;
    }
}

/* ((px ^ key) & mask) == 0. Branchless predicate; the caller counts it. */
static inline int prims_span_match(uint32_t px, uint32_t key, uint32_t mask)
{
    return ((px ^ key) & mask) == 0;
}

/* Keep the unmasked channels, replace the masked ones. */
static inline uint32_t prims_span_set(uint32_t px, uint32_t value, uint32_t mask)
{
    return (px & ~mask) | (value & mask);
}

static inline uint32_t prims_span_xor(uint32_t px, uint32_t mask)
{
    return px ^ mask;
}

/* Two channels per word: R with B in 0x00FF00FF, then G with A. a is 0..255. */
static inline uint32_t prims_blend_px(uint32_t dst, uint32_t src, unsigned a)
{
    unsigned inv = 256u - a;
    uint32_t s_rb = src & 0x00FF00FFu;
    uint32_t d_rb = dst & 0x00FF00FFu;
    uint32_t rb = ((d_rb * inv + s_rb * a) >> 8) & 0x00FF00FFu;
    uint32_t s_ga = (src >> 8) & 0x00FF00FFu;
    uint32_t d_ga = (dst >> 8) & 0x00FF00FFu;
    uint32_t ga = ((d_ga * inv + s_ga * a) >> 8) & 0x00FF00FFu;
    return rb | (ga << 8);
}

static inline void prims_span_fill_blend(uint32_t *row, int x0, int x1,
                                         uint32_t src, unsigned a)
{
    uint32_t *p = row + x0;
    uint32_t *end = row + x1;
    if (a >= 255u) {
        prims_span_fill_opaque(row, x0, x1, src);
        return;
    }
    if (a == 0u) return;
    while (p < end) {
        *p = prims_blend_px(*p, src, a);
        ++p;
    }
}

static inline int prims_span_count_match(const uint32_t *row, int x0, int x1,
                                         uint32_t key, uint32_t mask)
{
    int n = 0;
    int x;
    for (x = x0; x < x1; ++x)
        n += prims_span_match(row[x], key, mask);
    return n;
}

/* css pixels at 96 DPI, scaled. The cell picker takes the device-pixel target. */
static inline int prims_cell_target(int css_px, int dpi)
{
    if (dpi < 1) dpi = 96;
    if (css_px < 1) css_px = 1;
    return css_px * dpi / 96;
}

/* Divisor of gcd(w, h) near target. Powers of two, then multiples of 8, win ties
 * and beat a slightly closer unaligned divisor (rank costs 8 pixels).
 * This is the starting index on the ladder. */
int prims_cell_size(int w, int h, int target);

int prims_ladder_init(prims_ladder *L, int w, int h);
void prims_ladder_free(prims_ladder *L);
int prims_ladder_seek(prims_ladder *L, int target);
int prims_ladder_step(prims_ladder *L, int m);
int prims_ladder_cell(const prims_ladder *L);
int prims_ladder_major(const prims_ladder *L);

void prims_layout(prims_node *n);
/* One formula pass. Lattice index i runs 0 .. size/cell inclusive, so a
 * multiple of the cell puts a point on x = width and y = height. That point
 * is clipped to the last pixel in the box: a half-plus on an edge, a
 * quarter-plus in a corner, origin included. */
void prims_grid_overlay(uint32_t *px, int stride, int canvas_w, int canvas_h,
                        int x, int y, int w, int h, int minor, int major,
                        uint32_t minor_argb, uint32_t major_argb);
/* Same lattice as prims_grid_overlay. arm is the plus half-length in pixels.
 * thick is the stroke width: 1 is the single centre pixel, 2 adds the inward
 * neighbour so an edge mark stays inside the frame. thick <= 1 is the
 * one-pixel stroke. */
void prims_grid_overlay_ex(uint32_t *px, int stride, int canvas_w, int canvas_h,
                           int x, int y, int w, int h, int minor, int major,
                           uint32_t minor_argb, uint32_t major_argb,
                           int minor_arm, int major_arm,
                           int minor_thick, int major_thick);

/* Hierarchy 4:2:1 on one lattice of `cell`. Large where both indices are
 * multiples of 4, medium where both are multiples of 2, small elsewhere.
 * Arms are 0.30, 0.25 and 0.15 of the cell, half to even. Stroke is
 * max(1, round(cell/20)). A small whose arm is under 3 strokes is a dot.
 * Large and medium stay crosses. drop_small skips the small marks.
 * Lattice i = 0 .. size/cell, and a point on the far edge sits at size-1
 * with the stroke slid inward. */
enum { PRIMS_RULER_SMALL = 0, PRIMS_RULER_MEDIUM = 1, PRIMS_RULER_LARGE = 2 };

int prims_ruler_stroke(int cell);
int prims_ruler_arm(int cell, int rank);
int prims_ruler_dot(int cell, int rank);
int prims_ruler_rank(int i, int j);
int prims_ruler_reach(int cell, int i, int j);
int prims_ruler_gap_ok(int cell);
/* Reach is measured from geom. The open gap is measured in spacing. */
int prims_ruler_gap_ok_spaced(int spacing, int geom);
void prims_grid_ruler(uint32_t *px, int stride, int canvas_w, int canvas_h,
                      int x, int y, int w, int h, int cell, int drop_small,
                      uint32_t strong, uint32_t weak);
/* Same geometry. Coverage is 0..255 per rank and blends through the span
 * engine, so a low coverage stays faint on whatever is already in the buffer.
 * 255 is the opaque ruler. */
void prims_grid_ruler_cov(uint32_t *px, int stride, int canvas_w, int canvas_h,
                          int x, int y, int w, int h, int cell, int drop_small,
                          uint32_t ink, int large_cov, int medium_cov, int small_cov);
/* Arms, stroke, and the dot rule come from geom. The lattice step is spacing.
 * geom == spacing is prims_grid_ruler_cov. */
void prims_grid_ruler_spaced(uint32_t *px, int stride, int canvas_w, int canvas_h,
                             int x, int y, int w, int h, int spacing, int geom,
                             int drop_small, uint32_t ink,
                             int large_cov, int medium_cov, int small_cov);

/* Default no-op unless PRIMS_GRID is set to a non-zero cell target. */
void prims_hook(uint32_t *px, int w, int h, int stride);

int prims_write_png(const char *path, const uint32_t *px, int w, int h);

#endif
