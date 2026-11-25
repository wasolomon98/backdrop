/*
 * hamlet_plate_in.h -- what the plate's own files share (request
 * E1-01). Not for callers: hamlet_plate.h is the plate.
 *
 * Provides: the wheel's entry, columns by index, and the handful of
 * steps that both the making of a plate (hamlet_plate.c) and its tick
 * (hamlet_plate_tick.c) take: what a node holds and the room it
 * takes, laying and lifting things, a column that changed, an event,
 * a filing on the wheel. ISO C99.
 */
#ifndef HAMLET_PLATE_IN_H
#define HAMLET_PLATE_IN_H

/* Local Headers */
#include "hamlet_path.h"
#include "hamlet_plate.h"
#include "hamlet_roll.h"

enum {
    PL_TILE_MM = HAMLET_STEP_SIDE   /* a tile's edge: four of athanor's
                                     * cells, which the tables hold the
                                     * world to */
};

/* One filing on the wheel: at a tick, a creature (key is its id) or a
 * node (key is its column). */
struct hamlet_wheel_entry {
    long long tick;
    int node;
    int key;
};

/* Columns: (x, y) of the box as one index, south to north and west to
 * east within a row. The order of indices is the order of addresses. */
static inline int pl_ncol(const hamlet_plate *p)
{
    return p->ground.nx * p->ground.ny;
}

static inline int pl_col(const hamlet_plate *p, int x, int y)
{
    const hamlet_ground *g = &p->ground;

    if (g->top == NULL || x < g->x0 || x >= g->x0 + g->nx || y < g->y0 ||
        y >= g->y0 + g->ny)
        return -1;
    return (y - g->y0) * g->nx + (x - g->x0);
}

static inline int pl_x(const hamlet_plate *p, int col)
{
    return p->ground.x0 + col % p->ground.nx;
}

static inline int pl_y(const hamlet_plate *p, int col)
{
    return p->ground.y0 + col / p->ground.nx;
}

/* The z of the tile a body stands in at a column: the one above the
 * ground's top (WORLD-8). */
static inline int pl_z(const hamlet_plate *p, int col)
{
    return p->ground.top[col] + 1;
}

/* Records are found by their table properties, not by their names
 * (the names test loads a renamed copy of the tables). */

static inline int pl_land_mat(int mat)
{
    const hamlet_tab_world *wd = hamlet_tab_world_get();
    int i;

    if (wd == NULL || mat <= 0)
        return 0;
    for (i = 0; i < HAMLET_TAB_KINDS; i++) {
        if (wd->kind_material[i] == mat)
            return 1;
    }
    return 0;
}

/* The densest ground kind: rock in the starter tables. */
static inline int pl_rock_mat(void)
{
    const hamlet_tab_world *wd = hamlet_tab_world_get();
    int i, best = -1, dens = -1, d, m;

    if (wd == NULL)
        return -1;
    for (i = 0; i < HAMLET_TAB_KINDS; i++) {
        m = wd->kind_material[i];
        if (m <= 0)
            continue;
        d = hamlet_defs_material_density(m);
        if (d > dens) {
            dens = d;
            best = m;
        }
    }
    return best;
}

/* Marked solids denser than the ground rock, and not themselves a
 * ground kind: Edition 1's tin, copper and iron in the starter
 * tables, in table order. The list may grow. */
static inline int pl_vein_ore_at(int i)
{
    int rock = pl_rock_mat(), n, m, d, rd, k = 0;

    if (i < 0)
        return -1;
    rd = rock > 0 ? hamlet_defs_material_density(rock) : 0;
    n = hamlet_defs_material_count();
    for (m = 1; m < n; m++) {
        if (pl_land_mat(m) || hamlet_defs_material_glyph(m) == 0)
            continue;
        d = hamlet_defs_material_density(m);
        if (d > rd) {
            if (k == i)
                return m;
            k++;
        }
    }
    return -1;
}

static inline int pl_nvein_ore(void)
{
    int n = 0;

    while (pl_vein_ore_at(n) >= 0)
        n++;
    return n;
}

