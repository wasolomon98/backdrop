/*
 * hamlet_plate_tick.c -- the plate's tick (request E1-01, design D to
 * G): the wheel, the minds, the acts and the world's own growth.
 * Provides: hamlet_plate_tick, hamlet_plate_run and hamlet_plate_break.
 * A tick runs in one order (TIME-3): what the wheel files under it is
 * handed over; every creature that is due with nothing in hand
 * chooses, each from the plate as the tick began; then creatures act
 * in order of id, the one that chose first taking up what it chose if
 * it is still there; then, on the first tick of a day, nodes sprout,
 * bear and grow in order of address; then the events are written and
 * the clock moves.
 * Assumptions: ISO C99. Whole numbers only. Work is counted in
 * thousandths of a tick of plain labour and banked at strokes
 * (TIME-6, MAKE-4). No rule here names a record of a table.
 */

/* Local Headers */
#include "hamlet_plate.h"
#include "hamlet_plate_in.h"

/* Standard Headers */
#include <stdlib.h>
#include <limits.h>
#include <string.h>

/* How one tick of an act ended. */
enum {
    GOES_ON = 0,                /* more of it to come; its due is set */
    DONE,                       /* the step ended with this tick */
    NO_TIME,                    /* the step needed no tick at all */
    FAILED                      /* the step cannot be done */
};

/* What a tile says to a body that would enter it. */
enum {
    ENTER_OK = 0,
    ENTER_FULL,                 /* no room while the bodies there stay */
    ENTER_SHUT                  /* no room whoever leaves */
};

/* The steps of each job. */
static const int STAGES[HAMLET_NJOB] = { 0, 2, 4, 2, 2, 2, 2, 2, 2, 2 };

/* The eight neighbours, sides before corners, as the searches take
 * them. */
static const int NDX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
static const int NDY[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };

static int beside(const hamlet_plate *p, int col, int dir)
{
    return pl_col(p, pl_x(p, col) + NDX[dir], pl_y(p, col) + NDY[dir]);
}

/* 1 if two columns are the same or neighbours. */
static int at_arms_length(const hamlet_plate *p, int a, int b)
{
    int dx = pl_x(p, a) - pl_x(p, b), dy = pl_y(p, a) - pl_y(p, b);

    return dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1;
}

static long long mass_mg(int material, long long ml)
{
    /* Kilograms for a cubic metre, times millilitres, is milligrams
     * (MAT-6). */
    return (long long)hamlet_defs_material_density(material) * ml;
}

/* Everything a job reserved is freed, and the creature has no job. */
static void release(hamlet_plate *p, hamlet_creature *c)
{
    if (c->job == HAMLET_JOB_TAKE || c->job == HAMLET_JOB_FELL) {
        int col = pl_col(p, c->job_x, c->job_y);
        int i = col < 0 ? -1 : p->node_at[col];

        if (i >= 0 && p->node[i].reserved == c->id) {
            p->node[i].reserved = 0;
            hamlet_pl_node_settle(p, col);
        }
    }
    if (c->job_thing != 0) {
        hamlet_thing *t = hamlet_pl_thing(p, c->job_thing);

        if (t != NULL && t->reserved == c->id)
            t->reserved = 0;
    }
    if (c->stock >= 0)
        p->stock_reserved[c->stock] -= c->stock_ml;
    c->stock = -1;
    c->stock_ml = 0;
    c->job = HAMLET_JOB_NONE;
    c->stage = 0;
    c->job_x = c->job_y = 0;
    c->job_thing = 0;
    c->freed_mg = 0;
    c->act = HAMLET_ACT_NONE;
    c->act_begin = 0;
    c->act_banked = 0;
    c->nroute = 0;
    c->ox = c->oy = 0;
    c->route_mm = c->walked_mm = 0;
    c->blocked = 0;
}

/* Minds (design G) */
/* What a creature knows as it chooses: where it is, the groups of
 * open ground it can walk into, and the grid as it stands for it,
 * with the tiles that other bodies fill shut. */
typedef struct {
    hamlet_plate *p;
    hamlet_creature *c;
    int own;
    int mine[8], nmine;
    hamlet_grid grid;
} mind;

static void mind_open(mind *m, hamlet_plate *p, hamlet_creature *c)
{
    int i, dir, n = pl_ncol(p);

    m->p = p;
    m->c = c;
    m->own = pl_col(p, c->x, c->y);
    m->nmine = 0;
    hamlet_pl_reach_fresh(p);
    if (p->open[m->own]) {
        m->mine[m->nmine++] = p->reach[m->own];
    } else {
        /* A tile that closed about it: it may still leave, by any
         * step it could take were the tile open. */
        hamlet_grid g;

        p->open[m->own] = 1;
        hamlet_pl_grid(p, &g, p->open);
        for (dir = 0; dir < 8; dir++) {
            int b = beside(p, m->own, dir), seen = 0;

            if (b < 0 || !hamlet_path_step(&g, m->own, b))
                continue;
            for (i = 0; i < m->nmine; i++)
                seen |= m->mine[i] == p->reach[b];
            if (!seen)
                m->mine[m->nmine++] = p->reach[b];
        }
        p->open[m->own] = 0;
    }
    memcpy(p->open2, p->open, (size_t)n);
    for (i = 0; i < p->ncreature; i++) {
        const hamlet_creature *o = &p->creature[i];
        int col;

        if (o->id == 0 || o->id == c->id)
            continue;
        col = pl_col(p, o->x, o->y);
        if (p->open2[col] && hamlet_pl_room(p, col, c->id) < p->body_ml)
            p->open2[col] = 0;
    }
    p->open2[m->own] = 1;
    hamlet_pl_grid(p, &m->grid, p->open2);
}

/* 1 if open ground joins a column to where the creature is, bodies
 * aside. */
static int walks_to(const mind *m, int s)
{
    int i;

    if (s == m->own)
        return 1;
    if (s < 0 || !m->p->open[s])
        return 0;
    for (i = 0; i < m->nmine; i++) {
        if (m->mine[i] == m->p->reach[s])
            return 1;
    }
    return 0;
}

/* 1 if it could stand in a column to work from it: there is room for
 * it there now, and open ground joins it. */
static int stand_ok(const mind *m, int s)
{
    return s >= 0 && m->p->open2[s] && walks_to(m, s);
}

/* 1 if open ground joins a column to a tile it would stand in. */
static int joined(const mind *m, int s, int t)
{
    const hamlet_plate *p = m->p;

    if (t == s)
        return 1;
    if (t < 0 || !p->open[t])
        return 0;
    return p->open[s] ? p->reach[t] == p->reach[s] : walks_to(m, t);
}

/* The first stockpile tile, in the order of addresses, with room
 * nobody has reserved for a thing of so many ml, beside which a body
 * standing at s could come to stand. -1 for none. */
static int first_stock(const mind *m, long long item_ml, int s)
{
    const hamlet_plate *p = m->p;
    int i, dir, n = hamlet_pl_nstock(p);

    for (i = 0; i < n; i++) {
        int col;

        if (hamlet_pl_stock_free(p, i) < item_ml)
            continue;
        col = hamlet_pl_stock_col(p, i);
        for (dir = 0; dir < 8; dir++) {
            int b = beside(p, col, dir);

            if (b >= 0 && joined(m, s, b))
                return i;
        }
    }
    return -1;
}

/* The way the last search found from the creature's column to a
 * column becomes its route. 0, or -1 (the plate then stops). */
static int route_set(hamlet_plate *p, hamlet_creature *c, int from, int to)
{
    int n = 1, at, i;

    for (at = to; at != from; at = p->search.prev[at]) {
        if (at < 0 || n > pl_ncol(p)) {
            hamlet_pl_fail(p, HAMLET_PERR_STATE);
            return -1;
        }
        n++;
    }
    if (n > c->caproute) {
        int *list = realloc(c->route, (size_t)n * sizeof *list);

        if (list == NULL) {
            hamlet_pl_fail(p, HAMLET_PERR_MEMORY);
            return -1;
        }
        c->route = list;
        c->caproute = n;
    }
    for (at = to, i = n - 1; i >= 0; i--) {
        c->route[i] = at;
        if (i > 0)
            at = p->search.prev[at];
    }
    c->nroute = n;
    return 0;
}

static int near(mind *m, int toward)
{
    m->p->searches++;
    return hamlet_path_near(&m->grid, m->own, m->p->want, toward,
                            &m->p->search);
}

/* 1 if a creature may haul a stack at all: it lies outside the
 * stockpile, nobody has reserved it, and one of it can be lifted. */
static int haulable(const hamlet_plate *p, const hamlet_thing *t)
{
    const hamlet_form *f;

    if (t->id == 0 || t->holder != 0 || t->reserved != 0 ||
        hamlet_pl_stock_index(p, pl_col(p, t->x, t->y)) >= 0)
        return 0;
    f = hamlet_tab_form(t->form);
    return f->hands >= 1 && f->hands <= HAMLET_HANDS &&
           mass_mg(t->material, f->ml) <= p->carry_mg;
}

