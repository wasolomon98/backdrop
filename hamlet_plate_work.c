/*
 * hamlet_plate_work.c -- H3 work: grow the stockpile, mine stone,
 * fell trees through the hinge stub, fish at the shore, plant a bush.
 *
 * Work times, the felling spread, the starting tilt, the fish
 * yield, and the trunk/stump/root volume split are placeholders,
 * not book numbers. Integer math only. C99.
 * athanor is not called; GREY GOO owns the real hinge stepper.
 */
#include "hamlet_plate_in.h"
#include "hamlet_fell.h"
#include "hamlet_hinge.h"
#include "hamlet_tables.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* Not book numbers. Open until Solomon fills them. */
enum {
    HAMLET_FELL_BASE_SPREAD = 4000, /* 1/65536 of a turn; working formula */
    HAMLET_FELL_TILT = 6554,        /* 0.1 rad: the least first lean, 1/65536
                                     * rad; the lean adds up to 0.125 more.
                                     * The stub's landing ignores it; the
                                     * drawn fall (hamlet_hinge_fall_*)
                                     * uses it */
    HAMLET_FELL_WHY = 7,            /* hamlet_roll why-token for a cut */
    HAMLET_MINE_UNITS = 1,
    HAMLET_EDITION_STOCK_EAST_MAX = 64
};

int hamlet_plate_is_shore(const hamlet_plate *p, int x, int y)
{
    static const int dx[4] = { 1, -1, 0, 0 };
    static const int dy[4] = { 0, 0, 1, -1 };
    int i;

    if (p == NULL || !hamlet_ground_has(&p->ground, x, y) ||
        !hamlet_ground_dry(&p->ground, x, y))
        return 0;
    for (i = 0; i < 4; i++) {
        int nx = x + dx[i], ny = y + dy[i];

        if (hamlet_ground_has(&p->ground, nx, ny) &&
            !hamlet_ground_dry(&p->ground, nx, ny))
            return 1;
    }
    return 0;
}

int hamlet_plate_stone_z(const hamlet_plate *p, int x, int y)
{
    int stone, z, z1;

    if (p == NULL || p->matter.tile == NULL)
        return INT_MIN;
    stone = pl_rock_mat();
    if (stone < 0)
        return INT_MIN;
    z1 = p->matter.z0 + (int)p->matter.h - 1;
    for (z = z1; z >= p->matter.z0; z--) {
        const hamlet_fill *f = hamlet_plate_fill(p, x, y, z);

        if (f != NULL && hamlet_fill_count(f, (uint16_t)stone) > 0)
            return z;
    }
    return INT_MIN;
}

/* The form of one mined unit of this material, or -1. */
static int mine_form_of(int mat)
{
    return pl_item_form(mat);
}

static int fill_is_mineable(const hamlet_fill *f)
{
    int i;

    if (f == NULL || f->used == 0)
        return 0;
    for (i = 0; i < f->nmat; i++) {
        if (f->slot[i].n > 0 && pl_mat_is_rock((int)f->slot[i].mat))
            return 1;
    }
    return 0;
}

int hamlet_plate_mine_z(const hamlet_plate *p, int x, int y)
{
    int z, z1;

    if (p == NULL || p->matter.tile == NULL)
        return INT_MIN;
    z1 = p->matter.z0 + (int)p->matter.h - 1;
    for (z = z1; z >= p->matter.z0; z--) {
        if (fill_is_mineable(hamlet_plate_fill(p, x, y, z)))
            return z;
    }
    return INT_MIN;
}

/* Room a stroke at (x,y) will need, for one unit of each material
 * in the top mineable tile. 0 if there is nothing to mine. */
long long hamlet_plate_mine_need(const hamlet_plate *p, int x, int y)
{
    int z, i;
    const hamlet_fill *f;
    long long need = 0;

    z = hamlet_plate_mine_z(p, x, y);
    if (z == INT_MIN)
        return 0;
    f = hamlet_plate_fill(p, x, y, z);
    if (f == NULL)
        return 0;
    for (i = 0; i < f->nmat; i++) {
        int form;
        const hamlet_form *fr;

        if (f->slot[i].n == 0)
            continue;
        form = mine_form_of((int)f->slot[i].mat);
        fr = hamlet_tab_form(form);
        if (fr != NULL)
            need += fr->ml * (long long)HAMLET_MINE_UNITS;
    }
    return need;
}