static inline int pl_mat_is_ore(int mat)
{
    int i;

    if (mat <= 0)
        return 0;
    for (i = 0; i < pl_nvein_ore(); i++) {
        if (mat == pl_vein_ore_at(i))
            return 1;
    }
    return 0;
}

/* First ore, for leftover single-ore readers. */
static inline int pl_vein_mat(void)
{
    return pl_vein_ore_at(0);
}

/* The material of a node that has a piece and does not bear back
 * (a tree in the starter tables). */
static inline int pl_wood_mat(void)
{
    int i, n = hamlet_tab_node_count();

    for (i = 0; i < n; i++) {
        const hamlet_node_kind *k = hamlet_tab_node(i);

        if (k != NULL && k->piece >= 0 && k->bears <= 0)
            return k->material;
    }
    return -1;
}

/* The ground that kind grows in (dirt under a tree in the starter
 * tables). */
static inline int pl_soil_mat(void)
{
    int i, n = hamlet_tab_node_count();

    for (i = 0; i < n; i++) {
        const hamlet_node_kind *k = hamlet_tab_node(i);

        if (k != NULL && k->piece >= 0 && k->bears <= 0 &&
            k->nground > 0 && k->ground[0] >= 0)
            return k->ground[0];
    }
    return -1;
}

static inline int pl_mat_is_rock(int mat)
{
    return mat > 0 && (mat == pl_rock_mat() || pl_mat_is_ore(mat) ||
                       mat == pl_wood_mat());
}

/* PLACEHOLDER tree-volume shares, per mille of grown, not book numbers. */
enum {
    HAMLET_TREE_ROOT_PMILLE = 250,
    HAMLET_TREE_STUMP_PMILLE = 125
};

/* Split grown ml into trunk, stump and roots. Roots snap to a fill
 * part, stump to a log; the trunk takes the rest so the three sum
 * to grown. */
static inline void pl_tree_split(long long grown, long log_ml, long part_ml,
                                 long long *trunk, long long *stump,
                                 long long *roots)
{
    long long r = 0, s = 0, t;

    if (grown < 0)
        grown = 0;
    r = grown * HAMLET_TREE_ROOT_PMILLE / 1000;
    s = grown * HAMLET_TREE_STUMP_PMILLE / 1000;
    if (part_ml > 0)
        r = (r / part_ml) * part_ml;
    if (log_ml > 0)
        s = (s / log_ml) * log_ml;
    t = grown - r - s;
    if (t < 0)
        t = 0;
    /* Trunk is in log-sized units; a remainder smaller than a log
     * joins the roots (themselves snapped to a fill part) so the
     * three shares still sum to grown. */
    if (log_ml > 0) {
        long long rem = t % log_ml;

        t -= rem;
        r += rem;
        if (part_ml > 0)
            r = (r / part_ml) * part_ml;
        /* A tree with at least one log of wood keeps an above-ground
         * unit; roots must not swallow the last piece. */
        if (grown >= log_ml && t + s < log_ml) {
            long long need = log_ml - (t + s);

            if (need > r)
                need = r;
            r -= need;
            if (part_ml > 0)
                r = (r / part_ml) * part_ml;
            t = grown - r - s;
            if (t < 0)
                t = 0;
        }
    }
    if (r + s + t > grown) {
        r = grown - s - t;
        if (r < 0)
            r = 0;
    }
    *roots = r;
    *stump = s;
    *trunk = t;
}

/* A held form of this matter, preferring a fill-part's volume. */
static inline int pl_item_form(int mat)
{
    int i, n, found = -1;

    if (mat <= 0)
        return -1;
    n = hamlet_tab_form_count();
    for (i = 0; i < n; i++) {
        const hamlet_form *f = hamlet_tab_form(i);

        if (f == NULL || f->material != mat || f->hands == 0 || f->fixed)
            continue;
        if (f->ml == (long)HAMLET_ML_PER_PART)
            return i;
        if (found < 0)
            found = i;
    }
    return found;
}

