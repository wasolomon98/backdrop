/*
 * tools/plate_check.h -- a second opinion on a plate (request E1-01,
 * design H.2 and H.6): the ledger, a plainer search for work, and the
 * two detectors. For the batch runner and the sheet's harnesses. Not
 * part of the library, and it reads the plate only through its public
 * reads and fields.
 *
 * Provides:
 *   plate_ledger   the matter of the plate counted afresh after each
 *                  tick, and held to what the tick's events declared
 *   plate_job_open whether a creature could take up a job now, found
 *                  by a flood and the words of design G.2, with none
 *                  of the plate's own searching
 *   plate_watch    one creature followed tick by tick: whether it
 *                  stands with a job and gets nowhere, steps between
 *                  two tiles and gets nothing done, or has stopped
 *                  looking for work
 * Everything is static inline: a file that includes this holds its
 * own copy of what it uses.
 * ISO C99; plate_job_open allocates and frees its own scratch.
 */
#ifndef TOOLS_PLATE_CHECK_H
#define TOOLS_PLATE_CHECK_H

/* Local Headers */
#include "hamlet_plate.h"

/* Standard Headers */
#include <stdlib.h>
#include <string.h>

enum {
    PLATE_OSC_MAX = 64          /* the longest trail an oscillation is
                                 * looked for in */
};

/* The ledger (GAME-50g) */
typedef struct {
    long long was[HAMLET_DEFS_MAX];     /* ml of each material, as last
                                         * counted */
    long long fills[HAMLET_DEFS_MAX];   /* tile-fill ml, recounted only
                                         * when a mine might have moved
                                         * them */
} plate_ledger;

/* Tile fills are part of the plate's matter (H2) but are not in
 * hamlet_plate_matter, which still sums nodes and things only. */
static inline void plate_ledger_fills(const hamlet_plate *p, long long *sum)
{
    const hamlet_mgrid *g = &p->matter;
    int32_t x, y, z;
    int nm = hamlet_defs_material_count();
    unsigned i;

    if (g->tile == NULL)
        return;
    for (z = g->z0; z < g->z0 + (int)g->h; z++) {
        for (y = g->y0; y < g->y0 + (int)g->d; y++) {
            for (x = g->x0; x < g->x0 + (int)g->w; x++) {
                const hamlet_fill *f = hamlet_mgrid_look(g, x, y, z);

                if (f == NULL)
                    continue;
                for (i = 0; i < f->nmat; i++) {
                    int m = (int)f->slot[i].mat;

                    if (m > 0 && m < nm)
                        sum[m] += (long long)f->slot[i].n *
                                  (long long)HAMLET_ML_PER_PART;
                }
            }
        }
    }
}

static inline void plate_ledger_begin(plate_ledger *l, const hamlet_plate *p)
{
    memset(l, 0, sizeof *l);
    hamlet_plate_matter(p, l->was);
    plate_ledger_fills(p, l->fills);
    {
        int i, nm = hamlet_defs_material_count();

        for (i = 0; i < nm; i++)
            l->was[i] += l->fills[i];
    }
}

/* After a tick: the number of materials whose change since the last
 * count is not what the tick's grow and bear events declared. 0 is
 * the books balancing. */
