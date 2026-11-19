/*
 * hamlet_ground.c -- the plate's ground (request E1-01, design C.1 to
 * C.4).
 * Provides: what hamlet_ground.h declares. The land's height is smooth
 * noise: a draw at each point of a lattice world: land.reach tiles
 * apart, and between four points a blend whose weights ease in and
 * out, all in whole numbers. It is athanor's fill (its world sheet,
 * IV) at a metre and through hamlet's own roll.
 * Assumptions: ISO C99; the tables are loaded; athanor's chunk.c is
 * built with NDEBUG, so every argument it would assert is checked
 * here first.
 */

/* Local Headers */
#include "hamlet_ground.h"
#include "hamlet_roll.h"

/* Standard Headers */
#include <errno.h>
#include <stdlib.h>
#include <string.h>

enum {
    ONE = 65536                 /* a weight of one, and the draws' range */
};

/* Floor division: the same for a place below zero. */
static int fdiv(int a, int b)
{
    int q = a / b;

    return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
}

/* A weight from 0 to ONE that eases in and out across a lattice
 * cell: 3t^2 - 2t^3, with t = at / reach. */
static int64_t ease(int at, int reach)
{
    int64_t t = at, r = reach;

    return ONE * (3 * t * t * r - 2 * t * t * t) / (r * r * r);
}

static int64_t draw(uint32_t seed, int lx, int ly)
{
    return (int64_t)hamlet_roll_at(seed, 0, lx, ly, 0, HAMLET_WHY_LAND, NULL,
                                   ONE);
}

int hamlet_land_height(uint32_t seed, int x, int y)
{
    const hamlet_tab_world *w = hamlet_tab_world_get();
    int lx, ly, tx, ty;
    int64_t a, b, c, d, sx, sy, low, high, v;

    if (w == NULL)
        return 0;
    lx = fdiv(x, w->reach);
    ly = fdiv(y, w->reach);
    tx = x - lx * w->reach;
    ty = y - ly * w->reach;
    a = draw(seed, lx, ly);
    b = draw(seed, lx + 1, ly);
    c = draw(seed, lx, ly + 1);
    d = draw(seed, lx + 1, ly + 1);
    sx = ease(tx, w->reach);
    sy = ease(ty, w->reach);
    low = a * (ONE - sx) + b * sx;          /* under ONE * ONE */
    high = c * (ONE - sx) + d * sx;
    v = (low * (ONE - sy) + high * sy) >> 32;       /* 0 to ONE - 1 */
    return (int)((v * (w->relief + 1)) >> 16);
}

int hamlet_land_kind(int h, int z)
{
    const hamlet_tab_world *w = hamlet_tab_world_get();

    if (w == NULL)
        return CHUNK_AIR;
    if (z > h)
        return z <= w->sea ? CHUNK_WATER : CHUNK_AIR;
    if (z > h - w->soil)
        return h <= w->sea ? CHUNK_SAND : CHUNK_DIRT;
    return CHUNK_STONE;
}

/* A board's tile at height z: its top is at 0, with the land's soil
 * of dirt over stone, and air above. */
static int flat_kind(int z)
{
    const hamlet_tab_world *w = hamlet_tab_world_get();

    if (z > 0)
        return CHUNK_AIR;
    return (w != NULL && z > -w->soil) ? CHUNK_DIRT : CHUNK_STONE;
}