/* A held form that is not a node's piece and not a fill part: the
 * catch a fisher lays in the starter tables. */
static inline int pl_catch_form(void)
{
    int i, n = hamlet_tab_form_count(), j, nn = hamlet_tab_node_count();

    for (i = 0; i < n; i++) {
        const hamlet_form *f = hamlet_tab_form(i);
        int piece = 0;

        if (f == NULL || f->hands == 0 || f->fixed || f->ml <= 0)
            continue;
        if (f->ml == (long)HAMLET_ML_PER_PART)
            continue;
        for (j = 0; j < nn; j++) {
            const hamlet_node_kind *k = hamlet_tab_node(j);

            if (k != NULL && k->piece == i) {
                piece = 1;
                break;
            }
        }
        if (!piece)
            return i;
    }
    return -1;
}

/* A tree: it has a piece and does not bear back. Bushes stay on take. */
static inline int pl_is_fell_kind(const hamlet_node_kind *k)
{
    return k != NULL && k->piece >= 0 && k->bears <= 0;
}

static inline int pl_fell_piece(void)
{
    int i, n = hamlet_tab_node_count();

    for (i = 0; i < n; i++) {
        const hamlet_node_kind *k = hamlet_tab_node(i);

        if (pl_is_fell_kind(k))
            return k->piece;
    }
    return -1;
}

/* A form of the same matter and volume as the fell-kind's piece,
 * not held: the trunk is a lying body (not a fixture); the stump
 * is a fixture at the tree (starter tables). */
static inline int pl_chop_form(int want_fixed)
{
    int piece = pl_fell_piece();
    const hamlet_form *log = hamlet_tab_form(piece);
    int wood = pl_wood_mat();
    int i, n = hamlet_tab_form_count();

    if (log == NULL || wood < 0)
        return -1;
    for (i = 0; i < n; i++) {
        const hamlet_form *f = hamlet_tab_form(i);

        if (f != NULL && f->material == wood && f->ml == log->ml &&
            f->hands == 0 && f->fixed == want_fixed)
            return i;
    }
    return -1;
}

static inline int pl_trunk_form(void)
{
    return pl_chop_form(0);
}

static inline int pl_stump_form(void)
{
    return pl_chop_form(1);
}

static inline int pl_is_chop_form(int form)
{
    return form >= 0 && (form == pl_trunk_form() || form == pl_stump_form());
}


/* A kind that bears and has a piece: a bush in the starter tables. */
static inline int pl_bear_kind(void)
{
    int i, n = hamlet_tab_node_count();

    for (i = 0; i < n; i++) {
        const hamlet_node_kind *k = hamlet_tab_node(i);

        if (k != NULL && k->piece >= 0 && k->bears > 0)
            return i;
    }
    return -1;
}

static inline int pl_kind_wants_mat(const hamlet_node_kind *k, int mat)
{
    int i, listed = 0;

    if (k == NULL)
        return 0;
    for (i = 0; i < HAMLET_TAB_GROUND; i++) {
        if (k->ground[i] >= 0) {
            listed = 1;
            if (k->ground[i] == mat)
                return 1;
        }
    }
    return !listed;
}

/* The plate stops, for a reason. The first reason is kept. */
void hamlet_pl_fail(hamlet_plate *p, int why);

/* The stockpile's tiles, numbered in the order of their addresses. */
int hamlet_pl_nstock(const hamlet_plate *p);
int hamlet_pl_stock_index(const hamlet_plate *p, int col);  /* or -1 */
int hamlet_pl_stock_col(const hamlet_plate *p, int i);
long long hamlet_pl_lying_units(const hamlet_plate *p, int col);
long long hamlet_pl_stock_free(const hamlet_plate *p, int i);

/* Nodes */
/* What the node standing at a column holds, in ml, and its kind; -1
 * and kind -1 where none stands. */
