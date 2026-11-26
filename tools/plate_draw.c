/*
 * tools/plate_draw.c -- the plate drawn in the round, through sigl
 * (request E1-01a).
 * Provides: tools/plate_draw.h.
 * How: the painter's order of a grid. Seen from the south-west and
 * above, a cube can hide another only if it is no farther east, no
 * farther north and no lower; so columns are painted from the
 * north-east corner to the south-west one, each from its ground up
 * to what stands on it, and whatever is painted later is nearer.
 * Work is in whole numbers from millimetres, already on sigl's grid
 * (24.8 fixed point): no fraction is kept and libm is not asked.
 * Terrain is painted by a per-sample integer rasterizer that follows
 * sigl_tri_fx's fill rule: mixed tiles are a world-space Bayer mix
 * of their two largest materials; cavity AO and slope contours grade
 * the Lambert light (a fixed sun plus ambient); triplanar 8x8
 * ramp-shift patterns; and seeded decals sit on dry level ground.
 * Items, drums and boxes stay on solid sigl_tri_fx, which has no
 * per-vertex colour. The opt-in HAMLET_TRI_GRAD path is unchanged.
 * This file does not grow a Gouraud interpolator of its own.
 * Drop shadows fall onto the surface, not over it: each shadow is a
 * convex polygon on the ground, projected along the sun, and every
 * terrain sample whose world position is inside one is lit LIGHT_DIM_DROP
 * lower on its own material's ramp (floor LIGHT_DIM_MIN), so grain,
 * dither and contours stay readable. Water is a layer over its bed:
 * the bed is painted first, then the sea surface is written over it
 * with an ordered (Bayer) alpha whose opacity grows with the depth
 * beneath the sample. The canvas is palettized and a GIF has no
 * partial alpha, so the blend is a screen door in world space and
 * needs no new palette entries.
 * Assumptions: ISO C99; sigl's public contract (include/sigl.h) and
 * the plate's public header. A tool's file: it may not change the
 * plate, and does not.
 */

/* Local Headers */
#include "plate_draw.h"
#include "hamlet_hinge.h"

/* Standard Headers */
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

enum {
    TILE_MM = 1000,
    PAPER = 0xFAFAFA,           /* Graphite's paper, as the old view's */
    /* A fixed sun, world millimetres: east, north and up. The light
     * comes from the north-east and above, so the west and south
     * faces the view sees sit in shade, and a shadow falls toward
     * the south-west. The 8.8 unit vector below is this direction
     * over its length, times 256 (78^2 + 129^2 + 207^2 = 65574). */
    SUN_X = 3,
    SUN_Y = 5,
    SUN_Z = 8,
    SUN_HX = 78,
    SUN_HY = 129,
    SUN_HZ = 207,
    SUN_H = 256,
    SUN_XY = 5,                 /* isqrt(3*3 + 5*5); the ground heading */
    /* Ambient and diffuse are set so a level top (normal up) keeps
     * its fill (55 + 56 * 207 / 256 = 100). A face the sun does not
     * reach stays at the ambient; a slope grades between. */
    LIGHT_AMB = 55,
    LIGHT_DIFF = 56,
    LIGHT_MIN = 55,             /* Lambert, after the step below */
    LIGHT_STEP = 5,
    LIGHT_SHADE = 32,           /* HAMLET_TRI_GRAD only: opaque blot */
    LIGHT_DIM_DROP = 30,        /* a shadowed sample: this much lower */
    LIGHT_DIM_MIN = 40,         /* ... but never below this (ramp floor) */
    WATER_A_MIN = 10,           /* opacity of the sea at zero depth, of 64 */
    WATER_A_MAX = 48,           /* ... and at WATER_DEEP_MM and below */
    WATER_DEEP_MM = 4000,
    WATER_CELL_MM = 125,        /* the sea's mask cell: tile / 8 pixels */
    WATER_CELL_SMALL_MM = 250,  /* ... doubled below 16 pixels a tile */
    TEX_STEP_MM = 100,          /* world-space texture cell (10 per m) */
    PATCH = 4,                  /* subdivisions of a tile's top */
    RING = 24,                  /* corners of a drum */
    RING_WEST = 9,              /* the corner at 135 degrees: the first
                                 * of the half that faces the observer */
    RING_SOUTH = 15,            /* 225 degrees: from here it faces south */
    RING_END = 21               /* 315 degrees: the last */
};

/* The cosine of 0 to 90 degrees by fifteens, times 65536. */
static const long COS[7] = { 65536, 63303, 56756, 46341, 32768, 16962, 0 };

static long ring_cos(int i)
{
    int q = (i % RING) / 6, r = (i % RING) % 6;

    return q == 0 ? COS[r] : q == 1 ? -COS[6 - r] : q == 2 ? -COS[r]
                                                           : COS[6 - r];
}

static long ring_sin(int i)
{
    return ring_cos(i + 18);
}

/* Floor division by a positive number. */
static long long fdiv(long long a, long long b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

/* To the nearest whole, half away from zero. */
static long long rdiv(long long a, long long b)
{
    return a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b);
}

static uint32_t lit(unsigned long rgb, int light)
{
    unsigned r = (unsigned)((rgb >> 16) & 255) * (unsigned)light / 100;
    unsigned g = (unsigned)((rgb >> 8) & 255) * (unsigned)light / 100;
    unsigned b = (unsigned)(rgb & 255) * (unsigned)light / 100;

    return sigl_rgb((uint8_t)r, (uint8_t)g, (uint8_t)b);
}

/* Integer square root of a non-negative value, toward zero. */
static unsigned long long iroot(unsigned long long n)
{
    unsigned long long x, y;

    if (n <= 1)
        return n;
    x = n;
    y = (x + 1) / 2;
    while (y < x) {
        x = y;
        y = (x + n / x) / 2;
    }
    return x;
}

static unsigned long long usq(long long a)
{
    unsigned long long u = a >= 0 ? (unsigned long long)a
                                  : (unsigned long long)(-a);

    return u * u;
}

/* Per-material triplanar micro-pattern tag (Layer 3). */
enum tex_pat {
    PAT_NONE = 0,
    PAT_GRAIN,
    PAT_CRACK,
    PAT_STRATA,
    PAT_WAVE,
    PAT_WEAVE,
    NPAT
};

/* Hierarchical 8x8 Bayer matrix (4x4 core plus 2x2 macro bit, 0..63),
 * matching Hamlet's 64 units per tile without snapping ratios. */
static const unsigned char BAYER8[8][8] = {
    {  0, 32,  8, 40,  2, 34, 10, 42 },
    { 48, 16, 56, 24, 50, 18, 58, 26 },
    { 12, 44,  4, 36, 14, 46,  6, 38 },
    { 60, 28, 52, 20, 62, 30, 54, 22 },
    {  3, 35, 11, 43,  1, 33,  9, 41 },
    { 51, 19, 59, 27, 49, 17, 57, 25 },
    { 15, 47,  7, 39, 13, 45,  5, 37 },
    { 63, 31, 55, 23, 61, 29, 53, 21 }
};

/* 8x8 ternary ramp-shift masks {-1, 0, +1} on LIGHT_STEP. */
static const signed char PAT_MASK[NPAT][8][8] = {
    /* PAT_NONE */
    { { 0 } },
    /* PAT_GRAIN (sand, dirt): balanced non-periodic mineral grit */
    {
        {  0,  1,  0,  0,  0, -1,  0,  0 },
        {  0,  0,  0, -1,  0,  0,  1,  0 },
        { -1,  0,  0,  0,  1,  0,  0,  0 },
        {  0,  0,  1,  0,  0,  0, -1,  0 },
        {  0, -1,  0,  0,  0,  1,  0,  0 },
        {  0,  0,  0,  1,  0,  0,  0, -1 },
        {  1,  0,  0,  0, -1,  0,  0,  0 },
        {  0,  0, -1,  0,  0,  0,  1,  0 }
    },
    /* PAT_CRACK (stone): jointed bedrock fractures and bevels */
    {
        { -1, -1, -1, -1,  1, -1, -1, -1 },
        {  1,  0,  0,  0, -1,  0,  0,  0 },
        {  0,  0,  0,  0, -1,  0,  0,  1 },
        {  0,  0,  0,  1, -1,  0,  0,  0 },
        { -1, -1, -1, -1,  0, -1, -1, -1 },
        {  0, -1,  0,  0,  0,  1,  0,  0 },
        {  0, -1,  1,  0,  0,  0,  0,  0 },
        {  0, -1,  0,  0,  0,  0,  0,  1 }
    },
    /* PAT_STRATA (clay, ore, wood): bedded bands and glints */
    {
        {  0,  0,  0,  0,  0,  0,  0,  0 },
        { -1, -1, -1,  0, -1, -1, -1, -1 },
        {  1,  0,  0,  1,  0,  0,  1,  0 },
        {  0,  0,  0,  0,  0,  0,  0,  0 },
        {  0,  0,  0,  0,  0,  0,  0,  0 },
        { -1, -1, -1, -1,  0, -1, -1, -1 },
        {  0,  1,  0,  0,  1,  0,  0,  1 },
        {  0,  0,  0,  0,  0,  0,  0,  0 }
    },
    /* PAT_WAVE (water): calm staggered horizontal ripples */
    {
        {  0,  0,  0,  0,  0,  0,  0,  0 },
        {  0, -1, -1, -1,  0,  0,  0,  0 },
        {  0,  0,  1,  1,  0,  0,  0,  0 },
        {  0,  0,  0,  0,  0,  0,  0,  0 },
        {  0,  0,  0,  0,  0,  0,  0,  0 },
        {  0,  0,  0,  0, -1, -1, -1,  0 },
        {  0,  0,  0,  0,  0,  1,  1,  0 },
        {  0,  0,  0,  0,  0,  0,  0,  0 }
    },
    /* PAT_WEAVE (stock, cloth): crisp 2x2 basket-twill weave */
    {
        {  0,  1,  0, -1,  0,  1,  0, -1 },
        { -1,  0,  1,  0, -1,  0,  1,  0 },
        {  0,  1,  0, -1,  0,  1,  0, -1 },
        { -1,  0,  1,  0, -1,  0,  1,  0 },
        {  0,  1,  0, -1,  0,  1,  0, -1 },
        { -1,  0,  1,  0, -1,  0,  1,  0 },
        {  0,  1,  0, -1,  0,  1,  0, -1 },
        { -1,  0,  1,  0, -1,  0,  1,  0 }
    }
};

static long long pos_mod(long long a, long long m)
{
    long long r = a % m;

    return r < 0 ? r + m : r;
}

static int mod8(long long a)
{
    return (int)pos_mod(a, 8);
}

/* Unquantized Lambert illumination percentage in [LIGHT_AMB, 100]. */
static int lambert_raw(long long nx, long long ny, long long nz)
{
    long long nd, nlen;
    int light;

    nd = nx * SUN_HX + ny * SUN_HY + nz * SUN_HZ;
    if (nd <= 0)
        light = LIGHT_AMB;
    else {
        nlen = (long long)iroot(usq(nx) + usq(ny) + usq(nz));
        if (nlen == 0)
            light = LIGHT_AMB;
        else {
            light = LIGHT_AMB + (int)((nd * LIGHT_DIFF) / (nlen * SUN_H));
            if (light > 100)
                light = 100;
        }
    }
    if (light < LIGHT_MIN)
        light = LIGHT_MIN;
    return light;
}

static int quantize_light(int light)
{
    int q;

    if (light < LIGHT_MIN)
        light = LIGHT_MIN;
    if (light > 100)
        light = 100;
    q = (light - LIGHT_MIN + LIGHT_STEP / 2) / LIGHT_STEP;
    light = LIGHT_MIN + q * LIGHT_STEP;
    if (light < LIGHT_MIN)
        light = LIGHT_MIN;
    if (light > 100)
        light = 100;
    return light;
}

/* A light, as a per cent on LIGHT_STEP, from a world-space normal. */
static int lambert(long long nx, long long ny, long long nz)
{
    return quantize_light(lambert_raw(nx, ny, nz));
}

/* The light of a sample in shadow: LIGHT_DIM_DROP lower on its own
 * ramp, never below LIGHT_DIM_MIN. Every result is a step of the ramp
 * plate_draw_palette adds (LIGHT_DIM_MIN to 100 by LIGHT_STEP). */
static int dim_light(int light)
{
    light -= LIGHT_DIM_DROP;
    if (light < LIGHT_DIM_MIN)
        light = LIGHT_DIM_MIN;
    return light;
}

/* Pattern tag from numeric material properties alone (never record names). */
static int mat_pattern(int mat, int is_stock)
{
    const hamlet_tab_world *wd = hamlet_tab_world_get();
    int dens;

    if (is_stock)
        return PAT_WEAVE;
    if (wd != NULL) {
        if (mat == wd->kind_material[CHUNK_WATER])
            return PAT_WAVE;
        if (mat == wd->kind_material[CHUNK_STONE])
            return PAT_CRACK;
        if (mat == wd->kind_material[CHUNK_DIRT] ||
            mat == wd->kind_material[CHUNK_SAND])
            return PAT_GRAIN;
    }
    dens = hamlet_defs_material_density(mat);
    if (dens == 1000)
        return PAT_WAVE;
    if (dens >= 2000 && dens < 3500)
        return PAT_CRACK;
    if (dens >= 3500 || (dens > 1650 && dens < 2000) ||
        hamlet_defs_material_plant(mat) == 1)
        return PAT_STRATA;
    if (dens > 0 && dens < 600)
        return PAT_WEAVE;
    return PAT_GRAIN;
}

static unsigned long mat_fill(int mat)
{
    const hamlet_mark *m = hamlet_tab_mark_of(HAMLET_MARK_GROUND, mat);

    return m != NULL ? m->fill : 0;
}

/* Pick the two largest material counts in a fill at their true ratio.
 * skip is a material to leave out (the sea's, for a bed), or -1. */