/* The tiles a stack is lifted from: its own and the eight about it.
 * i runs from 0 to 8. */
static int haul_stand(const mind *m, const hamlet_thing *t, int i)
{
    const hamlet_plate *p = m->p;
    int col = pl_col(p, t->x, t->y);
    int s = i == 0 ? col : beside(p, col, i - 1);

    if (!stand_ok(m, s) ||
        first_stock(m, hamlet_tab_occupancy(t->form), s) < 0)
        return -1;
    return s;
}

/* Haul (design G.2): the nearest stack it may haul, then the lower
 * address, then the lower id. 1 if it chose one. */
static int propose_haul(mind *m, hamlet_proposal *pr)
{
    hamlet_plate *p = m->p;
    hamlet_creature *c = m->c;
    const hamlet_thing *best = NULL;
    const hamlet_form *f;
    int i, j, d, any = 0, stand = -1, bcol = -1;
    long long each, fit, count;

    memset(p->want, 0, (size_t)pl_ncol(p));
    for (i = 0; i < p->nthing; i++) {
        if (!haulable(p, &p->thing[i]))
            continue;
        for (j = 0; j < 9; j++) {
            int s = haul_stand(m, &p->thing[i], j);

            if (s >= 0) {
                p->want[s] = 1;
                any = 1;
            }
        }
    }
    if (!any)
        return 0;
    d = near(m, -1);
    if (d == HAMLET_PATH_FAR)
        return 0;
    for (i = 0; i < p->nthing; i++) {
        const hamlet_thing *t = &p->thing[i];
        int col, s0 = -1;

        if (!haulable(p, t))
            continue;
        for (j = 0; j < 9; j++) {
            int s = haul_stand(m, t, j);

            if (s >= 0 && p->search.dist[s] == d && (s0 < 0 || s < s0))
                s0 = s;
        }
        if (s0 < 0)
            continue;
        col = pl_col(p, t->x, t->y);
        if (best == NULL || col < bcol || (col == bcol && t->id < best->id)) {
            best = t;
            bcol = col;
            stand = s0;
        }
    }
    if (best == NULL || route_set(p, c, m->own, stand) != 0)
        return 0;
    f = hamlet_tab_form(best->form);
    each = mass_mg(best->material, f->ml);
    pr->job = HAMLET_JOB_HAUL;
    pr->col = bcol;
    pr->thing = best->id;
    pr->stock = first_stock(m, hamlet_tab_occupancy(best->form), stand);
    /* As many as it can carry, as lie there, and as the tile has
     * room for. */
    count = best->count;
    if (each > 0 && count > p->carry_mg / each)
        count = p->carry_mg / each;
    fit = hamlet_pl_stock_free(p, pr->stock) / hamlet_tab_occupancy(best->form);
    if (count > fit)
        count = fit;
    pr->stock_ml = count * (long long)hamlet_tab_occupancy(best->form);
    return 1;
}

/* 1 if the creature could work a node from a column: it could stand
 * there, and a piece would have room to lie beside it. */
static int take_stand_ok(const mind *m, int s, long long piece_ml)
{
    return stand_ok(m, s) &&
           hamlet_pl_room(m->p, s, m->c->id) - m->p->body_ml >= piece_ml;
}

static int lowest_at(const hamlet_plate *p, int d);

/* 1 if this kind is felled whole (a tree: logs, and it does not bear
 * back). Bushes stay on the take path. */
static int is_fell_kind(const hamlet_node_kind *k)
{
    return pl_is_fell_kind(k);
}

/* 1 if a node may be taken up: it is worked, holds a piece, and
 * nobody has reserved it. Trees are felled, not taken piece by piece. */
static int takeable(const hamlet_plate *p, int col, const char *room_ok)
{
    int kind, i = p->node_at[col];
    long long ml = hamlet_pl_node_amount(p, col, &kind);
    const hamlet_node_kind *k;

    if (kind < 0 || !room_ok[kind] || (i >= 0 && p->node[i].reserved != 0))
        return 0;
    k = hamlet_tab_node(kind);
    return k->piece >= 0 && ml >= k->piece_ml && !is_fell_kind(k);
}

/* Take (design G.2): the nearest node it may work, then the lower
 * address. It works from a tile beside the node in which a piece
 * would have room to lie. 1 if it chose one. */
static int propose_take(mind *m, hamlet_proposal *pr)
{
    hamlet_plate *p = m->p;
    char room_ok[HAMLET_TAB_MAX];
    long long piece;
    int i, dir, kind, d, any = 0, best = -1, stand = -1;
    int nkind = hamlet_tab_node_count(), nstock = hamlet_pl_nstock(p);

    /* A node is worked only while the stockpile has room nobody has
     * reserved for one of its pieces. */
    for (kind = 0; kind < nkind; kind++) {
        const hamlet_node_kind *k = hamlet_tab_node(kind);

        room_ok[kind] = 0;
        for (i = 0; i < nstock && k->piece >= 0 && !room_ok[kind]; i++)
            room_ok[kind] = hamlet_pl_stock_free(p, i) >= hamlet_tab_occupancy(k->piece);
        any |= room_ok[kind];
    }
    if (!any)
        return 0;
    any = 0;
    memset(p->want, 0, (size_t)pl_ncol(p));
    for (i = 0; i < p->nsite; i++) {
        int col = p->site_col[i];

        if (!takeable(p, col, room_ok))
            continue;
        piece = hamlet_tab_node(p->site[col])->piece_ml;
        for (dir = 0; dir < 8; dir++) {
            int s = beside(p, col, dir);

            if (take_stand_ok(m, s, piece)) {
                p->want[s] = 1;
                any = 1;
            }
        }
    }
    if (!any)
        return 0;
    d = near(m, -1);
    if (d == HAMLET_PATH_FAR)
        return 0;
    for (i = 0; i < p->nsite && best < 0; i++) {
        int col = p->site_col[i];

        if (!takeable(p, col, room_ok))
            continue;
        piece = hamlet_tab_node(p->site[col])->piece_ml;
        for (dir = 0; dir < 8; dir++) {
            int s = beside(p, col, dir);

            if (take_stand_ok(m, s, piece) && p->search.dist[s] == d &&
                (stand < 0 || s < stand)) {
                best = col;
                stand = s;
            }
        }
    }
    if (best < 0 || route_set(p, m->c, m->own, stand) != 0)
        return 0;
    pr->job = HAMLET_JOB_TAKE;
    pr->col = best;
    return 1;
}

/* PLACEHOLDER. Seconds of plain labour (work amount) for one act of
 * these jobs, at HAMLET_WORK_PLAIN. Not book numbers. Strokes stay
 * the verb's stroke; work is banked per stroke, not on a fixed clock. */
enum {
    HAMLET_WORK_BUILD_S = 10,
    HAMLET_WORK_MINE_S = 10,
    HAMLET_WORK_FISH_S = 10,
    HAMLET_WORK_PLANT_S = 10,
    HAMLET_WORK_CHOP_S = 10
};

static int fellable(const hamlet_plate *p, int col, int room_ok)
{
    int kind, i = p->node_at[col];
    long long ml = hamlet_pl_node_amount(p, col, &kind);
    const hamlet_node_kind *k;

    if (kind < 0 || !room_ok || (i >= 0 && p->node[i].reserved != 0))
        return 0;
    k = hamlet_tab_node(kind);
    return is_fell_kind(k) && ml >= k->piece_ml;
}

static int propose_fell(mind *m, hamlet_proposal *pr)
{
    hamlet_plate *p = m->p;
    long long piece;
    int i, dir, d, any = 0, best = -1, stand = -1, room_ok = 0;
    int nstock = hamlet_pl_nstock(p);
    const hamlet_form *f = hamlet_tab_form(pl_fell_piece());

    if (f == NULL)
        return 0;
    for (i = 0; i < nstock; i++) {
        if (hamlet_pl_stock_free(p, i) >= hamlet_tab_occupancy(pl_fell_piece()))
            room_ok = 1;
    }
    if (!room_ok)
        return 0;
    memset(p->want, 0, (size_t)pl_ncol(p));
    for (i = 0; i < p->nsite; i++) {
        int col = p->site_col[i];

        if (!fellable(p, col, 1))
            continue;
        piece = hamlet_tab_node(p->site[col])->piece_ml;
        for (dir = 0; dir < 8; dir++) {
            int s = beside(p, col, dir);

            if (take_stand_ok(m, s, piece)) {
                p->want[s] = 1;
                any = 1;
            }
        }
    }
    if (!any)
        return 0;
    d = near(m, -1);
    if (d == HAMLET_PATH_FAR)
        return 0;
    for (i = 0; i < p->nsite && best < 0; i++) {
        int col = p->site_col[i];

        if (!fellable(p, col, 1))
            continue;
        piece = hamlet_tab_node(p->site[col])->piece_ml;
        for (dir = 0; dir < 8; dir++) {
            int s = beside(p, col, dir);

            if (take_stand_ok(m, s, piece) && p->search.dist[s] == d &&
                (stand < 0 || s < stand)) {
                best = col;
                stand = s;
            }
        }
    }
    if (best < 0 || route_set(p, m->c, m->own, stand) != 0)
        return 0;
    pr->job = HAMLET_JOB_FELL;
    pr->col = best;
    return 1;
}