void hamlet_pl_mine_refresh(hamlet_plate *p, int x, int y)
{
    int col, z, i, units = 0;
    const hamlet_fill *f;
    long long need = 0;

    if (p == NULL || p->mine_need == NULL || p->mine_units == NULL)
        return;
    col = pl_col(p, x, y);
    if (col < 0)
        return;
    z = hamlet_plate_mine_z(p, x, y);
    if (z != INT_MIN) {
        f = hamlet_plate_fill(p, x, y, z);
        if (f != NULL) {
            for (i = 0; i < f->nmat; i++) {
                int form;
                const hamlet_form *fr;

                if (f->slot[i].n == 0)
                    continue;
                form = mine_form_of((int)f->slot[i].mat);
                fr = hamlet_tab_form(form);
                if (fr != NULL) {
                    need += fr->ml * (long long)HAMLET_MINE_UNITS;
                    units += hamlet_tab_occupancy(form) * HAMLET_MINE_UNITS;
                }
            }
        }
    }
    p->mine_need[col] = need;
    p->mine_units[col] = units;
}

void hamlet_pl_mine_fresh(hamlet_plate *p)
{
    int col, n;

    if (p == NULL || !p->mine_stale || p->mine_need == NULL)
        return;
    n = pl_ncol(p);
    for (col = 0; col < n; col++)
        hamlet_pl_mine_refresh(p, pl_x(p, col), pl_y(p, col));
    p->mine_stale = 0;
}

static int grow_col_ok(const hamlet_plate *p, int x, int y)
{
    int col = pl_col(p, x, y);

    if (col < 0 || !hamlet_ground_dry(&p->ground, x, y))
        return 0;
    if (p->site[col] >= 0 || hamlet_pl_stock_index(p, col) >= 0)
        return 0;
    /* Lying goods become the settlement's when the tile joins the
     * stockpile. A body on the tile is stepped aside in stock_grow.
     * A pile already over a cell's occupancy cannot join. */
    if (p->node_at != NULL && p->node_at[col] >= 0)
        return 0;
    if (hamlet_pl_lying_units(p, col) > (long long)HAMLET_STOCK_UNITS)
        return 0;
    return 1;
}


/* Step a body off a tile that has just joined the stockpile, onto the
 * nearest dry open tile. */
static void grow_evict(hamlet_plate *p, hamlet_creature *c)
{
    static const int dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
    static const int dy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
    int k, n, col, best = -1, bestd = 1 << 30;

    for (k = 0; k < 8; k++) {
        int nx = c->x + dx[k], ny = c->y + dy[k];
        int s = pl_col(p, nx, ny);

        if (s < 0 || !hamlet_ground_dry(&p->ground, nx, ny) ||
            hamlet_pl_stock_index(p, s) >= 0 || p->site[s] >= 0)
            continue;
        best = s;
        break;
    }
    if (best < 0) {
        n = pl_ncol(p);
        for (col = 0; col < n; col++) {
            int d, nx, ny;

            if (!p->open[col] || hamlet_pl_stock_index(p, col) >= 0)
                continue;
            nx = pl_x(p, col);
            ny = pl_y(p, col);
            if (!hamlet_ground_dry(&p->ground, nx, ny))
                continue;
            d = (nx - c->x) * (nx - c->x) + (ny - c->y) * (ny - c->y);
            if (d < bestd) {
                bestd = d;
                best = col;
            }
        }
    }
    if (best < 0)
        return;
    c->x = pl_x(p, best);
    c->y = pl_y(p, best);
    c->z = pl_z(p, best);
    c->mx = c->x * PL_TILE_MM + PL_TILE_MM / 2;
    c->my = c->y * PL_TILE_MM + PL_TILE_MM / 2;
    c->mz = c->z * PL_TILE_MM;
    hamlet_pl_col_changed(p, best);
}

static void grow_claim(hamlet_plate *p, int col)
{
    int i, x = pl_x(p, col), y = pl_y(p, col);

    for (i = 0; i < p->nthing; i++) {
        hamlet_thing *t = &p->thing[i];

        if (t->id != 0 && t->holder == 0 && t->x == x && t->y == y)
            t->owner = 1;
    }
    for (i = 0; i < p->ncreature; i++) {
        hamlet_creature *c = &p->creature[i];

        if (c->id != 0 && c->x == x && c->y == y)
            grow_evict(p, c);
    }
}

