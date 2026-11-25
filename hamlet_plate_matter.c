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


/* 1 if this material is a solid land constituent we may mix (not
 * water, not air). */
static int solid_mat(int mat, int water)
{
    return mat > 0 && mat != water;
}

/* Convert n units of src to dst in a full tile, one for one. 0 ok. */
static int convert_n(hamlet_fill *f, uint16_t src, uint16_t dst, unsigned n)
{
    unsigned have;

    if (f == NULL || src == 0 || dst == 0 || src == dst || n == 0)
        return 0;
    have = hamlet_fill_count(f, src);
    if (n > have)
        n = have;
    if (n == 0)
        return 0;
    return hamlet_fill_convert(f, src, dst, n, n, 0);
}

/* Mixed tiles at strata boundaries: a neighbour of a different solid
 * (dirt against stone is gravel) shares a seeded count, with no new
 * block type. Total units in the tile stay 64. */
static int matter_strata(hamlet_plate *p)
{
    const hamlet_mgrid *g = &p->matter;
    int water = water_mat();
    int32_t x, y, z;
    static const int dx[6] = { 1, -1, 0, 0, 0, 0 };
    static const int dy[6] = { 0, 0, 1, -1, 0, 0 };
    static const int dz[6] = { 0, 0, 0, 0, 1, -1 };

    for (z = g->z0; z < g->z0 + (int)g->h; z++) {
        for (y = g->y0; y < g->y0 + (int)g->d; y++) {
            for (x = g->x0; x < g->x0 + (int)g->w; x++) {
                hamlet_fill *f = hamlet_mgrid_at(&p->matter, x, y, z);
                uint16_t own;
                int i, n_nb = 0;
                int nb_mat[6];
                unsigned mix;

                if (f == NULL || f->used == 0 || f->nmat != 1)
                    continue;
                own = f->slot[0].mat;
                if (!solid_mat((int)own, water))
                    continue;
                for (i = 0; i < 6; i++) {
                    const hamlet_fill *nb = hamlet_mgrid_look(&p->matter,
                        x + dx[i], y + dy[i], z + dz[i]);
                    uint16_t m;

                    if (nb == NULL || nb->used == 0 || nb->nmat < 1)
                        continue;
                    m = nb->slot[0].mat;
                    if (!solid_mat((int)m, water) || m == own)
                        continue;
                    nb_mat[n_nb++] = (int)m;
                }
                if (n_nb == 0)
                    continue;
                /* 8..24 units, not a book figure. */
                mix = 8u + (unsigned)hamlet_roll_at(p->seed, 0, x, y, z,
                                                    1, "strata", 17);
                if (mix > (unsigned)f->used)
                    mix = (unsigned)f->used;
                /* Share the mix across distinct neighbour materials. */
                {
                    unsigned left = mix, k, share;

                    for (k = 0; k < (unsigned)n_nb && left > 0; k++) {
                        share = left / (unsigned)(n_nb - (int)k);
                        if (share == 0)
                            share = 1;
                        if (convert_n(f, own, (uint16_t)nb_mat[k],
                                      share) != 0)
                            return -1;
                        if (share > left)
                            share = left;
                        left -= share;
                    }
                }
            }
        }
    }
    return 0;
}

/* Deposit up to n units of a vein material, taking them from stone
 * (or, for roots, from dirt) in this tile. The used count is unchanged. */
static int deposit_ore(hamlet_plate *p, int x, int y, int z, unsigned n,
                       int stone, int ore)
{
    hamlet_fill *f;

    if (n == 0 || stone <= 0 || ore <= 0)
        return 0;
    f = hamlet_mgrid_at(&p->matter, x, y, z);
    if (f == NULL)
        return 0;
    if (convert_n(f, (uint16_t)stone, (uint16_t)ore, n) != 0)
        return -1;
    if (!p->mine_stale)
        hamlet_pl_mine_refresh(p, x, y);
    return 0;
}

/* Seeded veins through stone. Ends taper; some steps branch into
 * short spurs of mixed tiles. Parameters are not book figures. */