static long long stock_max_free(const hamlet_plate *p)
{
    int i, n = hamlet_pl_nstock(p);
    long long best = 0, free;

    for (i = 0; i < n; i++) {
        free = hamlet_pl_stock_free(p, i);
        if (free > best)
            best = free;
    }
    return best;
}

/* 1 if some haul, take, fell or held load will not fit in the
 * stockpile as it stands. */
static int stock_blocks(mind *m)
{
    hamlet_plate *p = m->p;
    long long room = stock_max_free(p);
    int i, kind;
    const hamlet_form *f;
    const hamlet_thing *held;

    if (m->c->holds != 0) {
        held = hamlet_pl_thing(p, m->c->holds);
        f = held != NULL ? hamlet_tab_form(held->form) : NULL;
        if (f != NULL &&
            hamlet_tab_occupancy(held->form) * held->count > room)
            return 1;
    }
    for (i = 0; i < p->nthing; i++) {
        if (!haulable(p, &p->thing[i]))
            continue;
        f = hamlet_tab_form(p->thing[i].form);
        if (f != NULL && hamlet_tab_occupancy(p->thing[i].form) > room)
            return 1;
    }
    for (i = 0; i < p->nsite; i++) {
        int col = p->site_col[i];
        const hamlet_node_kind *k;

        if (hamlet_pl_node_amount(p, col, &kind) < 0 || kind < 0)
            continue;
        k = hamlet_tab_node(kind);
        if (k == NULL || k->piece < 0)
            continue;
        /* One piece (or, after a fell, one log from a chop) is
         * what has to fit. */
        if ((is_fell_kind(k) || k->piece >= 0) &&
            hamlet_tab_occupancy(k->piece) > room)
            return 1;
    }
    return 0;
}


/* How many of this form the settlement has in the stockpile. */
static long stocked_form(const hamlet_plate *p, int form)
{
    long n = 0;
    int i;

    if (form < 0)
        return 0;
    for (i = 0; i < p->nthing; i++) {
        const hamlet_thing *th = &p->thing[i];

        if (th->id != 0 && th->holder == 0 && th->owner != 0 &&
            th->form == form)
            n += th->count;
    }
    return n;
}

/* Occupancy units of this form in the stockpile. */
static long long stocked_units(const hamlet_plate *p, int form)
{
    const hamlet_form *f = hamlet_tab_form(form);
    long n = stocked_form(p, form);
    int occ;

    if (f == NULL || n == 0)
        return 0;
    occ = f->occupancy;
    if (occ < 1)
        occ = 1;
    return n * (long long)occ;
}


/* 1 if this lying thing is a trunk or stump nobody has reserved. */
static int choppable(const hamlet_thing *t)
{
    if (t->id == 0 || t->holder != 0 || t->reserved != 0 || t->count < 1)
        return 0;
    return pl_is_chop_form(t->form);
}

/* Chop (H4a): the nearest unreserved trunk or stump, standing beside
 * it. 1 if it chose one. */
static int propose_chop(mind *m, hamlet_proposal *pr)
{
    hamlet_plate *p = m->p;
    const hamlet_thing *best = NULL;
    int i, dir, d, any = 0, stand = -1, bcol = -1;

    memset(p->want, 0, (size_t)pl_ncol(p));
    for (i = 0; i < p->nthing; i++) {
        int col, s;

        if (!choppable(&p->thing[i]))
            continue;
        col = pl_col(p, p->thing[i].x, p->thing[i].y);
        for (dir = 0; dir < 8; dir++) {
            s = beside(p, col, dir);
            if (stand_ok(m, s)) {
                p->want[s] = 1;
                any = 1;
            }
        }
    }
    if (!any)
        return 0;
    d = near(m, -1);
    if (d == HAMLET_PATH_FAR)
        return 0;
    for (i = 0; i < p->nthing; i++) {
        const hamlet_thing *t = &p->thing[i];
        int col, s0 = -1, s;

        if (!choppable(t))
            continue;
        col = pl_col(p, t->x, t->y);
        for (dir = 0; dir < 8; dir++) {
            s = beside(p, col, dir);
            if (stand_ok(m, s) && p->search.dist[s] == d &&
                (s0 < 0 || s < s0))
                s0 = s;
        }
        if (s0 < 0)
            continue;
        if (best == NULL || col < bcol || (col == bcol && t->id < best->id)) {
            best = t;
            bcol = col;
            stand = s0;
        }
    }
    if (best == NULL || route_set(p, m->c, m->own, stand) != 0)
        return 0;
    pr->job = HAMLET_JOB_CHOP;
    pr->col = bcol;
    pr->thing = best->id;
    return 1;
}

static int propose_build(mind *m, hamlet_proposal *pr)
{
    hamlet_plate *p = m->p;
    int col, dir, any = 0, d, stand = -1;

    if (!hamlet_plate_stock_can_grow(p) || !stock_blocks(m))
        return 0;
    col = pl_col(p, p->stock_x + p->stock_east, p->stock_y);
    if (col < 0)
        return 0;
    memset(p->want, 0, (size_t)pl_ncol(p));
    for (dir = 0; dir < 8; dir++) {
        int s = beside(p, col, dir);

        if (stand_ok(m, s)) {
            p->want[s] = 1;
            any = 1;
        }
    }
    if (!any)
        return 0;
    d = near(m, col);
    if (d == HAMLET_PATH_FAR)
        return 0;
    stand = lowest_at(p, d);
    if (stand < 0 || route_set(p, m->c, m->own, stand) != 0)
        return 0;
    pr->job = HAMLET_JOB_BUILD;
    pr->col = col;
    return 1;
}

static int propose_mine(mind *m, hamlet_proposal *pr)
{
    hamlet_plate *p = m->p;
    int col, n = pl_ncol(p), dir, any = 0, d, best = -1, stand = -1;
    long long piece, stock_room;

    stock_room = stock_max_free(p);
    if (stock_room <= 0)
        return 0;
    hamlet_pl_mine_fresh(p);
    memset(p->want, 0, (size_t)n);
    for (col = 0; col < n; col++) {
        if (hamlet_pl_stock_index(p, col) >= 0)
            continue;
        piece = p->mine_need[col];
        if (piece <= 0 || (long long)p->mine_units[col] > stock_room)
            continue;
        for (dir = 0; dir < 8; dir++) {
            int s = beside(p, col, dir);

            if (take_stand_ok(m, s, piece)) {
                p->want[s] = 1;
                any = 1;
            }
        }
    }
    if (!any)
        return 0;
    d = near(m, -1);
    if (d == HAMLET_PATH_FAR)
        return 0;
    for (col = 0; col < n && best < 0; col++) {
        if (hamlet_pl_stock_index(p, col) >= 0)
            continue;
        piece = p->mine_need[col];
        if (piece <= 0 || (long long)p->mine_units[col] > stock_room)
            continue;
        for (dir = 0; dir < 8; dir++) {
            int s = beside(p, col, dir);

            if (take_stand_ok(m, s, piece) && p->search.dist[s] == d &&
                (stand < 0 || s < stand)) {
                best = col;
                stand = s;
            }
        }
    }
    if (best < 0 || route_set(p, m->c, m->own, stand) != 0)
        return 0;
    pr->job = HAMLET_JOB_MINE;
    pr->col = best;
    return 1;
}

static int propose_fish(mind *m, hamlet_proposal *pr)
{
    hamlet_plate *p = m->p;
    int catch_form = pl_catch_form();
    const hamlet_form *f = hamlet_tab_form(catch_form);
    int col, n = pl_ncol(p), any = 0, d, best = -1;
    long long piece;

    if (f == NULL ||
        stock_max_free(p) < (long long)hamlet_tab_occupancy(catch_form))
        return 0;
    piece = f->ml;
    memset(p->want, 0, (size_t)n);
    for (col = 0; col < n; col++) {
        int x = pl_x(p, col), y = pl_y(p, col);

        if (!hamlet_plate_is_shore(p, x, y))
            continue;
        if (!stand_ok(m, col) ||
            hamlet_pl_room(p, col, m->c->id) - p->body_ml < piece)
            continue;
        p->want[col] = 1;
        any = 1;
    }
    if (!any)
        return 0;
    d = near(m, -1);
    if (d == HAMLET_PATH_FAR)
        return 0;
    best = lowest_at(p, d);
    if (best < 0 || route_set(p, m->c, m->own, best) != 0)
        return 0;
    pr->job = HAMLET_JOB_FISH;
    pr->col = best;
    return 1;
}