static void fill_pair(const hamlet_fill *f, int fallback_mat, int skip,
                      int *mat_a, unsigned *na, int *mat_b, unsigned *nb)
{
    int i, a = -1, b = -1;
    unsigned ca = 0, cb = 0;

    *mat_a = fallback_mat;
    *na = 1;
    *mat_b = 0;
    *nb = 0;
    if (f == NULL || f->used == 0)
        return;
    for (i = 0; i < f->nmat; i++) {
        unsigned n = f->slot[i].n;

        if (f->slot[i].mat == 0 || n == 0 || (int)f->slot[i].mat == skip)
            continue;
        if (n > ca) {
            b = a;
            cb = ca;
            a = (int)f->slot[i].mat;
            ca = n;
        } else if (n > cb) {
            b = (int)f->slot[i].mat;
            cb = n;
        }
    }
    if (a < 0)
        return;
    *mat_a = a;
    *na = ca;
    if (b >= 0 && cb > 0) {
        *mat_b = b;
        *nb = cb;
    }
}

int plate_draw_load(void)
{
    return hamlet_marks_load();
}

static int tile_ok(int tile)
{
    return tile >= PLATE_DRAW_TILE_MIN && tile <= PLATE_DRAW_TILE_MAX &&
           tile % 8 == 0;
}

void plate_view_at(const hamlet_plate *p, int tile, int x, int y,
                   plate_view *v)
{
    int top = hamlet_ground_top(&p->ground, x, y);

    v->tile = tile;
    v->x = x * TILE_MM + TILE_MM / 2;
    v->y = y * TILE_MM + TILE_MM / 2;
    v->z = (top < 0 ? 0 : top + 1) * TILE_MM;
#ifdef HAMLET_TRI_GRAD
    v->dither_bits = 0;
#endif
    v->prev_id = v->prev_mx = v->prev_my = v->prev_mz = NULL;
    v->nprev = 0;
    v->phase = v->phases = 0;
    v->every = 0;
}

void plate_view_home(const hamlet_plate *p, int tile, plate_view *v)
{
    if (p->stock_east > 0)
        plate_view_at(p, tile, p->found_x, p->found_y, v);
    else
        plate_view_at(p, tile, p->ground.x0 + p->ground.nx / 2,
                      p->ground.y0 + p->ground.ny / 2, v);
}

sigl_ptfx plate_view_fx(const plate_view *v, int w, int h, long long x,
                        long long y, long long z)
{
    long long dx = x - v->x, dy = y - v->y, dz = z - v->z;
    sigl_ptfx o;

    /* In pixels times 256, from the canvas's middle: a metre east is
     * half a tile across and a quarter up, a metre north half a tile
     * back across and a quarter up, a metre up five eighths up. */
    o.x = (int32_t)(w * 128LL + fdiv((dx - dy) * v->tile * 128, TILE_MM));
    o.y = (int32_t)(h * 128LL - fdiv((dx + dy) * v->tile * 64 +
                                     dz * v->tile * 160, TILE_MM));
    return o;
}

int plate_draw_scale(const hamlet_mark *m, long long num, long long den)
{
    const long long full = PLATE_DRAW_FULL;
    long long k = full, least;

    if (m == NULL || m->least == 0 || m->size[0] <= 0 || den <= 0)
        return PLATE_DRAW_FULL;
    if (num < 0)
        num = 0;
    if (num > den)
        num = den;
    while (k > 1 && k * k * k * den > full * full * full * num)
        k--;
    least = (m->least * full + m->size[0] - 1) / m->size[0];
    if (k < least)
        k = least;
    return (int)(k > full ? full : k);
}

/* ---------------------------------------------------------------- */

/* A point on the ground, world millimetres. */
typedef struct {
    long long x, y;
} shade_xy;

/* One shadow on one tile: a convex polygon, counter-clockwise, already
 * clipped to the tile, with its bounding box. */
enum { SHADE_MAXV = 56 };
typedef struct {
    long long xmin, xmax, ymin, ymax;
    int n;
    shade_xy v[SHADE_MAXV];
} shade_poly;

/* Every shadow of a frame, binned by the tile it falls on. head[] is
 * the first polygon of a tile (-1 for none); next[] chains them. */
typedef struct {
    shade_poly *poly;
    int *next;
    int *head;
    int n, cap, ntile;
    int failed;
} shade_set;

/* What a terrain triangle needs to know about its column: the shadows
 * that fall on it and, for a water surface, how deep it is. */
typedef struct {
    const shade_set *sh;
    int head;                   /* first shadow of the tile, or -1 */
    int wet;                    /* 1: a sea surface over a painted bed */
    long long x0, y0;           /* the tile's south-west corner, mm */
    long long d00, d10, d01, d11;   /* depth of the sea at the corners */
} terr_ctx;

typedef struct {
    const hamlet_plate *p;
    const plate_view *v;
    sigl_canvas *f;
    int sea;                    /* the sea's top tile */
    const shade_set *sh;        /* the frame's shadows */
    int *dim;                   /* set while a shadowed decal is drawn */
    const long long *bed_cor_mm;    /* (nx + 1) * (ny + 1): sea bed corners */
    const hamlet_mark *ground[HAMLET_TAB_KINDS];    /* by athanor's kind */
    const hamlet_mark *stock;
    const hamlet_mark *decal_tuft;
    const hamlet_mark *decal_pebble_dark;
    const long long *col_ao_mm; /* nx * ny: column surface height for AO */
    const long long *corner_mm; /* (nx + 1) * (ny + 1): cached corners */
} painter;

/* Something on the ground: a mark at a place, as large as it is. */
typedef struct {
    long turn;                  /* the column it is painted with */
    long long far;              /* east plus north: the farther first */
    int layer, seq;
    const hamlet_mark *m;
    long long x, y, z;          /* the middle of its foot, mm */
    int k;
    int shade;                  /* 1: a blot triangle on the ground */
    int decal;                  /* 1: seeded surface decal with explicit hx,hy,hz */
    long long hx, hy, hz;
    long long ax, ay, az, bx, by, bz, cx, cy, cz;
    /* A felled tree in the air (it->fall): x, y, z is the middle of
     * its base, and it runs flen mm along fa, a drum fr mm in radius
     * whose ring is turned out by fu and fw (all Q16 unit vectors).
     * fgz is the ground under the cut. */
    int fall;
    long long fgz, fr, flen;
    long long fa[3], fu[3], fw[3];
} item;

static sigl_ptfx at(const painter *t, long long x, long long y, long long z)
{
    return plate_view_fx(t->v, t->f->w, t->f->h, x, y, z);
}

/* 1 if the world point (x, y) is inside a shadow of the tile chain
 * starting at head. Edges count as inside. */
static int in_shadow(const shade_set *sh, int head, long long x, long long y)
{
    int i;

    for (i = head; i >= 0; i = sh->next[i]) {
        const shade_poly *q = &sh->poly[i];
        int k, inside = 1;

        if (x < q->xmin || x > q->xmax || y < q->ymin || y > q->ymax)
            continue;
        for (k = 0; k < q->n && inside; k++) {
            const shade_xy *a = &q->v[k];
            const shade_xy *b = &q->v[k + 1 == q->n ? 0 : k + 1];

            if ((b->x - a->x) * (y - a->y) - (b->y - a->y) * (x - a->x) < 0)
                inside = 0;
        }
        if (inside)
            return 1;
    }
    return 0;
}

/* The opacity of the sea over its bed at (x, y), of 64: the depth at
 * the sample, bilinear on the tile's four corners, from WATER_A_MIN at
 * the shore to WATER_A_MAX at WATER_DEEP_MM. */
static int water_alpha(const terr_ctx *c, long long x, long long y)
{
    long long u = x - c->x0, v = y - c->y0, d;

    if (u < 0)
        u = 0;
    if (u > TILE_MM)
        u = TILE_MM;
    if (v < 0)
        v = 0;
    if (v > TILE_MM)
        v = TILE_MM;
    d = (c->d00 * (TILE_MM - u) * (TILE_MM - v) +
         c->d10 * u * (TILE_MM - v) +
         c->d01 * (TILE_MM - u) * v +
         c->d11 * u * v) / ((long long)TILE_MM * TILE_MM);
    if (d < 0)
        d = 0;
    if (d > WATER_DEEP_MM)
        d = WATER_DEEP_MM;
    return WATER_A_MIN + (int)(d * (WATER_A_MAX - WATER_A_MIN) / WATER_DEEP_MM);
}


#ifdef HAMLET_TRI_GRAD
/* Height at (x, y) mm, snapped onto the box so a shared corner is
 * one sample. */
static long long height_mm(const hamlet_plate *p, long long x, long long y)
{
    const hamlet_ground *g = &p->ground;
    long long xmin = (long long)g->x0 * TILE_MM;
    long long ymin = (long long)g->y0 * TILE_MM;
    long long xmax = (long long)(g->x0 + g->nx) * TILE_MM;
    long long ymax = (long long)(g->y0 + g->ny) * TILE_MM;

    if (x < xmin)
        x = xmin;
    if (y < ymin)
        y = ymin;
    if (x >= xmax)
        x = xmax - 1;
    if (y >= ymax)
        y = ymax - 1;
    return hamlet_plate_surface_mm(p, x, y);
}

/* Per-vertex light from the heightfield gradient. Finite differences
 * of height_mm, one-sided at the box edges, so a shared corner has
 * one light by construction. */
static int height_light(const hamlet_plate *p, long long x, long long y)
{
    const hamlet_ground *g = &p->ground;
    const long long d = TILE_MM / PATCH;
    long long xmin = (long long)g->x0 * TILE_MM;
    long long ymin = (long long)g->y0 * TILE_MM;
    long long xmax = (long long)(g->x0 + g->nx) * TILE_MM;
    long long ymax = (long long)(g->y0 + g->ny) * TILE_MM;
    long long h, hx0, hx1, hy0, hy1, nxs, nys, nx, ny;

    h = height_mm(p, x, y);
    if (h == LLONG_MIN)
        return LIGHT_AMB;
    hx0 = (x - d >= xmin) ? height_mm(p, x - d, y) : LLONG_MIN;
    hx1 = (x + d < xmax) ? height_mm(p, x + d, y) : LLONG_MIN;
    hy0 = (y - d >= ymin) ? height_mm(p, x, y - d) : LLONG_MIN;
    hy1 = (y + d < ymax) ? height_mm(p, x, y + d) : LLONG_MIN;
    if (hx0 != LLONG_MIN && hx1 != LLONG_MIN) {
        nx = hx0 - hx1;
        nxs = 2 * d;
    } else if (hx1 != LLONG_MIN) {
        nx = h - hx1;
        nxs = d;
    } else if (hx0 != LLONG_MIN) {
        nx = hx0 - h;
        nxs = d;
    } else {
        nx = 0;
        nxs = d;
    }
    if (hy0 != LLONG_MIN && hy1 != LLONG_MIN) {
        ny = hy0 - hy1;
        nys = 2 * d;
    } else if (hy1 != LLONG_MIN) {
        ny = h - hy1;
        nys = d;
    } else if (hy0 != LLONG_MIN) {
        ny = hy0 - h;
        nys = d;
    } else {
        ny = 0;
        nys = d;
    }
    return lambert(nx * nys, ny * nxs, nxs * nys);
}

static void emit_grad(const painter *t,
                      long long x0, long long y0, long long z0,
                      long long x1, long long y1, long long z1,
                      long long x2, long long y2, long long z2,
                      unsigned long rgb, int mixed,
                      int l0, int l1, int l2)
{
    uint32_t c0, c1, c2;
    int bits;

    (void)mixed;
    c0 = lit(rgb, l0);
    c1 = lit(rgb, l1);
    c2 = lit(rgb, l2);
    bits = t->v->dither_bits;
    if (bits >= 1 && bits <= 8)
        sigl_tri_grad_dither_fx(t->f, at(t, x0, y0, z0), at(t, x1, y1, z1),
                                at(t, x2, y2, z2), c0, c1, c2, bits);
    else
        sigl_tri_grad_fx(t->f, at(t, x0, y0, z0), at(t, x1, y1, z1),
                         at(t, x2, y2, z2), c0, c1, c2);
}

static void face_height(const painter *t,
                        long long x0, long long y0, long long z0,
                        long long x1, long long y1, long long z1,
                        long long x2, long long y2, long long z2,
                        long long x3, long long y3, long long z3,
                        unsigned long rgb, int mixed)
{
    int l0 = height_light(t->p, x0, y0);
    int l1 = height_light(t->p, x1, y1);
    int l2 = height_light(t->p, x2, y2);
    int l3 = height_light(t->p, x3, y3);

    emit_grad(t, x0, y0, z0, x1, y1, z1, x2, y2, z2, rgb, mixed, l0, l1, l2);
    emit_grad(t, x0, y0, z0, x2, y2, z2, x3, y3, z3, rgb, mixed, l0, l2, l3);
}
#endif

/* 1 if the triangle's 24.8 bounding box cannot cover a canvas pixel
 * under the same top-left walk tri_terrain uses. */
static int fx_off_canvas(const painter *t, sigl_ptfx p0, sigl_ptfx p1,
                         sigl_ptfx p2);

/* A triangle in world millimetres, one colour from its face normal. */
static void tri_lit(const painter *t, long long x0, long long y0, long long z0,
                    long long x1, long long y1, long long z1,
                    long long x2, long long y2, long long z2,
                    unsigned long rgb)
{
    sigl_ptfx p0 = at(t, x0, y0, z0);
    sigl_ptfx p1 = at(t, x1, y1, z1);
    sigl_ptfx p2 = at(t, x2, y2, z2);
    long long nx, ny, nz;
    int light;

    if (fx_off_canvas(t, p0, p1, p2))
        return;
    nx = (y1 - y0) * (z2 - z0) - (z1 - z0) * (y2 - y0);
    ny = (z1 - z0) * (x2 - x0) - (x1 - x0) * (z2 - z0);
    nz = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    light = lambert(nx, ny, nz);
    if (t->dim != NULL && *t->dim)
        light = dim_light(light);
#ifdef HAMLET_TRI_GRAD
    emit_grad(t, x0, y0, z0, x1, y1, z1, x2, y2, z2, rgb, 0, light, light,
              light);
#else
    sigl_tri_fx(t->f, p0, p1, p2, lit(rgb, light));
#endif
}