int hamlet_plate_stock_can_grow(const hamlet_plate *p)
{
    const hamlet_edition *e;
    int j, x, cap;

    if (p == NULL || hamlet_pl_nstock(p) == 0)
        return 0;
    e = hamlet_tab_edition(p->edition);
    cap = HAMLET_EDITION_STOCK_EAST_MAX;
    if (e != NULL && e->stock_east > 0 && e->stock_east <= cap)
        cap = e->stock_east; /* edition's strip is the starting size, not a cap */
    /* The edition field is the founding strip. The field's allowed
     * range is 1..64 (editions.fields). Growing may go up to 64. */
    cap = HAMLET_EDITION_STOCK_EAST_MAX;
    if (p->stock_east >= cap)
        return 0;
    x = p->stock_x + p->stock_east;
    for (j = 0; j < p->stock_north; j++) {
        if (!grow_col_ok(p, x, p->stock_y + j))
            return 0;
    }
    return 1;
}

int hamlet_plate_stock_grow(hamlet_plate *p)
{
    int old_east, new_east, n, j, i, col;
    long long *nr;
    hamlet_pevent *e;

    if (p == NULL || !hamlet_plate_stock_can_grow(p))
        return -1;
    old_east = p->stock_east;
    new_east = old_east + 1;
    n = new_east * p->stock_north;
    nr = calloc((size_t)n, sizeof *nr);
    if (nr == NULL) {
        hamlet_pl_fail(p, HAMLET_PERR_MEMORY);
        return -1;
    }
    for (j = 0; j < p->stock_north; j++) {
        for (i = 0; i < old_east; i++)
            nr[j * new_east + i] = p->stock_reserved[j * old_east + i];
    }
    free(p->stock_reserved);
    p->stock_reserved = nr;
    p->stock_east = new_east;
    for (i = 0; i < p->ncreature; i++) {
        hamlet_creature *c = &p->creature[i];
        int x, y;

        if (c->id == 0 || c->stock < 0)
            continue;
        x = c->stock % old_east;
        y = c->stock / old_east;
        c->stock = y * new_east + x;
    }
    for (j = 0; j < p->stock_north; j++) {
        col = pl_col(p, p->stock_x + old_east, p->stock_y + j);
        if (col >= 0) {
            p->open[col] = 0;
            grow_claim(p, col);
            hamlet_pl_col_changed(p, col);
        }
    }
    p->reach_stale = 1;
    hamlet_pl_reach_fresh(p);
    e = hamlet_pl_event(p, HAMLET_PEV_BUILD);
    e->x = p->stock_x + old_east;
    e->y = p->stock_y;
    e->z = 0;
    e->count = p->stock_north;
    return 0;
}

/* A felling column is about to lose its node; that room is free
 * for the logs, so they may rest on the stump as they used to.
 * Neighbours are only tried when even that would overflow. A
 * stockpile cell is also bound by occupancy: millilitre room may
 * remain after the cell is full. credit_units is occupancy about
 * to be taken off dest (a chop of the body on its own tile). */
static int dest_fits(const hamlet_plate *p, int dest, long long need_ml,
                     long long need_units, int tree_col,
                     long long credit_units)
{
    long long r;
    int x, y;

    if (dest < 0 || need_ml < 0 || need_units < 0)
        return 0;
    r = hamlet_pl_room(p, dest, 0);
    if (tree_col >= 0 && dest == tree_col)
        r += hamlet_pl_node_room(p, dest);
    if (r < need_ml)
        return 0;
    x = pl_x(p, dest);
    y = pl_y(p, dest);
    if (hamlet_plate_is_stock(p, x, y) &&
        hamlet_plate_stock_free(p, x, y) + credit_units < need_units)
        return 0;
    return 1;
}