static int propose_plant(mind *m, hamlet_proposal *pr)
{
    hamlet_plate *p = m->p;
    int col, n = pl_ncol(p), kind, any = 0, d, best = -1;
    const hamlet_node_kind *k;

    kind = pl_bear_kind();
    k = hamlet_tab_node(kind);
    if (k == NULL)
        return 0;
    memset(p->want, 0, (size_t)n);
    for (col = 0; col < n; col++) {
        int x = pl_x(p, col), y = pl_y(p, col);
        const hamlet_fill *f;
        int i, mat = -1, nbest = 0, z;

        if (!hamlet_ground_dry(&p->ground, x, y) || p->site[col] >= 0 ||
            hamlet_pl_stock_index(p, col) >= 0 || p->lying_ml[col] != 0 ||
            hamlet_pl_bodies(p, col, m->c->id) != 0)
            continue;
        z = p->ground.top[col];
        f = hamlet_plate_fill(p, x, y, z);
        if (f != NULL) {
            for (i = 0; i < f->nmat; i++) {
                if (f->slot[i].n > nbest) {
                    nbest = (int)f->slot[i].n;
                    mat = (int)f->slot[i].mat;
                }
            }
        }
        if (!pl_kind_wants_mat(k, mat))
            continue;
        if (!stand_ok(m, col))
            continue;
        p->want[col] = 1;
        any = 1;
    }
    if (!any)
        return 0;
    d = near(m, -1);
    if (d == HAMLET_PATH_FAR)
        return 0;
    best = lowest_at(p, d);
    if (best < 0 || route_set(p, m->c, m->own, best) != 0)
        return 0;
    pr->job = HAMLET_JOB_PLANT;
    pr->col = best;
    return 1;
}

/* Of the wanted columns at a distance, the lowest. */
static int lowest_at(const hamlet_plate *p, int d)
{
    int col, n = pl_ncol(p);

    for (col = 0; col < n; col++) {
        if (p->want[col] && p->search.dist[col] == d)
            return col;
    }
    return -1;
}

/* A creature left holding something (design G.5): to the first
 * stockpile tile with room that it can get beside; if the stockpile
 * has no room, or no open ground leads there, down where it stands,
 * or in the nearest tile with room for it. 1 if it chose. */
static int propose_stock(mind *m, hamlet_proposal *pr)
{
    hamlet_plate *p = m->p;
    hamlet_creature *c = m->c;
    const hamlet_thing *held = hamlet_pl_thing(p, c->holds);
    const hamlet_form *f;
    int i, dir, d, s, col, way = 0, any = 0;
    int n = pl_ncol(p), nstock = hamlet_pl_nstock(p);
    long long count;

    if (held == NULL)
        return 0;
    f = hamlet_tab_form(held->form);
    for (i = 0; i < nstock; i++) {
        any = 0;
        if (hamlet_pl_stock_free(p, i) < hamlet_tab_occupancy(held->form))
            continue;
        col = hamlet_pl_stock_col(p, i);
        memset(p->want, 0, (size_t)n);
        for (dir = 0; dir < 8; dir++) {
            s = beside(p, col, dir);
            way |= walks_to(m, s);
            if (stand_ok(m, s)) {
                p->want[s] = 1;
                any = 1;
            }
        }
        if (!any)
            continue;
        d = near(m, col);
        if (d == HAMLET_PATH_FAR)
            continue;
        if (route_set(p, c, m->own, lowest_at(p, d)) != 0)
            return 0;
        count = hamlet_pl_stock_free(p, i) / hamlet_tab_occupancy(held->form);
        if (count > held->count)
            count = held->count;
        pr->job = HAMLET_JOB_STOCK;
        pr->col = col;
        pr->stock = i;
        pr->stock_ml = count * (long long)hamlet_tab_occupancy(held->form);
        return 1;
    }
    /* Open ground leads to a tile with room, and bodies are in the
     * way: wait, and look again. */
    if (way)
        return 0;
    pr->job = HAMLET_JOB_STOCK;
    pr->col = m->own;
    if (hamlet_pl_room(p, m->own, 0) >= f->ml)
        return route_set(p, c, m->own, m->own) == 0;
    any = 0;
    memset(p->want, 0, (size_t)n);
    for (s = 0; s < n; s++) {
        if (s != m->own && stand_ok(m, s) &&
            hamlet_pl_room(p, s, c->id) - p->body_ml >= f->ml) {
            p->want[s] = 1;
            any = 1;
        }
    }
    if (!any)
        return 0;
    d = near(m, -1);
    if (d == HAMLET_PATH_FAR)
        return 0;
    pr->col = lowest_at(p, d);
    return route_set(p, c, m->own, pr->col) == 0;
}

/* What a creature would do, from the plate as it stands. Changes
 * nothing that is state: the route it would walk is kept in its own
 * buffer, and is no route until the choice is taken up. */
static void propose(hamlet_plate *p, hamlet_creature *c, hamlet_proposal *pr)
{
    mind m;
    int chose;

    memset(pr, 0, sizeof *pr);
    pr->stock = -1;
    c->nroute = 0;
    mind_open(&m, p, c);
    if (c->holds != 0)
        chose = (!p->board && propose_build(&m, pr)) ||
                propose_stock(&m, pr);
    else if (p->board)
        chose = propose_haul(&m, pr) ||
                propose_chop(&m, pr) ||
                propose_fell(&m, pr) || propose_take(&m, pr);
    else {
        /* Grow first when the stockpile cannot take what is waiting,
         * so goods do not pile on the strip the stockpile would
         * grow onto, and the loop never stalls. */
        chose = propose_build(&m, pr) ||
                propose_haul(&m, pr);
        /* PLACEHOLDER reserve thresholds, in occupancy units not
         * item counts (Solomon, 21 November 2026, 1:57 PM CT). Once
         * the settlement has a wood pile, some work goes to fishing,
         * mining, and taking (so a bush can bear) rather than only
         * felling the next tree. */
        if (!chose && stocked_units(p, pl_fell_piece()) >= 64) {
            if (stocked_form(p, pl_catch_form()) < 1)
                chose = propose_fish(&m, pr);
            if (!chose && stocked_units(p, pl_item_form(pl_rock_mat())) < 32)
                chose = propose_mine(&m, pr);
            if (!chose)
                chose = propose_take(&m, pr);
        }
        if (!chose)
            chose = propose_chop(&m, pr) ||
                    propose_fell(&m, pr) || propose_take(&m, pr);
        if (!chose && stocked_form(p, pl_catch_form()) < 1)
            chose = propose_fish(&m, pr);
        if (!chose)
            chose = propose_mine(&m, pr) || propose_fish(&m, pr) ||
                    propose_plant(&m, pr);
    }
    if (!chose) {
        pr->job = HAMLET_JOB_NONE;
        pr->stock = -1;
        c->nroute = 0;
        if (p->probe != NULL)
            p->probe(p, c->id, p->probe_arg);
    }
}

/* Takes up what was chosen, if it is all still there: a creature
 * with a lower id may have taken it this tick (design G.4). 1 if it
 * did. */
