/*
 * hamlet_plate.c -- the plate: its making, and what it holds (request
 * E1-01, design C, E.3, F.1 and G.1).
 * Provides: making a plate from a seed and laying one by hand; the
 * seed's sites and the nodes on them; things and the room they take;
 * which columns a body may stand in and which of those connect; the
 * reads of hamlet_plate.h; and the count that holds a plate to its
 * own rules. The tick is hamlet_plate_tick.c's, and the text
 * hamlet_plate_text.c's.
 * Assumptions: ISO C99; the tables load (hamlet_tables.h). No rule
 * here names a record of a table: kinds, forms and materials are
 * known by their fields.
 */

/* Local Headers */
#include "hamlet_plate.h"
#include "hamlet_plate_in.h"
#include "hamlet_roll.h"

/* Standard Headers */
#include <stdlib.h>
#include <string.h>

enum {
    SITE_RANGE = 0x40000000         /* a site's draw: 0 to this, less 1 */
};

static const char *const ERR_TEXT[HAMLET_NPERR] = {
    NULL,
    "the tables were refused",
    "no such edition",
    "out of memory",
    "the box has no place for a stockpile and its founders",
    "a board that cannot be",
    "an invariant of the plate broke",
    "the clock has run out"
};

/* Small things */
void hamlet_pl_fail(hamlet_plate *p, int why)
{
    if (p->err == HAMLET_PERR_NONE)
        p->err = why;
}

int hamlet_plate_error(const hamlet_plate *p, const char **why)
{
    if (why != NULL)
        *why = hamlet_plate_error_text(p->err);
    return p->err;
}

const char *hamlet_plate_error_text(int why)
{
    return why > 0 && why < HAMLET_NPERR ? ERR_TEXT[why] : NULL;
}

int hamlet_pl_fdiv(int a, int b)
{
    int q = a / b;

    return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
}