int hamlet_plate_mine_at(hamlet_plate *p, int x, int y, int dest_col)
{
    int z, i, laid = 0;
    unsigned moved;
    const hamlet_fill *f;
    hamlet_mcount take[HAMLET_MAT_SLOTS];
    int ntake = 0;
    long long need, need_u;

    if (p == NULL)
        return -1;
    z = hamlet_plate_mine_z(p, x, y);
    if (z == INT_MIN)
        return -1;
    if (dest_col < 0)
        dest_col = pl_col(p, x, y);
    if (dest_col < 0)
        return -1;
    f = hamlet_plate_fill(p, x, y, z);
    if (f == NULL)
        return -1;
    need = 0;
    need_u = 0;
    for (i = 0; i < f->nmat; i++) {
        int form, mat;
        const hamlet_form *fr;
        unsigned n;

        mat = (int)f->slot[i].mat;
        n = f->slot[i].n;
        if (mat == 0 || n == 0)
            continue;
        form = mine_form_of(mat);
        fr = hamlet_tab_form(form);
        if (fr == NULL)
            continue;
        if (n < HAMLET_MINE_UNITS)
            continue;
        take[ntake].mat = (uint16_t)mat;
        take[ntake].n = (uint8_t)HAMLET_MINE_UNITS;
        ntake++;
        need += fr->ml * (long long)HAMLET_MINE_UNITS;
        need_u += (long long)HAMLET_MINE_UNITS *
                  (long long)hamlet_tab_occupancy(form);
    }
    if (ntake == 0 || !dest_fits(p, dest_col, need, need_u, -1, 0))
        return -1;
    for (i = 0; i < ntake; i++) {
        if (hamlet_plate_fill_sub(p, x, y, z, take[i].mat,
                                  take[i].n) != 0)
            return -1;
    }
    moved = hamlet_plate_settle(p);
    (void)moved;
    for (i = 0; i < ntake; i++) {
        int form = mine_form_of((int)take[i].mat);
        const hamlet_form *fr = hamlet_tab_form(form);
        hamlet_thing *t;
        hamlet_pevent *e;

        if (fr == NULL)
            return -1;
        t = hamlet_pl_lay(p, dest_col, form, (int)take[i].mat, 0,
                          (long)take[i].n);
        if (t == NULL)
            return -1;
        laid++;
        e = hamlet_pl_event(p, HAMLET_PEV_MINE);
        e->thing = t->id;
        e->form = form;
        e->material = (int)take[i].mat;
        e->count = (long)take[i].n;
        e->ml = fr->ml * (long long)take[i].n;
        e->x = x;
        e->y = y;
        e->z = z;
    }
    hamlet_pl_col_changed(p, pl_col(p, x, y));
    return laid > 0 ? 0 : -1;
}