/* A face of four corners, as two triangles that share a side, each
 * lit from its own normal. */
static void face_lit(const painter *t,
                     long long x0, long long y0, long long z0,
                     long long x1, long long y1, long long z1,
                     long long x2, long long y2, long long z2,
                     long long x3, long long y3, long long z3,
                     unsigned long rgb)
{
    tri_lit(t, x0, y0, z0, x1, y1, z1, x2, y2, z2, rgb);
    tri_lit(t, x0, y0, z0, x2, y2, z2, x3, y3, z3, rgb);
}

/* Exact integer triangle edge helpers matching sigl_tri_fx (24.8 fixed point,
 * top-left fill rule), so terrain triangles meet seamlessly with zero gaps. */
typedef struct {
    long long dx, dy, ax, ay, bias;
} tri_edge;

static long long sdiv_floor(long long a, long long b)
{
    long long q = a / b;

    return (a % b != 0 && a < 0) ? q - 1 : q;
}

static long long sdiv_ceil(long long a, long long b)
{
    long long q = a / b;

    return (a % b != 0 && a > 0) ? q + 1 : q;
}

static int fx_in_range(sigl_ptfx p)
{
    const long long lim = (long long)1 << 29;

    return p.x >= -lim && p.x <= lim && p.y >= -lim && p.y <= lim;
}

/* 1 if the triangle's 24.8 bounding box cannot cover a canvas pixel
 * under the same top-left walk tri_terrain uses. */
static int fx_off_canvas(const painter *t, sigl_ptfx p0, sigl_ptfx p1,
                         sigl_ptfx p2)
{
    long long ymin, ymax, xmin, xmax, first, last, lo, hi;

    ymin = p0.y;
    ymax = p0.y;
    xmin = p0.x;
    xmax = p0.x;
    if (p1.y < ymin) ymin = p1.y;
    if (p2.y < ymin) ymin = p2.y;
    if (p1.y > ymax) ymax = p1.y;
    if (p2.y > ymax) ymax = p2.y;
    if (p1.x < xmin) xmin = p1.x;
    if (p2.x < xmin) xmin = p2.x;
    if (p1.x > xmax) xmax = p1.x;
    if (p2.x > xmax) xmax = p2.x;
    first = sdiv_ceil(ymin - SIGL_SUBPX / 2, SIGL_SUBPX);
    last = sdiv_floor(ymax - SIGL_SUBPX / 2, SIGL_SUBPX);
    if (first < 0)
        first = 0;
    if (last > t->f->h - 1)
        last = t->f->h - 1;
    if (first > last)
        return 1;
    lo = sdiv_ceil(xmin - SIGL_SUBPX / 2, SIGL_SUBPX);
    hi = sdiv_floor(xmax - SIGL_SUBPX / 2, SIGL_SUBPX);
    if (lo < 0)
        lo = 0;
    if (hi > t->f->w - 1)
        hi = t->f->w - 1;
    return lo > hi;
}

static long long fx_orient(sigl_ptfx a, sigl_ptfx b, sigl_ptfx c)
{
    return ((long long)b.x - a.x) * ((long long)c.y - a.y) -
           ((long long)b.y - a.y) * ((long long)c.x - a.x);
}

static tri_edge tri_edge_make(sigl_ptfx a, sigl_ptfx b)
{
    tri_edge e;

    e.dx = (long long)b.x - a.x;
    e.dy = (long long)b.y - a.y;
    e.ax = a.x;
    e.ay = a.y;
    e.bias = (e.dy < 0 || (e.dy == 0 && e.dx > 0)) ? 0 : -1;
    return e;
}

static void tri_edge_narrow(const tri_edge *e, long long py,
                            long long *lo, long long *hi)
{
    long long k = e->dx * (py - e->ay) -
                  e->dy * (SIGL_SUBPX / 2 - e->ax) + e->bias;
    long long s = -e->dy * SIGL_SUBPX;

    if (s > 0) {
        long long m = sdiv_ceil(-k, s);

        if (m > *lo)
            *lo = m;
    } else if (s < 0) {
        long long m = sdiv_floor(k, -s);

        if (m < *hi)
            *hi = m;
    } else if (k < 0) {
        *hi = *lo - 1;
    }
}

/* World-space textured terrain triangle (Layers 1-3: T1 Bayer mix, T2 cavity
 * AO + slope contours, T3 triplanar 8x8 ramp-shift pattern). */
static void tri_terrain(const painter *t,
                        long long x0, long long y0, long long z0,
                        long long x1, long long y1, long long z1,
                        long long x2, long long y2, long long z2,
                        unsigned long rgb_a, int pat_a, unsigned na,
                        unsigned long rgb_b, int pat_b, unsigned nb,
                        int has_ao, long long avg_nb_mm, const terr_ctx *cx)
{
    sigl_ptfx p0 = at(t, x0, y0, z0);
    sigl_ptfx p1 = at(t, x1, y1, z1);
    sigl_ptfx p2 = at(t, x2, y2, z2);
    long long nx, ny, nz, ax, ay, az;
    long long area, ymin, ymax, first, last, j;
    unsigned long long h2, z2s;
    int base_light, steep_major, steep_minor, axis;
    long long wcell = t->v->tile < 16 ? WATER_CELL_SMALL_MM : WATER_CELL_MM;
    tri_edge e[3];

    if (!fx_in_range(p0) || !fx_in_range(p1) || !fx_in_range(p2))
        return;
    if (fx_off_canvas(t, p0, p1, p2))
        return;
    area = fx_orient(p0, p1, p2);
    if (area == 0)
        return;
    /* Face normal in world space before any screen winding swap. */
    nx = (y1 - y0) * (z2 - z0) - (z1 - z0) * (y2 - y0);
    ny = (z1 - z0) * (x2 - x0) - (x1 - x0) * (z2 - z0);
    nz = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    base_light = lambert_raw(nx, ny, nz);
    ax = nx < 0 ? -nx : nx;
    ay = ny < 0 ? -ny : ny;
    az = nz < 0 ? -nz : nz;
    if (az >= ax && az >= ay)
        axis = 0;       /* xy */
    else if (ay >= ax)
        axis = 1;       /* xz */
    else
        axis = 2;       /* yz */
    h2 = usq(nx) + usq(ny);
    z2s = usq(nz);
    steep_major = (nz > 0 && h2 > z2s / 16);
    steep_minor = (nz > 0 && h2 > z2s / 4);

    if (area < 0) {
        sigl_ptfx tp = p1;
        long long tx = x1, ty = y1, tz = z1;

        p1 = p2;
        p2 = tp;
        x1 = x2;
        y1 = y2;
        z1 = z2;
        x2 = tx;
        y2 = ty;
        z2 = tz;
        area = -area;
    }
    e[0] = tri_edge_make(p0, p1);
    e[1] = tri_edge_make(p1, p2);
    e[2] = tri_edge_make(p2, p0);

    ymin = p0.y;
    ymax = p0.y;
    if (p1.y < ymin) ymin = p1.y;
    if (p2.y < ymin) ymin = p2.y;
    if (p1.y > ymax) ymax = p1.y;
    if (p2.y > ymax) ymax = p2.y;
    first = sdiv_ceil(ymin - SIGL_SUBPX / 2, SIGL_SUBPX);
    last = sdiv_floor(ymax - SIGL_SUBPX / 2, SIGL_SUBPX);
    if (first < 0)
        first = 0;
    if (last > t->f->h - 1)
        last = t->f->h - 1;
    if (first > last)
        return;

    for (j = first; j <= last; j++) {
        long long py = j * SIGL_SUBPX + SIGL_SUBPX / 2;
        long long lo = 0, hi = t->f->w - 1, px0;
        long long w1, w2, dw1, dw2, i;
        long long nx0, ny0, nz0, dnx, dny, dnz;
        long long qx, qy, qz, rx, ry, rz, qsx, qsy, qsz, rsx, rsy, rsz;
        uint32_t *dst;
        int k;

        for (k = 0; k < 3 && lo <= hi; k++)
            tri_edge_narrow(&e[k], py, &lo, &hi);
        if (lo > hi)
            continue;
        px0 = lo * SIGL_SUBPX + SIGL_SUBPX / 2;
        w1 = ((long long)p0.x - p2.x) * (py - p2.y) -
             ((long long)p0.y - p2.y) * (px0 - p2.x);
        w2 = ((long long)p1.x - p0.x) * (py - p0.y) -
             ((long long)p1.y - p0.y) * (px0 - p0.x);
        dw1 = -((long long)p0.y - p2.y) * SIGL_SUBPX;
        dw2 = -((long long)p1.y - p0.y) * SIGL_SUBPX;
        nx0 = (x1 - x0) * w1 + (x2 - x0) * w2;
        ny0 = (y1 - y0) * w1 + (y2 - y0) * w2;
        nz0 = (z1 - z0) * w1 + (z2 - z0) * w2;
        dnx = (x1 - x0) * dw1 + (x2 - x0) * dw2;
        dny = (y1 - y0) * dw1 + (y2 - y0) * dw2;
        dnz = (z1 - z0) * dw1 + (z2 - z0) * dw2;
        qx = fdiv(nx0, area);
        qy = fdiv(ny0, area);
        qz = fdiv(nz0, area);
        rx = nx0 - qx * area;
        ry = ny0 - qy * area;
        rz = nz0 - qz * area;
        qsx = fdiv(dnx, area);
        qsy = fdiv(dny, area);
        qsz = fdiv(dnz, area);
        rsx = dnx - qsx * area;
        rsy = dny - qsy * area;
        rsz = dnz - qsz * area;
        dst = sigl_px(t->f, (int)lo, (int)j);
        for (i = lo; i <= hi; i++) {
            long long wx = x0 + qx, wy = y0 + qy, wz = z0 + qz;
            long long u_mm, v_mm, tx, ty;
            int light = base_light, pat, shift;
            unsigned long rgb;

            if (axis == 0) {
                u_mm = wx;
                v_mm = wy;
            } else if (axis == 1) {
                u_mm = wx;
                v_mm = wz;
            } else {
                u_mm = wy;
                v_mm = wz;
            }
            tx = fdiv(u_mm, TEX_STEP_MM);
            ty = fdiv(v_mm, TEX_STEP_MM);

            /* A sea surface is written over its bed through a world-
             * space Bayer mask: where the mask is not under the depth's
             * opacity the bed already in the canvas shows through. */
            if (cx != NULL && cx->wet &&
                (int)BAYER8[mod8(fdiv(v_mm, wcell))][mod8(fdiv(u_mm, wcell))] >=
                    water_alpha(cx, wx, wy)) {
                dst++;
                goto next;
            }
            if (has_ao && avg_nb_mm > wz) {
                long long ao = (avg_nb_mm - wz) * 35 / TILE_MM;

                if (ao > 15)
                    ao = 15;
                light -= (int)ao;
            }
            if (steep_major && pos_mod(wz, 1000) < 50)
                light -= 10;
            else if (steep_minor && pos_mod(wz, 250) < 30)
                light -= 5;
            light = quantize_light(light);

            if (nb > 0) {
                unsigned b8 = BAYER8[mod8(ty)][mod8(tx)];

                if ((2U * b8 + 1U) * (na + nb) < 128U * na) {
                    rgb = rgb_a;
                    pat = pat_a;
                } else {
                    rgb = rgb_b;
                    pat = pat_b;
                }
            } else {
                rgb = rgb_a;
                pat = pat_a;
            }

            if (pat > PAT_NONE && pat < NPAT) {
                shift = PAT_MASK[pat][mod8(ty)][mod8(tx)];
                light += shift * LIGHT_STEP;
                if (light < LIGHT_MIN)
                    light = LIGHT_MIN;
                if (light > 100)
                    light = 100;
            }
            if (cx != NULL && cx->head >= 0 &&
                in_shadow(cx->sh, cx->head, wx, wy))
                light = dim_light(light);
            *dst++ = lit(rgb, light);
        next:
            rx += rsx;
            qx += qsx;
            if (rx >= area) {
                rx -= area;
                qx++;
            }
            ry += rsy;
            qy += qsy;
            if (ry >= area) {
                ry -= area;
                qy++;
            }
            rz += rsz;
            qz += qsz;
            if (rz >= area) {
                rz -= area;
                qz++;
            }
        }
    }
}

static void face_terrain(const painter *t,
                         long long x0, long long y0, long long z0,
                         long long x1, long long y1, long long z1,
                         long long x2, long long y2, long long z2,
                         long long x3, long long y3, long long z3,
                         unsigned long rgb_a, int pat_a, unsigned na,
                         unsigned long rgb_b, int pat_b, unsigned nb,
                         int has_ao, long long avg_nb_mm, const terr_ctx *cx)
{
    tri_terrain(t, x0, y0, z0, x1, y1, z1, x2, y2, z2,
                rgb_a, pat_a, na, rgb_b, pat_b, nb, has_ao, avg_nb_mm, cx);
    tri_terrain(t, x0, y0, z0, x2, y2, z2, x3, y3, z3,
                rgb_a, pat_a, na, rgb_b, pat_b, nb, has_ao, avg_nb_mm, cx);
}

static long long cached_corner(const painter *t, int cx, int cy)
{
    const hamlet_ground *g = &t->p->ground;

    if (t->corner_mm != NULL && cx >= g->x0 && cx <= g->x0 + g->nx &&
        cy >= g->y0 && cy <= g->y0 + g->ny)
        return t->corner_mm[(cy - g->y0) * (g->nx + 1) + (cx - g->x0)];
    return hamlet_plate_corner_mm(t->p, cx, cy);
}

/* Mean height of valid cardinal neighbours for cavity AO (wet tiles sit at
 * sea surface height, not bed height). */