/* Fills a chunk tile by tile from a rule that gives each tile's kind. */
static int fill_tiles(chunk *out, int32_t cx, int32_t cy, int32_t cz,
                      int edge, const int *h, int flat)
{
    int i, j, k, a, b, c;
    int zlo = cz * edge;

    chunk_init(out, cx, cy, cz, CHUNK_AIR);
    if (chunk_expand(out) != 0)
        return -1;
    for (k = 0; k < edge; k++) {
        for (j = 0; j < edge; j++) {
            for (i = 0; i < edge; i++) {
                int z = zlo + k;
                unsigned char kind = (unsigned char)
                    (flat ? flat_kind(z)
                          : hamlet_land_kind(h[j * edge + i], z));

                /* The tile's 64 cells, all one kind (WORLD-9). */
                for (c = 0; c < HAMLET_CELLS_PER_TILE; c++) {
                    for (b = 0; b < HAMLET_CELLS_PER_TILE; b++) {
                        for (a = 0; a < HAMLET_CELLS_PER_TILE; a++)
                            out->cell[(i * HAMLET_CELLS_PER_TILE + a) +
                                      CHUNK_EDGE *
                                      ((j * HAMLET_CELLS_PER_TILE + b) +
                                       CHUNK_EDGE *
                                       (k * HAMLET_CELLS_PER_TILE + c))] = kind;
                    }
                }
            }
        }
    }
    chunk_collapse(out);
    return 0;
}

int hamlet_ground_gen(chunk *out, unsigned long long seed, int32_t cx,
                      int32_t cy, int32_t cz)
{
    const hamlet_tab_world *w = hamlet_tab_world_get();
    int edge, i, j;
    int h[(CHUNK_EDGE / HAMLET_CELLS_PER_TILE) *
          (CHUNK_EDGE / HAMLET_CELLS_PER_TILE)];
    int hmin = 127, hmax = -1, zlo, zhi;

    if (w == NULL) {
        errno = EINVAL;
        return -1;
    }
    edge = w->chunk_edge;       /* CHUNK_EDGE / 4: the loader checked */
    zlo = cz * edge;
    zhi = zlo + edge - 1;
    for (j = 0; j < edge; j++) {
        for (i = 0; i < edge; i++) {
            int v = hamlet_land_height((uint32_t)seed, cx * edge + i,
                                       cy * edge + j);

            h[j * edge + i] = v;
            if (v < hmin)
                hmin = v;
            if (v > hmax)
                hmax = v;
        }
    }
    /* All stone below every column's soil; all air above the highest
     * ground and the sea. Then nothing need be written. */
    if (zhi <= hmin - w->soil) {
        chunk_init(out, cx, cy, cz, CHUNK_STONE);
        return 0;
    }
    if (zlo > hmax && zlo > w->sea) {
        chunk_init(out, cx, cy, cz, CHUNK_AIR);
        return 0;
    }
    return fill_tiles(out, cx, cy, cz, edge, h, 0);
}

/* A board's generator: the same at every seed and in every column. */
static int flat_gen(chunk *out, unsigned long long seed, int32_t cx,
                    int32_t cy, int32_t cz)
{
    const hamlet_tab_world *w = hamlet_tab_world_get();

    (void)seed;
    if (w == NULL) {
        errno = EINVAL;
        return -1;
    }
    return fill_tiles(out, cx, cy, cz, w->chunk_edge, NULL, 1);
}

int hamlet_ground_open(hamlet_ground *g, uint32_t seed, int east, int north,
                       int up)
{
    const hamlet_tab_world *w = hamlet_tab_world_get();
    int x, y;

    memset(g, 0, sizeof *g);
    if (w == NULL || east < 1 || north < 1 || up < 2 || up % 2 != 0 ||
        east > 1024 || north > 1024 || up > 64)
        return -1;
    if (chunk_box_new(&g->box, seed, hamlet_ground_gen, -(east / 2),
                      -(north / 2), -(up / 2), east, north, up) != 0)
        return -1;
    g->seed = seed;
    g->x0 = -(east / 2) * w->chunk_edge;
    g->y0 = -(north / 2) * w->chunk_edge;
    g->z0 = -(up / 2) * w->chunk_edge;
    g->nx = east * w->chunk_edge;
    g->ny = north * w->chunk_edge;
    g->nz = up * w->chunk_edge;
    g->top = malloc((size_t)g->nx * (size_t)g->ny);
    if (g->top == NULL) {
        hamlet_ground_close(g);
        return -1;
    }
    for (y = 0; y < g->ny; y++) {
        for (x = 0; x < g->nx; x++)
            g->top[y * g->nx + x] =
                (signed char)hamlet_land_height(seed, g->x0 + x, g->y0 + y);
    }
    return 0;
}