static inline int plate_ledger_step(plate_ledger *l, const hamlet_plate *p)
{
    long long now[HAMLET_DEFS_MAX], in[HAMLET_DEFS_MAX];
    const hamlet_pevent *ev;
    int i, n = hamlet_plate_events(p, &ev), nm = hamlet_defs_material_count();
    int breaks = 0;

    memset(in, 0, sizeof in);
    for (i = 0; i < n; i++) {
        if ((ev[i].verb == HAMLET_PEV_GROW || ev[i].verb == HAMLET_PEV_BEAR ||
             ev[i].verb == HAMLET_PEV_FISH) &&
            ev[i].material >= 0 && ev[i].material < nm)
            in[ev[i].material] += ev[i].ml;
    }
    hamlet_plate_matter(p, now);
    /* Fills are recounted every tick: roots convert dirt to wood in
     * the ground (H4a), as well as a mine moving stone to items. */
    memset(l->fills, 0, sizeof l->fills);
    plate_ledger_fills(p, l->fills);
    for (i = 0; i < nm; i++)
        now[i] += l->fills[i];
    {
        int dirt = -1, wood = -1, ni, nn = hamlet_tab_node_count();
        long long ddelta, wdelta;

        for (ni = 0; ni < nn; ni++) {
            const hamlet_node_kind *k = hamlet_tab_node(ni);

            if (k != NULL && k->piece >= 0 && k->bears <= 0) {
                wood = k->material;
                if (k->nground > 0)
                    dirt = k->ground[0];
                break;
            }
        }
        if (dirt > 0 && wood > 0 && dirt < nm && wood < nm) {
            ddelta = now[dirt] - (l->was[dirt] + in[dirt]);
            wdelta = now[wood] - (l->was[wood] + in[wood]);
            /* A root walk moves ml from dirt fill to wood fill. */
            if (ddelta < 0 && wdelta == -ddelta) {
                in[dirt] += ddelta;
                in[wood] += wdelta;
            }
        }
    }
    for (i = 0; i < nm; i++) {
        if (now[i] != l->was[i] + in[i])
            breaks++;
        l->was[i] = now[i];
    }
    return breaks;
}

/* A plainer search for work */
static inline int pc_col(const hamlet_plate *p, int x, int y)
{
    const hamlet_ground *g = &p->ground;

    if (x < g->x0 || x >= g->x0 + g->nx || y < g->y0 || y >= g->y0 + g->ny)
        return -1;
    return (y - g->y0) * g->nx + (x - g->x0);
}

/* A flood: from a tile, either as the creature would walk now, with
 * the tiles that other bodies fill shut to it, or over open ground
 * with bodies aside. The tile it starts from is always open to it: a
 * body in a tile that closed about it may still leave. */
typedef struct {
    const hamlet_plate *p;
    int sx, sy;                 /* where the flood starts */
    int bodies;                 /* 1: bodies are counted */
} pc_walk;

static inline int pc_stand(const pc_walk *w, int x, int y)
{
    if (pc_col(w->p, x, y) < 0)
        return 0;
    if (x == w->sx && y == w->sy)
        return 1;
    if (!hamlet_plate_standable(w->p, x, y))
        return 0;
    return !w->bodies || hamlet_plate_room(w->p, x, y) >= w->p->body_ml;
}

static inline int pc_level(const hamlet_plate *p, int ax, int ay, int bx,
                           int by)
{
    int d = hamlet_ground_top(&p->ground, ax, ay) -
            hamlet_ground_top(&p->ground, bx, by);

    return (d < 0 ? -d : d) <= p->step_tiles;
}

/* 1 if a body may step from one tile to a neighbour (WORLD-8). */
static inline int pc_step(const pc_walk *w, int ax, int ay, int bx, int by)
{
    const hamlet_plate *p = w->p;

    if (!pc_stand(w, ax, ay) || !pc_stand(w, bx, by) ||
        !pc_level(p, ax, ay, bx, by))
        return 0;
    if (ax != bx && ay != by) {
        /* A diagonal: both tiles it passes between are open to it,
         * and it could have gone round by either. */
        if (!pc_stand(w, bx, ay) || !pc_stand(w, ax, by) ||
            !pc_level(p, ax, ay, bx, ay) || !pc_level(p, ax, ay, ax, by) ||
            !pc_level(p, bx, ay, bx, by) || !pc_level(p, ax, by, bx, by))
            return 0;
    }
    return 1;
}

/* Every tile a body can walk to from (sx, sy), flagged in seen. queue
 * is scratch; both hold a number for each column of the box. */