static int nb_avg_mm(const painter *t, int x, int y, long long *avg_out)
{
    static const int off[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
    const hamlet_ground *g = &t->p->ground;
    long long sea_mm = (long long)(t->sea + 1) * TILE_MM;
    long long sum = 0;
    int i, n = 0;

    for (i = 0; i < 4; i++) {
        int nx = x + off[i][0], ny = y + off[i][1];
        long long h;

        if (!hamlet_ground_has(g, nx, ny))
            continue;
        if (t->col_ao_mm != NULL) {
            h = t->col_ao_mm[(ny - g->y0) * g->nx + (nx - g->x0)];
        } else {
            h = hamlet_plate_column_mm(t->p, nx, ny);
            if (h != LLONG_MIN && !hamlet_ground_dry(g, nx, ny) && h < sea_mm)
                h = sea_mm;
        }
        if (h == LLONG_MIN)
            continue;
        sum += h;
        n++;
    }
    if (n == 0)
        return 0;
    *avg_out = sum / n;
    return 1;
}

/* A bilinear sample of a tile's four corner heights. */
static long long patch_h(long long h00, long long h10, long long h01,
                         long long h11, int ix, int iy)
{
    return (h00 * (PATCH - ix) * (PATCH - iy) +
            h10 * ix * (PATCH - iy) +
            h01 * (PATCH - ix) * iy +
            h11 * ix * iy) / (PATCH * PATCH);
}

/* The mark of the matter in tile (x, y, z), or of the land rule if
 * the tile has no fill. */
static const hamlet_mark *tile_mark(const painter *t, int x, int y, int z)
{
    const hamlet_fill *f = hamlet_plate_fill(t->p, x, y, z);
    const hamlet_mark *m;
    const hamlet_ground *g = &t->p->ground;
    int kind, i, mat = 0, n = 0;

    if (f != NULL) {
        for (i = 0; i < f->nmat; i++) {
            if (f->slot[i].n > n && f->slot[i].mat != 0) {
                n = f->slot[i].n;
                mat = f->slot[i].mat;
            }
        }
        if (mat != 0) {
            m = hamlet_tab_mark_of(HAMLET_MARK_GROUND, mat);
            if (m != NULL)
                return m;
        }
    }
    kind = hamlet_ground_kind(g, x, y, z);
    return kind >= 0 && kind < HAMLET_TAB_KINDS ? t->ground[kind] : NULL;
}

static int solid_enough(const hamlet_plate *p, int x, int y, int z);

/* The mark of a column's top: stock, or the top solid, or the sea. */
static const hamlet_mark *column_mark(const painter *t, int x, int y)
{
    const hamlet_ground *g = &t->p->ground;
    const hamlet_mark *m;
    int z, kind;

    if (t->stock != NULL && hamlet_plate_is_stock(t->p, x, y))
        return t->stock;
    if (!hamlet_ground_dry(g, x, y)) {
        kind = hamlet_ground_face(g, x, y);
        return kind >= 0 && kind < HAMLET_TAB_KINDS ? t->ground[kind] : NULL;
    }
    for (z = g->z0 + g->nz - 1; z >= g->z0; z--) {
        m = tile_mark(t, x, y, z);
        if (m != NULL && hamlet_plate_fill(t->p, x, y, z) != NULL &&
            solid_enough(t->p, x, y, z))
            return m;
        if (m != NULL && hamlet_plate_fill(t->p, x, y, z) == NULL)
            return m;
    }
    kind = hamlet_ground_face(g, x, y);
    return kind >= 0 && kind < HAMLET_TAB_KINDS ? t->ground[kind] : NULL;
}

/* 1 if the tile holds solid matter (not only water or air). */
static int solid_enough(const hamlet_plate *p, int x, int y, int z)
{
    const hamlet_fill *f = hamlet_plate_fill(p, x, y, z);
    const hamlet_tab_world *wd = hamlet_tab_world_get();
    unsigned water, i;

    if (f == NULL || f->used == 0)
        return 0;
    water = wd != NULL ? (unsigned)wd->kind_material[CHUNK_WATER] : 0;
    for (i = 0; i < f->nmat; i++) {
        if (f->slot[i].mat != 0 && f->slot[i].mat != (uint16_t)water &&
            f->slot[i].n > 0)
            return 1;
    }
    return 0;
}

/* A skirt at the box's west (south 0) or south (south 1) edge, from
 * the floor up to the sloped surface, in the materials of the column. */
static void skirt(const painter *t, int x, int y, int south)
{
    const hamlet_ground *g = &t->p->ground;
    long long t0, t1, x0, y0, x1, y1, lo, hi, a0, a1, top;
    int from, z;
    const hamlet_mark *m, *m2;

    t0 = cached_corner(t, x, y);
    if (south) {
        t1 = cached_corner(t, x + 1, y);
        x0 = (long long)x * TILE_MM;
        y0 = (long long)y * TILE_MM;
        x1 = x0 + TILE_MM;
        y1 = y0;
    } else {
        t1 = cached_corner(t, x, y + 1);
        x0 = (long long)x * TILE_MM;
        y0 = (long long)y * TILE_MM;
        x1 = x0;
        y1 = y0 + TILE_MM;
    }
    if (t0 == LLONG_MIN)
        t0 = (long long)g->z0 * TILE_MM;
    if (t1 == LLONG_MIN)
        t1 = (long long)g->z0 * TILE_MM;
    top = t0 > t1 ? t0 : t1;
    for (from = g->z0; (long long)from * TILE_MM < top; from = z) {
        m = tile_mark(t, x, y, from);
        for (z = from + 1; (long long)z * TILE_MM < top; z++) {
            m2 = tile_mark(t, x, y, z);
            if (m2 != m)
                break;
        }
        if (m == NULL)
            continue;
        {
            const hamlet_fill *f = hamlet_plate_fill(t->p, x, y, from);
            int mat_a, mat_b, pat_a, pat_b;
            unsigned na, nb;
            unsigned long rgb_a, rgb_b = 0;

            fill_pair(f, m->ref, -1, &mat_a, &na, &mat_b, &nb);
            rgb_a = mat_fill(mat_a);
            if (rgb_a == 0)
                rgb_a = m->fill;
            pat_a = mat_pattern(mat_a, 0);
            if (nb > 0) {
                rgb_b = mat_fill(mat_b);
                if (rgb_b == 0) {
                    nb = 0;
                    pat_b = PAT_NONE;
                } else {
                    pat_b = mat_pattern(mat_b, 0);
                }
            } else {
                pat_b = PAT_NONE;
            }
            lo = (long long)from * TILE_MM;
            hi = (long long)z * TILE_MM;
            a0 = t0 < lo ? lo : (t0 > hi ? hi : t0);
            a1 = t1 < lo ? lo : (t1 > hi ? hi : t1);
            if (t0 < lo && t1 < lo)
                continue;
            if (south)
#ifdef HAMLET_TRI_GRAD
                face_height(t, x0, y0, lo, x1, y1, lo, x1, y1, a1, x0, y0, a0,
                            rgb_a, 0);
#else
                face_terrain(t, x0, y0, lo, x1, y1, lo, x1, y1, a1, x0, y0, a0,
                             rgb_a, pat_a, na, rgb_b, pat_b, nb, 0, 0, NULL);
#endif
            else
#ifdef HAMLET_TRI_GRAD
                face_height(t, x1, y1, lo, x0, y0, lo, x0, y0, a0, x1, y1, a1,
                            rgb_a, 0);
#else
                face_terrain(t, x1, y1, lo, x0, y0, lo, x0, y0, a0, x1, y1, a1,
                             rgb_a, pat_a, na, rgb_b, pat_b, nb, 0, 0, NULL);
#endif
        }
    }
}

/* The terrain context of the column (x, y): the shadows that fall on
 * it, and no sea. */
static void column_ctx(const painter *t, int x, int y, terr_ctx *cx)
{
    const hamlet_ground *g = &t->p->ground;

    memset(cx, 0, sizeof *cx);
    cx->sh = t->sh;
    cx->head = t->sh != NULL
                   ? t->sh->head[(y - g->y0) * g->nx + (x - g->x0)]
                   : -1;
    cx->x0 = (long long)x * TILE_MM;
    cx->y0 = (long long)y * TILE_MM;
}

/* The solid under a column's sea: the mark and the fill of its topmost
 * tile that is not water (or air). NULL if there is none. */
static const hamlet_mark *bed_mark(const painter *t, int x, int y,
                                   const hamlet_fill **fill)
{
    const hamlet_ground *g = &t->p->ground;
    int z, kind;

    for (z = g->z0 + g->nz - 1; z >= g->z0; z--) {
        const hamlet_fill *f = hamlet_plate_fill(t->p, x, y, z);
        const hamlet_mark *m;

        if (f != NULL) {
            if (!solid_enough(t->p, x, y, z))
                continue;
            m = tile_mark(t, x, y, z);
        } else {
            kind = hamlet_ground_kind(g, x, y, z);
            if (kind == CHUNK_WATER)
                continue;
            m = tile_mark(t, x, y, z);
        }
        if (m != NULL && m != t->ground[CHUNK_WATER]) {
            *fill = f;
            return m;
        }
    }
    return NULL;
}

/* Paint the bed of a sea column, with the same world-space texture as
 * land, and fill cx with the sea's depth at its corners. 0 if the
 * column has no bed to show (the sea is then opaque, as it was). */
static int draw_bed(const painter *t, int x, int y, terr_ctx *cx)
{
    const hamlet_ground *g = &t->p->ground;
    long long sea_mm = (long long)(t->sea + 1) * TILE_MM;
    long long x0 = (long long)x * TILE_MM, y0 = (long long)y * TILE_MM;
    long long b00, b10, b01, b11;
    const hamlet_fill *f = NULL;
    const hamlet_mark *m;
    int mat_a, mat_b, pat_a, pat_b = PAT_NONE, ix, iy;
    unsigned na, nb;
    unsigned long rgb_a, rgb_b = 0;
    size_t stride = (size_t)g->nx + 1;
    size_t c0 = (size_t)(y - g->y0) * stride + (size_t)(x - g->x0);

    if (t->bed_cor_mm == NULL)
        return 0;
    b00 = t->bed_cor_mm[c0];
    b10 = t->bed_cor_mm[c0 + 1];
    b01 = t->bed_cor_mm[c0 + stride];
    b11 = t->bed_cor_mm[c0 + stride + 1];
    if (b00 == LLONG_MIN || b10 == LLONG_MIN || b01 == LLONG_MIN ||
        b11 == LLONG_MIN)
        return 0;
    m = bed_mark(t, x, y, &f);
    if (m == NULL)
        return 0;
    fill_pair(f, m->ref, t->ground[CHUNK_WATER] != NULL
                         ? t->ground[CHUNK_WATER]->ref : -1,
              &mat_a, &na, &mat_b, &nb);
    rgb_a = mat_fill(mat_a);
    if (rgb_a == 0)
        rgb_a = m->fill;
    if (nb > 0) {
        rgb_b = mat_fill(mat_b);
        if (rgb_b == 0)
            nb = 0;
    }
    pat_a = mat_pattern(mat_a, 0);
    if (nb > 0)
        pat_b = mat_pattern(mat_b, 0);
    for (iy = 0; iy < PATCH; iy++) {
        for (ix = 0; ix < PATCH; ix++) {
            long long xa = x0 + (long long)ix * TILE_MM / PATCH;
            long long xb = x0 + (long long)(ix + 1) * TILE_MM / PATCH;
            long long ya = y0 + (long long)iy * TILE_MM / PATCH;
            long long yb = y0 + (long long)(iy + 1) * TILE_MM / PATCH;
            long long za = patch_h(b00, b10, b01, b11, ix, iy);
            long long zb = patch_h(b00, b10, b01, b11, ix + 1, iy);
            long long zc = patch_h(b00, b10, b01, b11, ix + 1, iy + 1);
            long long zd = patch_h(b00, b10, b01, b11, ix, iy + 1);

            face_terrain(t, xa, ya, za, xb, ya, zb, xb, yb, zc, xa, yb, zd,
                         rgb_a, pat_a, na, rgb_b, pat_b, nb, 0, 0, cx);
        }
    }
    cx->wet = 1;
    cx->d00 = sea_mm - b00;
    cx->d10 = sea_mm - b10;
    cx->d01 = sea_mm - b01;
    cx->d11 = sea_mm - b11;
    return 1;
}

/* A column of ground: a sloped top from its four corners (the count
 * of this tile and its neighbours), and a skirt at the box's west or
 * south edge. Interior steps are the one surface, not cliffs. A sea
 * column paints its bed first, so the sea can be laid over it. */
static void column(const painter *t, int x, int y)
{
    const hamlet_ground *g = &t->p->ground;
    long long x0 = (long long)x * TILE_MM, y0 = (long long)y * TILE_MM;
    long long h00, h10, h01, h11;
    const hamlet_mark *m = column_mark(t, x, y);
    terr_ctx cx;

    column_ctx(t, x, y, &cx);
#ifndef HAMLET_TRI_GRAD
    if (m != NULL && !hamlet_ground_dry(g, x, y) &&
        !(t->stock != NULL && hamlet_plate_is_stock(t->p, x, y)))
        draw_bed(t, x, y, &cx);
#endif
    if (x == g->x0)
        skirt(t, x, y, 0);
    if (y == g->y0)
        skirt(t, x, y, 1);
    h00 = cached_corner(t, x, y);
    h10 = cached_corner(t, x + 1, y);
    h01 = cached_corner(t, x, y + 1);
    h11 = cached_corner(t, x + 1, y + 1);
    if (h00 == LLONG_MIN || h10 == LLONG_MIN || h01 == LLONG_MIN ||
        h11 == LLONG_MIN)
        return;
    if (m != NULL) {
        int ix, iy, topz, is_stock;
        int mat_a = m->ref, mat_b = 0, pat_a, pat_b = PAT_NONE;
        unsigned na = 1, nb = 0;
        unsigned long rgb_a = m->fill, rgb_b = 0;
        long long avg_nb = 0;
        int has_ao = 0;

        is_stock = (t->stock != NULL && hamlet_plate_is_stock(t->p, x, y));
        /* Stock keeps its mark. Other tops read the two largest materials. */
        if (!is_stock) {
            const hamlet_ground *gg = &t->p->ground;

            for (topz = gg->z0 + gg->nz - 1; topz >= gg->z0; topz--) {
                const hamlet_fill *f = hamlet_plate_fill(t->p, x, y, topz);

                if (f != NULL && f->used > 0) {
                    fill_pair(f, m->ref, -1, &mat_a, &na, &mat_b, &nb);
                    rgb_a = mat_fill(mat_a);
                    if (rgb_a == 0)
                        rgb_a = m->fill;
                    if (nb > 0) {
                        rgb_b = mat_fill(mat_b);
                        if (rgb_b == 0)
                            nb = 0;
                    }
                    break;
                }
            }
            has_ao = nb_avg_mm(t, x, y, &avg_nb);
        }
        pat_a = mat_pattern(mat_a, is_stock);
        if (nb > 0)
            pat_b = mat_pattern(mat_b, 0);
        /* The tile's top is the bilinear patch of its four corners,
         * cut into PATCH by PATCH cells so a slope reads as a grade
         * of facets with world-space texturing and shading. */
        for (iy = 0; iy < PATCH; iy++) {
            for (ix = 0; ix < PATCH; ix++) {
                long long xa = x0 + (long long)ix * TILE_MM / PATCH;
                long long xb = x0 + (long long)(ix + 1) * TILE_MM / PATCH;
                long long ya = y0 + (long long)iy * TILE_MM / PATCH;
                long long yb = y0 + (long long)(iy + 1) * TILE_MM / PATCH;
                long long za = patch_h(h00, h10, h01, h11, ix, iy);
                long long zb = patch_h(h00, h10, h01, h11, ix + 1, iy);
                long long zc = patch_h(h00, h10, h01, h11, ix + 1, iy + 1);
                long long zd = patch_h(h00, h10, h01, h11, ix, iy + 1);

#ifdef HAMLET_TRI_GRAD
                face_height(t, xa, ya, za, xb, ya, zb, xb, yb, zc, xa, yb, zd,
                            rgb_a, 0);
#else
                face_terrain(t, xa, ya, za, xb, ya, zb, xb, yb, zc, xa, yb, zd,
                             rgb_a, pat_a, na, rgb_b, pat_b, nb,
                             has_ao, avg_nb, &cx);
#endif
            }
        }
    }
}

/* A box: its west side, its south side, its top. */
static void box(const painter *t, const item *it, long long hx, long long hy,
                long long hz)
{
    long long x0 = it->x - hx, x1 = it->x + hx, y0 = it->y - hy;
    long long y1 = it->y + hy, z0 = it->z, z1 = it->z + hz;

    face_lit(t, x0, y1, z0, x0, y0, z0, x0, y0, z1, x0, y1, z1, it->m->fill);
    face_lit(t, x0, y0, z0, x1, y0, z0, x1, y0, z1, x0, y0, z1, it->m->fill);
    face_lit(t, x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1, it->m->fill);
}

/* A drum: the half of its wall that faces the observer, each facet
 * lit from its outward normal so the trunk reads as a grade around,
 * and its top as a fan about the middle. */
static void drum(const painter *t, const item *it, long long hx, long long hy,
                 long long hz)
{
    long long fx[RING + 1], fy[RING + 1];
    int i;

    for (i = 0; i <= RING; i++) {
        fx[i] = it->x + rdiv(hx * ring_cos(i), 65536);
        fy[i] = it->y + rdiv(hy * ring_sin(i), 65536);
    }
    for (i = RING_WEST; i < RING_END; i++)
#ifdef HAMLET_TRI_GRAD
    {
        int l0 = lambert(fx[i] - it->x, fy[i] - it->y, 0);
        int l1 = lambert(fx[i + 1] - it->x, fy[i + 1] - it->y, 0);

        emit_grad(t, fx[i], fy[i], it->z, fx[i + 1], fy[i + 1], it->z,
                  fx[i + 1], fy[i + 1], it->z + hz, it->m->fill, 0, l0, l1, l1);
        emit_grad(t, fx[i], fy[i], it->z, fx[i + 1], fy[i + 1], it->z + hz,
                  fx[i], fy[i], it->z + hz, it->m->fill, 0, l0, l1, l0);
    }
#else
        face_lit(t, fx[i], fy[i], it->z, fx[i + 1], fy[i + 1], it->z,
                 fx[i + 1], fy[i + 1], it->z + hz, fx[i], fy[i], it->z + hz,
                 it->m->fill);
#endif
    for (i = 0; i < RING; i++)
        tri_lit(t, it->x, it->y, it->z + hz, fx[i], fy[i], it->z + hz,
                fx[i + 1], fy[i + 1], it->z + hz, it->m->fill);
}

static void draw_fall(const painter *t, const item *it);

static void draw_item(const painter *t, const item *it)
{
    long long hx, hy, hz;

    if (it->fall) {
        draw_fall(t, it);
        return;
    }

    if (it->shade) {
        sigl_tri_fx(t->f, at(t, it->ax, it->ay, it->az),
                    at(t, it->bx, it->by, it->bz),
                    at(t, it->cx, it->cy, it->cz),
                    lit(it->m->fill, LIGHT_SHADE));
        return;
    }
    if (it->decal) {
        hx = it->hx;
        hy = it->hy;
        hz = it->hz;
    } else {
        hx = (long long)it->m->size[0] * it->k / (2 * PLATE_DRAW_FULL);
        hy = (long long)it->m->size[1] * it->k / (2 * PLATE_DRAW_FULL);
        hz = (long long)it->m->size[2] * it->k / PLATE_DRAW_FULL;
    }

    /* A decal lying in a shadow is lit as the ground under it is. */
    if (it->decal && t->sh != NULL && t->dim != NULL) {
        const hamlet_ground *g = &t->p->ground;
        long long tx = fdiv(it->x, TILE_MM), ty = fdiv(it->y, TILE_MM);

        if (tx >= g->x0 && tx < g->x0 + g->nx &&
            ty >= g->y0 && ty < g->y0 + g->ny)
            *t->dim = in_shadow(t->sh,
                                t->sh->head[(ty - g->y0) * g->nx +
                                            (tx - g->x0)],
                                it->x, it->y);
    }
    if (it->m->shape == HAMLET_SHAPE_RECT)
        box(t, it, hx, hy, hz);
    else
        drum(t, it, hx, hy, hz);
    if (t->dim != NULL)
        *t->dim = 0;
}

/* ---------------------------------------------------------------- */

typedef struct {
    item *list;
    int n, cap;
    int failed;
} items;

/* The turn of the column a foot at (x, y) reaching hx and hy is
 * painted with: the nearest column it stands in, so that no ground
 * painted later covers it. */
static long turn_of(const hamlet_plate *p, long long x, long long y,
                    long long hx, long long hy)
{
    const hamlet_ground *g = &p->ground;
    long long cx = fdiv(x - hx, TILE_MM), cy = fdiv(y - hy, TILE_MM);

    if (cx < g->x0)
        cx = g->x0;
    if (cx > g->x0 + g->nx - 1)
        cx = g->x0 + g->nx - 1;
    if (cy < g->y0)
        cy = g->y0;
    if (cy > g->y0 + g->ny - 1)
        cy = g->y0 + g->ny - 1;
    return (long)((g->y0 + g->ny - 1 - cy) * g->nx + (g->x0 + g->nx - 1 - cx));
}

static void add(items *s, const hamlet_plate *p, const hamlet_mark *m,
                long long x, long long y, long long z, int k)
{
    item *it;

    if (m == NULL || s->failed)
        return;
    if (s->n == s->cap) {
        int cap = s->cap ? 2 * s->cap : 512;
        item *list = realloc(s->list, (size_t)cap * sizeof *list);

        if (list == NULL) {
            s->failed = 1;
            return;
        }
        s->list = list;
        s->cap = cap;
    }
    it = &s->list[s->n];
    memset(it, 0, sizeof *it);
    it->m = m;
    it->x = x;
    it->y = y;
    it->z = z;
    it->k = k;
    it->far = x + y;
    it->layer = m->depth;
    it->seq = s->n++;
    it->turn = turn_of(p, x, y,
                       (long long)m->size[0] * k / (2 * PLATE_DRAW_FULL),
                       (long long)m->size[1] * k / (2 * PLATE_DRAW_FULL));
}

static int by_turn(const void *a, const void *b)
{
    const item *x = a, *y = b;

    if (x->turn != y->turn)
        return (x->turn > y->turn) - (x->turn < y->turn);
    /* Shadows (layer -1) are blots on the ground and must sit under
     * the thing that casts them, even when their centre is nearer. */
    if (x->layer != y->layer)
        return (x->layer > y->layer) - (x->layer < y->layer);
    if (x->far != y->far)
        return (x->far < y->far) - (x->far > y->far);
    return (x->seq > y->seq) - (x->seq < y->seq);
}

/* A stack lying in a tile, before it is given its height in the heap. */
typedef struct {
    int col, layer, id, k;
    const hamlet_mark *m;
    long long x, y, z;
} lying;

static int by_heap(const void *a, const void *b)
{
    const lying *x = a, *y = b;

    if (x->col != y->col)
        return (x->col > y->col) - (x->col < y->col);
    if (x->layer != y->layer)
        return (x->layer > y->layer) - (x->layer < y->layer);
    return (x->id > y->id) - (x->id < y->id);
}

/* ---------------------------------------------------------------- */
/* A felled tree going over (hamlet_pfall). The sim laid the trunk and
 * the stump at the cut; this is the picture of the time between. The
 * tree's own bar tips about the cut's edge as hamlet_hinge_fall_theta
 * says, lands, lies a moment (FALL_HOLD_MS), and is then the trunk. */

enum { FALL_HOLD_MS = 1000 };

/* The pose of the fall f at this view's moment: 1 and the bar's tilt
 * (Q16 rad) while it is drawn, else 0. A pose of the same tree at the
 * cut is the stump's top, so the bar is its length less the stump. */
static int fall_pose(const hamlet_plate *p, const plate_view *v,
                     const hamlet_pfall *f, int *k, long long *len,
                     long long *rad, int32_t *theta)
{
    const hamlet_tab_time *tm = hamlet_tab_time_get();
    const hamlet_mark *m = hamlet_tab_mark_of(HAMLET_MARK_NODE_FULL, f->kind);
    const hamlet_node_kind *nk = hamlet_tab_node(f->kind);
    long long age_ms, ramp_ms = 0, total;
    uint32_t land;

    if (tm == NULL || tm->tick_ms <= 0 || m == NULL || nk == NULL ||
        f->trunk_form < 0)
        return 0;
    /* Long done, whatever the tree: no fall is run past the cap. */
    if ((p->tick - (f->tick + 1)) * tm->tick_ms >=
        (long long)HAMLET_HINGE_MS_MAX + FALL_HOLD_MS)
        return 0;
    *k = plate_draw_scale(m, f->ml, nk->amount);
    total = (long long)m->size[2] * *k / PLATE_DRAW_FULL;
    *len = total - f->stump_mm;
    *rad = (long long)m->size[0] * *k / (2 * PLATE_DRAW_FULL);
    if (*len < 500 || *rad < 1)
        return 0;
    land = hamlet_hinge_fall_ms((uint32_t)*len, (uint32_t)f->stump_mm, f->tilt);
    if (land == 0)
        return 0;
    age_ms = (p->tick - (f->tick + 1)) * tm->tick_ms;
    if (v != NULL && v->phases >= 2 && v->every >= 1) {
        ramp_ms = (long long)v->every * tm->tick_ms;
        age_ms -= (long long)(v->phases - v->phase) * ramp_ms / v->phases;
    }
    if (age_ms >= (long long)land + FALL_HOLD_MS)
        return 0;
    if (age_ms < 0) {
        /* A glide's frames before the cut's own tick: the tree leans
         * in from upright to its first tilt. */
        long long t = ramp_ms > 0 ? ramp_ms + age_ms : 0;

        *theta = (int32_t)(t > 0 ? (long long)f->tilt * t / ramp_ms : 0);
        return 1;
    }
    *theta = hamlet_hinge_fall_theta((uint32_t)*len, (uint32_t)f->stump_mm,
                                     f->tilt, (uint32_t)age_ms);
    return 1;
}

/* 1 if the trunk laid by f is still hidden under its fall. */
static int fall_hides(const hamlet_plate *p, const plate_view *v,
                      const hamlet_pfall *f)
{
    int k, ok;
    long long len, rad;
    int32_t th;

    ok = fall_pose(p, v, f, &k, &len, &rad, &th);
    return ok && f->ntrunk > 0;
}

/* The two rings of a fall item, 24 corners each, at its base and tip. */
static void fall_rings(const item *it, long long bx[RING], long long by[RING],
                       long long bz[RING], long long tx[RING],
                       long long ty[RING], long long tz[RING])
{
    int i;
    long long ex = it->x + rdiv(it->flen * it->fa[0], 65536);
    long long ey = it->y + rdiv(it->flen * it->fa[1], 65536);
    long long ez = it->z + rdiv(it->flen * it->fa[2], 65536);

    for (i = 0; i < RING; i++) {
        long long c = ring_cos(i), s = ring_sin(i);
        long long ox = rdiv(it->fr * (c * it->fu[0] + s * it->fw[0]), 4294967296LL);
        long long oy = rdiv(it->fr * (c * it->fu[1] + s * it->fw[1]), 4294967296LL);
        long long oz = rdiv(it->fr * (c * it->fu[2] + s * it->fw[2]), 4294967296LL);

        bx[i] = it->x + ox;
        by[i] = it->y + oy;
        bz[i] = it->z + oz;
        tx[i] = ex + ox;
        ty[i] = ey + oy;
        tz[i] = ez + oz;
    }
}

/* Where the observer is, from a point: south-west and thirty degrees
 * up, in the units of a drum's facing test (a normal's dot with this
 * is positive for a face the view can see). */
static long long faces_view(long long nx, long long ny, long long nz)
{
    return -1000 * nx - 1000 * ny + 816 * nz;
}

/* A triangle lit from the normal on the side of n, whichever way its
 * corners were given. */
static void tri_out(const painter *t, const long long *a, const long long *b,
                    const long long *c, const long long n[3],
                    unsigned long rgb)
{
    long long ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
    long long wx = c[0] - a[0], wy = c[1] - a[1], wz = c[2] - a[2];
    long long cx = uy * wz - uz * wy, cy = uz * wx - ux * wz;
    long long cz = ux * wy - uy * wx;
    /* The cross product is up to ~1e13 and n is Q16 (~1e5): scale n
     * down so the sign test cannot overflow. */
    long long dot = (cx >> 12) * (n[0] >> 4) + (cy >> 12) * (n[1] >> 4) +
                    (cz >> 12) * (n[2] >> 4);

    if (dot >= 0)
        tri_lit(t, a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2], rgb);
    else
        tri_lit(t, a[0], a[1], a[2], c[0], c[1], c[2], b[0], b[1], b[2], rgb);
}