int hamlet_plate_fell_at(hamlet_plate *p, int x, int y, int who,
                         long long tick, int chopping_bonus)
{
    int col, kind = -1, mat, dest;
    long long left, piece;
    const hamlet_node_kind *k;
    const hamlet_form *lf, *tf;
    hamlet_pnode *n;
    hamlet_lean lean;
    hamlet_heading heading, planned;
    hamlet_hinge_in in;
    hamlet_hinge_out out;
    hamlet_pevent *e;
    int32_t cx, cy;
    const hamlet_creature *chopper;
    int rec_form = -1, rec_ntrunk = 0, rec_stump = 0;

    if (p == NULL)
        return -1;
    col = pl_col(p, x, y);
    if (col < 0 || hamlet_pl_node_amount(p, col, &kind) < 0 || kind < 0)
        return -1;
    k = hamlet_tab_node(kind);
    if (k == NULL || k->piece < 0 || k->bears > 0)
        return -1; /* bushes come back; a fell is for a spent node */
    lf = hamlet_tab_form(k->piece);
    tf = hamlet_tab_form(k->form);
    if (lf == NULL || lf->ml <= 0)
        return -1;
    left = hamlet_pl_node_amount(p, col, &kind);
    if (left < 1)
        return -1;
    /* Roots first, so the split can conserve against wood already
     * in the ground. */
    if (hamlet_plate_place_roots(p) != 0)
        return -1;
    cx = cy = 0;
    chopper = NULL;
    if (who > 0 && who <= p->ncreature)
        chopper = &p->creature[who - 1];
    if (chopper != NULL && chopper->id == who) {
        cx = chopper->x;
        cy = chopper->y;
    } else {
        cx = x - 1;
        cy = y;
    }
    lean = hamlet_tree_lean(p->seed, x, y, pl_z(p, col));
    planned = hamlet_heading_away(x, y, cx, cy);
    heading = hamlet_fell_heading(planned, lean, p->seed, tick,
                                  (uint32_t)who, HAMLET_FELL_WHY,
                                  chopping_bonus, HAMLET_FELL_BASE_SPREAD);
    memset(&in, 0, sizeof in);
    in.hinge_x = x * PL_TILE_MM + PL_TILE_MM / 2;
    in.hinge_y = y * PL_TILE_MM + PL_TILE_MM / 2;
    in.hinge_z = pl_z(p, col) * PL_TILE_MM;
    in.heading = heading;
    in.tilt = (uint16_t)(HAMLET_FELL_TILT + lean.magnitude / 8);
    in.length_mm = tf != NULL && tf->size[2] > 0 ? (uint32_t)tf->size[2]
                                                 : (uint32_t)PL_TILE_MM;
    in.nlogs = 1;
    hamlet_hinge_land(&in, &out);
    {
        long long trunk_ml, stump_ml, roots_ml;
        int trunk_form, stump_form, wood, ntrunk, nstump;
        const hamlet_form *trf, *stf;
        hamlet_thing *tr, *st;
        static const int dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
        static const int dy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };

        /* Roots have already been placed (or already stood) for this
         * grown amount. trunk + stump + roots = grown, less a snap
         * remainder smaller than a log. */
        wood = k->material;
        pl_tree_split(left, lf->ml, (long)HAMLET_ML_PER_PART,
                      &trunk_ml, &stump_ml, &roots_ml);
        /* Roots already in the ground for a seed-made tree are paid.
         * A tree that came up later could not claim those fills; its
         * root share joins the trunk so the grown amount is conserved. */
        {
            hamlet_pnode *cur = p->node_at != NULL && p->node_at[col] >= 0
                                    ? &p->node[p->node_at[col]] : NULL;

            if (cur != NULL && cur->born >= 0)
                trunk_ml += roots_ml;
        }
        trunk_form = pl_trunk_form();
        stump_form = pl_stump_form();
        trf = hamlet_tab_form(trunk_form);
        stf = hamlet_tab_form(stump_form);
        if (trf == NULL || trf->ml <= 0 || stf == NULL || stf->ml <= 0)
            return -1;
        ntrunk = (int)(trunk_ml / trf->ml);
        nstump = (int)(stump_ml / stf->ml);
        piece = trf->ml * (long long)(ntrunk > 0 ? ntrunk : 1);
        {
            long long trunk_u = (long long)ntrunk *
                                (long long)hamlet_tab_occupancy(trunk_form);
            long long stump_u = (long long)nstump *
                                (long long)hamlet_tab_occupancy(stump_form);
            int ki, alt, ax, ay;

            dest = col;
            if (out.n > 0) {
                int tx = hamlet_pl_fdiv(out.log[0].x, PL_TILE_MM);
                int ty = hamlet_pl_fdiv(out.log[0].y, PL_TILE_MM);

                alt = pl_col(p, tx, ty);
                if (alt >= 0 && hamlet_ground_dry(&p->ground, tx, ty) &&
                    dest_fits(p, alt, piece,
                              trunk_u + (alt == col ? stump_u : 0),
                              col, 0))
                    dest = alt;
            }
            if (dest == col ||
                !dest_fits(p, dest, piece,
                           trunk_u + (dest == col ? stump_u : 0), col, 0)) {
                for (ki = 0; ki < 8; ki++) {
                    ax = x + dx[ki];
                    ay = y + dy[ki];
                    alt = pl_col(p, ax, ay);
                    if (alt >= 0 && hamlet_ground_dry(&p->ground, ax, ay) &&
                        dest_fits(p, alt, piece,
                                  trunk_u + (alt == col ? stump_u : 0),
                                  col, 0)) {
                        dest = alt;
                        break;
                    }
                }
            }
            if (dest < 0 ||
                !dest_fits(p, dest, piece,
                           trunk_u + (dest == col ? stump_u : 0), col, 0)) {
                int n = pl_ncol(p), best = -1, bestd = 1 << 30, c;

                for (c = 0; c < n; c++) {
                    int d, cx, cy;

                    cx = pl_x(p, c);
                    cy = pl_y(p, c);
                    if (!hamlet_ground_dry(&p->ground, cx, cy))
                        continue;
                    if (!dest_fits(p, c, piece,
                                   trunk_u + (c == col ? stump_u : 0),
                                   col, 0))
                        continue;
                    d = (cx - x) * (cx - x) + (cy - y) * (cy - y);
                    if (d < bestd) {
                        bestd = d;
                        best = c;
                    }
                }
                dest = best;
            }
            mat = wood;
            if (ntrunk > 0) {
                if (dest < 0 ||
                    !dest_fits(p, dest, ntrunk * trf->ml,
                               trunk_u + (dest == col ? stump_u : 0), col, 0) ||
                    (tr = hamlet_pl_lay(p, dest, trunk_form, mat, 0,
                                        ntrunk)) == NULL)
                    return -1;
            } else {
                tr = NULL;
            }
            if (nstump > 0) {
                if (!dest_fits(p, col, nstump * stf->ml, stump_u, col, 0) ||
                    (st = hamlet_pl_lay(p, col, stump_form, mat, 0,
                                        nstump)) == NULL)
                    return -1;
            } else {
                st = NULL;
            }
        }
        (void)st;
        rec_form = trunk_form;
        rec_ntrunk = ntrunk;
        rec_stump = stf->size[2];
        n = hamlet_pl_node_touch(p, col);
        if (n == NULL)
            return -1;
        e = hamlet_pl_event(p, HAMLET_PEV_FELL);
        e->who = who;
        e->node = 1;
        e->nx = x;
        e->ny = y;
        e->nz = pl_z(p, col);
        e->form = trunk_form;
        e->material = mat;
        e->count = (long)ntrunk;
        /* The node is spent in full; criterion 10 keys off this ml. */
        e->ml = left;
        e->thing = tr != NULL ? tr->id : 0;
        e->x = x;
        e->y = y;
        e->z = pl_z(p, col);
    }
    e = hamlet_pl_event(p, HAMLET_PEV_SPENT);
    e->who = who;
    e->node = 1;
    e->nx = x;
    e->ny = y;
    e->nz = pl_z(p, col);
    e->material = mat;
    e->x = x;
    e->y = y;
    e->z = pl_z(p, col);
    n->standing = 0;
    n->born = -1;
    n->grown = n->taken = n->banked = 0;
    n->bear_day = -1;
    n->sprout_day = -1;
    n->reserved = 0;
    p->spent++;
    hamlet_pl_col_changed(p, col);
    {
        hamlet_pfall *f = &p->fall[p->nfall % HAMLET_PLATE_FALLS];

        f->tick = tick;
        f->x = x;
        f->y = y;
        f->kind = kind;
        f->ml = left;
        f->heading = heading;
        f->tilt = in.tilt;
        f->stump_mm = rec_stump;
        f->tx = pl_x(p, dest);
        f->ty = pl_y(p, dest);
        f->trunk_form = rec_form;
        f->ntrunk = rec_ntrunk;
        p->nfall++;
    }
    return 0;
}