static inline void pc_flood(const hamlet_plate *p, int sx, int sy, int bodies,
                     unsigned char *seen, int *queue)
{
    const hamlet_ground *g = &p->ground;
    pc_walk w;
    int head = 0, tail = 0, dx, dy;

    w.p = p;
    w.sx = sx;
    w.sy = sy;
    w.bodies = bodies;
    memset(seen, 0, (size_t)g->nx * (size_t)g->ny);
    seen[pc_col(p, sx, sy)] = 1;
    queue[tail++] = pc_col(p, sx, sy);
    while (head < tail) {
        int at = queue[head++];
        int ax = g->x0 + at % g->nx, ay = g->y0 + at / g->nx;

        for (dy = -1; dy <= 1; dy++) {
            for (dx = -1; dx <= 1; dx++) {
                int b = pc_col(p, ax + dx, ay + dy);

                if ((dx == 0 && dy == 0) || b < 0 || seen[b] ||
                    !pc_step(&w, ax, ay, ax + dx, ay + dy))
                    continue;
                seen[b] = 1;
                queue[tail++] = b;
            }
        }
    }
}

/* The most room nobody has reserved in any one stockpile tile. */
static inline long long pc_stock_room(const hamlet_plate *p)
{
    long long most = 0;
    int i, j;

    for (j = 0; j < p->stock_north; j++) {
        for (i = 0; i < p->stock_east; i++) {
            long long r = hamlet_plate_stock_free(p, p->stock_x + i,
                                                 p->stock_y + j);

            if (r > most)
                most = r;
        }
    }
    return most;
}

/* 1 if some stockpile tile with room for a thing of so many ml has a
 * tile beside it that is flagged in seen. */
static inline int pc_stock_beside(const hamlet_plate *p, long long item_ml,
                           const unsigned char *seen)
{
    int i, j, dx, dy;

    for (j = 0; j < p->stock_north; j++) {
        for (i = 0; i < p->stock_east; i++) {
            int x = p->stock_x + i, y = p->stock_y + j;

            if (hamlet_plate_stock_free(p, x, y) < item_ml)
                continue;
            for (dy = -1; dy <= 1; dy++) {
                for (dx = -1; dx <= 1; dx++) {
                    int b = pc_col(p, x + dx, y + dy);

                    if (b >= 0 && seen[b])
                        return 1;
                }
            }
        }
    }
    return 0;
}

/* 1 if one thing of a stack could be lifted and carried. */
static inline int pc_liftable(const hamlet_plate *p, const hamlet_thing *t)
{
    const hamlet_form *f = hamlet_tab_form(t->form);

    return f->hands >= 1 && f->hands <= HAMLET_HANDS &&
           (long long)hamlet_defs_material_density(t->material) * f->ml <=
               p->carry_mg;
}

/* 1 if there is a job the creature could take up now (design G.2):
 * a stack to haul, or a node to work; or, for one that holds
 * something, a place to store it or to put it down. -1 out of
 * memory. What can be told without a flood is told first, since a
 * flood looks at the whole box. */