/* The bar: the wall that faces the observer, each facet lit from its
 * own outward normal, and the tip's end if it faces the observer. */
static void draw_fall(const painter *t, const item *it)
{
    long long bx[RING], by[RING], bz[RING], tx[RING], ty[RING], tz[RING];
    int i;

    fall_rings(it, bx, by, bz, tx, ty, tz);
    for (i = 0; i < RING; i++) {
        int j = (i + 1) % RING;
        long long c = ring_cos(i) + ring_cos(j), s = ring_sin(i) + ring_sin(j);
        long long n[3], p0[3], p1[3], p2[3], p3[3];

        n[0] = (c * it->fu[0] + s * it->fw[0]) >> 17;
        n[1] = (c * it->fu[1] + s * it->fw[1]) >> 17;
        n[2] = (c * it->fu[2] + s * it->fw[2]) >> 17;
        if (faces_view(n[0], n[1], n[2]) <= 0)
            continue;
        p0[0] = bx[i]; p0[1] = by[i]; p0[2] = bz[i];
        p1[0] = bx[j]; p1[1] = by[j]; p1[2] = bz[j];
        p2[0] = tx[j]; p2[1] = ty[j]; p2[2] = tz[j];
        p3[0] = tx[i]; p3[1] = ty[i]; p3[2] = tz[i];
        tri_out(t, p0, p1, p2, n, it->m->fill);
        tri_out(t, p0, p2, p3, n, it->m->fill);
    }
    if (faces_view(it->fa[0], it->fa[1], it->fa[2]) > 0) {
        long long mid[3], a[3], b[3];

        mid[0] = it->x + rdiv(it->flen * it->fa[0], 65536);
        mid[1] = it->y + rdiv(it->flen * it->fa[1], 65536);
        mid[2] = it->z + rdiv(it->flen * it->fa[2], 65536);
        for (i = 0; i < RING; i++) {
            int j = (i + 1) % RING;

            a[0] = tx[i]; a[1] = ty[i]; a[2] = tz[i];
            b[0] = tx[j]; b[1] = ty[j]; b[2] = tz[j];
            tri_out(t, mid, a, b, it->fa, it->m->fill);
        }
    }
}