static int commit(hamlet_plate *p, hamlet_creature *c,
                  const hamlet_proposal *pr)
{
    hamlet_pnode *n;
    hamlet_thing *t;
    const hamlet_node_kind *k;
    int kind, i, room = 0;

    if (pr->stock >= 0 && hamlet_pl_stock_free(p, pr->stock) < pr->stock_ml)
        return 0;
    switch (pr->job) {
    case HAMLET_JOB_TAKE:
        if (hamlet_pl_node_amount(p, pr->col, &kind) < 0 || kind < 0)
            return 0;
        k = hamlet_tab_node(kind);
        for (i = 0; i < hamlet_pl_nstock(p); i++)
            room |= hamlet_pl_stock_free(p, i) >= hamlet_tab_occupancy(k->piece);
        n = hamlet_pl_node_touch(p, pr->col);
        if (!room || n == NULL || n->reserved != 0 ||
            n->grown - n->taken < k->piece_ml) {
            hamlet_pl_node_settle(p, pr->col);
            return 0;
        }
        n->reserved = c->id;
        break;
    case HAMLET_JOB_HAUL:
        t = hamlet_pl_thing(p, pr->thing);
        if (t == NULL || !haulable(p, t) || pr->stock < 0 ||
            pr->stock_ml <= 0)
            return 0;
        t->reserved = c->id;
        c->job_thing = t->id;
        break;
    case HAMLET_JOB_STOCK:
        if (c->holds == 0)
            return 0;
        break;
    case HAMLET_JOB_FELL:
        if (hamlet_pl_node_amount(p, pr->col, &kind) < 0 || kind < 0)
            return 0;
        k = hamlet_tab_node(kind);
        if (k == NULL || !is_fell_kind(k))
            return 0;
        n = hamlet_pl_node_touch(p, pr->col);
        if (n == NULL || n->reserved != 0 ||
            n->grown - n->taken < k->piece_ml) {
            hamlet_pl_node_settle(p, pr->col);
            return 0;
        }
        n->reserved = c->id;
        break;
    case HAMLET_JOB_BUILD:
        if (!hamlet_plate_stock_can_grow(p))
            return 0;
        break;
    case HAMLET_JOB_MINE:
        hamlet_pl_mine_fresh(p);
        if (p->mine_need[pr->col] <= 0 ||
            stock_max_free(p) < (long long)p->mine_units[pr->col])
            return 0;
        break;
    case HAMLET_JOB_FISH:
        if (!hamlet_plate_is_shore(p, pl_x(p, pr->col), pl_y(p, pr->col)) ||
            stock_max_free(p) < (long long)hamlet_tab_occupancy(pl_catch_form()))
            return 0;
        break;
    case HAMLET_JOB_PLANT:
        break;
    case HAMLET_JOB_CHOP:
        t = hamlet_pl_thing(p, pr->thing);
        if (t == NULL || t->reserved != 0 || t->holder != 0)
            return 0;
        t->reserved = c->id;
        c->job_thing = t->id;
        break;
    default:
        return 0;
    }
    if (pr->stock >= 0) {
        p->stock_reserved[pr->stock] += pr->stock_ml;
        c->stock = pr->stock;
        c->stock_ml = pr->stock_ml;
    }
    c->job = pr->job;
    c->stage = 0;
    c->job_x = pl_x(p, pr->col);
    c->job_y = pl_y(p, pr->col);
    c->freed_mg = 0;
    return 1;
}

/* Walking (TIME-9) */
static int centre(int tile)
{
    return tile * PL_TILE_MM + PL_TILE_MM / 2;
}

/* The length of the route's leg that ends at its i-th column: the
 * first from where the walk began, the rest from centre to centre. */
static long long leg_mm(const hamlet_plate *p, const hamlet_creature *c, int i)
{
    int a = c->route[i - 1], b = c->route[i];

    if (i == 1) {
        long long dx = centre(pl_x(p, b)) - c->ox;
        long long dy = centre(pl_y(p, b)) - c->oy;

        return hamlet_pl_isqrt(dx * dx + dy * dy);
    }
    return (pl_x(p, a) != pl_x(p, b) && pl_y(p, a) != pl_y(p, b))
               ? HAMLET_STEP_DIAGONAL : HAMLET_STEP_SIDE;
}

static void walk_begin(const hamlet_plate *p, hamlet_creature *c, long long t)
{
    int i;

    c->act = HAMLET_ACT_WALK;
    c->act_begin = t;
    c->ox = c->mx;
    c->oy = c->my;
    c->walked_mm = 0;
    c->route_mm = 0;
    c->blocked = 0;
    for (i = 1; i < c->nroute; i++)
        c->route_mm += leg_mm(p, c, i);
}

static void walk_end(hamlet_creature *c)
{
    c->nroute = 0;
    c->ox = c->oy = 0;
    c->route_mm = c->walked_mm = 0;
    c->blocked = 0;
}

/* The point so far along the route. */
static void walk_point(const hamlet_plate *p, const hamlet_creature *c,
                       long long w, int *x, int *y)
{
    long long ax = c->ox, ay = c->oy, at = 0;
    int i;

    for (i = 1; i < c->nroute; i++) {
        long long bx = centre(pl_x(p, c->route[i]));
        long long by = centre(pl_y(p, c->route[i]));
        long long len = leg_mm(p, c, i);

        if (w < at + len) {
            *x = (int)(ax + (bx - ax) * (w - at) / len);
            *y = (int)(ay + (by - ay) * (w - at) / len);
            return;
        }
        at += len;
        ax = bx;
        ay = by;
    }
    *x = (int)ax;
    *y = (int)ay;
}

/* What the tile (tx, ty) says to a body that would cross into it from
 * the tile beside it that it is in (WORLD-7, WORLD-8). */
static int enter(const hamlet_plate *p, const hamlet_creature *c, int tx,
                 int ty)
{
    int col = pl_col(p, tx, ty);

    if (col < 0 || !hamlet_ground_dry(&p->ground, tx, ty) ||
        hamlet_pl_stock_index(p, col) >= 0 ||
        HAMLET_ML_PER_TILE - p->lying_ml[col] - hamlet_pl_node_room(p, col) <
            p->body_ml)
        return ENTER_SHUT;
    /* A corner is not cut. */
    if (tx != c->x && ty != c->y &&
        (!hamlet_pl_standable(p, pl_col(p, tx, c->y)) ||
         !hamlet_pl_standable(p, pl_col(p, c->x, ty))))
        return ENTER_SHUT;
    return hamlet_pl_room(p, col, c->id) < p->body_ml ? ENTER_FULL : ENTER_OK;
}

static int run_walk(hamlet_plate *p, hamlet_creature *c, long long t)
{
    long long left = p->speed;

    if (c->nroute < 2 || c->route_mm == 0) {
        walk_end(c);
        return NO_TIME;
    }
    /* A quarter of a tile at a time, so that no tile is stepped
     * over. */
    while (left > 0 && c->walked_mm < c->route_mm) {
        long long step = left < HAMLET_CELL_MM ? left : HAMLET_CELL_MM;
        int x, y, tx, ty;

        if (step > c->route_mm - c->walked_mm)
            step = c->route_mm - c->walked_mm;
        walk_point(p, c, c->walked_mm + step, &x, &y);
        tx = hamlet_pl_fdiv(x, PL_TILE_MM);
        ty = hamlet_pl_fdiv(y, PL_TILE_MM);
        if (tx != c->x || ty != c->y) {
            int r = enter(p, c, tx, ty);

            if (r == ENTER_SHUT)
                return FAILED;
            if (r == ENTER_FULL) {
                /* It waits where it is, and gives up after as long
                 * as a creature with nothing to do waits. */
                if (++c->blocked >= hamlet_tab_verb(HAMLET_DO_WAIT)->time_ticks)
                    return FAILED;
                c->due = t + 1;
                return GOES_ON;
            }
            c->x = tx;
            c->y = ty;
            c->z = pl_z(p, pl_col(p, tx, ty));
        }
        c->mx = x;
        c->my = y;
        c->mz = c->z * PL_TILE_MM;
        c->walked_mm += step;
        left -= step;
    }
    c->blocked = 0;
    if (c->walked_mm >= c->route_mm) {
        walk_end(c);
        return DONE;
    }
    c->due = t + 1;
    return GOES_ON;
}

/* Work (MAKE-1 to MAKE-6) */
/* 1 if this tick ends a stroke of the act; if not, the creature is
 * next due at the tick that does. */
static int stroke_ends(hamlet_creature *c, long long t, int stroke_ticks)
{
    long long so_far = t - c->act_begin + 1;

    if (so_far % stroke_ticks == 0)
        return 1;
    c->due = c->act_begin + (so_far / stroke_ticks + 1) * stroke_ticks - 1;
    return 0;
}

static void event_node(hamlet_pevent *e, const hamlet_plate *p, int col)
{
    e->node = 1;
    e->nx = pl_x(p, col);
    e->ny = pl_y(p, col);
    e->nz = pl_z(p, col);
}

static void event_at(hamlet_pevent *e, const hamlet_plate *p, int col)
{
    e->x = pl_x(p, col);
    e->y = pl_y(p, col);
    e->z = pl_z(p, col);
}

/* Taking (MAKE-6, MAKE-10): work is banked on the node at each
 * stroke, and when it reaches a piece's cost one piece comes free
 * into the worker's tile. */
