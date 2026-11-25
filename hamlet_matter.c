/*
 * hamlet_matter.c -- tile fill, neighbour-update falls, item stacks.
 * Provides the functions in hamlet_matter.h. ISO C99, integer math
 * only; no libm. Layout draws use hamlet_roll_at.
 */

/* Local Headers */
#include "hamlet_matter.h"
#include "hamlet_roll.h"

/* Standard Headers */
#include <stdlib.h>
#include <string.h>

void hamlet_fill_clear(hamlet_fill *f)
{
    if (f == NULL)
        return;
    memset(f, 0, sizeof(*f));
}

unsigned hamlet_fill_used(const hamlet_fill *f)
{
    return f == NULL ? 0 : f->used;
}

unsigned hamlet_fill_room(const hamlet_fill *f)
{
    return f == NULL ? 0 : (unsigned)HAMLET_TILE_UNITS - f->used;
}

unsigned hamlet_fill_count(const hamlet_fill *f, uint16_t mat)
{
    unsigned i;

    if (f == NULL || mat == 0)
        return 0;
    for (i = 0; i < f->nmat; i++) {
        if (f->slot[i].mat == mat)
            return f->slot[i].n;
    }
    return 0;
}

uint32_t hamlet_fill_mass(const hamlet_fill *f, hamlet_density_fn density)
{
    unsigned i;
    uint32_t m;

    if (f == NULL || density == NULL)
        return 0;
    m = 0;
    for (i = 0; i < f->nmat; i++)
        m += density(f->slot[i].mat) * (uint32_t)f->slot[i].n;
    return m;
}

static void fill_recompute_used(hamlet_fill *f)
{
    unsigned i, u;

    u = 0;
    for (i = 0; i < f->nmat; i++)
        u += f->slot[i].n;
    f->used = (uint8_t)u;
}

/* Keep slots packed, sorted by mat, no zero mats, no zero counts. */
static void fill_pack(hamlet_fill *f)
{
    unsigned i, j;
    hamlet_mcount tmp;

    j = 0;
    for (i = 0; i < f->nmat; i++) {
        if (f->slot[i].mat != 0 && f->slot[i].n != 0)
            f->slot[j++] = f->slot[i];
    }
    f->nmat = (uint8_t)j;
    for (i = 0; i < f->nmat; i++) {
        for (j = i + 1; j < f->nmat; j++) {
            if (f->slot[j].mat < f->slot[i].mat) {
                tmp = f->slot[i];
                f->slot[i] = f->slot[j];
                f->slot[j] = tmp;
            }
        }
    }
    for (i = f->nmat; i < HAMLET_MAT_SLOTS; i++) {
        f->slot[i].mat = 0;
        f->slot[i].n = 0;
    }
    fill_recompute_used(f);
}

int hamlet_fill_add(hamlet_fill *f, uint16_t mat, unsigned n)
{
    unsigned i;

    if (f == NULL || mat == 0 || n == 0)
        return -1;
    if (n > hamlet_fill_room(f))
        return -1;
    for (i = 0; i < f->nmat; i++) {
        if (f->slot[i].mat == mat) {
            if ((unsigned)f->slot[i].n + n > 255)
                return -1;
            f->slot[i].n = (uint8_t)(f->slot[i].n + n);
            fill_recompute_used(f);
            return 0;
        }
    }
    if (f->nmat >= HAMLET_MAT_SLOTS)
        return -1;
    f->slot[f->nmat].mat = mat;
    f->slot[f->nmat].n = (uint8_t)n;
    f->nmat++;
    fill_pack(f);
    return 0;
}

int hamlet_fill_sub(hamlet_fill *f, uint16_t mat, unsigned n)
{
    unsigned i;

    if (f == NULL || mat == 0 || n == 0)
        return -1;
    for (i = 0; i < f->nmat; i++) {
        if (f->slot[i].mat == mat) {
            if (f->slot[i].n < n)
                return -1;
            f->slot[i].n = (uint8_t)(f->slot[i].n - n);
            fill_pack(f);
            return 0;
        }
    }
    return -1;
}