static int vein_walk(hamlet_plate *p, int x, int y, int z, int dir,
                     int len, int branch, int stone, int ore, uint32_t tag)
{
    static const int hx[4] = { 1, 0, -1, 0 };
    static const int hy[4] = { 0, 1, 0, -1 };
    int step;

    for (step = 0; step < len; step++) {
        unsigned core, taper;
        const hamlet_fill *f;
        int turn, nx, ny, nz, k, ok = 0;

        f = hamlet_mgrid_look(&p->matter, x, y, z);
        if (f == NULL || hamlet_fill_count(f, (uint16_t)stone) == 0)
            break;
        /* Full in the middle, tapering over the last third. */
        taper = (unsigned)(len - step) * 56u / (unsigned)(len > 0 ? len : 1);
        if (taper < 8)
            taper = 8;
        if (taper > 56)
            taper = 56;
        core = taper;
        if (deposit_ore(p, x, y, z, core, stone, ore) != 0)
            return -1;
        if (branch && step > 2 && step < len - 2 &&
            hamlet_roll_at(p->seed, 0, x, y, z, tag, "spur", 100) < 18) {
            int sdir = (dir + (hamlet_roll_at(p->seed, 0, x, y, z, tag,
                                             "spur-dir", 2) == 0
                               ? 1 : 3)) & 3;
            int slen = 3 + (int)hamlet_roll_at(p->seed, 0, x, y, z, tag,
                                              "spur-len", 6);

            if (vein_walk(p, x + hx[sdir], y + hy[sdir], z, sdir, slen,
                          0, stone, ore, tag + 17) != 0)
                return -1;
        }
        /* Prefer the heading; otherwise any stone neighbour. */
        for (k = 0; k < 5 && !ok; k++) {
            int d = dir, dz = 0;

            if (k == 0)
                turn = (int)hamlet_roll_at(p->seed, 0, x, y, z, tag,
                                           "turn", 8);
            else
                turn = k;
            if (turn >= 5 && turn <= 6)
                d = (dir + (turn == 5 ? 1 : 3)) & 3;
            else if (turn == 7)
                dz = hamlet_roll_at(p->seed, 0, x, y, z, tag, "up", 2)
                         ? 1 : -1;
            nx = x + hx[d];
            ny = y + hy[d];
            nz = z + dz;
            f = hamlet_mgrid_look(&p->matter, nx, ny, nz);
            if (f != NULL && hamlet_fill_count(f, (uint16_t)stone) > 0) {
                x = nx;
                y = ny;
                z = nz;
                dir = d;
                ok = 1;
            }
        }
        if (!ok)
            break;
    }
    return 0;
}

static int matter_veins(hamlet_plate *p)
{
    const hamlet_mgrid *g = &p->matter;
    int stone = pl_rock_mat();
    unsigned nvein, v, attempt, nore;
    int x, y, z, dir, len, ore;

    nore = (unsigned)pl_nvein_ore();
    if (stone < 0 || nore == 0 || g->tile == NULL)
        return 0;
    /* Two to four veins. Not a book figure. */
    nvein = 2u + (unsigned)hamlet_roll_at(p->seed, 0, 0, 0, 0, 2,
                                          "vein-n", 3);
    for (v = 0; v < nvein; v++) {
        ore = pl_vein_ore_at((int)hamlet_roll_at(p->seed, 0, (int32_t)v,
                                                 0, 0, 9, "vein-ore", nore));
        if (ore < 0)
            continue;
        int found = 0;

        for (attempt = 0; attempt < 64 && !found; attempt++) {
            const hamlet_fill *f;

            x = g->x0 + (int)hamlet_roll_at(p->seed, 0, (int32_t)v,
                                            (int32_t)attempt, 0, 3,
                                            "vein-x", g->w);
            y = g->y0 + (int)hamlet_roll_at(p->seed, 0, (int32_t)v,
                                            (int32_t)attempt, 0, 4,
                                            "vein-y", g->d);
            z = g->z0 + (int)hamlet_roll_at(p->seed, 0, (int32_t)v,
                                            (int32_t)attempt, 0, 5,
                                            "vein-z", g->h);
            f = hamlet_mgrid_look(&p->matter, x, y, z);
            if (f != NULL && hamlet_fill_count(f, (uint16_t)stone) >= 32)
                found = 1;
        }
        if (!found)
            continue;
        dir = (int)hamlet_roll_at(p->seed, 0, x, y, z, 6 + v, "vein-dir",
                                  4);
        len = 16 + (int)hamlet_roll_at(p->seed, 0, x, y, z, 7 + v,
                                       "vein-len", 32);
        if (vein_walk(p, x, y, z, dir, len, 1, stone, ore, 8 + v) != 0)
            return -1;
    }
    return 0;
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
    /* A hand-laid flat board keeps its land-rule fills, with no
     * strata mix or ore veins, so law tests are not a quarry. */
    if (!p->ground.flat &&
        (matter_strata(p) != 0 || matter_veins(p) != 0)) {
        hamlet_mgrid_free(&p->matter);
        return -1;
    }
    /* Roots under standing trees, even on a flat board: they convert
     * dirt, they do not add units. */
    if (hamlet_plate_place_roots(p) != 0) {
        hamlet_mgrid_free(&p->matter);
        return -1;
    }
    p->mine_stale = 1;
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
    if (!p->mine_stale)
        hamlet_pl_mine_refresh(p, x, y);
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
    if (!p->mine_stale)
        hamlet_pl_mine_refresh(p, x, y);
    return 0;
}