static int run_take(hamlet_plate *p, hamlet_creature *c, long long t)
{
    const hamlet_verb *v = hamlet_tab_verb(HAMLET_DO_TAKE);
    int col = pl_col(p, c->job_x, c->job_y), own = pl_col(p, c->x, c->y);
    int i = col < 0 ? -1 : p->node_at[col];
    hamlet_pnode *n;
    const hamlet_node_kind *k;
    const hamlet_form *f;
    hamlet_thing *piece;
    hamlet_pevent *e;
    long long each, left;

    if (!stroke_ends(c, t, v->stroke_ticks))
        return GOES_ON;
    if (i < 0 || p->node[i].reserved != c->id || !p->node[i].standing)
        return FAILED;
    n = &p->node[i];
    k = hamlet_tab_node(n->kind);
    f = hamlet_tab_form(k->piece);
    if (n->grown - n->taken < f->ml)
        return FAILED;
    /* Work is banked toward the next piece, and no further: a piece
     * that is owed and has not come free is not worked again. */
    if (n->banked < k->work_units)
        n->banked += (long long)c->rate * v->stroke_ticks;
    if (n->banked < k->work_units) {
        c->due = t + v->stroke_ticks;
        return GOES_ON;
    }
    /* A piece is owed. With no room for it underfoot the step stops
     * here, its work still banked (design F.3). */
    if (hamlet_pl_room(p, own, 0) < f->ml)
        return FAILED;
    n->banked -= k->work_units;
    n->taken += f->ml;
    if (k->bears > 0 && n->bear_day < 0) {
        n->bear_day = hamlet_cal_day(t) + k->bears;
        hamlet_pl_wheel(p, hamlet_cal_day_tick(n->bear_day), 1, col);
    }
    left = n->grown - n->taken;
    piece = hamlet_pl_lay(p, own, k->piece, k->material, 0, 1);
    if (piece == NULL)
        return FAILED;
    e = hamlet_pl_event(p, HAMLET_PEV_TAKE);
    e->who = c->id;
    event_node(e, p, col);
    e->thing = piece->id;
    e->form = k->piece;
    e->material = k->material;
    e->count = 1;
    e->ml = f->ml;
    event_at(e, p, own);
    each = mass_mg(k->material, f->ml);
    c->freed_mg += each;
    if (left == 0 && k->bears <= 0) {
        /* Its last: the node is gone and its site is empty
         * (WORLD-18). */
        e = hamlet_pl_event(p, HAMLET_PEV_SPENT);
        e->who = c->id;
        event_node(e, p, col);
        e->material = k->material;
        event_at(e, p, col);
        n = &p->node[p->node_at[col]];
        n->standing = 0;
        n->born = -1;
        n->grown = n->taken = n->banked = 0;
        n->bear_day = -1;
        n->sprout_day = -1;
        n->reserved = 0;
        p->spent++;
        hamlet_pl_col_changed(p, col);
        return DONE;
    }
    hamlet_pl_col_changed(p, col);
    /* It goes on until it has freed as much as it can carry at once,
     * or the node has no more (design G.2). */
    if (left < f->ml || c->freed_mg + each > p->carry_mg)
        return DONE;
    c->due = t + v->stroke_ticks;
    return GOES_ON;
}

/* 1 when the work of a lift or a put is done at this stroke. */
static int act_done(hamlet_creature *c, long long t, const hamlet_verb *v)
{
    if (!stroke_ends(c, t, v->stroke_ticks))
        return 0;
    c->act_banked += (long long)c->rate * v->stroke_ticks;
    if (c->act_banked >= v->work_units)
        return 1;
    c->due = t + v->stroke_ticks;
    return 0;
}

/* Lifting (THING-8, THING-9): as many of the stack as its load
 * allows and it has room reserved for, in one act. */
static int run_lift(hamlet_plate *p, hamlet_creature *c, long long t)
{
    hamlet_thing *lies = hamlet_pl_thing(p, c->job_thing), *held;
    const hamlet_form *f;
    hamlet_pevent *e;
    long long each;
    long count;
    int col, form, material;

    if (!act_done(c, t, hamlet_tab_verb(HAMLET_DO_LIFT)))
        return GOES_ON;
    if (lies == NULL || lies->holder != 0 || lies->reserved != c->id ||
        c->holds != 0)
        return FAILED;
    col = pl_col(p, lies->x, lies->y);
    if (!at_arms_length(p, col, pl_col(p, c->x, c->y)))
        return FAILED;
    form = lies->form;
    material = lies->material;
    f = hamlet_tab_form(form);
    each = mass_mg(material, f->ml);
    count = lies->count;
    if (each > 0 && count > p->carry_mg / each)
        count = (long)(p->carry_mg / each);
    if (count > c->stock_ml / hamlet_tab_occupancy(form))
        count = (long)(c->stock_ml / hamlet_tab_occupancy(form));
    if (count < 1)
        return FAILED;
    hamlet_pl_unlay(p, lies, count);
    if (count == lies->count) {
        held = lies;
    } else {
        /* A part of the stack: what stays keeps its id and is free
         * for the next hauler; what is lifted is a new thing. */
        lies->count -= count;
        lies->reserved = 0;
        held = hamlet_pl_thing_new(p);
        if (held == NULL)
            return FAILED;
        held->form = form;
        held->material = material;
        held->count = count;
    }
    held->holder = c->id;
    held->reserved = 0;
    held->owner = 0;
    held->x = held->y = held->z = 0;
    c->holds = held->id;
    c->job_thing = 0;
    e = hamlet_pl_event(p, HAMLET_PEV_LIFT);
    e->who = c->id;
    e->thing = held->id;
    e->form = form;
    e->material = material;
    e->count = count;
    e->ml = count * f->ml;
    event_at(e, p, col);
    return DONE;
}

/* Putting (THING-5, THING-11): into the stockpile tile it reserved
 * room in, where what is put becomes the settlement's; or, with none
 * reserved, down where it stands. */
static int run_put(hamlet_plate *p, hamlet_creature *c, long long t)
{
    hamlet_thing *held = hamlet_pl_thing(p, c->holds), *stack;
    const hamlet_form *f;
    hamlet_pevent *e;
    int own = pl_col(p, c->x, c->y), col = own, owner = 0, form, material;
    int id;
    long count;
    long long room;

    if (!act_done(c, t, hamlet_tab_verb(HAMLET_DO_PUT)))
        return GOES_ON;
    if (held == NULL)
        return FAILED;
    form = held->form;
    material = held->material;
    f = hamlet_tab_form(form);
    count = held->count;
    if (c->stock >= 0) {
        col = hamlet_pl_stock_col(p, c->stock);
        if (!at_arms_length(p, col, own))
            return FAILED;
        owner = 1;
        room = HAMLET_ML_PER_TILE - p->lying_ml[col];
        if (count > c->stock_ml / hamlet_tab_occupancy(form))
            count = (long)(c->stock_ml / hamlet_tab_occupancy(form));
    } else {
        room = hamlet_pl_room(p, own, 0);
    }
    if (count > room / f->ml)
        count = (long)(room / f->ml);
    if (count < 1)
        return FAILED;
    stack = hamlet_pl_lying(p, col, form, material, owner);
    if (stack == NULL && count == held->count) {
        /* The whole of it, where nothing alike lies: the thing
         * itself is put down, and keeps its id. */
        held->holder = 0;
        held->owner = owner;
        held->x = pl_x(p, col);
        held->y = pl_y(p, col);
        held->z = pl_z(p, col);
        id = held->id;
        c->holds = 0;
        p->lying_ml[col] += count * f->ml;
        hamlet_pl_col_changed(p, col);
    } else {
        stack = hamlet_pl_lay(p, col, form, material, owner, count);
        if (stack == NULL)
            return FAILED;
        id = stack->id;
        held = hamlet_pl_thing(p, c->holds);
        held->count -= count;
        if (held->count == 0) {
            hamlet_pl_thing_free(p, held);
            c->holds = 0;
        }
    }
    if (c->stock >= 0) {
        p->stock_reserved[c->stock] -= c->stock_ml;
        c->stock = -1;
        c->stock_ml = 0;
    }
    e = hamlet_pl_event(p, HAMLET_PEV_PUT);
    e->who = c->id;
    e->thing = id;
    e->form = form;
    e->material = material;
    e->count = count;
    e->ml = count * f->ml;
    e->owner = owner;
    event_at(e, p, col);
    return DONE;
}

/* A creature's turn */
/* The way from where it stands to a tile beside the stockpile tile
 * it reserved room in. 0, or -1 for no way. */
static int route_to_stock(hamlet_plate *p, hamlet_creature *c)
{
    mind m;
    int dir, d, any = 0, col = hamlet_pl_stock_col(p, c->stock);

    mind_open(&m, p, c);
    memset(p->want, 0, (size_t)pl_ncol(p));
    for (dir = 0; dir < 8; dir++) {
        int s = beside(p, col, dir);

        if (stand_ok(&m, s)) {
            p->want[s] = 1;
            any = 1;
        }
    }
    if (!any)
        return -1;
    d = near(&m, col);
    if (d == HAMLET_PATH_FAR)
        return -1;
    return route_set(p, c, m.own, lowest_at(p, d));
}

/* Per-stroke speed from attribute, skill and tool (PLACEHOLDER
 * weights). TAKE, LIFT and PUT still use c->rate. */