/* Adds the item for a fall, and none for one the view has done with. */
static void add_fall(items *s, const hamlet_plate *p, const plate_view *v,
                     const hamlet_pfall *f)
{
    const hamlet_mark *m = hamlet_tab_mark_of(HAMLET_MARK_NODE_FULL, f->kind);
    long long len, rad, gz, px, py, pz;
    int k;
    int32_t th, sn, cs, dx, dy;
    item *it;

    if (s->failed || !fall_pose(p, v, f, &k, &len, &rad, &th))
        return;
    px = (long long)f->x * TILE_MM + TILE_MM / 2;
    py = (long long)f->y * TILE_MM + TILE_MM / 2;
    gz = hamlet_plate_surface_mm(p, px, py);
    if (gz == LLONG_MIN)
        return;
    if (s->n == s->cap) {
        int cap = s->cap ? 2 * s->cap : 512;
        item *list = realloc(s->list, (size_t)cap * sizeof *list);

        if (list == NULL) {
            s->failed = 1;
            return;
        }
        s->list = list;
        s->cap = cap;
    }
    hamlet_hinge_sincos(th, &sn, &cs);
    hamlet_hinge_dir(f->heading, &dx, &dy);
    /* The pivot is the cut's edge on the side it falls toward, at the
     * stump's top; the bar's base middle turns about it. */
    px += rdiv(rad * dx, 65536);
    py += rdiv(rad * dy, 65536);
    pz = gz + f->stump_mm;
    it = &s->list[s->n];
    memset(it, 0, sizeof *it);
    it->m = m;
    it->k = PLATE_DRAW_FULL;
    it->fall = 1;
    it->fgz = gz;
    it->fr = rad;
    it->flen = len;
    it->x = px - rdiv(rad * cs, 65536) * dx / 65536;
    it->y = py - rdiv(rad * cs, 65536) * dy / 65536;
    it->z = pz + rdiv(rad * sn, 65536);
    it->fa[0] = (long long)sn * dx / 65536;
    it->fa[1] = (long long)sn * dy / 65536;
    it->fa[2] = cs;
    it->fu[0] = -dy;
    it->fu[1] = dx;
    it->fu[2] = 0;
    it->fw[0] = (long long)cs * dx / 65536;
    it->fw[1] = (long long)cs * dy / 65536;
    it->fw[2] = -sn;
    it->far = it->x + it->y;
    it->layer = m->depth;
    it->seq = s->n++;
    /* Painted with the nearer of its two ends' columns. */
    {
        long a = turn_of(p, it->x, it->y, rad, rad);
        long b = turn_of(p, it->x + rdiv(len * it->fa[0], 65536),
                    it->y + rdiv(len * it->fa[1], 65536), rad, rad);

        it->turn = a > b ? a : b;
    }
}

/* Everything that stands or lies on the plate, as items. */
static void gather(items *s, const hamlet_plate *p, const plate_view *v)
{
    const hamlet_ground *g = &p->ground;
    lying *heap;
    int i, n = 0;

    for (i = 0; i < p->nsite; i++) {
        int col = p->site_col[i];
        int x = g->x0 + col % g->nx, y = g->y0 + col / g->nx, kind;
        long long ml;
        const hamlet_mark *m;

        kind = hamlet_plate_node(p, x, y, &ml, NULL);
        if (kind < 0)
            continue;
        m = hamlet_tab_mark_of(ml > 0 ? HAMLET_MARK_NODE_FULL
                                      : HAMLET_MARK_NODE_BARE, kind);
        add(s, p, m, (long long)x * TILE_MM + TILE_MM / 2,
            (long long)y * TILE_MM + TILE_MM / 2,
            hamlet_plate_surface_mm(p, (long long)x * TILE_MM + TILE_MM / 2,
                                    (long long)y * TILE_MM + TILE_MM / 2),
            ml > 0 ? plate_draw_scale(m, ml, hamlet_tab_node(kind)->amount)
                   : PLATE_DRAW_FULL);
    }
    /* A tree in the air: its bar, and its trunk not yet down. */
    {
        long long first = p->nfall > HAMLET_PLATE_FALLS
                              ? p->nfall - HAMLET_PLATE_FALLS : 0, q;

        for (q = first; q < p->nfall; q++)
            add_fall(s, p, v, &p->fall[q % HAMLET_PLATE_FALLS]);
    }
    /* Stacks in one tile lie in a heap: each on the one before it, in
     * the order of their marks' depths. */
    heap = malloc((size_t)(p->nthing > 0 ? p->nthing : 1) * sizeof *heap);
    if (heap == NULL) {
        s->failed = 1;
        return;
    }
    for (i = 0; i < p->nthing; i++) {
        const hamlet_thing *t = &p->thing[i];
        const hamlet_form *form = hamlet_tab_form(t->form);
        const hamlet_mark *m = hamlet_tab_mark_of(HAMLET_MARK_THING, t->form);
        long count = t->count;

        if (t->id == 0 || t->holder != 0 || m == NULL || form == NULL ||
            !hamlet_ground_has(g, t->x, t->y))
            continue;
        /* What lies in the tile of a tree still going over is not
         * drawn yet: its pieces, taken off this stack from the top. */
        {
            long long first = p->nfall > HAMLET_PLATE_FALLS
                                  ? p->nfall - HAMLET_PLATE_FALLS : 0, q;

            for (q = first; q < p->nfall; q++) {
                const hamlet_pfall *f = &p->fall[q % HAMLET_PLATE_FALLS];

                if (f->tx == t->x && f->ty == t->y &&
                    f->trunk_form == t->form && fall_hides(p, v, f))
                    count -= f->ntrunk;
            }
        }
        if (count < 1)
            continue;
        heap[n].col = (t->y - g->y0) * g->nx + (t->x - g->x0);
        heap[n].layer = m->depth;
        heap[n].id = t->id;
        heap[n].m = m;
        heap[n].k = plate_draw_scale(m, (long long)count * form->ml,
                                     HAMLET_ML_PER_TILE);
        heap[n].x = (long long)t->x * TILE_MM + TILE_MM / 2;
        heap[n].y = (long long)t->y * TILE_MM + TILE_MM / 2;
        heap[n].z = hamlet_plate_surface_mm(p, heap[n].x, heap[n].y);
        if (heap[n].z == LLONG_MIN)
            heap[n].z = (long long)t->z * TILE_MM;
        n++;
    }
    if (n > 1)
        qsort(heap, (size_t)n, sizeof *heap, by_heap);
    for (i = 0; i < n; i++) {
        if (i > 0 && heap[i].col == heap[i - 1].col)
            heap[i].z = heap[i - 1].z + (long long)heap[i - 1].m->size[2] *
                                            heap[i - 1].k / PLATE_DRAW_FULL;
        add(s, p, heap[i].m, heap[i].x, heap[i].y, heap[i].z, heap[i].k);
    }
    free(heap);
    for (i = 0; i < p->ncreature; i++) {
        const hamlet_creature *c = &p->creature[i];
        const hamlet_mark *m, *hm;
        int j;

        if (c->id == 0)
            continue;
        m = hamlet_tab_mark_of(HAMLET_MARK_CREATURE, c->kind);
        {
            int gx = c->mx, gy = c->my, gz = c->mz;
            long long foot;

            if (v != NULL && v->phases >= 2 && v->prev_id != NULL &&
                i < v->nprev)
                hamlet_plate_glide_point(c, v->prev_id[i], v->prev_mx[i],
                                         v->prev_my[i], v->prev_mz[i],
                                         v->phase, v->phases, &gx, &gy, &gz);
            foot = hamlet_plate_surface_mm(p, gx, gy);
            if (foot == LLONG_MIN)
                foot = gz;
            add(s, p, m, gx, gy, foot, PLATE_DRAW_FULL);
            if (c->holds == 0 || m == NULL)
                continue;
            /* What it holds, over its head. */
            for (j = 0; j < p->nthing; j++) {
                if (p->thing[j].id == c->holds)
                    break;
            }
            if (j == p->nthing)
                continue;
            hm = hamlet_tab_mark_of(HAMLET_MARK_HELD, p->thing[j].form);
            add(s, p, hm, gx, gy, foot + m->size[2], PLATE_DRAW_FULL);
        }
    }
}


/* 1 if this mark gets a drop shadow on the ground. */
static int casts_shade(const hamlet_mark *m)
{
    const hamlet_node_kind *k;

    if (m == NULL)
        return 0;
    if (m->of == HAMLET_MARK_CREATURE || m->of == HAMLET_MARK_THING)
        return 1;
    if (m->of != HAMLET_MARK_NODE_FULL && m->of != HAMLET_MARK_NODE_BARE)
        return 0;
    k = hamlet_tab_node(m->ref);
    return k != NULL && k->piece >= 0 && k->bears <= 0;
}

#ifdef HAMLET_TRI_GRAD
static void add_shade_tri(items *s, const hamlet_plate *p, const hamlet_mark *m,
                          long long x0, long long y0, long long z0,
                          long long x1, long long y1, long long z1,
                          long long x2, long long y2, long long z2)
{
    item *it;
    long long cx, cy;

    if (m == NULL || s->failed)
        return;
    if (z0 == LLONG_MIN || z1 == LLONG_MIN || z2 == LLONG_MIN)
        return;
    if (s->n == s->cap) {
        int cap = s->cap ? 2 * s->cap : 512;
        item *list = realloc(s->list, (size_t)cap * sizeof *list);

        if (list == NULL) {
            s->failed = 1;
            return;
        }
        s->list = list;
        s->cap = cap;
    }
    it = &s->list[s->n];
    memset(it, 0, sizeof *it);
    it->m = m;
    it->shade = 1;
    it->ax = x0;
    it->ay = y0;
    it->az = z0;
    it->bx = x1;
    it->by = y1;
    it->bz = z1;
    it->cx = x2;
    it->cy = y2;
    it->cz = z2;
    cx = (x0 + x1 + x2) / 3;
    cy = (y0 + y1 + y2) / 3;
    it->x = cx;
    it->y = cy;
    it->z = (z0 + z1 + z2) / 3;
    it->far = cx + cy;
    it->layer = -1;
    it->seq = s->n++;
    it->turn = turn_of(p, cx, cy, 0, 0);
}
#endif

/* Project a world point along the fixed sun onto the plane z = zg.
 * The light comes from (SUN_X, SUN_Y, SUN_Z), so a shadow falls the
 * other way. Later this will sit under the real lighting model. */
static void project_sun(long long x, long long y, long long z, long long zg,
                        long long *ox, long long *oy)
{
    long long dz = z - zg;

    *ox = x - rdiv(dz * SUN_X, SUN_Z);
    *oy = y - rdiv(dz * SUN_Y, SUN_Z);
}

/* Keep the side of the line coord <= a (axis 0: x, 1: y). */
static int clip_le(shade_xy *dst, const shade_xy *src, int n,
                   int axis, long long a)
{
    int i, m = 0;

    if (n <= 0)
        return 0;
    for (i = 0; i < n; i++) {
        shade_xy p = src[i], q = src[(i + 1) % n];
        long long cp = axis ? p.y : p.x, cq = axis ? q.y : q.x;
        int pin = cp <= a, qin = cq <= a;

        if (pin)
            dst[m++] = p;
        if (pin != qin) {
            long long d = cq - cp;

            if (d == 0)
                continue;
            dst[m].x = p.x + rdiv((a - cp) * (q.x - p.x), d);
            dst[m].y = p.y + rdiv((a - cp) * (q.y - p.y), d);
            m++;
        }
    }
    return m;
}