/* Lying goods stay in the tile above the ground's top (WORLD-8),
 * which is where unsound looks for them. A single mined unit lowers
 * column_mm by a fraction of a tile; snapping z to sit/TILE_MM would
 * put the stack a tile below the standing height. Ground.top is
 * updated when a later slice lets a pit take a whole tile. */
static void drop_things(hamlet_plate *p)
{
    int i, col;

    for (i = 0; i < p->nthing; i++) {
        hamlet_thing *t = &p->thing[i];

        if (t->id == 0 || t->holder != 0)
            continue;
        col = pl_col(p, t->x, t->y);
        if (col < 0)
            continue;
        t->z = pl_z(p, col);
    }
}

unsigned hamlet_plate_settle(hamlet_plate *p)
{
    unsigned moved, hn, i;

    if (p == NULL)
        return 0;
    hn = p->matter.harm_n;
    moved = hamlet_mgrid_settle(&p->matter);
    if (moved > 0 && !p->mine_stale) {
        if (p->matter.harm_n > hn) {
            for (i = hn; i < p->matter.harm_n; i++)
                hamlet_pl_mine_refresh(p, (int)p->matter.harm[i].x,
                                       (int)p->matter.harm[i].y);
        } else
            p->mine_stale = 1;
    }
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

/* Wood already in the ground in a column, in ml. */
static long long wood_ml_at(const hamlet_plate *p, int x, int y, int wood)
{
    long long ml = 0;
    int z, z1;
    const hamlet_mgrid *g = &p->matter;

    if (wood < 0 || g->tile == NULL)
        return 0;
    z1 = g->z0 + (int)g->h - 1;
    for (z = g->z0; z <= z1; z++) {
        const hamlet_fill *f = hamlet_mgrid_look(&p->matter, x, y, z);

        if (f != NULL)
            ml += (long long)hamlet_fill_count(f, (uint16_t)wood) *
                  (long long)HAMLET_ML_PER_PART;
    }
    return ml;
}

/* A tapering, branching vein of wood, converting dirt. */
static int root_walk(hamlet_plate *p, int x, int y, int z, int dir,
                     int len, int branch, int host, int wood, uint32_t tag,
                     unsigned *left)
{
    static const int hx[4] = { 1, 0, -1, 0 };
    static const int hy[4] = { 0, 1, 0, -1 };
    int step;

    if (host < 0 || wood < 0 || left == NULL || *left == 0)
        return 0;
    for (step = 0; step < len && *left > 0; step++) {
        unsigned core, taper;
        const hamlet_fill *f;
        int turn, nx, ny, nz, k, ok = 0;

        f = hamlet_mgrid_look(&p->matter, x, y, z);
        if (f == NULL || hamlet_fill_count(f, (uint16_t)host) == 0)
            break;
        taper = (unsigned)(len - step) * 56u / (unsigned)(len > 0 ? len : 1);
        if (taper < 8)
            taper = 8;
        if (taper > 56)
            taper = 56;
        core = taper;
        if (core > *left)
            core = *left;
        if (deposit_ore(p, x, y, z, core, host, wood) != 0)
            return -1;
        *left -= core;
        if (branch && step > 2 && step < len - 2 &&
            hamlet_roll_at(p->seed, 0, x, y, z, tag, "root-spur", 100) < 18) {
            int sdir = (dir + (hamlet_roll_at(p->seed, 0, x, y, z, tag,
                                             "root-spur-dir", 2) == 0
                               ? 1 : 3)) & 3;
            int slen = 3 + (int)hamlet_roll_at(p->seed, 0, x, y, z, tag,
                                              "root-spur-len", 6);

            if (root_walk(p, x + hx[sdir], y + hy[sdir], z, sdir, slen,
                          0, host, wood, tag + 17, left) != 0)
                return -1;
        }
        for (k = 0; k < 5 && !ok; k++) {
            int d = dir, dz = 0;

            if (k == 0)
                turn = (int)hamlet_roll_at(p->seed, 0, x, y, z, tag,
                                           "root-turn", 8);
            else
                turn = k;
            if (turn >= 5 && turn <= 6)
                d = (dir + (turn == 5 ? 1 : 3)) & 3;
            else if (turn == 7)
                dz = -1;
            nx = x + hx[d];
            ny = y + hy[d];
            nz = z + dz;
            f = hamlet_mgrid_look(&p->matter, nx, ny, nz);
            if (f != NULL && hamlet_fill_count(f, (uint16_t)host) > 0) {
                x = nx;
                y = ny;
                z = nz;
                dir = d;
                ok = 1;
            }
        }
        if (!ok)
            break;
    }
    return 0;
}

int hamlet_plate_place_roots(hamlet_plate *p)
{
    int wood, dirt, i, log_form, col, kind;
    const hamlet_form *lf;
    static const int dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
    static const int dy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };

    if (p == NULL || p->matter.tile == NULL)
        return 0;
    wood = pl_wood_mat();
    dirt = pl_soil_mat();
    log_form = pl_fell_piece();
    lf = hamlet_tab_form(log_form);
    if (wood < 0 || dirt < 0)
        return 0;
    for (i = 0; i < p->nsite; i++) {
        const hamlet_node_kind *k;
        long long grown, trunk, stump, roots, have, need;
        unsigned left;
        int x, y, z, dir, len, rec, k2;

        col = p->site_col[i];
        kind = p->site[col];
        k = hamlet_tab_node(kind);
        if (!pl_is_fell_kind(k))
            continue;
        rec = p->node_at != NULL ? p->node_at[col] : -1;
        if (rec >= 0 && !p->node[rec].standing)
            continue;
        grown = rec >= 0 ? (p->node[rec].grown - p->node[rec].taken)
                         : k->amount;
        pl_tree_split(grown, lf != NULL ? lf->ml : 62500,
                      (long)HAMLET_ML_PER_PART, &trunk, &stump, &roots);
        x = pl_x(p, col);
        y = pl_y(p, col);
        have = wood_ml_at(p, x, y, wood);
        for (k2 = 0; k2 < 8; k2++)
            have += wood_ml_at(p, x + dx[k2], y + dy[k2], wood);
        if (have >= roots)
            continue;
        need = roots - have;
        left = (unsigned)(need / (long long)HAMLET_ML_PER_PART);
        if (left == 0)
            continue;
        z = (p->ground.top != NULL) ? p->ground.top[col] - 1 : 0;
        dir = (int)hamlet_roll_at(p->seed, 0, x, y, z, 21, "root-dir", 4);
        len = 4 + (int)hamlet_roll_at(p->seed, 0, x, y, z, 22, "root-len", 8);
        if (root_walk(p, x, y, z, dir, len, 1, dirt, wood,
                      23u + (uint32_t)i, &left) != 0)
            return -1;
    }
    return 0;
}