long long hamlet_pl_isqrt(long long v)
{
    long long r = 0, bit = 1LL << 62;

    if (v <= 0)
        return 0;
    while (bit > v)
        bit >>= 2;
    while (bit != 0) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

long long hamlet_pl_day_done(const hamlet_plate *p)
{
    return p->tick > 0 ? hamlet_cal_day(p->tick - 1) : 0;
}

/* The stockpile */
int hamlet_pl_nstock(const hamlet_plate *p)
{
    return p->stock_east * p->stock_north;
}

int hamlet_pl_stock_index(const hamlet_plate *p, int col)
{
    int x, y;

    if (col < 0 || hamlet_pl_nstock(p) == 0)
        return -1;
    x = pl_x(p, col) - p->stock_x;
    y = pl_y(p, col) - p->stock_y;
    if (x < 0 || x >= p->stock_east || y < 0 || y >= p->stock_north)
        return -1;
    return y * p->stock_east + x;
}

int hamlet_pl_stock_col(const hamlet_plate *p, int i)
{
    return pl_col(p, p->stock_x + i % p->stock_east,
                  p->stock_y + i / p->stock_east);
}

/* Occupancy units of lying things in a column. */
long long hamlet_pl_lying_units(const hamlet_plate *p, int col)
{
    long long u = 0;
    int i, x, y;

    if (p == NULL || col < 0)
        return 0;
    x = pl_x(p, col);
    y = pl_y(p, col);
    for (i = 0; i < p->nthing; i++) {
        const hamlet_thing *th = &p->thing[i];

        if (th->id != 0 && th->holder == 0 && th->x == x && th->y == y)
            u += th->count * (long long)hamlet_tab_occupancy(th->form);
    }
    return u;
}

long long hamlet_pl_stock_free(const hamlet_plate *p, int i)
{
    int col = hamlet_pl_stock_col(p, i);

    return (long long)HAMLET_STOCK_UNITS - hamlet_pl_lying_units(p, col) -
           p->stock_reserved[i];
}

int hamlet_plate_is_stock(const hamlet_plate *p, int x, int y)
{
    return hamlet_pl_stock_index(p, pl_col(p, x, y)) >= 0;
}

long long hamlet_plate_stock_free(const hamlet_plate *p, int x, int y)
{
    int i = hamlet_pl_stock_index(p, pl_col(p, x, y));

    return i < 0 ? -1 : hamlet_pl_stock_free(p, i);
}

/* Sites (WORLD-32) */
static uint32_t site_draw(uint32_t seed, const char *name, int x, int y)
{
    return hamlet_roll_at(seed, 0, x, y, 0, HAMLET_WHY_SITE, name,
                          (uint32_t)SITE_RANGE);
}

static int site_kept(uint32_t seed, const hamlet_node_kind *k, int x, int y)
{
    return hamlet_roll_at(seed, 0, x, y, 0, HAMLET_WHY_SITE_KEPT, k->name,
                          1000) < (uint32_t)k->share;
}

int hamlet_plate_is_site(uint32_t seed, int kind, int x, int y)
{
    const hamlet_node_kind *k = hamlet_tab_node(kind);
    uint32_t mine;
    int dx, dy;

    if (k == NULL || !site_kept(seed, k, x, y))
        return 0;
    mine = site_draw(seed, k->name, x, y);
    for (dy = -k->spacing; dy <= k->spacing; dy++) {
        for (dx = -k->spacing; dx <= k->spacing; dx++) {
            uint32_t other;

            if (dx == 0 && dy == 0)
                continue;
            other = site_draw(seed, k->name, x + dx, y + dy);
            /* A tie goes to the lower address: the column farther
             * south, and of two in a row the one farther west. */
            if (other > mine ||
                (other == mine && (dy < 0 || (dy == 0 && dx < 0))))
                return 0;
        }
    }
    return 1;
}

/* 1 if the ground of a column is one a kind of node comes up on, and
 * the tile above it is air. */
static int ground_suits(const hamlet_plate *p, const hamlet_node_kind *k,
                        int col)
{
    const hamlet_tab_world *w = hamlet_tab_world_get();
    int x = pl_x(p, col), y = pl_y(p, col), kind, mat, j;

    if (!hamlet_ground_dry(&p->ground, x, y))
        return 0;
    kind = hamlet_ground_kind(&p->ground, x, y, p->ground.top[col]);
    if (kind < 0 || kind >= HAMLET_TAB_KINDS)
        return 0;
    mat = w->kind_material[kind];
    for (j = 0; j < k->nground; j++) {
        if (k->ground[j] == mat)
            return 1;
    }
    return 0;
}

static int site_add(hamlet_plate *p, int col, int kind)
{
    int i;

    if (p->nsite == p->capsite) {
        int cap = p->capsite ? 2 * p->capsite : 256;
        int *list = realloc(p->site_col, (size_t)cap * sizeof *list);

        if (list == NULL)
            return -1;
        p->site_col = list;
        p->capsite = cap;
    }
    /* The list stays in the order of addresses. */
    for (i = p->nsite; i > 0 && p->site_col[i - 1] > col; i--)
        p->site_col[i] = p->site_col[i - 1];
    p->site_col[i] = col;
    p->nsite++;
    p->site[col] = (signed char)kind;
    return 0;
}

int hamlet_pl_site_add(hamlet_plate *p, int col, int kind)
{
    return site_add(p, col, kind);
}

/* The seed's sites over the whole box: for each kind its draws on a
 * grid a spacing wider than the box all round, drawn once; then each
 * column asked as hamlet_plate_is_site asks it. Kinds claim in the
 * table's order, and a column that does not suit a kind is left for
 * the next. */
static int sites_build(hamlet_plate *p)
{
    const hamlet_ground *g = &p->ground;
    int kind, nkind = hamlet_tab_node_count(), n = pl_ncol(p), col;
    unsigned char *is = malloc((size_t)n);
    uint32_t *draws = NULL;
    int rc = -1;

    if (is == NULL)
        return -1;
    for (kind = 0; kind < nkind; kind++) {
        const hamlet_node_kind *k = hamlet_tab_node(kind);
        int s = k->spacing, w = g->nx + 2 * s, h = g->ny + 2 * s, i, j;
        uint32_t *grid = realloc(draws, (size_t)w * (size_t)h * sizeof *grid);

        if (grid == NULL)
            goto out;
        draws = grid;
        for (j = 0; j < h; j++) {
            for (i = 0; i < w; i++)
                draws[j * w + i] = site_draw(p->seed, k->name,
                                             g->x0 - s + i, g->y0 - s + j);
        }
        for (col = 0; col < n; col++) {
            int cx = col % g->nx + s, cy = col / g->nx + s, dx, dy, top = 1;
            uint32_t mine = draws[cy * w + cx];

            for (dy = -s; dy <= s && top; dy++) {
                for (dx = -s; dx <= s; dx++) {
                    uint32_t other = draws[(cy + dy) * w + cx + dx];

                    if (other > mine ||
                        (other == mine && (dy < 0 || (dy == 0 && dx < 0)))) {
                        top = 0;
                        break;
                    }
                }
            }
            is[col] = (unsigned char)(top && site_kept(p->seed, k, pl_x(p, col),
                                                       pl_y(p, col)));
        }
        for (col = 0; col < n; col++) {
            if (is[col] && p->site[col] < 0 && ground_suits(p, k, col)) {
                if (site_add(p, col, kind) != 0)
                    goto out;
            }
        }
    }
    rc = 0;
out:
    free(is);
    free(draws);
    return rc;
}

/* Nodes */
static int as_seed(const hamlet_plate *p, const hamlet_pnode *n, int col)
{
    const hamlet_node_kind *k = hamlet_tab_node(n->kind);

    return n->kind == p->site[col] && n->standing && n->born < 0 &&
           n->grown == k->amount && n->taken == 0 && n->banked == 0 &&
           n->bear_day < 0 && n->sprout_day < 0 && n->reserved == 0;
}

long long hamlet_pl_node_amount(const hamlet_plate *p, int col, int *kind)
{
    int i;

    if (kind != NULL)
        *kind = -1;
    if (col < 0 || p->site[col] < 0)
        return -1;
    i = p->node_at[col];
    if (i < 0) {
        if (kind != NULL)
            *kind = p->site[col];
        return hamlet_tab_node(p->site[col])->amount;
    }
    if (!p->node[i].standing)
        return -1;
    if (kind != NULL)
        *kind = p->node[i].kind;
    return p->node[i].grown - p->node[i].taken;
}

long long hamlet_pl_node_room(const hamlet_plate *p, int col)
{
    int kind;
    long long ml = hamlet_pl_node_amount(p, col, &kind);
    const hamlet_node_kind *k;

    if (kind < 0)
        return 0;
    k = hamlet_tab_node(kind);
    /* A rooted node takes the box of its form; a loose one what it
     * holds (WORLD-7). */
    return k->rooted ? hamlet_tab_form(k->form)->room_ml : ml;
}

long long hamlet_pl_grown(const hamlet_node_kind *k, long long age)
{
    if (k->grow <= 0 || age >= k->grow)
        return k->amount;
    if (age <= 0)
        return 0;
    return age * k->pieces / k->grow * k->piece_ml;
}

long long hamlet_pl_grow_day(const hamlet_node_kind *k, const hamlet_pnode *n)
{
    long long steps;

    if (n->born < 0 || k->grow <= 0 || n->grown >= k->amount)
        return -1;
    /* The first day on which one more piece's share of the days to
     * full has gone by. */
    steps = n->grown / k->piece_ml + 1;
    return n->born + (steps * k->grow + k->pieces - 1) / k->pieces;
}

hamlet_pnode *hamlet_pl_node_touch(hamlet_plate *p, int col)
{
    hamlet_pnode *n;

    if (col < 0 || p->site[col] < 0)
        return NULL;
    if (p->node_at[col] >= 0)
        return &p->node[p->node_at[col]];
    if (p->nnode == p->capnode) {
        int cap = p->capnode ? 2 * p->capnode : 64;
        hamlet_pnode *list = realloc(p->node, (size_t)cap * sizeof *list);

        if (list == NULL) {
            hamlet_pl_fail(p, HAMLET_PERR_MEMORY);
            return NULL;
        }
        p->node = list;
        p->capnode = cap;
    }
    n = &p->node[p->nnode];
    memset(n, 0, sizeof *n);
    n->x = pl_x(p, col);
    n->y = pl_y(p, col);
    n->kind = p->site[col];
    n->standing = 1;
    n->born = -1;
    n->grown = hamlet_tab_node(n->kind)->amount;
    n->bear_day = -1;
    n->sprout_day = -1;
    p->node_at[col] = p->nnode++;
    return n;
}

void hamlet_pl_node_settle(hamlet_plate *p, int col)
{
    int i = col < 0 ? -1 : p->node_at[col], last = p->nnode - 1;

    if (i < 0 || !as_seed(p, &p->node[i], col))
        return;
    /* The last record takes its place. Nothing reads the records in
     * the order they are kept. */
    if (i != last) {
        p->node[i] = p->node[last];
        p->node_at[pl_col(p, p->node[i].x, p->node[i].y)] = i;
    }
    p->node_at[col] = -1;
    p->nnode--;
}

int hamlet_plate_node(const hamlet_plate *p, int x, int y, long long *ml,
                      int *young)
{
    int col = pl_col(p, x, y), kind;
    long long have = hamlet_pl_node_amount(p, col, &kind);

    if (ml != NULL)
        *ml = kind < 0 ? 0 : have;
    if (young != NULL) {
        *young = 0;
        if (kind >= 0 && p->node_at[col] >= 0) {
            const hamlet_pnode *n = &p->node[p->node_at[col]];

            *young = n->born >= 0 && n->grown < hamlet_tab_node(kind)->amount;
        }
    }
    return kind;
}

/* Room (WORLD-7, THING-26) */
int hamlet_pl_bodies(const hamlet_plate *p, int col, int but)
{
    int i, n = 0, x = pl_x(p, col), y = pl_y(p, col);

    for (i = 0; i < p->ncreature; i++) {
        const hamlet_creature *c = &p->creature[i];

        if (c->id != 0 && c->id != but && c->x == x && c->y == y)
            n++;
    }
    return n;
}

long long hamlet_pl_room(const hamlet_plate *p, int col, int but)
{
    return HAMLET_ML_PER_TILE - p->lying_ml[col] - hamlet_pl_node_room(p, col) -
           hamlet_pl_bodies(p, col, but) * p->body_ml;
}

int hamlet_pl_standable(const hamlet_plate *p, int col)
{
    if (col < 0 || hamlet_pl_stock_index(p, col) >= 0 ||
        !hamlet_ground_dry(&p->ground, pl_x(p, col), pl_y(p, col)))
        return 0;
    return HAMLET_ML_PER_TILE - p->lying_ml[col] -
           hamlet_pl_node_room(p, col) >= p->body_ml;
}

int hamlet_plate_standable(const hamlet_plate *p, int x, int y)
{
    return hamlet_pl_standable(p, pl_col(p, x, y));
}

long long hamlet_plate_room(const hamlet_plate *p, int x, int y)
{
    int col = pl_col(p, x, y);

    if (col < 0 || !hamlet_ground_dry(&p->ground, x, y))
        return -1;
    return hamlet_pl_room(p, col, 0);
}

/* An empty site opens or shuts with what lies on it (WORLD-32). On
 * the day it opens a wait is drawn for it, from the seed, that day
 * and the tile: half the kind's wait to three halves of it. Shut
 * before the day comes, it waits afresh when it next opens. */
static void site_refresh(hamlet_plate *p, int col)
{
    int i = p->node_at[col];
    hamlet_pnode *n;
    const hamlet_node_kind *k;
    long long day, wait;

    if (i < 0 || p->node[i].standing)
        return;
    n = &p->node[i];
    k = hamlet_tab_node(n->kind);
    if (p->lying_ml[col] != 0 || k->wait <= 0) {
        n->sprout_day = -1;
        return;
    }
    if (n->sprout_day >= 0)
        return;
    day = hamlet_cal_day(p->tick);
    wait = k->wait / 2 +
           hamlet_roll_at(p->seed, hamlet_cal_day_tick(day), n->x, n->y,
                          pl_z(p, col), HAMLET_WHY_SPROUT, k->name,
                          (uint32_t)k->wait + 1);
    if (wait < 1)
        wait = 1;
    n->sprout_day = day + wait;
    hamlet_pl_wheel(p, hamlet_cal_day_tick(n->sprout_day), 1, col);
}

void hamlet_pl_col_changed(hamlet_plate *p, int col)
{
    unsigned char now = (unsigned char)hamlet_pl_standable(p, col);

    if (p->open[col] != now) {
        p->open[col] = now;
        p->reach_stale = 1;
    }
    site_refresh(p, col);
}

/* Things (THING-5, THING-6) */
hamlet_thing *hamlet_pl_thing(hamlet_plate *p, int id)
{
    int i;

    if (id <= 0)
        return NULL;
    for (i = 0; i < p->nthing; i++) {
        if (p->thing[i].id == id)
            return &p->thing[i];
    }
    return NULL;
}

hamlet_thing *hamlet_pl_thing_new(hamlet_plate *p)
{
    hamlet_thing *t;
    int i;

    for (i = 0; i < p->nthing && p->thing[i].id != 0; i++)
        ;
    if (i == p->capthing) {
        int cap = p->capthing ? 2 * p->capthing : 64;
        hamlet_thing *list = realloc(p->thing, (size_t)cap * sizeof *list);

        if (list == NULL) {
            hamlet_pl_fail(p, HAMLET_PERR_MEMORY);
            return NULL;
        }
        p->thing = list;
        p->capthing = cap;
    }
    if (i == p->nthing)
        p->nthing++;
    t = &p->thing[i];
    memset(t, 0, sizeof *t);
    t->id = p->next_thing++;
    return t;
}

void hamlet_pl_thing_free(hamlet_plate *p, hamlet_thing *t)
{
    memset(t, 0, sizeof *t);
    while (p->nthing > 0 && p->thing[p->nthing - 1].id == 0)
        p->nthing--;
}

hamlet_thing *hamlet_pl_lying(hamlet_plate *p, int col, int form,
                              int material, int owner)
{
    int i, x = pl_x(p, col), y = pl_y(p, col);

    for (i = 0; i < p->nthing; i++) {
        hamlet_thing *t = &p->thing[i];

        if (t->id != 0 && t->holder == 0 && t->x == x && t->y == y &&
            t->form == form && t->material == material && t->owner == owner)
            return t;
    }
    return NULL;
}

/* A stack's owner is the tile's: settlement goods on the stockpile,
 * nobody's off it. A log the hinge drops on a stockpile tile is
 * claimed; two stacks that then match are one. */
static void pl_own_lying(hamlet_plate *p, int col, int owner)
{
    int i, j, x = pl_x(p, col), y = pl_y(p, col);

    for (i = 0; i < p->nthing; i++) {
        hamlet_thing *t = &p->thing[i];

        if (t->id != 0 && t->holder == 0 && t->x == x && t->y == y)
            t->owner = owner;
    }
    for (i = 0; i < p->nthing; i++) {
        hamlet_thing *t = &p->thing[i];

        if (t->id == 0 || t->holder != 0 || t->x != x || t->y != y)
            continue;
        for (j = i + 1; j < p->nthing; j++) {
            hamlet_thing *u = &p->thing[j];

            if (u->id == 0 || u->holder != 0 || u->x != x || u->y != y ||
                u->form != t->form || u->material != t->material ||
                u->owner != t->owner)
                continue;
            t->count += u->count;
            hamlet_pl_thing_free(p, u);
        }
    }
}

hamlet_thing *hamlet_pl_lay(hamlet_plate *p, int col, int form, int material,
                            int owner, long count)
{
    hamlet_thing *t;

    owner = hamlet_pl_stock_index(p, col) >= 0 ? 1 : 0;
    pl_own_lying(p, col, owner);
    t = hamlet_pl_lying(p, col, form, material, owner);
    if (t == NULL) {
        t = hamlet_pl_thing_new(p);
        if (t == NULL)
            return NULL;
        t->form = form;
        t->material = material;
        t->owner = owner;
        t->x = pl_x(p, col);
        t->y = pl_y(p, col);
        t->z = pl_z(p, col);
    }
    t->count += count;
    p->lying_ml[col] += count * hamlet_tab_form(form)->ml;
    hamlet_pl_col_changed(p, col);
    return t;
}

void hamlet_pl_unlay(hamlet_plate *p, hamlet_thing *t, long count)
{
    int col = pl_col(p, t->x, t->y);

    p->lying_ml[col] -= count * hamlet_tab_form(t->form)->ml;
    hamlet_pl_col_changed(p, col);
}

/* The wheel (TIME-7): a heap of filings, the earliest first; of two
 * at one tick a creature before a node, and then the lower key. */
static int wheel_before(const struct hamlet_wheel_entry *a,
                        const struct hamlet_wheel_entry *b)
{
    if (a->tick != b->tick)
        return a->tick < b->tick;
    if (a->node != b->node)
        return a->node < b->node;
    return a->key < b->key;
}

void hamlet_pl_wheel(hamlet_plate *p, long long tick, int node, int key)
{
    struct hamlet_wheel_entry e;
    int at;

    if (p->ask_everyone)
        return;
    if (p->nwheel == p->capwheel) {
        int cap = p->capwheel ? 2 * p->capwheel : 64;
        struct hamlet_wheel_entry *list =
            realloc(p->wheel, (size_t)cap * sizeof *list);

        if (list == NULL) {
            hamlet_pl_fail(p, HAMLET_PERR_MEMORY);
            return;
        }
        p->wheel = list;
        p->capwheel = cap;
    }
    e.tick = tick;
    e.node = node;
    e.key = key;
    at = p->nwheel++;
    while (at > 0 && wheel_before(&e, &p->wheel[(at - 1) / 2])) {
        p->wheel[at] = p->wheel[(at - 1) / 2];
        at = (at - 1) / 2;
    }
    p->wheel[at] = e;
}

int hamlet_pl_wheel_pop(hamlet_plate *p, long long tick,
                        struct hamlet_wheel_entry *out)
{
    struct hamlet_wheel_entry last;
    int at = 0;

    if (p->nwheel == 0 || p->wheel[0].tick > tick)
        return 0;
    *out = p->wheel[0];
    last = p->wheel[--p->nwheel];
    for (;;) {
        int kid = 2 * at + 1;

        if (kid >= p->nwheel)
            break;
        if (kid + 1 < p->nwheel &&
            wheel_before(&p->wheel[kid + 1], &p->wheel[kid]))
            kid++;
        if (!wheel_before(&p->wheel[kid], &last))
            break;
        p->wheel[at] = p->wheel[kid];
        at = kid;
    }
    if (p->nwheel > 0)
        p->wheel[at] = last;
    return 1;
}

/* Events */
hamlet_pevent *hamlet_pl_event(hamlet_plate *p, int verb)
{
    hamlet_pevent *e = &p->spare;

    if (p->nnow == p->capnow) {
        int cap = p->capnow ? 2 * p->capnow : 32;
        hamlet_pevent *list = realloc(p->now, (size_t)cap * sizeof *list);

        if (list == NULL) {
            hamlet_pl_fail(p, HAMLET_PERR_MEMORY);
        } else {
            p->now = list;
            p->capnow = cap;
        }
    }
    if (p->nnow < p->capnow)
        e = &p->now[p->nnow++];
    memset(e, 0, sizeof *e);
    e->verb = verb;
    e->tick = p->tick;
    e->form = -1;
    e->material = -1;
    return e;
}

int hamlet_plate_events(const hamlet_plate *p, const hamlet_pevent **out)
{
    if (out != NULL)
        *out = p->now;
    return p->nnow;
}

const hamlet_pevent *hamlet_plate_event(const hamlet_plate *p, long long seq)
{
    if (seq < 0 || seq >= p->nevent || seq < p->nevent - HAMLET_PLATE_RING)
        return NULL;
    return &p->ring[seq % HAMLET_PLATE_RING];
}

void hamlet_plate_watching(hamlet_plate *p, hamlet_plate_watch fn, void *arg)
{
    p->watch = fn;
    p->watch_arg = arg;
}

void hamlet_plate_probing(hamlet_plate *p, hamlet_plate_probe fn, void *arg)
{
    p->probe = fn;
    p->probe_arg = arg;
}

/* Reach (WORLD-21) */
void hamlet_pl_grid(const hamlet_plate *p, hamlet_grid *g,
                    const unsigned char *open)
{
    g->nx = p->ground.nx;
    g->ny = p->ground.ny;
    g->open = open;
    g->top = p->ground.top;
    g->step = p->step_tiles;
}

void hamlet_pl_reach_fresh(hamlet_plate *p)
{
    hamlet_grid g;

    if (!p->reach_stale)
        return;
    hamlet_pl_grid(p, &g, p->open);
    hamlet_path_reach(&g, p->reach, p->queue);
    p->reach_stale = 0;
}

int hamlet_plate_reach(hamlet_plate *p, int x, int y)
{
    int col = pl_col(p, x, y);

    if (col < 0)
        return 0;
    hamlet_pl_reach_fresh(p);
    return p->reach[col];
}

/* Reads */
const hamlet_creature *hamlet_plate_creature(const hamlet_plate *p, int id)
{
    if (id < 1 || id > p->ncreature || p->creature[id - 1].id != id)
        return NULL;
    return &p->creature[id - 1];
}

void hamlet_plate_matter(const hamlet_plate *p, long long *sum)
{
    int i, n = hamlet_defs_material_count();

    for (i = 0; i < n; i++)
        sum[i] = 0;
    /* Every node of the box: a node stands only on a site. */
    for (i = 0; i < p->nsite; i++) {
        int kind;
        long long ml = hamlet_pl_node_amount(p, p->site_col[i], &kind);

        if (kind >= 0) {
            const hamlet_node_kind *nk = hamlet_tab_node(kind);
            const hamlet_form *lf;
            long long trunk_ml, stump_ml, roots_ml;
            int rec;

            /* Seed-made trees had roots placed at open, already in
             * the fill: count only the above-ground share. A tree
             * that came up later does not reuse those fills as its
             * own root share (the share goes into the trunk at fell).
             */
            rec = p->node_at != NULL ? p->node_at[p->site_col[i]] : -1;
            if (nk != NULL && pl_is_fell_kind(nk) && ml > 0 &&
                (rec < 0 || p->node[rec].born < 0)) {
                lf = hamlet_tab_form(nk->piece);
                pl_tree_split(ml, lf != NULL ? lf->ml : 62500,
                              (long)HAMLET_ML_PER_PART,
                              &trunk_ml, &stump_ml, &roots_ml);
                ml -= roots_ml;
            }
            if (nk != NULL)
                sum[nk->material] += ml;
        }
    }
    /* Every thing, lying or in a hand. */
    for (i = 0; i < p->nthing; i++) {
        const hamlet_thing *t = &p->thing[i];

        if (t->id != 0)
            sum[t->material] += t->count * hamlet_tab_form(t->form)->ml;
    }
}

long long hamlet_plate_idle_ticks(const hamlet_plate *p)
{
    long long sum = p->waited;
    int i;

    /* Less what is left of the waits still running. */
    for (i = 0; i < p->ncreature; i++) {
        const hamlet_creature *c = &p->creature[i];

        if (c->act == HAMLET_ACT_WAITING && c->due > p->tick)
            sum -= c->due - p->tick;
    }
    return sum;
}

int hamlet_plate_halted(const hamlet_plate *p)
{
    int i, n, bodies;

    if (p == NULL || hamlet_pl_nstock(p) == 0)
        return 0;
    if (hamlet_plate_stock_can_grow(p))
        return 0;
    n = hamlet_pl_nstock(p);
    for (i = 0; i < n; i++) {
        if (hamlet_pl_stock_free(p, i) > 0)
            return 0;
    }
    bodies = 0;
    for (i = 0; i < p->ncreature; i++) {
        const hamlet_creature *c = &p->creature[i];

        if (c->id == 0)
            continue;
        bodies++;
        if (!c->idle || c->job != HAMLET_JOB_NONE)
            return 0;
        if (c->act != HAMLET_ACT_NONE && c->act != HAMLET_ACT_WAITING)
            return 0;
    }
    return bodies > 0;
}

int hamlet_plate_glide_mm_s(const hamlet_plate *p)
{
    const hamlet_tab_time *tm = hamlet_tab_time_get();

    if (p == NULL || tm == NULL || tm->tick_ms <= 0)
        return 0;
    return (int)((long)p->speed * 1000 / tm->tick_ms);
}

void hamlet_plate_glide_point(const hamlet_creature *c,
                              int prev_id, int prev_mx, int prev_my,
                              int prev_mz, int phase, int phases,
                              int *mx, int *my, int *mz)
{
    int x, y, z;

    if (c == NULL || c->id == 0) {
        x = y = z = 0;
    } else if (phases < 2 || phase < 1 || phase > phases ||
               prev_id != c->id) {
        x = c->mx;
        y = c->my;
        z = c->mz;
    } else if (phase == phases) {
        x = c->mx;
        y = c->my;
        z = c->mz;
    } else {
        x = prev_mx + (int)(((long long)c->mx - prev_mx) * phase / phases);
        y = prev_my + (int)(((long long)c->my - prev_my) * phase / phases);
        z = prev_mz + (int)(((long long)c->mz - prev_mz) * phase / phases);
    }
    if (mx != NULL)
        *mx = x;
    if (my != NULL)
        *my = y;
    if (mz != NULL)
        *mz = z;
}

int hamlet_plate_look(hamlet_plate *p, int x, int y, int z, hamlet_look *out)
{
    int count[HAMLET_TAB_KINDS], col = pl_col(p, x, y), k, i;

    memset(out, 0, sizeof *out);
    out->kind = -1;
    out->node = -1;
    out->room = -1;
    if (hamlet_ground_cells(&p->ground, x, y, z, count) != 0)
        return -1;
    for (k = 0; k < HAMLET_TAB_KINDS; k++) {
        if (count[k] == HAMLET_PARTS)
            out->kind = k;
    }
    /* Everything else that is in the plate is in the tile above the
     * ground of its column. */
    if (z != pl_z(p, col))
        return 0;
    out->stock = hamlet_pl_stock_index(p, col) >= 0;
    out->node_ml = hamlet_pl_node_amount(p, col, &out->node);
    if (out->node < 0)
        out->node_ml = 0;
    for (i = 0; i < p->nthing; i++) {
        const hamlet_thing *t = &p->thing[i];

        if (t->id != 0 && t->holder == 0 && t->x == x && t->y == y) {
            out->things++;
            out->things_ml += t->count * hamlet_tab_form(t->form)->ml;
        }
    }
    out->creatures = hamlet_pl_bodies(p, col, 0);
    out->room = hamlet_plate_room(p, x, y);
    return 0;
}

/* Making */
static void derive(hamlet_plate *p)
{
    const hamlet_edition *e = hamlet_tab_edition(p->edition);
    const hamlet_kind *k = hamlet_defs_kind(e->kind);

    p->body_ml = (long long)k->room * HAMLET_ML_PER_PART;
    p->carry_mg = (long long)k->carry * 1000;
    p->step_tiles = k->step / PL_TILE_MM;
    p->speed = e->mm_per_tick;
}

static int plate_alloc(hamlet_plate *p)
{
    size_t n = (size_t)pl_ncol(p);
    size_t i;

    p->site = malloc(n);
    p->node_at = malloc(n * sizeof *p->node_at);
    p->lying_ml = calloc(n, sizeof *p->lying_ml);
    p->open = calloc(n, 1);
    p->reach = calloc(n, sizeof *p->reach);
    p->queue = malloc(n * sizeof *p->queue);
    p->open2 = malloc(n);
    p->want = malloc(n);
    p->mine_need = calloc(n, sizeof *p->mine_need);
    p->mine_units = calloc(n, sizeof *p->mine_units);
    if (p->site == NULL || p->node_at == NULL || p->lying_ml == NULL ||
        p->open == NULL || p->reach == NULL || p->queue == NULL ||
        p->open2 == NULL || p->want == NULL ||
        p->mine_need == NULL || p->mine_units == NULL ||
        hamlet_search_open(&p->search, (int)n) != 0)
        return -1;
    for (i = 0; i < n; i++) {
        p->site[i] = -1;
        p->node_at[i] = -1;
    }
    p->next_thing = 1;
    p->reach_stale = 1;
    p->mine_stale = 1;
    return 0;
}

/* The start of a plate or a board: the tables and the edition. */
static int plate_begin(hamlet_plate *p, uint32_t seed, const char *edition)
{
    memset(p, 0, sizeof *p);
    p->seed = seed;
    if (hamlet_tables_load() != 0)
        return HAMLET_PERR_TABLES;
    p->edition = edition == NULL ? 0 : hamlet_tab_edition_id(edition);
    if (hamlet_tab_edition(p->edition) == NULL)
        return HAMLET_PERR_EDITION;
    derive(p);
    hamlet_tables_sha256(p->tables_sha);
    return 0;
}

static void open_all(hamlet_plate *p)
{
    int col, n = pl_ncol(p);

    for (col = 0; col < n; col++)
        p->open[col] = (unsigned char)hamlet_pl_standable(p, col);
    p->reach_stale = 1;
}

static int creature_add(hamlet_plate *p, int col)
{
    hamlet_creature *c;

    if (p->ncreature >= HAMLET_PLATE_CREATURES)
        return -1;
    c = &p->creature[p->ncreature];
    memset(c, 0, sizeof *c);
    c->id = ++p->ncreature;
    c->kind = hamlet_tab_edition(p->edition)->kind;
    c->x = pl_x(p, col);
    c->y = pl_y(p, col);
    c->z = pl_z(p, col);
    c->mx = c->x * PL_TILE_MM + PL_TILE_MM / 2;
    c->my = c->y * PL_TILE_MM + PL_TILE_MM / 2;
    c->mz = c->z * PL_TILE_MM;
    c->rate = HAMLET_RATE_PLAIN;
    c->stock = -1;
    c->due = p->tick;
    hamlet_skills_init(&c->skills);
    /* Generated founders spend Adaptable on a seeded, weighted pick.
     * A hand-laid board leaves it unspent, as a flex pick for
     * pre-designed characters (Solomon, 21 November 2026). */
    if (!p->board) {
        const hamlet_kind *k = hamlet_defs_kind(c->kind);
        int sum, skill;

        if (k != NULL) {
            sum = hamlet_skills_adaptable_weight(&c->skills, k->attr);
            if (sum > 0) {
                skill = hamlet_skills_pick_adaptable(
                    &c->skills, k->attr,
                    hamlet_roll(p->seed, 0, (uint32_t)c->id,
                                HAMLET_WHY_ADAPTABLE, (uint32_t)sum));
                if (skill >= 0)
                    hamlet_skills_spend_adaptable(&c->skills, skill);
            }
        }
    }
    hamlet_pl_wheel(p, c->due, 0, c->id);
    return c->id;
}

/* 1 if athanor's box holds, at a column, the ground the land rule
 * gives it and air to stand in. The founding looks at what it founds
 * on. */
static int ground_agrees(hamlet_plate *p, int col)
{
    int count[HAMLET_TAB_KINDS], x = pl_x(p, col), y = pl_y(p, col);
    int top = p->ground.top[col];
    int kind = hamlet_ground_kind(&p->ground, x, y, top);

    if (kind < 0 || hamlet_ground_cells(&p->ground, x, y, top, count) != 0 ||
        count[kind] != HAMLET_PARTS)
        return 0;
    if (hamlet_ground_cells(&p->ground, x, y, top + 1, count) != 0 ||
        count[CHUNK_AIR] != HAMLET_PARTS)
        return 0;
    return 1;
}

/* 1 if the strip east of a spot is clear: every tile in the box, dry,
 * level with the spot and with no node on it. */
static int strip_clear(const hamlet_plate *p, int spot,
                       const hamlet_edition *e)
{
    int i, j, x = pl_x(p, spot), y = pl_y(p, spot);

    for (j = 0; j < e->stock_north; j++) {
        for (i = 0; i < e->stock_east; i++) {
            int col = pl_col(p, x + 1 + i, y + j);

            if (col < 0 || !hamlet_ground_dry(&p->ground, x + 1 + i, y + j) ||
                p->ground.top[col] != p->ground.top[spot] ||
                p->site[col] >= 0)
                return 0;
        }
    }
    return 1;
}

/* Founding (design G.1). 0, or the reason it cannot be. */
static int found(hamlet_plate *p)
{
    const hamlet_edition *e = hamlet_tab_edition(p->edition);
    const hamlet_ground *g = &p->ground;
    int n = pl_ncol(p), col, spot = -1, k, i;
    long long least = 0;
    /* Twice the middle of the box, so that it is a whole number. */
    int mx = 2 * g->x0 + g->nx, my = 2 * g->y0 + g->ny;

    for (col = 0; col < n; col++) {
        long long dx = 2 * pl_x(p, col) + 1 - mx;
        long long dy = 2 * pl_y(p, col) + 1 - my;
        long long far = dx * dx + dy * dy;

        if ((spot >= 0 && far >= least) || !p->open[col] ||
            !strip_clear(p, col, e))
            continue;
        spot = col;
        least = far;
    }
    if (spot < 0)
        return HAMLET_PERR_FOUNDING;
    p->found_x = pl_x(p, spot);
    p->found_y = pl_y(p, spot);
    p->stock_x = p->found_x + 1;
    p->stock_y = p->found_y;
    p->stock_east = e->stock_east;
    p->stock_north = e->stock_north;
    p->stock_reserved = calloc((size_t)hamlet_pl_nstock(p),
                               sizeof *p->stock_reserved);
    if (p->stock_reserved == NULL)
        return HAMLET_PERR_MEMORY;
    if (!ground_agrees(p, spot))
        return HAMLET_PERR_STATE;
    for (i = 0; i < hamlet_pl_nstock(p); i++) {
        col = hamlet_pl_stock_col(p, i);
        if (!ground_agrees(p, col))
            return HAMLET_PERR_STATE;
        p->open[col] = 0;       /* nobody stands on the stockpile */
    }
    p->reach_stale = 1;
    hamlet_pl_reach_fresh(p);

    /* The founders: the open tiles nearest the spot that connect to
     * it, one to a tile, the first on the spot itself. */
    for (k = 0; k < e->founders; k++) {
        int best = -1;

        least = 0;
        for (col = 0; col < n; col++) {
            long long dx = pl_x(p, col) - p->found_x;
            long long dy = pl_y(p, col) - p->found_y;
            long long far = dx * dx + dy * dy;

            if ((best >= 0 && far >= least) || !p->open[col] ||
                p->reach[col] != p->reach[spot] ||
                hamlet_pl_bodies(p, col, 0) != 0)
                continue;
            best = col;
            least = far;
        }
        if (best < 0 || creature_add(p, best) < 0)
            return HAMLET_PERR_FOUNDING;
    }
    return 0;
}

int hamlet_plate_open(hamlet_plate *p, uint32_t seed, const char *edition,
                      int *why)
{
    const hamlet_edition *e;
    int rc = plate_begin(p, seed, edition);

    if (rc == 0) {
        e = hamlet_tab_edition(p->edition);
        if (hamlet_ground_open(&p->ground, seed, e->box[0], e->box[1],
                               e->box[2]) != 0 || plate_alloc(p) != 0 ||
            sites_build(p) != 0 || hamlet_pl_matter_open(p) != 0)
            rc = HAMLET_PERR_MEMORY;
    }
    if (rc == 0) {
        open_all(p);
        rc = found(p);
    }
    if (rc == 0 && p->err != 0)
        rc = p->err;
    if (rc != 0) {
        hamlet_plate_close(p);
        if (why != NULL)
            *why = rc;
        return -1;
    }
    if (why != NULL)
        *why = 0;
    return 0;
}

void hamlet_plate_close(hamlet_plate *p)
{
    int i;

    for (i = 0; i < HAMLET_PLATE_CREATURES; i++)
        free(p->creature[i].route);
    hamlet_pl_matter_close(p);
    hamlet_ground_close(&p->ground);
    free(p->site);
    free(p->site_col);
    free(p->node);
    free(p->node_at);
    free(p->thing);
    free(p->lying_ml);
    free(p->stock_reserved);
    free(p->open);
    free(p->reach);
    hamlet_search_close(&p->search);
    free(p->queue);
    free(p->open2);
    free(p->want);
    free(p->mine_need);
    free(p->mine_units);
    free(p->due_node);
    free(p->wheel);
    free(p->now);
    memset(p, 0, sizeof *p);
}

/* Boards */
int hamlet_plate_board(hamlet_plate *p, uint32_t seed, const char *edition,
                       int w, int h, int *why)
{
    int rc = plate_begin(p, seed, edition);

    if (rc == 0 && (hamlet_ground_flat(&p->ground, w, h) != 0 ||
                    plate_alloc(p) != 0 || hamlet_pl_matter_open(p) != 0))
        rc = w < 1 || h < 1 || w > 1024 || h > 1024 ? HAMLET_PERR_BOARD
                                                    : HAMLET_PERR_MEMORY;
    if (rc != 0) {
        hamlet_plate_close(p);
        if (why != NULL)
            *why = rc;
        return -1;
    }
    p->board = 1;
    open_all(p);
    if (why != NULL)
        *why = 0;
    return 0;
}

int hamlet_board_node(hamlet_plate *p, int x, int y, const char *kind,
                      long long ml)
{
    int col = pl_col(p, x, y), id = hamlet_tab_node_id(kind);
    const hamlet_node_kind *k = hamlet_tab_node(id);
    hamlet_pnode *n;

    if (!p->board || col < 0 || k == NULL || p->site[col] >= 0 ||
        hamlet_pl_stock_index(p, col) >= 0 || p->lying_ml[col] != 0 ||
        ml < 0 || ml > k->amount ||
        (ml != k->amount && (k->piece_ml == 0 || ml % k->piece_ml != 0)))
        return -1;
    if (site_add(p, col, id) != 0) {
        hamlet_pl_fail(p, HAMLET_PERR_MEMORY);
        return -1;
    }
    if (ml != k->amount) {
        n = hamlet_pl_node_touch(p, col);
        if (n == NULL)
            return -1;
        n->taken = k->amount - ml;
    }
    hamlet_pl_col_changed(p, col);
    if (pl_is_fell_kind(k) && hamlet_plate_place_roots(p) != 0)
        return -1;
    return 0;
}

int hamlet_board_creature(hamlet_plate *p, int x, int y)
{
    int col = pl_col(p, x, y);

    if (!p->board || col < 0 || hamlet_pl_stock_index(p, col) >= 0)
        return -1;
    return creature_add(p, col);
}

int hamlet_board_stock(hamlet_plate *p, int x, int y, int east, int north)
{
    int i, j;

    if (!p->board || hamlet_pl_nstock(p) != 0 || east < 1 || north < 1)
        return -1;
    for (j = 0; j < north; j++) {
        for (i = 0; i < east; i++) {
            int col = pl_col(p, x + i, y + j);

            if (col < 0 || p->site[col] >= 0 ||
                hamlet_pl_bodies(p, col, 0) != 0 || p->lying_ml[col] != 0)
                return -1;
        }
    }
    p->stock_reserved = calloc((size_t)east * (size_t)north,
                               sizeof *p->stock_reserved);
    if (p->stock_reserved == NULL) {
        hamlet_pl_fail(p, HAMLET_PERR_MEMORY);
        return -1;
    }
    p->found_x = x - 1;
    p->found_y = y;
    p->stock_x = x;
    p->stock_y = y;
    p->stock_east = east;
    p->stock_north = north;
    for (i = 0; i < east * north; i++)
        hamlet_pl_col_changed(p, hamlet_pl_stock_col(p, i));
    return 0;
}

int hamlet_board_thing(hamlet_plate *p, int x, int y, const char *form,
                       long count)
{
    int col = pl_col(p, x, y), id = hamlet_tab_form_id(form), owner;
    const hamlet_form *f = hamlet_tab_form(id);
    hamlet_thing *t;

    if (!p->board || col < 0 || f == NULL || f->ml <= 0 || f->fixed ||
        count < 1)
        return -1;
    /* A stockpile tile is filled to its room; anywhere else the
     * bodies there keep theirs. */
    owner = hamlet_pl_stock_index(p, col) >= 0;
    if (owner) {
        int si = hamlet_pl_stock_index(p, col);

        if (hamlet_pl_stock_free(p, si) < count * (long long)hamlet_tab_occupancy(id))
            return -1;
    } else if (hamlet_pl_room(p, col, 0) < count * f->ml)
        return -1;
    t = hamlet_pl_lay(p, col, id, f->material, owner, count);
    return t == NULL ? -1 : t->id;
}

int hamlet_board_give(hamlet_plate *p, int id, const char *form, long count)
{
    int fid = hamlet_tab_form_id(form);
    const hamlet_form *f = hamlet_tab_form(fid);
    hamlet_thing *t;

    if (!p->board || id < 1 || id > p->ncreature || f == NULL ||
        f->ml <= 0 || f->fixed || count < 1 || p->creature[id - 1].holds != 0)
        return -1;
    t = hamlet_pl_thing_new(p);
    if (t == NULL)
        return -1;
    t->form = fid;
    t->material = f->material;
    t->count = count;
    t->holder = id;
    p->creature[id - 1].holds = t->id;
    return t->id;
}

/* The count that holds a plate to its rules */
static int unsound(FILE *err, const char *what, long long a, long long b)
{
    if (err != NULL)
        fprintf(err, "hamlet: plate unsound: %s (%lld, %lld)\n", what, a, b);
    return -1;
}

int hamlet_plate_sound(const hamlet_plate *p, int deep, FILE *err)
{
    long long day = hamlet_pl_day_done(p);
    int i, j, n = pl_ncol(p);

    /* Things: each in one place, and no two alike in one place. */
    for (i = 0; i < p->nthing; i++) {
        const hamlet_thing *t = &p->thing[i];
        const hamlet_form *f;

        if (t->id == 0)
            continue;
        f = hamlet_tab_form(t->form);
        if (f == NULL || t->count < 1 || t->id >= p->next_thing)
            return unsound(err, "a thing that is none", t->id, t->count);
        if (t->holder != 0) {
            const hamlet_creature *c = hamlet_plate_creature(p, t->holder);

            if (c == NULL || c->holds != t->id)
                return unsound(err, "a thing held by nobody", t->id,
                               t->holder);
            if (t->reserved != 0)
                return unsound(err, "a held thing is reserved", t->id,
                               t->reserved);
        } else {
            int col = pl_col(p, t->x, t->y);
            int stock = hamlet_pl_stock_index(p, col) >= 0;

            if (col < 0 || t->z != pl_z(p, col))
                return unsound(err, "a thing lies nowhere", t->id, col);
            if (t->owner != stock)
                return unsound(err, "a thing's owner is not its tile's",
                               t->id, t->owner);
            if (t->reserved != 0) {
                const hamlet_creature *c =
                    hamlet_plate_creature(p, t->reserved);

                if (c == NULL || c->job_thing != t->id || c->holds != 0 ||
                    (c->job != HAMLET_JOB_HAUL && c->job != HAMLET_JOB_CHOP))
                    return unsound(err, "a reservation with no job", t->id,
                                   t->reserved);
            }
        }
        for (j = i + 1; j < p->nthing; j++) {
            const hamlet_thing *u = &p->thing[j];

            if (u->id == t->id)
                return unsound(err, "two things with one id", t->id, 0);
            if (u->id != 0 && u->holder == 0 && t->holder == 0 &&
                u->x == t->x && u->y == t->y && u->form == t->form &&
                u->material == t->material && u->owner == t->owner)
                return unsound(err, "two stacks alike in one tile", t->id,
                               u->id);
        }
    }
    /* Creatures. */
    for (i = 0; i < p->ncreature; i++) {
        const hamlet_creature *c = &p->creature[i];
        int col = pl_col(p, c->x, c->y);

        if (c->id != i + 1)
            return unsound(err, "a creature out of its slot", i, c->id);
        if (col < 0 || c->z != pl_z(p, col) ||
            hamlet_pl_fdiv(c->mx, PL_TILE_MM) != c->x ||
            hamlet_pl_fdiv(c->my, PL_TILE_MM) != c->y)
            return unsound(err, "a creature is not in the tile that holds "
                           "its point", c->id, col);
        if (hamlet_pl_stock_index(p, col) >= 0)
            return unsound(err, "a creature stands on the stockpile", c->id,
                           col);
        if (c->holds != 0) {
            const hamlet_thing *t = NULL;

            for (j = 0; j < p->nthing; j++) {
                if (p->thing[j].id == c->holds)
                    t = &p->thing[j];
            }
            if (t == NULL || t->holder != c->id)
                return unsound(err, "a creature holds nothing", c->id,
                               c->holds);
        }
        if (c->due < p->tick)
            return unsound(err, "a creature is overdue", c->id, c->due);
        if (c->job == HAMLET_JOB_NONE
                ? (c->act != HAMLET_ACT_NONE && c->act != HAMLET_ACT_WAITING)
                : c->act == HAMLET_ACT_WAITING)
            return unsound(err, "an act with no job, or a job that waits",
                           c->id, c->act);
        if (c->job == HAMLET_JOB_TAKE || c->job == HAMLET_JOB_FELL) {
            int at = pl_col(p, c->job_x, c->job_y);

            if (at < 0 || p->node_at[at] < 0 ||
                p->node[p->node_at[at]].reserved != c->id)
                return unsound(err, "a take job without its node", c->id, at);
        }
        if ((c->stock >= 0) != (c->stock_ml > 0) ||
            c->stock >= hamlet_pl_nstock(p) ||
            (c->stock >= 0 && c->job != HAMLET_JOB_HAUL &&
             c->job != HAMLET_JOB_STOCK))
            return unsound(err, "room reserved without a job", c->id,
                           c->stock);
    }
    /* The stockpile's reservations are its haulers'. */
    for (i = 0; i < hamlet_pl_nstock(p); i++) {
        long long sum = 0;

        for (j = 0; j < p->ncreature; j++) {
            if (p->creature[j].stock == i)
                sum += p->creature[j].stock_ml;
        }
        if (sum != p->stock_reserved[i])
            return unsound(err, "a stockpile tile's reservations do not add "
                           "up", i, p->stock_reserved[i]);
        if (hamlet_pl_stock_free(p, i) < 0)
            return unsound(err, "a stockpile tile is promised more than it "
                           "holds", i, hamlet_pl_stock_free(p, i));
    }
    /* Node records. */
    for (i = 0; i < p->nnode; i++) {
        const hamlet_pnode *nd = &p->node[i];
        const hamlet_node_kind *k = hamlet_tab_node(nd->kind);
        int col = pl_col(p, nd->x, nd->y);

        if (col < 0 || k == NULL || p->node_at[col] != i ||
            p->site[col] != nd->kind)
            return unsound(err, "a node record is not its column's", i, col);
        if (as_seed(p, nd, col))
            return unsound(err, "a record of a node that is as its seed made "
                           "it", nd->x, nd->y);
        if (nd->reserved != 0) {
            const hamlet_creature *c = hamlet_plate_creature(p, nd->reserved);

            if (c == NULL ||
                (c->job != HAMLET_JOB_TAKE && c->job != HAMLET_JOB_FELL) ||
                pl_col(p, c->job_x, c->job_y) != col)
                return unsound(err, "a node reserved with no job", nd->x,
                               nd->y);
        }
        if (!nd->standing) {
            if (nd->reserved != 0 || nd->taken != 0 || nd->grown != 0 ||
                nd->banked != 0 || nd->bear_day >= 0)
                return unsound(err, "an empty site holds something", nd->x,
                               nd->y);
            if (nd->sprout_day >= 0 && nd->sprout_day <= day && p->tick > 0)
                return unsound(err, "a sprout is overdue", nd->x, nd->y);
            if ((nd->sprout_day >= 0) !=
                (p->lying_ml[col] == 0 && k->wait > 0))
                return unsound(err, "an open site does not wait, or a shut "
                               "one does", nd->x, nd->y);
            continue;
        }
        if (nd->sprout_day >= 0)
            return unsound(err, "a standing node waits to sprout", nd->x,
                           nd->y);
        if (nd->taken < 0 || nd->taken > nd->grown || nd->grown > k->amount ||
            nd->banked < 0 ||
            (k->piece_ml > 0 && (nd->taken % k->piece_ml != 0 ||
                                 nd->grown % k->piece_ml != 0)))
            return unsound(err, "a node's amount is no amount", nd->x, nd->y);
        if (nd->born >= 0 && nd->grown != hamlet_pl_grown(k, day - nd->born))
            return unsound(err, "a node has not grown as its age says",
                           nd->x, nd->y);
        if (nd->born < 0 && nd->grown != k->amount)
            return unsound(err, "a node the seed made is not full grown",
                           nd->x, nd->y);
        if (nd->bear_day >= 0 &&
            (k->bears <= 0 || nd->taken == 0 ||
             (nd->bear_day <= day && p->tick > 0)))
            return unsound(err, "a bearing is overdue or owed nothing",
                           nd->x, nd->y);
        if (k->bears > 0 && nd->taken > 0 && nd->bear_day < 0)
            return unsound(err, "a node that bears owes and has no day",
                           nd->x, nd->y);
    }
    if (!deep)
        return 0;
    /* Every column: what lies there, whether it is open, and that
     * what lies and stands there fits a tile. */
    for (i = 0; i < n; i++) {
        long long lying = 0;

        for (j = 0; j < p->nthing; j++) {
            const hamlet_thing *t = &p->thing[j];

            if (t->id != 0 && t->holder == 0 && pl_col(p, t->x, t->y) == i)
                lying += t->count * hamlet_tab_form(t->form)->ml;
        }
        if (lying != p->lying_ml[i])
            return unsound(err, "what lies in a column is miscounted", i,
                           lying);
        if (lying + hamlet_pl_node_room(p, i) > HAMLET_ML_PER_TILE)
            return unsound(err, "a tile holds more than a tile", i, lying);
        if (p->open[i] != hamlet_pl_standable(p, i))
            return unsound(err, "a column's standing is stale", i,
                           p->open[i]);
        if (p->node_at[i] >= p->nnode ||
            (p->node_at[i] >= 0 && p->site[i] < 0))
            return unsound(err, "a column points at no node", i,
                           p->node_at[i]);
    }
    return 0;
}