static int worker_speed(const hamlet_plate *p, const hamlet_creature *c,
                        int skill)
{
    const hamlet_kind *k = hamlet_defs_kind(c->kind);
    int attr = HAMLET_WORK_ATTR_BASE, bonus, tool, key, i;

    key = hamlet_skill_attr(skill);
    if (k != NULL && key >= 0 && key < HAMLET_NATTR)
        attr = k->attr[key];
    bonus = hamlet_skills_bonus(&c->skills, skill);
    tool = HAMLET_WORK_TOOL_BARE;
    if (c->holds != 0) {
        for (i = 0; i < p->nthing; i++) {
            if (p->thing[i].id == c->holds) {
                tool = hamlet_work_tool_factor(p->thing[i].form, skill);
                break;
            }
        }
    }
    {
        int speed = hamlet_work_speed(attr, bonus, tool);
        long long rate = c->rate;

        /* c->rate is the creature's own per-mille (MAKE-3). Skill,
         * attribute and tool scale that rate; a test that halves it
         * still halves the work. */
        if (rate < 0)
            rate = 0;
        return (int)((long long)speed * rate / (long long)HAMLET_RATE_PLAIN);
    }
}

/* Work banked like a lift, then one act. Amounts are placeholders. */
static int run_work_s(hamlet_plate *p, hamlet_creature *c, long long t,
                      int seconds, int skill)
{
    const hamlet_verb *v = hamlet_tab_verb(HAMLET_DO_TAKE);
    long long need = (long long)seconds * HAMLET_WORK_UNIT;
    int rate = worker_speed(p, c, skill);

    if (!stroke_ends(c, t, v->stroke_ticks))
        return GOES_ON;
    c->act_banked += (long long)rate * v->stroke_ticks;
    if (c->act_banked >= need)
        return 1;
    c->due = t + v->stroke_ticks;
    return GOES_ON;
}

static int run_fell(hamlet_plate *p, hamlet_creature *c, long long t)
{
    const hamlet_verb *v = hamlet_tab_verb(HAMLET_DO_TAKE);
    int col = pl_col(p, c->job_x, c->job_y);
    int i = col < 0 ? -1 : p->node_at[col];
    hamlet_pnode *n;
    const hamlet_node_kind *k;
    long long left, need, pieces;
    int bonus;

    if (!stroke_ends(c, t, v->stroke_ticks))
        return GOES_ON;
    if (i < 0 || p->node[i].reserved != c->id || !p->node[i].standing)
        return FAILED;
    n = &p->node[i];
    k = hamlet_tab_node(n->kind);
    if (k == NULL || !is_fell_kind(k))
        return FAILED;
    left = n->grown - n->taken;
    pieces = k->piece_ml > 0 ? left / k->piece_ml : 1;
    if (pieces < 1)
        pieces = 1;
    need = pieces * k->work_units;
    if (n->banked < need)
        n->banked += (long long)worker_speed(p, c, HAMLET_SKILL_CHOPPING)
                      * v->stroke_ticks;
    if (n->banked < need) {
        c->due = t + v->stroke_ticks;
        return GOES_ON;
    }
    bonus = hamlet_skills_bonus(&c->skills, HAMLET_SKILL_CHOPPING);
    if (bonus < 0)
        bonus = 0;
    if (hamlet_plate_fell_at(p, c->job_x, c->job_y, c->id, t, bonus) != 0)
        return FAILED;
    return DONE;
}

static int run_build(hamlet_plate *p, hamlet_creature *c, long long t)
{
    int r = run_work_s(p, c, t, HAMLET_WORK_BUILD_S, HAMLET_SKILL_CONSTRUCTION);

    if (r != 1)
        return r;
    if (hamlet_plate_stock_grow(p) != 0)
        return FAILED;
    return DONE;
}

static int run_mine(hamlet_plate *p, hamlet_creature *c, long long t)
{
    int own = pl_col(p, c->x, c->y);
    int r = run_work_s(p, c, t, HAMLET_WORK_MINE_S, HAMLET_SKILL_MINING);

    if (r != 1)
        return r;
    if (hamlet_plate_mine_at(p, c->job_x, c->job_y, own) != 0)
        return FAILED;
    return DONE;
}

static int run_fish_job(hamlet_plate *p, hamlet_creature *c, long long t)
{
    int own = pl_col(p, c->x, c->y);
    int r = run_work_s(p, c, t, HAMLET_WORK_FISH_S, HAMLET_SKILL_FISHING);

    if (r != 1)
        return r;
    if (hamlet_plate_fish_at(p, own) != 0)
        return FAILED;
    return DONE;
}

static int run_plant(hamlet_plate *p, hamlet_creature *c, long long t)
{
    int r = run_work_s(p, c, t, HAMLET_WORK_PLANT_S, HAMLET_SKILL_PLANTING);

    if (r != 1)
        return r;
    if (hamlet_plate_plant_at(p, c->job_x, c->job_y) != 0)
        return FAILED;
    return DONE;
}

/* Chop a reserved trunk or stump thing into one log per completed act. */
static int run_chop(hamlet_plate *p, hamlet_creature *c, long long t)
{
    int r = run_work_s(p, c, t, HAMLET_WORK_CHOP_S, HAMLET_SKILL_CHOPPING);

    if (r != 1)
        return r;
    if (hamlet_plate_chop_at(p, c->job_thing, c->id) != 0)
        return FAILED;
    return DONE;
}

/* Begins the step its job and stage name, in tick t. 0, or -1 if the
 * step cannot begin. */
static int begin(hamlet_plate *p, hamlet_creature *c, long long t)
{
    int own = pl_col(p, c->x, c->y);
    int target = pl_col(p, c->job_x, c->job_y);
    int act = HAMLET_ACT_NONE;

    switch (c->job) {
    case HAMLET_JOB_TAKE:
        act = c->stage == 0 ? HAMLET_ACT_WALK : HAMLET_ACT_WORK;
        /* At arm's length, and not from the node's own tile. */
        if (c->stage == 1 && (own == target || !at_arms_length(p, own, target)))
            return -1;
        break;
    case HAMLET_JOB_HAUL:
        if (c->stage == 0) {
            act = HAMLET_ACT_WALK;
        } else if (c->stage == 1) {
            act = HAMLET_ACT_LIFTING;
        } else if (c->stage == 2) {
            if (c->stock < 0 || route_to_stock(p, c) != 0)
                return -1;
            act = HAMLET_ACT_WALK;
        } else {
            act = HAMLET_ACT_PUTTING;
        }
        break;
    case HAMLET_JOB_STOCK:
        act = c->stage == 0 ? HAMLET_ACT_WALK : HAMLET_ACT_PUTTING;
        break;
    case HAMLET_JOB_FELL:
    case HAMLET_JOB_BUILD:
    case HAMLET_JOB_MINE:
    case HAMLET_JOB_CHOP:
        act = c->stage == 0 ? HAMLET_ACT_WALK : HAMLET_ACT_WORK;
        if (c->stage == 1 && (own == target || !at_arms_length(p, own, target)))
            return -1;
        break;
    case HAMLET_JOB_FISH:
    case HAMLET_JOB_PLANT:
        act = c->stage == 0 ? HAMLET_ACT_WALK : HAMLET_ACT_WORK;
        if (c->stage == 1 && own != target)
            return -1;
        break;
    default:
        return -1;
    }
    if (act == HAMLET_ACT_WALK) {
        walk_begin(p, c, t);
    } else {
        c->act = act;
        c->act_begin = t;
        c->act_banked = 0;
    }
    return 0;
}

static int run(hamlet_plate *p, hamlet_creature *c, long long t)
{
    switch (c->act) {
    case HAMLET_ACT_WALK:
        return run_walk(p, c, t);
    case HAMLET_ACT_WORK:
        if (c->job == HAMLET_JOB_FELL)
            return run_fell(p, c, t);
        if (c->job == HAMLET_JOB_BUILD)
            return run_build(p, c, t);
        if (c->job == HAMLET_JOB_MINE)
            return run_mine(p, c, t);
        if (c->job == HAMLET_JOB_CHOP)
            return run_chop(p, c, t);
        if (c->job == HAMLET_JOB_FISH)
            return run_fish_job(p, c, t);
        if (c->job == HAMLET_JOB_PLANT)
            return run_plant(p, c, t);
        return run_take(p, c, t);
    case HAMLET_ACT_LIFTING:
        return run_lift(p, c, t);
    case HAMLET_ACT_PUTTING:
        return run_put(p, c, t);
    default:
        return FAILED;
    }
}

/* A step could not be done (design G.5): the job is dropped, what it
 * reserved is freed, and the creature chooses again at the next
 * tick. */
static void drop(hamlet_plate *p, hamlet_creature *c, long long t)
{
    hamlet_pevent *e = hamlet_pl_event(p, HAMLET_PEV_DROP);

    e->who = c->id;
    e->job = c->job;
    event_at(e, p, pl_col(p, c->x, c->y));
    p->drops++;
    release(p, c);
    c->due = t + 1;
}

