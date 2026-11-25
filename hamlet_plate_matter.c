/*
 * hamlet_plate_matter.c -- the plate's matter grid and its surface
 * (request H2). Per-material counts, neighbour-update falls, and the
 * height a view reads. athanor's chunks are not written. ISO C99,
 * integer math only.
 */

/* Local Headers */
#include "hamlet_defs.h"
#include "hamlet_plate_in.h"

/* Standard Headers */
#include <limits.h>
#include <stdint.h>

enum { TILE_MM = 1000 };

static uint32_t plate_density(uint16_t mat)
{
    int d = hamlet_defs_material_density((int)mat);

    if (d <= 0)
        return 1;
    return (uint32_t)d * 1000u / (uint32_t)HAMLET_TILE_UNITS;
}

static int water_mat(void)
{
    const hamlet_tab_world *wd = hamlet_tab_world_get();

    if (wd == NULL)
        return 0;
    return wd->kind_material[CHUNK_WATER];
}

static unsigned solid_used(const hamlet_fill *f)
{
    unsigned w, water;

    if (f == NULL)
        return 0;
    water = (unsigned)water_mat();
    w = water != 0 ? hamlet_fill_count(f, (uint16_t)water) : 0;
    return f->used > w ? f->used - w : 0;
}

int hamlet_pl_matter_open(hamlet_plate *p)
{
    const hamlet_ground *g = &p->ground;
    const hamlet_tab_world *wd = hamlet_tab_world_get();
    int x, y, z, kind, mat;
    hamlet_fill *f;

    hamlet_mgrid_free(&p->matter);
    if (g->top == NULL || wd == NULL || g->nx < 1 || g->ny < 1 || g->nz < 1)
        return -1;
    if (hamlet_mgrid_init_at(&p->matter, (unsigned)g->nx, (unsigned)g->ny,
                            (unsigned)g->nz, g->x0, g->y0, g->z0,
                            plate_density) != 0)
        return -1;
    for (z = g->z0; z < g->z0 + g->nz; z++) {
        for (y = g->y0; y < g->y0 + g->ny; y++) {
            for (x = g->x0; x < g->x0 + g->nx; x++) {
                kind = hamlet_ground_kind(g, x, y, z);
                if (kind <= CHUNK_AIR || kind >= CHUNK_KINDS)
                    continue;
                mat = wd->kind_material[kind];
                if (mat <= 0)
                    continue;
                f = hamlet_mgrid_at(&p->matter, x, y, z);
                if (f == NULL || hamlet_fill_add(f, (uint16_t)mat, 64) != 0) {
                    hamlet_mgrid_free(&p->matter);
                    return -1;
                }
            }
        }
    }
    return 0;
}

void hamlet_pl_matter_close(hamlet_plate *p)
{
    hamlet_mgrid_free(&p->matter);
}

const hamlet_fill *hamlet_plate_fill(const hamlet_plate *p, int x, int y,
                                     int z)
{
    if (p == NULL)
        return NULL;
    return hamlet_mgrid_look(&p->matter, x, y, z);
}

int hamlet_plate_fill_add(hamlet_plate *p, int x, int y, int z, uint16_t mat,
                          unsigned n)
{
    hamlet_fill *f;

    if (p == NULL)
        return -1;
    f = hamlet_mgrid_at(&p->matter, x, y, z);
    if (f == NULL)
        return -1;
    if (hamlet_fill_add(f, mat, n) != 0)
        return -1;
    hamlet_mgrid_touch(&p->matter, x, y, z);
    return 0;
}

int hamlet_plate_fill_sub(hamlet_plate *p, int x, int y, int z, uint16_t mat,
                          unsigned n)
{
    hamlet_fill *f;

    if (p == NULL)
        return -1;
    f = hamlet_mgrid_at(&p->matter, x, y, z);
    if (f == NULL)
        return -1;
    if (hamlet_fill_sub(f, mat, n) != 0)
        return -1;
    hamlet_mgrid_touch(&p->matter, x, y, z);
    return 0;
}

static void drop_things(hamlet_plate *p)
{
    int i;
    long long sit, at;

    for (i = 0; i < p->nthing; i++) {
        hamlet_thing *t = &p->thing[i];

        if (t->id == 0 || t->holder != 0)
            continue;
        sit = hamlet_plate_column_mm(p, t->x, t->y);
        if (sit == LLONG_MIN)
            continue;
        at = (long long)t->z * TILE_MM;
        if (at <= sit)
            continue;
        t->z = (int)(sit / TILE_MM);
    }
}