static inline int plate_job_open(const hamlet_plate *p, int id)
{
    const hamlet_creature *c = hamlet_plate_creature(p, id);
    const hamlet_ground *g = &p->ground;
    size_t n = (size_t)g->nx * (size_t)g->ny;
    unsigned char *walk, *ground;
    int *queue, i, dx, dy, open = 0, walked = 0;
    long long most = pc_stock_room(p);

    if (c == NULL)
        return 0;
    walk = malloc(n);
    ground = malloc(n);
    queue = malloc(n * sizeof *queue);
    if (walk == NULL || ground == NULL || queue == NULL) {
        free(walk);
        free(ground);
        free(queue);
        return -1;
    }

    if (c->holds != 0) {
        const hamlet_thing *held = NULL;
        const hamlet_form *f;

        for (i = 0; i < p->nthing; i++) {
            if (p->thing[i].id == c->holds)
                held = &p->thing[i];
        }
        f = held != NULL ? hamlet_tab_form(held->form) : NULL;
        if (f != NULL) {
            /* To the stockpile if it can get beside a tile with
             * room, walking as it would now; down where it stands if
             * no open ground leads to such a tile, and there is room
             * underfoot. */
            if (most >= f->ml) {
                pc_flood(p, c->x, c->y, 1, walk, queue);
                open = pc_stock_beside(p, f->ml, walk);
            }
            if (!open && hamlet_plate_room(p, c->x, c->y) >= f->ml) {
                open = most < f->ml;
                if (!open) {
                    pc_flood(p, c->x, c->y, 0, ground, queue);
                    open = !pc_stock_beside(p, f->ml, ground);
                }
            }
        }
        goto out;
    }

    /* Haul: a stack lying outside the stockpile that nobody has
     * reserved, of which it can lift one, that it can walk to, and
     * for which the stockpile has room it could carry it to. */
    for (i = 0; i < p->nthing && !open; i++) {
        const hamlet_thing *t = &p->thing[i];
        const hamlet_form *f;

        if (t->id == 0 || t->holder != 0 || t->reserved != 0 ||
            hamlet_plate_is_stock(p, t->x, t->y) || !pc_liftable(p, t))
            continue;
        f = hamlet_tab_form(t->form);
        if (most < f->ml)
            continue;
        if (!walked) {
            /* Where it can walk to, with the tiles other bodies fill
             * shut. */
            pc_flood(p, c->x, c->y, 1, walk, queue);
            walked = 1;
        }
        for (dy = -1; dy <= 1 && !open; dy++) {
            for (dx = -1; dx <= 1 && !open; dx++) {
                int s = pc_col(p, t->x + dx, t->y + dy);

                if (s < 0 || !walk[s])
                    continue;
                /* From there, by open ground and bodies aside, to
                 * beside a stockpile tile with the room. */
                pc_flood(p, t->x + dx, t->y + dy, 0, ground, queue);
                open = pc_stock_beside(p, f->ml, ground);
            }
        }
    }

    /* Take: a node that is worked, holds a piece and is reserved by
     * nobody, with a tile beside it that it can walk to and in which
     * a piece would have room, while the stockpile has room for one
     * of its pieces. */
    for (i = 0; i < p->nsite && !open; i++) {
        int col = p->site_col[i];
        int x = g->x0 + col % g->nx, y = g->y0 + col / g->nx, kind;
        long long ml;
        const hamlet_node_kind *k;

        kind = hamlet_plate_node(p, x, y, &ml, NULL);
        if (kind < 0)
            continue;
        k = hamlet_tab_node(kind);
        if (k->piece < 0 || ml < k->piece_ml || most < k->piece_ml ||
            (p->node_at[col] >= 0 && p->node[p->node_at[col]].reserved != 0))
            continue;
        if (!walked) {
            pc_flood(p, c->x, c->y, 1, walk, queue);
            walked = 1;
        }
        for (dy = -1; dy <= 1 && !open; dy++) {
            for (dx = -1; dx <= 1 && !open; dx++) {
                int s = pc_col(p, x + dx, y + dy);
                long long room;

                if ((dx == 0 && dy == 0) || s < 0 || !walk[s])
                    continue;
                room = hamlet_plate_room(p, x + dx, y + dy);
                if (x + dx != c->x || y + dy != c->y)
                    room -= p->body_ml;
                open = room >= k->piece_ml;
            }
        }
    }
out:
    free(walk);
    free(ground);
    free(queue);
    return open;
}

/* The detectors */
/* One creature, followed. Zero it before its first tick. */
typedef struct {
    int seen;                   /* 0 until its first tick */
    int mx, my;                 /* its point after the last tick */
    long long still;            /* ticks in a row it neither moved nor
                                 * worked */
    int stuck_on;               /* 1 while that stand has been told */
    long long looked;           /* the tick of its last choice to wait */
    int asleep_on;
    int trail[PLATE_OSC_MAX][2];        /* the tiles it has entered */
    int head, ntrail;
    int idle_steps;             /* tiles entered since it last worked */
    int osc_on;
} plate_watch;

/* The creature chose to wait at a tick: it looked for work and found
 * none. Tell the watch from the plate's probe. */
static inline void plate_watch_looked(plate_watch *w, long long tick)
{
    w->looked = tick;
}