static void turn(hamlet_plate *p, hamlet_creature *c, long long t,
                 int decided)
{
    hamlet_pevent *e;

    if (decided) {
        const hamlet_proposal *pr = &p->prop[c->id - 1];

        if (pr->job == HAMLET_JOB_NONE) {
            /* Nothing to do: it waits, and looks again. It says so
             * the first time only. */
            const hamlet_verb *v = hamlet_tab_verb(HAMLET_DO_WAIT);

            c->act = HAMLET_ACT_WAITING;
            c->act_begin = t;
            c->due = t + v->time_ticks;
            p->waited += v->time_ticks;
            if (!c->idle) {
                c->idle = 1;
                e = hamlet_pl_event(p, HAMLET_PEV_IDLE);
                e->who = c->id;
                event_at(e, p, pl_col(p, c->x, c->y));
            }
            return;
        }
        if (!commit(p, c, pr)) {
            c->nroute = 0;
            c->due = t + 1;
            return;
        }
        c->idle = 0;
        e = hamlet_pl_event(p, HAMLET_PEV_JOB);
        e->who = c->id;
        e->job = c->job;
        if (c->job == HAMLET_JOB_TAKE)
            event_node(e, p, pr->col);
        e->thing = c->job == HAMLET_JOB_HAUL ? c->job_thing : c->holds;
        event_at(e, p, pr->col);
    }
    for (;;) {
        int r;

        if (c->act == HAMLET_ACT_NONE && begin(p, c, t) != 0) {
            drop(p, c, t);
            return;
        }
        r = run(p, c, t);
        if (r == GOES_ON)
            return;
        if (r == FAILED) {
            drop(p, c, t);
            return;
        }
        c->act = HAMLET_ACT_NONE;
        c->act_begin = 0;
        c->act_banked = 0;
        c->stage++;
        if (c->stage >= STAGES[c->job]) {
            release(p, c);
            c->due = t + 1;
            return;
        }
        if (r == DONE) {
            c->due = t + 1;
            return;
        }
        /* The step needed no tick: the next begins in this one. */
    }
}

/* The world's own (TIME-13): on the first tick of a day, each node
 * that is due sprouts, bears or grows. */
static void node_day(hamlet_plate *p, int col, long long day)
{
    int i = p->node_at[col];
    hamlet_pnode *n;
    const hamlet_node_kind *k;
    hamlet_pevent *e;
    long long next;

    if (i < 0)
        return;
    n = &p->node[i];
    k = hamlet_tab_node(n->kind);
    if (!n->standing) {
        if (n->sprout_day != day)
            return;
        /* A body standing on the site would overflow the tile when
         * a rooted form comes up; wait one day. */
        if (hamlet_pl_bodies(p, col, 0) != 0) {
            n->sprout_day = day + 1;
            hamlet_pl_wheel(p, hamlet_cal_day_tick(n->sprout_day), 1, col);
            return;
        }
        /* A node comes up, with nothing (WORLD-32). */
        n->standing = 1;
        n->born = day;
        n->grown = n->taken = n->banked = 0;
        n->sprout_day = -1;
        n->bear_day = -1;
        p->sprouts++;
        e = hamlet_pl_event(p, HAMLET_PEV_SPROUT);
        event_node(e, p, col);
        e->material = k->material;
        event_at(e, p, col);
        hamlet_pl_col_changed(p, col);
        if (pl_is_fell_kind(k))
            hamlet_plate_place_roots(p);
        next = hamlet_pl_grow_day(k, n);
        if (next >= 0)
            hamlet_pl_wheel(p, hamlet_cal_day_tick(next), 1, col);
        return;
    }
    if (n->bear_day == day) {
        /* What was taken is back (WORLD-31). */
        e = hamlet_pl_event(p, HAMLET_PEV_BEAR);
        event_node(e, p, col);
        e->material = k->material;
        e->count = (long)(n->taken / k->piece_ml);
        e->ml = n->taken;
        event_at(e, p, col);
        n->taken = 0;
        n->bear_day = -1;
    }
    if (n->born >= 0) {
        long long now = hamlet_pl_grown(k, day - n->born);

        if (now > n->grown) {
            /* The only way matter enters the plate (MAT-28). */
            e = hamlet_pl_event(p, HAMLET_PEV_GROW);
            event_node(e, p, col);
            e->material = k->material;
            e->count = (long)((now - n->grown) / k->piece_ml);
            e->ml = now - n->grown;
            event_at(e, p, col);
            n->grown = now;
            if (pl_is_fell_kind(k))
                hamlet_plate_place_roots(p);
        }
        next = hamlet_pl_grow_day(k, n);
        if (next > day)
            hamlet_pl_wheel(p, hamlet_cal_day_tick(next), 1, col);
    }
    hamlet_pl_col_changed(p, col);
    hamlet_pl_node_settle(p, col);
}

static int by_number(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;

    return (x > y) - (x < y);
}

static int due_add(hamlet_plate *p, int col)
{
    if (p->ndue == p->capdue) {
        int cap = p->capdue ? 2 * p->capdue : 64;
        int *list = realloc(p->due_node, (size_t)cap * sizeof *list);

        if (list == NULL) {
            hamlet_pl_fail(p, HAMLET_PERR_MEMORY);
            return -1;
        }
        p->due_node = list;
        p->capdue = cap;
    }
    p->due_node[p->ndue++] = col;
    return 0;
}

int hamlet_plate_tick(hamlet_plate *p)
{
    const hamlet_tab_time *tm = hamlet_tab_time_get();
    struct hamlet_wheel_entry due;
    long long t = p->tick;
    int i;

    if (p->err != HAMLET_PERR_NONE)
        return -1;
    if (t >= HAMLET_PLATE_TICKS_MAX) {
        hamlet_pl_fail(p, HAMLET_PERR_CLOCK);
        return -1;
    }
    p->nnow = 0;
    p->ndue = 0;

    /* The wheel hands over what is filed under the tick. Without it,
     * everyone is asked. */
    memset(p->asked, p->ask_everyone ? 1 : 0, sizeof p->asked);
    memset(p->decided, 0, sizeof p->decided);
    while (!p->ask_everyone && hamlet_pl_wheel_pop(p, t, &due)) {
        if (due.node)
            due_add(p, due.key);
        else if (due.key >= 1 && due.key <= p->ncreature)
            p->asked[due.key - 1] = 1;
    }

    /* Whoever is due with nothing in hand chooses, from the plate as
     * the tick began. A wait that has run out is over. */
    for (i = 0; i < p->ncreature; i++) {
        hamlet_creature *c = &p->creature[i];

        if (!p->asked[i] || c->due > t)
            continue;
        if (c->act == HAMLET_ACT_WAITING) {
            c->act = HAMLET_ACT_NONE;
            c->act_begin = 0;
        }
        if (c->act == HAMLET_ACT_NONE && c->job == HAMLET_JOB_NONE) {
            propose(p, c, &p->prop[i]);
            p->decided[i] = 1;
        }
    }

    /* Acts, in order of id. */
    for (i = 0; i < p->ncreature; i++) {
        hamlet_creature *c = &p->creature[i];

        if (!p->asked[i] || c->due > t)
            continue;
        turn(p, c, t, p->decided[i]);
        hamlet_pl_wheel(p, c->due, 0, c->id);
    }

    /* The world's own, on the first tick of a day, in order of
     * address. */
    if (t % tm->ticks_per_day == 0) {
        long long day = t / tm->ticks_per_day;

        if (p->ask_everyone) {
            int col, n = pl_ncol(p);

            for (col = 0; col < n; col++) {
                if (p->node_at[col] >= 0)
                    node_day(p, col, day);
            }
        } else {
            if (p->ndue > 1)
                qsort(p->due_node, (size_t)p->ndue, sizeof *p->due_node,
                      by_number);
            for (i = 0; i < p->ndue; i++) {
                if (i == 0 || p->due_node[i] != p->due_node[i - 1])
                    node_day(p, p->due_node[i], day);
            }
        }
    }

    /* The events are written and the clock moves. */
    for (i = 0; i < p->nnow; i++) {
        p->now[i].seq = p->nevent++;
        p->ring[p->now[i].seq % HAMLET_PLATE_RING] = p->now[i];
    }
    p->tick = t + 1;
    if (p->watch != NULL) {
        for (i = 0; i < p->nnow; i++)
            p->watch(&p->now[i], p->watch_arg);
    }
    return p->err != HAMLET_PERR_NONE ? -1 : 0;
}

long long hamlet_plate_run(hamlet_plate *p, long long n)
{
    long long done = 0;

    while (done < n && hamlet_plate_tick(p) == 0)
        done++;
    return done;
}

int hamlet_plate_break(hamlet_plate *p, int id)
{
    hamlet_creature *c;

    if (id < 1 || id > p->ncreature)
        return -1;
    c = &p->creature[id - 1];
    /* Work banked at a stroke is on the node, and stays. The act
     * ends where it is: a walker stops at its point. */
    release(p, c);
    c->due = p->tick;
    hamlet_pl_wheel(p, c->due, 0, c->id);
    return 0;
}