unsigned hamlet_plate_settle(hamlet_plate *p)
{
    unsigned moved;

    if (p == NULL)
        return 0;
    moved = hamlet_mgrid_settle(&p->matter);
    drop_things(p);
    return moved;
}

long long hamlet_plate_column_mm(const hamlet_plate *p, int x, int y)
{
    const hamlet_ground *g;
    const hamlet_fill *f;
    int z;
    long long h;

    if (p == NULL)
        return LLONG_MIN;
    g = &p->ground;
    if (!hamlet_ground_has(g, x, y))
        return LLONG_MIN;
    if (p->matter.tile == NULL) {
        if (!hamlet_ground_dry(g, x, y)) {
            const hamlet_tab_world *wd = hamlet_tab_world_get();

            return wd == NULL ? LLONG_MIN
                              : (long long)(wd->sea + 1) * TILE_MM;
        }
        return (long long)(hamlet_ground_top(g, x, y) + 1) * TILE_MM;
    }
    h = (long long)g->z0 * TILE_MM;
    for (z = g->z0; z < g->z0 + g->nz; z++) {
        f = hamlet_mgrid_look(&p->matter, x, y, z);
        h += (long long)solid_used(f) * TILE_MM / HAMLET_TILE_UNITS;
    }
    return h;
}

long long hamlet_plate_corner_mm(const hamlet_plate *p, int cx, int cy)
{
    const hamlet_ground *g;
    const hamlet_tab_world *wd;
    int i, land_n = 0, wet = 0;
    long long sum = 0, sea, h;
    static const int off[4][2] = { { -1, -1 }, { 0, -1 }, { -1, 0 }, { 0, 0 } };

    if (p == NULL)
        return LLONG_MIN;
    g = &p->ground;
    wd = hamlet_tab_world_get();
    sea = wd == NULL ? 0 : (long long)(wd->sea + 1) * TILE_MM;
    for (i = 0; i < 4; i++) {
        int x = cx + off[i][0], y = cy + off[i][1];

        if (!hamlet_ground_has(g, x, y))
            continue;
        if (!hamlet_ground_dry(g, x, y)) {
            wet = 1;
            continue;
        }
        h = hamlet_plate_column_mm(p, x, y);
        if (h == LLONG_MIN)
            continue;
        sum += h;
        land_n++;
    }
    if (land_n == 0)
        return wet ? sea : LLONG_MIN;
    if (wet)
        return sea;
    return sum / land_n;
}

long long hamlet_plate_surface_mm(const hamlet_plate *p, long long x,
                                  long long y)
{
    int tx, ty;
    long long fx, fy, h00, h10, h01, h11, h0, h1;

    if (p == NULL)
        return LLONG_MIN;
    /* Floor division for negative coordinates. */
    tx = (int)(x >= 0 ? x / TILE_MM : -((-x + TILE_MM - 1) / TILE_MM));
    ty = (int)(y >= 0 ? y / TILE_MM : -((-y + TILE_MM - 1) / TILE_MM));
    fx = x - (long long)tx * TILE_MM;
    fy = y - (long long)ty * TILE_MM;
    if (fx < 0)
        fx = 0;
    if (fy < 0)
        fy = 0;
    if (fx > TILE_MM)
        fx = TILE_MM;
    if (fy > TILE_MM)
        fy = TILE_MM;
    h00 = hamlet_plate_corner_mm(p, tx, ty);
    h10 = hamlet_plate_corner_mm(p, tx + 1, ty);
    h01 = hamlet_plate_corner_mm(p, tx, ty + 1);
    h11 = hamlet_plate_corner_mm(p, tx + 1, ty + 1);
    if (h00 == LLONG_MIN || h10 == LLONG_MIN || h01 == LLONG_MIN ||
        h11 == LLONG_MIN)
        return hamlet_plate_column_mm(p, tx, ty);
    h0 = h00 + (h10 - h00) * fx / TILE_MM;
    h1 = h01 + (h11 - h01) * fx / TILE_MM;
    return h0 + (h1 - h0) * fy / TILE_MM;
}