void hamlet_fill_layout(const hamlet_fill *f, uint16_t layout[HAMLET_TILE_UNITS],
                        uint32_t seed, int32_t x, int32_t y, int32_t z)
{
    unsigned i, k, j, nleft;
    uint16_t tmp;

    if (f == NULL || layout == NULL)
        return;
    memset(layout, 0, HAMLET_TILE_UNITS * sizeof(layout[0]));
    k = 0;
    for (i = 0; i < f->nmat; i++) {
        for (j = 0; j < f->slot[i].n && k < HAMLET_TILE_UNITS; j++)
            layout[k++] = f->slot[i].mat;
    }
    /* Fisher-Yates over the 64 unit places, including empties, so
     * the voids are placed as well as the matter. */
    for (i = HAMLET_TILE_UNITS - 1; i > 0; i--) {
        nleft = i + 1;
        j = hamlet_roll_at(seed, 0, x, y, z, (uint32_t)i, "layout",
                           (uint32_t)nleft);
        tmp = layout[i];
        layout[i] = layout[j];
        layout[j] = tmp;
    }
}

int hamlet_fill_convert(hamlet_fill *f, uint16_t src, uint16_t dst,
                        unsigned n_in, unsigned n_out, unsigned waste_min)
{
    unsigned have, leftover;

    if (f == NULL || src == 0 || dst == 0 || n_in == 0)
        return -1;
    have = hamlet_fill_count(f, src);
    if (have < n_in)
        return -1;
    leftover = have - n_in;
    if (leftover > 0 && leftover < waste_min)
        leftover = 0; /* residue too small to matter, expended */
    /* used after: used - have + leftover + n_out */
    if (f->used - have + leftover + n_out > HAMLET_TILE_UNITS)
        return -1;
    if (hamlet_fill_sub(f, src, have) != 0)
        return -1;
    if (leftover > 0 && hamlet_fill_add(f, src, leftover) != 0)
        return -1;
    if (n_out > 0 && hamlet_fill_add(f, dst, n_out) != 0)
        return -1;
    return 0;
}

static unsigned grid_index(const hamlet_mgrid *g, int32_t x, int32_t y, int32_t z)
{
    unsigned ux = (unsigned)(x - g->x0);
    unsigned uy = (unsigned)(y - g->y0);
    unsigned uz = (unsigned)(z - g->z0);

    return (uz * g->d + uy) * g->w + ux;
}

static int grid_inside(const hamlet_mgrid *g, int32_t x, int32_t y, int32_t z)
{
    if (g == NULL)
        return 0;
    if (x < g->x0 || y < g->y0 || z < g->z0)
        return 0;
    if ((unsigned)(x - g->x0) >= g->w || (unsigned)(y - g->y0) >= g->d ||
        (unsigned)(z - g->z0) >= g->h)
        return 0;
    return 1;
}

int hamlet_mgrid_init(hamlet_mgrid *g, unsigned w, unsigned d, unsigned h,
                     hamlet_density_fn density)
{
    return hamlet_mgrid_init_at(g, w, d, h, 0, 0, 0, density);
}

int hamlet_mgrid_init_at(hamlet_mgrid *g, unsigned w, unsigned d, unsigned h,
                        int32_t x0, int32_t y0, int32_t z0,
                        hamlet_density_fn density)
{
    unsigned n;

    if (g == NULL || w == 0 || d == 0 || h == 0 || density == NULL)
        return -1;
    memset(g, 0, sizeof(*g));
    n = w * d * h;
    g->x0 = x0;
    g->y0 = y0;
    g->z0 = z0;
    g->tile = (hamlet_fill *)calloc(n, sizeof(hamlet_fill));
    g->qflag = (uint8_t *)calloc(n, 1);
    g->qcap = n + 8;
    g->q = (int32_t (*)[3])calloc(g->qcap, sizeof(*g->q));
    if (g->tile == NULL || g->qflag == NULL || g->q == NULL) {
        hamlet_mgrid_free(g);
        return -1;
    }
    g->w = w;
    g->d = d;
    g->h = h;
    g->density = density;
    return 0;
}

void hamlet_mgrid_free(hamlet_mgrid *g)
{
    if (g == NULL)
        return;
    free(g->tile);
    free(g->qflag);
    free(g->q);
    free(g->harm);
    memset(g, 0, sizeof(*g));
}

const hamlet_fill *hamlet_mgrid_look(const hamlet_mgrid *g, int32_t x, int32_t y,
                                    int32_t z)
{
    if (!grid_inside(g, x, y, z))
        return NULL;
    return &g->tile[grid_index(g, x, y, z)];
}

hamlet_fill *hamlet_mgrid_at(hamlet_mgrid *g, int32_t x, int32_t y, int32_t z)
{
    return (hamlet_fill *)hamlet_mgrid_look(g, x, y, z);
}