int hamlet_ground_flat(hamlet_ground *g, int w, int h)
{
    const hamlet_tab_world *t = hamlet_tab_world_get();
    int edge;

    memset(g, 0, sizeof *g);
    if (t == NULL || w < 1 || h < 1 || w > 1024 || h > 1024)
        return -1;
    edge = t->chunk_edge;
    /* One chunk below the ground's top and one from it up. */
    if (chunk_box_new(&g->box, 0, flat_gen, 0, 0, -1, (w + edge - 1) / edge,
                      (h + edge - 1) / edge, 2) != 0)
        return -1;
    g->flat = 1;
    g->x0 = 0;
    g->y0 = 0;
    g->z0 = -edge;
    g->nx = w;
    g->ny = h;
    g->nz = 2 * edge;
    g->top = calloc((size_t)w * (size_t)h, 1);
    if (g->top == NULL) {
        hamlet_ground_close(g);
        return -1;
    }
    return 0;
}

void hamlet_ground_close(hamlet_ground *g)
{
    if (g->box.slot != NULL)
        chunk_box_free(&g->box);
    free(g->top);
    memset(g, 0, sizeof *g);
}

int hamlet_ground_has(const hamlet_ground *g, int x, int y)
{
    return g->top != NULL && x >= g->x0 && x < g->x0 + g->nx &&
           y >= g->y0 && y < g->y0 + g->ny;
}

int hamlet_ground_top(const hamlet_ground *g, int x, int y)
{
    if (!hamlet_ground_has(g, x, y))
        return -1;
    return g->top[(y - g->y0) * g->nx + (x - g->x0)];
}

int hamlet_ground_kind(const hamlet_ground *g, int x, int y, int z)
{
    int h = hamlet_ground_top(g, x, y);

    if (h < 0 || z < g->z0 || z >= g->z0 + g->nz)
        return -1;
    return g->flat ? flat_kind(z) : hamlet_land_kind(h, z);
}

int hamlet_ground_dry(const hamlet_ground *g, int x, int y)
{
    int h = hamlet_ground_top(g, x, y);

    return h >= 0 && hamlet_ground_kind(g, x, y, h + 1) == CHUNK_AIR;
}

int hamlet_ground_face(const hamlet_ground *g, int x, int y)
{
    int h = hamlet_ground_top(g, x, y);

    if (h < 0)
        return -1;
    return hamlet_ground_kind(g, x, y, h + 1) == CHUNK_WATER
               ? CHUNK_WATER : hamlet_ground_kind(g, x, y, h);
}

int hamlet_ground_cells(hamlet_ground *g, int x, int y, int z,
                        int count[HAMLET_TAB_KINDS])
{
    int a, b, c, k;

    for (k = 0; k < HAMLET_TAB_KINDS; k++)
        count[k] = 0;
    if (!hamlet_ground_has(g, x, y) || z < g->z0 || z >= g->z0 + g->nz)
        return -1;
    for (c = 0; c < HAMLET_CELLS_PER_TILE; c++) {
        for (b = 0; b < HAMLET_CELLS_PER_TILE; b++) {
            for (a = 0; a < HAMLET_CELLS_PER_TILE; a++) {
                int32_t ci = (int32_t)(x * HAMLET_CELLS_PER_TILE + a);
                int32_t cj = (int32_t)(y * HAMLET_CELLS_PER_TILE + b);
                int32_t ck = (int32_t)(z * HAMLET_CELLS_PER_TILE + c);

                if (chunk_box_chunk(&g->box, chunk_of_cell(ci),
                                    chunk_of_cell(cj),
                                    chunk_of_cell(ck)) == NULL)
                    return -1;
                k = chunk_box_get(&g->box, ci, cj, ck);
                if (k < 0 || k >= HAMLET_TAB_KINDS)
                    return -1;
                count[k]++;
            }
        }
    }
    return 0;
}