int hamlet_plate_chop_at(hamlet_plate *p, int thing, int who)
{
    hamlet_thing *src, *log;
    const hamlet_form *f, *lf;
    int col, log_form, dest;
    hamlet_pevent *e;

    if (p == NULL)
        return -1;
    src = hamlet_pl_thing(p, thing);
    if (src == NULL || src->holder != 0 || src->count < 1)
        return -1;
    if (src->reserved != 0 && src->reserved != who)
        return -1;
    f = hamlet_tab_form(src->form);
    if (f == NULL || !pl_is_chop_form(src->form))
        return -1;
    log_form = pl_fell_piece();
    lf = hamlet_tab_form(log_form);
    if (lf == NULL || lf->ml <= 0)
        return -1;
    col = pl_col(p, src->x, src->y);
    dest = col;
    {
        long long log_u = (long long)hamlet_tab_occupancy(log_form);
        long long src_u = (long long)hamlet_tab_occupancy(src->form);
        static const int dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
        static const int dy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
        int i, alt;

        if (dest < 0 ||
            !dest_fits(p, dest, lf->ml, log_u, -1, src_u)) {
            dest = -1;
            for (i = 0; i < 8; i++) {
                alt = pl_col(p, src->x + dx[i], src->y + dy[i]);
                if (alt >= 0 &&
                    dest_fits(p, alt, lf->ml, log_u, -1, 0)) {
                    dest = alt;
                    break;
                }
            }
        }
        if (dest < 0 || !dest_fits(p, dest, lf->ml, log_u, -1,
                                   dest == col ? src_u : 0))
            return -1;
    }
    {
        int mat = src->material;

        src->count -= 1;
        hamlet_pl_unlay(p, src, 1);
        if (src->count < 1) {
            hamlet_pl_thing_free(p, src);
            src = NULL;
        }
        log = hamlet_pl_lay(p, dest, log_form, mat, 0, 1);
    }
    if (log == NULL)
        return -1;
    e = hamlet_pl_event(p, HAMLET_PEV_CHOP);
    e->who = who;
    e->thing = log->id;
    e->form = log_form;
    e->material = log->material;
    e->count = 1;
    e->ml = lf->ml;
    e->x = pl_x(p, dest);
    e->y = pl_y(p, dest);
    e->z = pl_z(p, dest);
    return 0;
}