static int queue_push(hamlet_mgrid *g, int32_t x, int32_t y, int32_t z)
{
    unsigned i, cap;
    int32_t (*nq)[3];

    if (!grid_inside(g, x, y, z))
        return 0;
    i = grid_index(g, x, y, z);
    if (g->qflag[i])
        return 0;
    if (g->qn >= g->qcap) {
        cap = g->qcap * 2;
        nq = (int32_t (*)[3])realloc(g->q, cap * sizeof(*g->q));
        if (nq == NULL)
            return -1;
        g->q = nq;
        g->qcap = cap;
    }
    /* ring: store at (qhead + qn) % qcap — after a grow, compact */
    if (g->qhead != 0 && g->qn + 1 >= g->qcap) {
        /* compact to the front */
        unsigned k, src;
        int32_t (*tmp)[3];

        tmp = (int32_t (*)[3])calloc(g->qcap, sizeof(*g->q));
        if (tmp == NULL)
            return -1;
        for (k = 0; k < g->qn; k++) {
            src = (g->qhead + k) % g->qcap;
            tmp[k][0] = g->q[src][0];
            tmp[k][1] = g->q[src][1];
            tmp[k][2] = g->q[src][2];
        }
        free(g->q);
        g->q = tmp;
        g->qhead = 0;
    }
    {
        unsigned at;

        at = (g->qhead + g->qn) % g->qcap;
        g->q[at][0] = x;
        g->q[at][1] = y;
        g->q[at][2] = z;
    }
    g->qn++;
    g->qflag[i] = 1;
    return 0;
}

void hamlet_mgrid_touch(hamlet_mgrid *g, int32_t x, int32_t y, int32_t z)
{
    static const int off[7][3] = {
        {0, 0, 0},
        {1, 0, 0}, {-1, 0, 0},
        {0, 1, 0}, {0, -1, 0},
        {0, 0, 1}, {0, 0, -1}
    };
    unsigned i;

    if (g == NULL)
        return;
    for (i = 0; i < 7; i++)
        queue_push(g, x + off[i][0], y + off[i][1], z + off[i][2]);
}

static int harm_push(hamlet_mgrid *g, int32_t x, int32_t y, int32_t z,
                     uint32_t mass, uint32_t drop)
{
    hamlet_harm *nh;
    unsigned cap;

    if (g->harm_n >= g->harm_cap) {
        cap = g->harm_cap == 0 ? 8 : g->harm_cap * 2;
        nh = (hamlet_harm *)realloc(g->harm, cap * sizeof(*nh));
        if (nh == NULL)
            return -1;
        g->harm = nh;
        g->harm_cap = cap;
    }
    g->harm[g->harm_n].x = x;
    g->harm[g->harm_n].y = y;
    g->harm[g->harm_n].z = z;
    g->harm[g->harm_n].mass = mass;
    g->harm[g->harm_n].drop = drop;
    g->harm_n++;
    return 0;
}

/* Sort keys for pouring: heavier first, then lower material id. */
typedef struct {
    uint16_t mat;
    uint8_t n;
    uint32_t density;
} pour_slot;

static void sort_pour(pour_slot *a, unsigned n)
{
    unsigned i, j;
    pour_slot t;

    for (i = 0; i < n; i++) {
        for (j = i + 1; j < n; j++) {
            if (a[j].density > a[i].density ||
                (a[j].density == a[i].density && a[j].mat < a[i].mat)) {
                t = a[i];
                a[i] = a[j];
                a[j] = t;
            }
        }
    }
}

/* Pour from (x,y,z) into the tile below. Returns units moved. */
static unsigned pour_down(hamlet_mgrid *g, int32_t x, int32_t y, int32_t z)
{
    hamlet_fill *here, *below;
    unsigned room, i, moved, take;
    pour_slot ps[HAMLET_MAT_SLOTS];
    unsigned nps;
    uint32_t mass;

    if (g == NULL || z <= g->z0)
        return 0;
    here = hamlet_mgrid_at(g, x, y, z);
    below = hamlet_mgrid_at(g, x, y, z - 1);
    if (here == NULL || below == NULL)
        return 0;
    room = hamlet_fill_room(below);
    if (room == 0 || here->used == 0)
        return 0;
    nps = 0;
    for (i = 0; i < here->nmat; i++) {
        ps[nps].mat = here->slot[i].mat;
        ps[nps].n = here->slot[i].n;
        ps[nps].density = g->density(here->slot[i].mat);
        nps++;
    }
    sort_pour(ps, nps);
    moved = 0;
    mass = 0;
    for (i = 0; i < nps && room > 0; i++) {
        take = ps[i].n;
        if (take > room)
            take = room;
        if (take == 0)
            continue;
        if (hamlet_fill_sub(here, ps[i].mat, take) != 0)
            break;
        if (hamlet_fill_add(below, ps[i].mat, take) != 0) {
            /* Should not happen: room was checked. Put it back. */
            hamlet_fill_add(here, ps[i].mat, take);
            break;
        }
        moved += take;
        room -= take;
        mass += g->density(ps[i].mat) * (uint32_t)take;
    }
    if (moved > 0) {
        harm_push(g, x, y, z - 1, mass, 1);
        hamlet_mgrid_touch(g, x, y, z);
        hamlet_mgrid_touch(g, x, y, z - 1);
    }
    return moved;
}