/* 1 if the last m tiles of the trail are two tiles, turn and turn
 * about. */
static inline int plate_alternates(const plate_watch *w, int m)
{
    int j;

    if (w->ntrail < m || m < 3)
        return 0;
    for (j = 0; j < m; j++) {
        int a = (w->head - m + j + 2 * PLATE_OSC_MAX) % PLATE_OSC_MAX;

        if (j >= 2) {
            int b = (a - 2 + PLATE_OSC_MAX) % PLATE_OSC_MAX;

            if (w->trail[a][0] != w->trail[b][0] ||
                w->trail[a][1] != w->trail[b][1])
                return 0;
        } else if (j == 1) {
            int b = (a - 1 + PLATE_OSC_MAX) % PLATE_OSC_MAX;

            if (w->trail[a][0] == w->trail[b][0] &&
                w->trail[a][1] == w->trail[b][1])
                return 0;
        }
    }
    return 1;
}

/* After the tick before `tick`. Three things are told, each once for
 * a stand or a spell:
 *   *stuck   the creature has a job, and has stood for stuck_k ticks
 *            or more without moving or working. A creature at work
 *            on a node, or lifting or putting, is working; one that
 *            walks is moving; so this is a walk that goes nowhere,
 *            or a job taken up and dropped over and over.
 *   *osc     its last osc_m tiles are two tiles, turn and turn about,
 *            with nothing taken, lifted or put on the way.
 *   *asleep  it has no job, has stood for stuck_k ticks or more, and
 *            has not looked for work for twice as long as a creature
 *            with nothing to do waits. The caller then asks whether a
 *            job is open to it (plate_job_open).
 * A creature with no job that does look is judged where it looks: a
 * job may open between two looks, and that is no fault (design
 * G.3). */
static inline void plate_watch_step(plate_watch *w, const hamlet_creature *c,
                                    long long tick, int stuck_k, int osc_m,
                                    int wait_ticks, int *stuck, int *osc,
                                    int *asleep)
{
    int working = c->act == HAMLET_ACT_WORK || c->act == HAMLET_ACT_LIFTING ||
                  c->act == HAMLET_ACT_PUTTING;
    int has_job = c->job != HAMLET_JOB_NONE;
    int tx = c->x, ty = c->y, last;

    *stuck = 0;
    *osc = 0;
    *asleep = 0;
    if (!w->seen) {
        w->seen = 1;
        w->mx = c->mx;
        w->my = c->my;
        w->looked = tick;
        w->trail[0][0] = tx;
        w->trail[0][1] = ty;
        w->head = 1;
        w->ntrail = 1;
        return;
    }
    if (c->mx != w->mx || c->my != w->my || working) {
        w->still = 0;
        w->stuck_on = 0;
        w->asleep_on = 0;
    } else {
        w->still++;
        if (w->still >= stuck_k && has_job && !w->stuck_on) {
            w->stuck_on = 1;
            *stuck = 1;
        }
        if (w->still >= stuck_k && !has_job && !w->asleep_on &&
            tick - w->looked > 2 * (long long)wait_ticks) {
            w->asleep_on = 1;
            *asleep = 1;
        }
    }
    if (has_job)
        w->looked = tick;       /* it found work: that is a look */
    w->mx = c->mx;
    w->my = c->my;
    if (working) {
        w->idle_steps = 0;
        w->osc_on = 0;
    }
    last = (w->head - 1 + PLATE_OSC_MAX) % PLATE_OSC_MAX;
    if (w->trail[last][0] != tx || w->trail[last][1] != ty) {
        w->trail[w->head][0] = tx;
        w->trail[w->head][1] = ty;
        w->head = (w->head + 1) % PLATE_OSC_MAX;
        if (w->ntrail < PLATE_OSC_MAX)
            w->ntrail++;
        w->idle_steps++;
        if (w->idle_steps < osc_m || !plate_alternates(w, osc_m)) {
            w->osc_on = 0;
        } else if (!w->osc_on) {
            w->osc_on = 1;
            *osc = 1;
        }
    }
}

#endif