int hamlet_plate_fish_at(hamlet_plate *p, int dest_col)
{
    int form, mat, x, y;
    const hamlet_form *f;
    hamlet_thing *t;
    hamlet_pevent *e;

    if (p == NULL || dest_col < 0)
        return -1;
    x = pl_x(p, dest_col);
    y = pl_y(p, dest_col);
    if (!hamlet_plate_is_shore(p, x, y))
        return -1;
    form = pl_catch_form();
    f = hamlet_tab_form(form);
    if (f == NULL)
        return -1;
    mat = f->material;
    if (!dest_fits(p, dest_col, f->ml,
                   (long long)hamlet_tab_occupancy(form), -1, 0))
        return -1;
    t = hamlet_pl_lay(p, dest_col, form, mat, 0, 1);
    if (t == NULL)
        return -1;
    e = hamlet_pl_event(p, HAMLET_PEV_FISH);
    e->thing = t->id;
    e->form = form;
    e->material = mat;
    e->count = 1;
    e->ml = f->ml;
    e->x = x;
    e->y = y;
    e->z = pl_z(p, dest_col);
    return 0;
}

int hamlet_plate_plant_at(hamlet_plate *p, int x, int y)
{
    int col, kind, i;
    const hamlet_node_kind *k;
    hamlet_pnode *n;
    hamlet_pevent *e;

    if (p == NULL)
        return -1;
    col = pl_col(p, x, y);
    kind = pl_bear_kind();
    k = hamlet_tab_node(kind);
    if (col < 0 || k == NULL)
        return -1;
    if (!hamlet_ground_dry(&p->ground, x, y) || p->site[col] >= 0 ||
        hamlet_pl_stock_index(p, col) >= 0 || p->lying_ml[col] != 0 ||
        hamlet_pl_bodies(p, col, 0) != 0)
        return -1;
    {
        const hamlet_fill *f = hamlet_plate_fill(p, x, y, p->ground.top[col]);
        int mat = -1, nbest = 0;

        if (f != NULL) {
            for (i = 0; i < f->nmat; i++) {
                if (f->slot[i].n > nbest) {
                    nbest = (int)f->slot[i].n;
                    mat = (int)f->slot[i].mat;
                }
            }
        }
        if (!pl_kind_wants_mat(k, mat))
            return -1;
    }
    if (hamlet_pl_site_add(p, col, kind) != 0) {
        hamlet_pl_fail(p, HAMLET_PERR_MEMORY);
        return -1;
    }
    n = hamlet_pl_node_touch(p, col);
    if (n == NULL)
        return -1;
    /* Just planted: come up today, not yet grown. */
    n->born = hamlet_pl_day_done(p);
    if (n->born < 0)
        n->born = 0;
    n->grown = 0;
    n->taken = 0;
    n->banked = 0;
    n->bear_day = -1;
    n->sprout_day = -1;
    e = hamlet_pl_event(p, HAMLET_PEV_PLANT);
    e->node = 1;
    e->nx = x;
    e->ny = y;
    e->nz = pl_z(p, col);
    e->material = k->material;
    e->x = x;
    e->y = y;
    e->z = pl_z(p, col);
    hamlet_pl_col_changed(p, col);
    return 0;
}