long long hamlet_pl_node_amount(const hamlet_plate *p, int col, int *kind);
/* The room the node standing at a column takes from its tile. */
long long hamlet_pl_node_room(const hamlet_plate *p, int col);
/* What a node that came up has grown to after so many days. */
long long hamlet_pl_grown(const hamlet_node_kind *k, long long age);
/* The day a node next grows, or -1 if it is full or never grew. */
long long hamlet_pl_grow_day(const hamlet_node_kind *k,
                             const hamlet_pnode *n);
/* The record of the node at a column, made from the seed's if it had
 * none. NULL where the seed made no node, or out of memory (the plate
 * then stops). The pointer is good until the next call that may add
 * or drop a record. */
hamlet_pnode *hamlet_pl_node_touch(hamlet_plate *p, int col);
/* Drops the record of a node that is again as its seed made it. */
void hamlet_pl_node_settle(hamlet_plate *p, int col);
/* A site of a kind at a column, inserted in address order. 0, or -1. */
int hamlet_pl_site_add(hamlet_plate *p, int col, int kind);

/* Room */
/* Bodies in a column, not counting the creature with id but. */
int hamlet_pl_bodies(const hamlet_plate *p, int col, int but);
/* The room left in the tile above a column's ground: a tile's, less
 * what lies there and the node there, and less the bodies there other
 * than but. May be under 0 for a tile that closed about a body. */
long long hamlet_pl_room(const hamlet_plate *p, int col, int but);
/* 1 if a body may stand in a column, other bodies aside. */
int hamlet_pl_standable(const hamlet_plate *p, int col);
/* What lies or stands in a column changed: whether a body may stand
 * there is asked again, and an empty site there opens or shuts. */
void hamlet_pl_col_changed(hamlet_plate *p, int col);

/* Things */
hamlet_thing *hamlet_pl_thing(hamlet_plate *p, int id);
/* A fresh thing with the next id, zeroed but for the id; NULL out of
 * memory (the plate then stops). Earlier pointers into the things
 * are no good after it. */
hamlet_thing *hamlet_pl_thing_new(hamlet_plate *p);
void hamlet_pl_thing_free(hamlet_plate *p, hamlet_thing *t);
/* The stack of such things lying at a column, or NULL. */
hamlet_thing *hamlet_pl_lying(hamlet_plate *p, int col, int form,
                              int material, int owner);
/* Lays count things at a column: onto the stack alike there, or as a
 * new one. The stack, or NULL out of memory. The caller has seen to
 * the room. */
hamlet_thing *hamlet_pl_lay(hamlet_plate *p, int col, int form, int material,
                            int owner, long count);
/* Takes a lying stack off its tile's books, before it is lifted
 * whole, or count of it before a part is. */
void hamlet_pl_unlay(hamlet_plate *p, hamlet_thing *t, long count);

/* The wheel and the events */
void hamlet_pl_wheel(hamlet_plate *p, long long tick, int node, int key);
/* Takes the earliest filing if it is due by a tick; 1 if it did. */
int hamlet_pl_wheel_pop(hamlet_plate *p, long long tick,
                        struct hamlet_wheel_entry *out);
/* A new event of this tick, zeroed but for the verb, the tick and the
 * fields that mean none; never NULL. */
hamlet_pevent *hamlet_pl_event(hamlet_plate *p, int verb);

/* Reach */
void hamlet_pl_grid(const hamlet_plate *p, hamlet_grid *g,
                    const unsigned char *open);
void hamlet_pl_reach_fresh(hamlet_plate *p);
/* The last day whose growth has run. */
long long hamlet_pl_day_done(const hamlet_plate *p);
/* The whole part of a square root. */
long long hamlet_pl_isqrt(long long v);
/* Floor division, for a place below zero. */
int hamlet_pl_fdiv(int a, int b);

/* Matter grid: fill from the land, or free it. 0, or -1 on memory. */
int hamlet_pl_matter_open(hamlet_plate *p);
void hamlet_pl_matter_close(hamlet_plate *p);
/* Refresh cached mining stroke need/units for one column or the plate. */
void hamlet_pl_mine_refresh(hamlet_plate *p, int x, int y);
void hamlet_pl_mine_fresh(hamlet_plate *p);

#endif