unsigned hamlet_mgrid_settle(hamlet_mgrid *g)
{
    unsigned moved, step;
    int32_t x, y, z;
    unsigned at;

    if (g == NULL)
        return 0;
    moved = 0;
    while (g->qn > 0) {
        at = g->qhead % g->qcap;
        x = g->q[at][0];
        y = g->q[at][1];
        z = g->q[at][2];
        g->qhead = (g->qhead + 1) % g->qcap;
        g->qn--;
        if (grid_inside(g, x, y, z))
            g->qflag[grid_index(g, x, y, z)] = 0;
        step = pour_down(g, x, y, z);
        moved += step;
    }
    return moved;
}

int hamlet_items_init(hamlet_items *it, unsigned cap)
{
    if (it == NULL || cap == 0)
        return -1;
    memset(it, 0, sizeof(*it));
    it->s = (hamlet_stack *)calloc(cap, sizeof(hamlet_stack));
    if (it->s == NULL)
        return -1;
    it->cap = cap;
    return 0;
}

void hamlet_items_free(hamlet_items *it)
{
    if (it == NULL)
        return;
    free(it->s);
    memset(it, 0, sizeof(*it));
}

int hamlet_items_add(hamlet_items *it, const hamlet_stack *st)
{
    if (it == NULL || st == NULL || it->s == NULL)
        return -1;
    if (it->n >= it->cap)
        return -1;
    it->s[it->n] = *st;
    it->n++;
    return (int)(it->n - 1);
}

uint32_t hamlet_items_held_volume(const hamlet_items *it, unsigned parent)
{
    unsigned i;
    uint32_t v, one;

    if (it == NULL || parent >= it->n)
        return 0;
    v = 0;
    for (i = 0; i < it->n; i++) {
        if (it->s[i].place == HAMLET_PLACE_IN &&
            it->s[i].parent == parent + 1) {
            one = it->s[i].volume * it->s[i].count;
            v += one;
        }
    }
    return v;
}

int hamlet_items_can_put(const hamlet_items *it, unsigned parent, uint32_t vol)
{
    uint32_t have, cap;

    if (it == NULL || parent >= it->n)
        return -1;
    cap = it->s[parent].capacity;
    if (cap == 0)
        return -1;
    have = hamlet_items_held_volume(it, parent);
    if (have > cap || cap - have < vol)
        return -1;
    return 0;
}

unsigned hamlet_items_fall(hamlet_items *it, hamlet_mgrid *g)
{
    unsigned i, nmove, steps;
    hamlet_fill *cell;
    uint32_t mass, dens;
    unsigned k;

    if (it == NULL || g == NULL)
        return 0;
    nmove = 0;
    for (i = 0; i < it->n; i++) {
        if (it->s[i].place != HAMLET_PLACE_TILE)
            continue;
        steps = 0;
        while (it->s[i].z > g->z0) {
            cell = hamlet_mgrid_at(g, it->s[i].x, it->s[i].y, it->s[i].z - 1);
            if (cell == NULL || hamlet_fill_used(cell) != 0)
                break;
            it->s[i].z--;
            steps++;
        }
        if (steps > 0) {
            nmove++;
            mass = 0;
            for (k = 0; k < it->s[i].ncomp; k++) {
                dens = g->density(it->s[i].comp[k].mat);
                mass += dens * (uint32_t)it->s[i].comp[k].n * it->s[i].count;
            }
            harm_push(g, it->s[i].x, it->s[i].y, it->s[i].z, mass, steps);
        }
    }
    return nmove;
}

uint32_t hamlet_carry_allowance(uint32_t strength, uint32_t kind_carry_at_10)
{
    /* Baseline strength is 10. Integer division toward zero. */
    return (kind_carry_at_10 * strength) / 10u;
}

uint32_t hamlet_carry_excess(uint32_t load, uint32_t allowance)
{
    return load <= allowance ? 0 : load - allowance;
}