static int clip_ge(shade_xy *dst, const shade_xy *src, int n,
                   int axis, long long a)
{
    int i, m = 0;

    if (n <= 0)
        return 0;
    for (i = 0; i < n; i++) {
        shade_xy p = src[i], q = src[(i + 1) % n];
        long long cp = axis ? p.y : p.x, cq = axis ? q.y : q.x;
        int pin = cp >= a, qin = cq >= a;

        if (pin)
            dst[m++] = p;
        if (pin != qin) {
            long long d = cq - cp;

            if (d == 0)
                continue;
            dst[m].x = p.x + rdiv((a - cp) * (q.x - p.x), d);
            dst[m].y = p.y + rdiv((a - cp) * (q.y - p.y), d);
            m++;
        }
    }
    return m;
}

/* In-place monotone chain. pts must have room for n points, n <= 64. */
static int xy_cmp(const void *a, const void *b)
{
    const shade_xy *p = a, *q = b;

    if (p->x != q->x)
        return (p->x > q->x) - (p->x < q->x);
    return (p->y > q->y) - (p->y < q->y);
}

static long long xy_cross(shade_xy o, shade_xy a, shade_xy b)
{
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

static int convex_hull(shade_xy *pts, int n)
{
    shade_xy tmp[64];
    int i, k, m;

    if (n < 3)
        return n;
    if (n > 64)
        n = 64;
    qsort(pts, (size_t)n, sizeof *pts, xy_cmp);
    k = 0;
    for (i = 0; i < n; i++) {
        while (k >= 2 && xy_cross(tmp[k - 2], tmp[k - 1], pts[i]) <= 0)
            k--;
        tmp[k++] = pts[i];
    }
    m = k + 1;
    for (i = n - 2; i >= 0; i--) {
        while (k >= m && xy_cross(tmp[k - 2], tmp[k - 1], pts[i]) <= 0)
            k--;
        tmp[k++] = pts[i];
    }
    k--;
    for (i = 0; i < k; i++)
        pts[i] = tmp[i];
    return k;
}

/* Keep a convex polygon (counter-clockwise, already clipped to the
 * tile) on that tile's chain of shadows. */
static void shade_add(shade_set *ss, int tile, const shade_xy *v, int n)
{
    shade_poly *q;
    int i;

    if (ss->failed || n < 3 || n > SHADE_MAXV)
        return;
    if (ss->n == ss->cap) {
        int cap = ss->cap ? 2 * ss->cap : 256;
        shade_poly *poly = realloc(ss->poly, (size_t)cap * sizeof *poly);
        int *next;

        if (poly == NULL) {
            ss->failed = 1;
            return;
        }
        ss->poly = poly;
        next = realloc(ss->next, (size_t)cap * sizeof *next);
        if (next == NULL) {
            ss->failed = 1;
            return;
        }
        ss->next = next;
        ss->cap = cap;
    }
    q = &ss->poly[ss->n];
    q->n = n;
    q->xmin = q->xmax = v[0].x;
    q->ymin = q->ymax = v[0].y;
    for (i = 0; i < n; i++) {
        q->v[i] = v[i];
        if (v[i].x < q->xmin) q->xmin = v[i].x;
        if (v[i].x > q->xmax) q->xmax = v[i].x;
        if (v[i].y < q->ymin) q->ymin = v[i].y;
        if (v[i].y > q->ymax) q->ymax = v[i].y;
    }
    ss->next[ss->n] = ss->head[tile];
    ss->head[tile] = ss->n;
    ss->n++;
}

/* Clip a ground polygon to each tile it covers. On the default path
 * the pieces are kept per tile, and the column that owns a tile
 * darkens its own samples inside them, so painter's order is the
 * terrain's. With HAMLET_TRI_GRAD (terrain is not sampled) each piece
 * is an opaque blot instead, painted with that column. */
static void shade_poly_on_ground(items *s, shade_set *ss, const painter *t,
                                 const hamlet_mark *gm,
                                 shade_xy *pts, int npts)
{
    const hamlet_plate *p = t->p;
    const hamlet_ground *g = &p->ground;
    long long xmin, xmax, ymin, ymax;
    int tx0, ty0, tx1, ty1, tx, ty, i;

    npts = convex_hull(pts, npts);
    if (npts < 3)
        return;
    xmin = xmax = pts[0].x;
    ymin = ymax = pts[0].y;
    for (i = 1; i < npts; i++) {
        if (pts[i].x < xmin) xmin = pts[i].x;
        if (pts[i].x > xmax) xmax = pts[i].x;
        if (pts[i].y < ymin) ymin = pts[i].y;
        if (pts[i].y > ymax) ymax = pts[i].y;
    }
    tx0 = (int)fdiv(xmin, TILE_MM);
    ty0 = (int)fdiv(ymin, TILE_MM);
    tx1 = (int)fdiv(xmax, TILE_MM);
    ty1 = (int)fdiv(ymax, TILE_MM);
    if (tx0 < g->x0) tx0 = g->x0;
    if (ty0 < g->y0) ty0 = g->y0;
    if (tx1 > g->x0 + g->nx - 1) tx1 = g->x0 + g->nx - 1;
    if (ty1 > g->y0 + g->ny - 1) ty1 = g->y0 + g->ny - 1;
    for (ty = ty0; ty <= ty1; ty++) {
        for (tx = tx0; tx <= tx1; tx++) {
            const hamlet_mark *tm = column_mark(t, tx, ty);
            shade_xy a[64], b[64], *src, *dst;
            long long xlo = (long long)tx * TILE_MM;
            long long ylo = (long long)ty * TILE_MM;
            long long xhi = xlo + TILE_MM;
            long long yhi = ylo + TILE_MM;
            int n, k;

            if (tm == NULL)
                tm = gm;
            if (tm == NULL)
                continue;
            for (i = 0; i < npts; i++)
                a[i] = pts[i];
            n = npts;
            src = a;
            dst = b;
            n = clip_ge(dst, src, n, 0, xlo);
            src = dst; dst = (dst == a) ? b : a;
            n = clip_le(dst, src, n, 0, xhi);
            src = dst; dst = (dst == a) ? b : a;
            n = clip_ge(dst, src, n, 1, ylo);
            src = dst; dst = (dst == a) ? b : a;
            n = clip_le(dst, src, n, 1, yhi);
            src = dst;
            if (n < 3)
                continue;
#ifndef HAMLET_TRI_GRAD
            (void)s;
            (void)k;
            shade_add(ss, (ty - g->y0) * g->nx + (tx - g->x0), src, n);
#else
            (void)ss;
            for (k = 1; k + 1 < n; k++)
                add_shade_tri(s, p, tm,
                              src[0].x, src[0].y,
                              hamlet_plate_surface_mm(p, src[0].x, src[0].y),
                              src[k].x, src[k].y,
                              hamlet_plate_surface_mm(p, src[k].x, src[k].y),
                              src[k + 1].x, src[k + 1].y,
                              hamlet_plate_surface_mm(p, src[k + 1].x,
                                                      src[k + 1].y));
#endif
        }
    }
}

/* Opaque blots: the sun-projection of a disc (the cylinder drum()
 * draws: trunk and crown are that one solid today) onto the foot
 * plane, then lifted to the ground. */
static void shade_disc(items *s, shade_set *ss, const painter *t, const hamlet_mark *gm,
                       long long x, long long y, long long z,
                       long long hx, long long hy, long long hz)
{
    shade_xy pts[2 * RING];
    int i;

    for (i = 0; i < RING; i++) {
        long long px = x + rdiv(hx * ring_cos(i), 65536);
        long long py = y + rdiv(hy * ring_sin(i), 65536);

        project_sun(px, py, z, z, &pts[i].x, &pts[i].y);
        project_sun(px, py, z + hz, z, &pts[i + RING].x, &pts[i + RING].y);
    }
    shade_poly_on_ground(s, ss, t, gm, pts, 2 * RING);
}

/* Opaque blots: the sun-projection of a box, as box() draws it. */
static void shade_rect(items *s, shade_set *ss, const painter *t, const hamlet_mark *gm,
                       long long x, long long y, long long z,
                       long long hx, long long hy, long long hz)
{
    shade_xy pts[8];
    int i = 0, xi, yi, zi;

    for (xi = 0; xi < 2; xi++) {
        for (yi = 0; yi < 2; yi++) {
            for (zi = 0; zi < 2; zi++) {
                project_sun(x + (xi ? hx : -hx), y + (yi ? hy : -hy),
                            z + (zi ? hz : 0), z, &pts[i].x, &pts[i].y);
                i++;
            }
        }
    }
    shade_poly_on_ground(s, ss, t, gm, pts, 8);
}

/* Opaque blots on the ground: the sun-projection of each tree,
 * founder and lying stack, as that item is drawn. */
static void spawn_shadows(items *s, shade_set *ss, const painter *t)
{
    int i, n0 = s->n;

    for (i = 0; i < n0 && !s->failed; i++) {
        const item *it = &s->list[i];
        long long hx, hy, hz, sx, sy, cx, cy;
        const hamlet_mark *gm;
        int tile_x, tile_y;

        if (it->fall) {
            long long bx[RING], by[RING], bz[RING], tx[RING], ty[RING];
            long long tz[RING], mx, my;
            shade_xy pts[2 * RING];
            int q;

            fall_rings(it, bx, by, bz, tx, ty, tz);
            for (q = 0; q < RING; q++) {
                project_sun(bx[q], by[q], bz[q], it->fgz, &pts[q].x,
                            &pts[q].y);
                project_sun(tx[q], ty[q], tz[q], it->fgz,
                            &pts[q + RING].x, &pts[q + RING].y);
            }
            mx = (pts[0].x + pts[RING].x) / 2;
            my = (pts[0].y + pts[RING].y) / 2;
            gm = column_mark(t, (int)fdiv(mx, TILE_MM), (int)fdiv(my, TILE_MM));
            if (gm != NULL)
                shade_poly_on_ground(s, ss, t, gm, pts, 2 * RING);
            continue;
        }
        if (it->shade || it->decal || !casts_shade(it->m))
            continue;
        hx = (long long)it->m->size[0] * it->k / (2 * PLATE_DRAW_FULL);
        hy = (long long)it->m->size[1] * it->k / (2 * PLATE_DRAW_FULL);
        hz = (long long)it->m->size[2] * it->k / PLATE_DRAW_FULL;
        if (hx < 1)
            hx = 1;
        if (hy < 1)
            hy = 1;
        project_sun(it->x, it->y, it->z + hz, it->z, &sx, &sy);
        cx = (it->x + sx) / 2;
        cy = (it->y + sy) / 2;
        tile_x = (int)fdiv(cx, TILE_MM);
        tile_y = (int)fdiv(cy, TILE_MM);
        gm = column_mark(t, tile_x, tile_y);
        if (gm == NULL)
            continue;
        if (it->m->shape == HAMLET_SHAPE_RECT)
            shade_rect(s, ss, t, gm, it->x, it->y, it->z, hx, hy, hz);
        else
            shade_disc(s, ss, t, gm, it->x, it->y, it->z, hx, hy, hz);
    }
}

static uint32_t decal_hash(uint32_t seed, int x, int y)
{
    uint32_t h = seed ^ ((uint32_t)x * 0x9E3779B1u) ^ ((uint32_t)y * 0x85EBCA77u);

    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h;
}

static void add_decal(items *s, const hamlet_plate *p, const hamlet_mark *m,
                      long long x, long long y, long long z,
                      long long hx, long long hy, long long hz)
{
    item *it;

    if (m == NULL || s->failed)
        return;
    if (s->n == s->cap) {
        int cap = s->cap ? 2 * s->cap : 512;
        item *list = realloc(s->list, (size_t)cap * sizeof *list);

        if (list == NULL) {
            s->failed = 1;
            return;
        }
        s->list = list;
        s->cap = cap;
    }
    it = &s->list[s->n];
    memset(it, 0, sizeof *it);
    it->m = m;
    it->x = x;
    it->y = y;
    it->z = z;
    it->k = PLATE_DRAW_FULL;
    it->decal = 1;
    it->hx = hx;
    it->hy = hy;
    it->hz = hz;
    it->far = x + y;
    it->layer = -2;
    it->seq = s->n++;
    it->turn = turn_of(p, x, y, hx, hy);
}

/* Layer 5: sparse seeded decals (2-to-3-slice stacked tufts and pebbles)
 * on dry, level tiles without nodes or stockpiles, below shadows/items. */
static void spawn_decals(items *s, const painter *t)
{
    const hamlet_plate *p = t->p;
    const hamlet_ground *g = &p->ground;
    int x, y;

    for (y = g->y0; y < g->y0 + g->ny && !s->failed; y++) {
        for (x = g->x0; x < g->x0 + g->nx && !s->failed; x++) {
            long long h00, h10, h01, h11, hmin, hmax, ox, oy, dx, dy, dz;
            const hamlet_mark *cm;
            uint32_t h;

            h = decal_hash(p->seed, x, y);
            if (h % 12u != 0)
                continue;
            if (!hamlet_ground_dry(g, x, y))
                continue;
            if (t->stock != NULL && hamlet_plate_is_stock(p, x, y))
                continue;
            if (hamlet_plate_node(p, x, y, NULL, NULL) >= 0)
                continue;
            h00 = cached_corner(t, x, y);
            h10 = cached_corner(t, x + 1, y);
            h01 = cached_corner(t, x, y + 1);
            h11 = cached_corner(t, x + 1, y + 1);
            if (h00 == LLONG_MIN || h10 == LLONG_MIN ||
                h01 == LLONG_MIN || h11 == LLONG_MIN)
                continue;
            hmin = h00;
            hmax = h00;
            if (h10 < hmin) hmin = h10;
            if (h01 < hmin) hmin = h01;
            if (h11 < hmin) hmin = h11;
            if (h10 > hmax) hmax = h10;
            if (h01 > hmax) hmax = h01;
            if (h11 > hmax) hmax = h11;
            if (hmax - hmin > 250)
                continue;
            /* Place off tile centre so tile-centre items and tests remain clear. */
            ox = ((h >> 4) & 1u) ? (610 + (long long)((h >> 5) % 160u))
                                 : (230 + (long long)((h >> 5) % 160u));
            oy = ((h >> 13) & 1u) ? (610 + (long long)((h >> 14) % 160u))
                                  : (230 + (long long)((h >> 14) % 160u));
            dx = (long long)x * TILE_MM + ox;
            dy = (long long)y * TILE_MM + oy;
            dz = hamlet_plate_surface_mm(p, dx, dy);
            if (dz == LLONG_MIN)
                continue;
            cm = column_mark(t, x, y);
            if (cm != NULL && cm == t->ground[CHUNK_SAND]) {
                const hamlet_mark *pm = t->ground[CHUNK_STONE] != NULL
                                            ? t->ground[CHUNK_STONE]
                                            : t->decal_pebble_dark;

                add_decal(s, p, pm, dx, dy, dz, 75, 65, 35);
                add_decal(s, p, t->ground[CHUNK_SAND], dx + 10, dy + 10,
                          dz + 35, 45, 40, 25);
            } else if (((h >> 22) & 1u) && t->decal_tuft != NULL) {
                add_decal(s, p, t->decal_tuft, dx, dy, dz, 110, 110, 45);
                add_decal(s, p, t->decal_tuft, dx + 15, dy - 10, dz + 45,
                          75, 75, 45);
                add_decal(s, p, t->decal_tuft, dx - 10, dy + 10, dz + 90,
                          45, 45, 35);
            } else {
                const hamlet_mark *pm = t->decal_pebble_dark != NULL
                                            ? t->decal_pebble_dark
                                            : t->ground[CHUNK_STONE];
                const hamlet_mark *pm2 = t->ground[CHUNK_STONE] != NULL
                                             ? t->ground[CHUNK_STONE]
                                             : pm;

                add_decal(s, p, pm, dx, dy, dz, 90, 70, 45);
                add_decal(s, p, pm2, dx + 15, dy + 10, dz + 45, 55, 45, 35);
            }
        }
    }
}


/* 1 if this column's terrain (top and any west/south skirt) may cover
 * a canvas pixel. Items on the column are still drawn even if this
 * returns 0. The x test is the one used before; the y test is a
 * conservative bound of the four plan corners at the surface and, at
 * a map edge, the skirt floor. */
static int column_may_show(const painter *t, int x, int y)
{
    const plate_view *v = t->v;
    const sigl_canvas *f = t->f;
    const hamlet_ground *g = &t->p->ground;
    long long slop = (long long)v->tile * SIGL_SUBPX;
    long long x0 = (long long)x * TILE_MM;
    long long y0 = (long long)y * TILE_MM;
    sigl_ptfx w, e, p;
    long long h00, h10, h01, h11, zmin, zmax, ymin, ymax, first, last;
    long long xs[4], ys[4];
    int i;

    w = plate_view_fx(v, f->w, f->h, x0, y0 + TILE_MM, 0);
    e = plate_view_fx(v, f->w, f->h, x0 + TILE_MM, y0, 0);
    if (e.x < -slop || w.x > (long long)f->w * SIGL_SUBPX + slop)
        return 0;

    h00 = cached_corner(t, x, y);
    h10 = cached_corner(t, x + 1, y);
    h01 = cached_corner(t, x, y + 1);
    h11 = cached_corner(t, x + 1, y + 1);
    zmin = LLONG_MAX;
    zmax = LLONG_MIN;
    if (h00 != LLONG_MIN) {
        zmin = h00;
        zmax = h00;
    }
    if (h10 != LLONG_MIN) {
        if (h10 < zmin)
            zmin = h10;
        if (h10 > zmax)
            zmax = h10;
    }
    if (h01 != LLONG_MIN) {
        if (h01 < zmin)
            zmin = h01;
        if (h01 > zmax)
            zmax = h01;
    }
    if (h11 != LLONG_MIN) {
        if (h11 < zmin)
            zmin = h11;
        if (h11 > zmax)
            zmax = h11;
    }
    if (x == g->x0 || y == g->y0) {
        long long floor_z = (long long)g->z0 * TILE_MM;

        if (floor_z < zmin)
            zmin = floor_z;
        if (zmax == LLONG_MIN)
            zmax = floor_z;
    }
    if (zmin == LLONG_MAX)
        return 0;

    xs[0] = x0;
    ys[0] = y0;
    xs[1] = x0 + TILE_MM;
    ys[1] = y0;
    xs[2] = x0;
    ys[2] = y0 + TILE_MM;
    xs[3] = x0 + TILE_MM;
    ys[3] = y0 + TILE_MM;
    ymin = LLONG_MAX;
    ymax = LLONG_MIN;
    for (i = 0; i < 4; i++) {
        p = plate_view_fx(v, f->w, f->h, xs[i], ys[i], zmin);
        if (p.y < ymin)
            ymin = p.y;
        if (p.y > ymax)
            ymax = p.y;
        p = plate_view_fx(v, f->w, f->h, xs[i], ys[i], zmax);
        if (p.y < ymin)
            ymin = p.y;
        if (p.y > ymax)
            ymax = p.y;
    }
    first = sdiv_ceil(ymin - SIGL_SUBPX / 2, SIGL_SUBPX);
    last = sdiv_floor(ymax - SIGL_SUBPX / 2, SIGL_SUBPX);
    if (last < -v->tile || first > f->h - 1 + v->tile)
        return 0;
    return 1;
}

/* Let go of everything plate_draw made for one frame. */
static void draw_free(painter *t, items *s, shade_set *ss)
{
    free((void *)t->col_ao_mm);
    free((void *)t->corner_mm);
    free((void *)t->bed_cor_mm);
    free(s->list);
    free(ss->poly);
    free(ss->next);
    free(ss->head);
}

int plate_draw(const hamlet_plate *p, const plate_view *v, sigl_canvas *f)
{
    const hamlet_tab_world *wd = hamlet_tab_world_get();
    const hamlet_ground *g;
    painter t;
    items s;
    shade_set ss;
    int x, y, k, next = 0, dim = 0;
    long turn = 0;

    if (p == NULL || v == NULL || f == NULL || wd == NULL ||
        hamlet_tab_mark_count() == 0 || !tile_ok(v->tile) ||
        p->ground.top == NULL) {
        errno = EINVAL;
        return -1;
    }
    g = &p->ground;
    memset(&t, 0, sizeof t);
    t.p = p;
    t.v = v;
    t.f = f;
    t.sea = wd->sea;
    for (k = 0; k < HAMLET_TAB_KINDS; k++)
        t.ground[k] = hamlet_tab_mark_of(HAMLET_MARK_GROUND,
                                         wd->kind_material[k]);
    t.stock = hamlet_tab_mark_of(HAMLET_MARK_STOCK, -1);
    for (k = 0; k < hamlet_tab_mark_count(); k++) {
        const hamlet_mark *mk = hamlet_tab_mark(k);

        if (mk == NULL)
            continue;
        if (mk->of == HAMLET_MARK_NODE_BARE && t.decal_tuft == NULL) {
            const hamlet_node_kind *nk = hamlet_tab_node(mk->ref);

            if (nk != NULL && nk->bears > 0)
                t.decal_tuft = mk;
        } else if (mk->of == HAMLET_MARK_NODE_FULL &&
                   t.decal_pebble_dark == NULL &&
                   mk->shape == HAMLET_SHAPE_RECT) {
            const hamlet_node_kind *nk = hamlet_tab_node(mk->ref);

            if (nk != NULL && nk->piece >= 0 && nk->bears <= 0)
                t.decal_pebble_dark = mk;
        }
    }
    {
        size_t ncol = (size_t)g->nx * (size_t)g->ny;
        size_t ncor = (size_t)(g->nx + 1) * (size_t)(g->ny + 1);
        long long *col_raw = malloc(ncol * sizeof *col_raw);
        long long *col_ao = malloc(ncol * sizeof *col_ao);
        long long *cor = malloc(ncor * sizeof *cor);
        long long *bcor = malloc(ncor * sizeof *bcor);
        long long *bed = malloc(ncol * sizeof *bed);
        unsigned char *dry = malloc(ncol * sizeof *dry);
        long long sea_mm = (long long)(t.sea + 1) * TILE_MM;
        int cy, cx;

        if (col_raw == NULL || col_ao == NULL || cor == NULL ||
            bcor == NULL || bed == NULL || dry == NULL) {
            free(col_raw);
            free(col_ao);
            free(cor);
            free(bcor);
            free(bed);
            free(dry);
            errno = ENOMEM;
            return -1;
        }
        for (y = g->y0; y < g->y0 + g->ny; y++) {
            for (x = g->x0; x < g->x0 + g->nx; x++) {
                size_t idx = (size_t)(y - g->y0) * (size_t)g->nx +
                             (size_t)(x - g->x0);
                long long h = hamlet_plate_column_mm(p, x, y);
                int is_dry = hamlet_ground_dry(g, x, y);

                dry[idx] = (unsigned char)(is_dry ? 1 : 0);
                col_raw[idx] = h;
                /* The solid under a sea column, never above the sea. With
                 * no matter grid the column's solid is the land's top. */
                if (is_dry) {
                    bed[idx] = LLONG_MIN;
                } else {
                    long long b = p->matter.tile != NULL
                                      ? h
                                      : (long long)(hamlet_ground_top(g, x, y) + 1) *
                                            TILE_MM;

                    bed[idx] = (b == LLONG_MIN || b > sea_mm) ? sea_mm : b;
                }
                col_ao[idx] = (!is_dry && h != LLONG_MIN && h < sea_mm)
                                  ? sea_mm
                                  : h;
            }
        }
        for (cy = g->y0; cy <= g->y0 + g->ny; cy++) {
            for (cx = g->x0; cx <= g->x0 + g->nx; cx++) {
                static const int off[4][2] = {
                    { -1, -1 }, { 0, -1 }, { -1, 0 }, { 0, 0 }
                };
                int i, land_n = 0, wet = 0, bed_n = 0;
                long long sum = 0, bsum = 0;
                size_t cidx = (size_t)(cy - g->y0) * (size_t)(g->nx + 1) +
                              (size_t)(cx - g->x0);

                for (i = 0; i < 4; i++) {
                    int nx = cx + off[i][0], ny = cy + off[i][1];
                    size_t idx;
                    long long h;

                    if (!hamlet_ground_has(g, nx, ny))
                        continue;
                    idx = (size_t)(ny - g->y0) * (size_t)g->nx +
                          (size_t)(nx - g->x0);
                    if (!dry[idx]) {
                        wet = 1;
                        bsum += bed[idx];
                        bed_n++;
                        continue;
                    }
                    h = col_raw[idx];
                    if (h == LLONG_MIN)
                        continue;
                    sum += h;
                    land_n++;
                }
                if (land_n == 0)
                    cor[cidx] = wet ? sea_mm : LLONG_MIN;
                else if (wet)
                    cor[cidx] = sea_mm;
                else
                    cor[cidx] = sum / land_n;
                /* A corner of the sea bed meets the land at the shore, at
                 * sea level; wholly under water it is the mean of the beds. */
                if (land_n > 0 && wet)
                    bcor[cidx] = sea_mm;
                else if (bed_n > 0 && land_n == 0)
                    bcor[cidx] = bsum / bed_n;
                else
                    bcor[cidx] = LLONG_MIN;
            }
        }
        free(col_raw);
        free(dry);
        free(bed);
        t.col_ao_mm = col_ao;
        t.corner_mm = cor;
        t.bed_cor_mm = bcor;
    }
    memset(&s, 0, sizeof s);
    memset(&ss, 0, sizeof ss);
    ss.ntile = g->nx * g->ny;
    ss.head = malloc((size_t)ss.ntile * sizeof *ss.head);
    if (ss.head == NULL) {
        draw_free(&t, &s, &ss);
        errno = ENOMEM;
        return -1;
    }
    for (k = 0; k < ss.ntile; k++)
        ss.head[k] = -1;
    t.sh = &ss;
    t.dim = &dim;
    gather(&s, p, v);
    if (!s.failed)
        spawn_decals(&s, &t);
    if (!s.failed)
        spawn_shadows(&s, &ss, &t);
    if (s.failed || ss.failed) {
        draw_free(&t, &s, &ss);
        errno = ENOMEM;
        return -1;
    }
    if (s.n > 1)
        qsort(s.list, (size_t)s.n, sizeof *s.list, by_turn);
    sigl_fill(f, PAPER);
    for (y = g->y0 + g->ny - 1; y >= g->y0; y--) {
        for (x = g->x0 + g->nx - 1; x >= g->x0; x--, turn++) {
            /* A column wholly off the canvas, in x or in y, is left
             * out, with nothing on it lost: what stands on it is no
             * wider than it, and is still drawn in the item pass. */
            if (column_may_show(&t, x, y))
                column(&t, x, y);
            for (; next < s.n && s.list[next].turn == turn; next++)
                draw_item(&t, &s.list[next]);
        }
    }
    draw_free(&t, &s, &ss);
    return 0;
}

int plate_draw_palette(sigl_palette *pal)
{
    int i, light;

    sigl_palette_init(pal);
    if (sigl_palette_add(pal, PAPER) < 0)
        return -1;
    for (i = 0; i < hamlet_tab_mark_count(); i++) {
        unsigned long fill = hamlet_tab_mark(i)->fill;

#ifdef HAMLET_TRI_GRAD
        if (sigl_palette_add(pal, lit(fill, LIGHT_SHADE)) < 0)
            return -1;
#endif
        /* The ramp, and below it the shadowed steps (a sample in a
         * shadow is lit LIGHT_DIM_DROP lower, down to LIGHT_DIM_MIN). */
        for (light = LIGHT_DIM_MIN; light <= 100; light += LIGHT_STEP) {
            if (sigl_palette_add(pal, lit(fill, light)) < 0)
                return -1;
        }
    }
    /* World-space Bayer dither assigns each mixed sample to one of its
     * two constituent materials' own light ramps, so no two-material RGB
     * blends are needed in the palette (188 colours total, 68 free). */
    return 0;
}
