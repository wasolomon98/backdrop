/*
 * test/plate.c -- request E1-01: the plate's laws over whole runs.
 * Compiled by test.sh; not part of any binary. The board laws are
 * test/plate_board.c's.
 *
 * Usage: plate MODE ...
 *   laws A B DAYS EVERY   seeds A to B for DAYS days. For each seed,
 *                         one run in which, after every tick: the
 *                         plate is counted over (one place, criterion
 *                         11), the ledger is held to the tick's
 *                         events (14), each node an event names is
 *                         held to them (10), no tile a creature is in
 *                         holds more than its room (12), each choice
 *                         to wait is put to a plainer search for work
 *                         and each creature to the detectors (16). The state is hashed every EVERY ticks
 *                         and at the end; a second run must give the
 *                         same hashes (7), and so must a run that
 *                         asks everyone at every tick (8). Prints a
 *                         line a law with its count of breaks.
 *   watch A B DAYS EVERY MAPS
 *                         a run in which the whole box is mapped
 *                         every MAPS ticks, and every creature's tile
 *                         looked at through athanor's box at every
 *                         tick, against a silent one (15)
 *   found A B             founding: refused for no seed, and as
 *                         design G.1 lays it (16)
 *   untouched SEED DAYS   a plate nobody touches is, after DAYS days,
 *                         the plate of the first day (6)
 *   sites A B             no two sites of a kind nearer than its
 *                         spacing; what holds a column is the first
 *                         kind, in the table's order, whose site it
 *                         is and whose ground it suits (5)
 *   sites-dump SEED NAME...
 *                         the sites of the named kinds by the seed
 *                         alone, a line each, in a box about the
 *                         origin
 *   scenario [bare]       the scenario's events, as the table the
 *                         command prints; with bare, without a name
 *                         in it (17, 18)
 * Exit 0 if the mode ran; a law's breaks are in what it prints. Exit
 * 1 if it could not run, with a line on stderr.
 */

/* Local Headers */
#include "board.h"
#include "hamlet_plate.h"
#include "hamlet_roll.h"
#include "tools/plate_check.h"

/* Standard Headers */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    DEEP_EVERY = 499,           /* ticks between the counts of every
                                 * column */
    STUCK_K = 100,              /* the batch runner's own settings */
    OSC_M = 8
};

static int die(const char *what)
{
    fprintf(stderr, "plate: %s\n", what);
    return 1;
}

/* The counts of breaks, one a law, and what the runs did. */
typedef struct {
    long long seeds;
    long long sound, books, taking, room, missed, stuck, replay, wheel;
    long long watch;
    long long ticks, pieces, takes, drops, bears, grows, sprouts, spents;
    long long waits;            /* choices to wait that were put to the
                                 * plainer search */
} tally;

/* A run's hashes, at the ticks asked for and at its end. */
typedef struct {
    char (*hex)[65];
    long n, cap;
} hashes;

static int hash_add(hashes *h, const hamlet_plate *p)
{
    if (h->n == h->cap) {
        long cap = h->cap ? 2 * h->cap : 256;
        char (*list)[65] = realloc(h->hex, (size_t)cap * sizeof *list);

        if (list == NULL)
            return -1;
        h->hex = list;
        h->cap = cap;
    }
    hamlet_plate_hash(p, h->hex[h->n++]);
    return 0;
}

static int hashes_differ(const hashes *a, const hashes *b)
{
    long i;

    if (a->n != b->n)
        return 1;
    for (i = 0; i < a->n; i++) {
        if (strcmp(a->hex[i], b->hex[i]) != 0)
            return 1;
    }
    return 0;
}

/* What the probe is told: the plate chose to wait. */
typedef struct {
    tally *t;
    plate_watch *watch;
} probing;

static void on_wait(const hamlet_plate *p, int id, void *arg)
{
    probing *pr = arg;

    pr->t->waits++;
    plate_watch_looked(&pr->watch[id - 1], p->tick);
    if (plate_job_open(p, id) != 0)
        pr->t->missed++;
}

/* What each column's node held when it was last looked at. */
typedef struct {
    long long *ml;
    int ncol;
} amounts;

static int amounts_begin(amounts *a, const hamlet_plate *p)
{
    int i;

    a->ncol = p->ground.nx * p->ground.ny;
    a->ml = calloc((size_t)a->ncol, sizeof *a->ml);
    if (a->ml == NULL)
        return -1;
    for (i = 0; i < p->nsite; i++) {
        int col = p->site_col[i], kind;
        long long ml;

        kind = hamlet_plate_node(p, p->ground.x0 + col % p->ground.nx,
                                 p->ground.y0 + col / p->ground.nx, &ml, NULL);
        a->ml[col] = kind < 0 ? 0 : ml;
    }
    return 0;
}

/* Criterion 10, node by node: after a tick, each node an event named
 * holds what it held, less the pieces taken from it and plus what
 * grew or came back. The breaks. */
static int amounts_step(amounts *a, const hamlet_plate *p)
{
    const hamlet_pevent *ev;
    int i, j, n = hamlet_plate_events(p, &ev), breaks = 0;

    for (i = 0; i < n; i++) {
        long long want, now;
        int col, kind, first = 1;

        if (!ev[i].node)
            continue;
        for (j = 0; j < i; j++)
            first &= !(ev[j].node && ev[j].nx == ev[i].nx &&
                       ev[j].ny == ev[i].ny);
        if (!first)
            continue;
        col = (ev[i].ny - p->ground.y0) * p->ground.nx +
              (ev[i].nx - p->ground.x0);
        want = a->ml[col];
        for (j = i; j < n; j++) {
            if (!ev[j].node || ev[j].nx != ev[i].nx || ev[j].ny != ev[i].ny)
                continue;
            if (ev[j].verb == HAMLET_PEV_TAKE || ev[j].verb == HAMLET_PEV_FELL)
                want -= ev[j].ml;
            else if (ev[j].verb == HAMLET_PEV_GROW ||
                     ev[j].verb == HAMLET_PEV_BEAR)
                want += ev[j].ml;
        }
        kind = hamlet_plate_node(p, ev[i].nx, ev[i].ny, &now, NULL);
        if (kind < 0)
            now = 0;
        if (now != want)
            breaks++;
        a->ml[col] = now;
    }
    return breaks;
}

static long long stockpiled(const hamlet_plate *p)
{
    long long n = 0;
    int i;

    for (i = 0; i < p->nthing; i++) {
        if (p->thing[i].id != 0 && p->thing[i].holder == 0 &&
            p->thing[i].owner != 0)
            n += p->thing[i].count;
    }
    return n;
}

/* One run of a seed. With checks, every law that is held tick by
 * tick is; the hashes are kept either way. 0, or -1 if it could not
 * run. */
static int run(uint32_t seed, long long ticks, long every, int everyone,
               int checks, hashes *h, tally *t)
{
    hamlet_plate p;
    plate_ledger ledger;
    plate_watch watch[HAMLET_PLATE_CREATURES];
    amounts amt;
    probing pr;
    long long i;
    int j, rc = 0;

    h->n = 0;
    if (hamlet_plate_open(&p, seed, NULL, NULL) != 0)
        return -1;
    p.ask_everyone = everyone;
    memset(watch, 0, sizeof watch);
    amt.ml = NULL;
    if (checks) {
        pr.t = t;
        pr.watch = watch;
        hamlet_plate_probing(&p, on_wait, &pr);
        plate_ledger_begin(&ledger, &p);
        if (amounts_begin(&amt, &p) != 0) {
            hamlet_plate_close(&p);
            return -1;
        }
        if (hamlet_plate_sound(&p, 1, stderr) != 0)
            t->sound++;
    }
    for (i = 0; i < ticks; i++) {
        if (hamlet_plate_tick(&p) != 0) {
            fprintf(stderr, "plate: seed %lu stopped at tick %lld: %s\n",
                    (unsigned long)seed, i,
                    hamlet_plate_error_text(hamlet_plate_error(&p, NULL)));
            rc = -1;
            break;
        }
        if (checks) {
            const hamlet_pevent *ev;
            int n = hamlet_plate_events(&p, &ev);

            if (hamlet_plate_sound(&p, i % DEEP_EVERY == 0 || i + 1 == ticks,
                                   stderr) != 0)
                t->sound++;
            t->books += plate_ledger_step(&ledger, &p);
            t->taking += amounts_step(&amt, &p);
            for (j = 0; j < n; j++) {
                const hamlet_pevent *kept = hamlet_plate_event(&p, ev[j].seq);

                /* The newest events are kept, each under its number,
                 * and no older one is handed out as one of them. */
                if (kept == NULL || kept->seq != ev[j].seq ||
                    kept->tick != ev[j].tick || kept->verb != ev[j].verb ||
                    kept->who != ev[j].who || kept->thing != ev[j].thing ||
                    kept->ml != ev[j].ml || kept->x != ev[j].x ||
                    kept->y != ev[j].y ||
                    hamlet_plate_event(&p, ev[j].seq - HAMLET_PLATE_RING)
                        != NULL || hamlet_plate_event(&p, p.nevent) != NULL)
                    t->sound++;
                /* A fell frees every log in one event; count the
                 * pieces so the long-run "work happened" check stays
                 * in the same units as piece-by-piece take. */
                if (ev[j].verb == HAMLET_PEV_TAKE ||
                    ev[j].verb == HAMLET_PEV_FELL)
                    t->takes += ev[j].count > 0 ? ev[j].count : 1;
                t->bears += ev[j].verb == HAMLET_PEV_BEAR;
                t->grows += ev[j].verb == HAMLET_PEV_GROW;
                t->sprouts += ev[j].verb == HAMLET_PEV_SPROUT;
                t->spents += ev[j].verb == HAMLET_PEV_SPENT;
            }
            for (j = 0; j < p.ncreature; j++) {
                const hamlet_creature *c = &p.creature[j];
                int stuck, osc, asleep;

                /* A tile that closes about a body may hold more than
                 * its room; no node comes up in these runs' first
                 * days, and where one does the count says so. */
                if (hamlet_plate_room(&p, c->x, c->y) < 0)
                    t->room++;
                plate_watch_step(&watch[j], c, p.tick, STUCK_K, OSC_M,
                                 hamlet_tab_verb(HAMLET_DO_WAIT)->time_ticks,
                                 &stuck, &osc, &asleep);
                if (stuck || osc ||
                    (asleep && plate_job_open(&p, c->id) != 0))
                    t->stuck++;
            }
        }
        if ((every > 0 && (i + 1) % every == 0) || i + 1 == ticks) {
            if (hash_add(h, &p) != 0) {
                rc = -1;
                break;
            }
        }
    }
    if (checks && rc == 0) {
        t->ticks += p.tick;
        t->pieces += stockpiled(&p);
        t->drops += p.drops;
    }
    free(amt.ml);
    hamlet_plate_close(&p);
    return rc;
}

static int mode_laws(int a, int b, long long days, long every)
{
    const hamlet_tab_time *tm;
    tally t;
    hashes first, again, asked;
    long long ticks;
    int seed, rc = 0;

    if (hamlet_tables_load() != 0)
        return die("the tables did not load");
    tm = hamlet_tab_time_get();
    ticks = days * tm->ticks_per_day;
    memset(&t, 0, sizeof t);
    memset(&first, 0, sizeof first);
    memset(&again, 0, sizeof again);
    memset(&asked, 0, sizeof asked);
    for (seed = a; seed <= b && rc == 0; seed++) {
        tally unused;

        memset(&unused, 0, sizeof unused);
        if (run((uint32_t)seed, ticks, every, 0, 1, &first, &t) != 0 ||
            run((uint32_t)seed, ticks, every, 0, 0, &again, &unused) != 0 ||
            run((uint32_t)seed, ticks, every, 1, 0, &asked, &unused) != 0) {
            rc = die("a run could not be made");
            break;
        }
        t.seeds++;
        t.replay += hashes_differ(&first, &again);
        t.wheel += hashes_differ(&first, &asked);
    }
    free(first.hex);
    free(again.hex);
    free(asked.hex);
    if (rc != 0)
        return rc;
    printf("seeds %lld\n", t.seeds);
    printf("ticks %lld\n", t.ticks);
    printf("sound %lld\n", t.sound);
    printf("books %lld\n", t.books);
    printf("taking %lld\n", t.taking);
    printf("room %lld\n", t.room);
    printf("missed %lld\n", t.missed);
    printf("stuck %lld\n", t.stuck);
    printf("replay %lld\n", t.replay);
    printf("wheel %lld\n", t.wheel);
    printf("pieces %lld\n", t.pieces);
    printf("takes %lld\n", t.takes);
    printf("spents %lld\n", t.spents);
    printf("sprouts %lld\n", t.sprouts);
    printf("grows %lld\n", t.grows);
    printf("bears %lld\n", t.bears);
    printf("drops %lld\n", t.drops);
    printf("waits %lld\n", t.waits);
    return 0;
}

/* Criterion 15: the run again, mapped whole and every creature's
 * tile looked at each tick. */
static int mode_watch(int a, int b, long long days, long every, long maps)
{
    const hamlet_tab_time *tm;
    FILE *sink = fopen("/dev/null", "w");
    hashes silent, seen;
    tally unused;
    long long ticks, i, breaks = 0, looked = 0, made = 0, mapped = 0;
    int seed, j, rc = 0;

    if (hamlet_tables_load() != 0 || sink == NULL)
        return die("the tables did not load, or there is nowhere to "
                   "print to");
    tm = hamlet_tab_time_get();
    ticks = days * tm->ticks_per_day;
    memset(&silent, 0, sizeof silent);
    memset(&seen, 0, sizeof seen);
    memset(&unused, 0, sizeof unused);
    for (seed = a; seed <= b && rc == 0; seed++) {
        hamlet_plate p;
        size_t before;

        if (run((uint32_t)seed, ticks, every, 0, 0, &silent, &unused) != 0 ||
            hamlet_plate_open(&p, (uint32_t)seed, NULL, NULL) != 0) {
            rc = die("a run could not be made");
            break;
        }
        before = p.ground.box.held;
        seen.n = 0;
        for (i = 0; i < ticks; i++) {
            if (hamlet_plate_tick(&p) != 0) {
                rc = die("a watched plate stopped");
                break;
            }
            if (maps > 0 && i % maps == 0) {
                hamlet_plate_map(&p, p.ground.x0 + p.ground.nx / 2,
                                 p.ground.y0 + p.ground.ny / 2, p.ground.nx,
                                 p.ground.ny, sink);
                mapped++;
            }
            for (j = 0; j < p.ncreature; j++) {
                const hamlet_creature *c = &p.creature[j];
                hamlet_look at, under;

                if (hamlet_plate_look(&p, c->x, c->y, c->z, &at) != 0 ||
                    hamlet_plate_look(&p, c->x, c->y, c->z - 1, &under) != 0 ||
                    at.creatures < 1 || at.kind != CHUNK_AIR ||
                    !chunk_kind_solid(under.kind))
                    breaks++;
                looked++;
            }
            if ((every > 0 && (i + 1) % every == 0) || i + 1 == ticks) {
                if (hash_add(&seen, &p) != 0) {
                    rc = die("out of memory");
                    break;
                }
            }
        }
        made += (long long)(p.ground.box.held - before);
        hamlet_plate_close(&p);
        if (rc == 0)
            breaks += hashes_differ(&silent, &seen);
    }
    free(silent.hex);
    free(seen.hex);
    fclose(sink);
    if (rc != 0)
        return rc;
    printf("watch %lld\n", breaks);
    printf("maps %lld\n", mapped);
    printf("looks %lld\n", looked);
    /* Looking did make chunks, so the law above was put to work. */
    printf("chunks %s\n", made > 0 ? "made" : "none");
    return 0;
}

/* Design G.1, worked out again with plain loops. */
static int founding_breaks(hamlet_plate *p)
{
    const hamlet_edition *e = hamlet_tab_edition(p->edition);
    const hamlet_ground *g = &p->ground;
    int x, y, i, j, breaks = 0, spot_x = 0, spot_y = 0, have = 0, last = -1;
    long long least = 0, farthest = 0;
    int mx = 2 * g->x0 + g->nx, my = 2 * g->y0 + g->ny;

    /* The spot: the open tile nearest the middle with a clear strip
     * to its east, the lower address on a tie. A stockpile tile is
     * not open now, so the strip is asked of the ground. */
    for (y = g->y0; y < g->y0 + g->ny; y++) {
        for (x = g->x0; x < g->x0 + g->nx; x++) {
            long long dx = 2 * x + 1 - mx, dy = 2 * y + 1 - my;
            long long far = dx * dx + dy * dy;
            int clear = 1;

            if (have && far >= least)
                continue;
            if (!hamlet_ground_dry(g, x, y) ||
                hamlet_plate_node(p, x, y, NULL, NULL) >= 0)
                continue;
            for (j = 0; j < e->stock_north && clear; j++) {
                for (i = 0; i < e->stock_east && clear; i++) {
                    int sx = x + 1 + i, sy = y + j;

                    clear = hamlet_ground_has(g, sx, sy) &&
                            hamlet_ground_dry(g, sx, sy) &&
                            hamlet_ground_top(g, sx, sy) ==
                                hamlet_ground_top(g, x, y) &&
                            hamlet_plate_node(p, sx, sy, NULL, NULL) < 0;
                }
            }
            if (!clear)
                continue;
            have = 1;
            least = far;
            spot_x = x;
            spot_y = y;
        }
    }
    if (!have || spot_x != p->found_x || spot_y != p->found_y)
        breaks++;
    if (p->stock_x != p->found_x + 1 || p->stock_y != p->found_y ||
        p->stock_east != e->stock_east || p->stock_north != e->stock_north)
        breaks++;
    /* The founders: as many as the edition says, the first on the
     * spot, one to a tile, each on open ground that joins the spot,
     * and no such tile left empty nearer than the farthest of them. */
    if (p->ncreature != e->founders)
        return breaks + 1;
    if (p->creature[0].x != p->found_x || p->creature[0].y != p->found_y)
        breaks++;
    for (i = 0; i < p->ncreature; i++) {
        const hamlet_creature *c = &p->creature[i];
        long long dx = c->x - p->found_x, dy = c->y - p->found_y;
        long long far = dx * dx + dy * dy;
        int at = (c->y - g->y0) * g->nx + (c->x - g->x0);

        /* Distance decides, then address. */
        if (!hamlet_plate_standable(p, c->x, c->y) ||
            hamlet_plate_reach(p, c->x, c->y) !=
                hamlet_plate_reach(p, p->found_x, p->found_y) ||
            hamlet_plate_is_stock(p, c->x, c->y) || far < farthest ||
            (i > 0 && far == farthest && at <= last))
            breaks++;
        farthest = far;
        last = at;
        for (j = 0; j < i; j++) {
            if (p->creature[j].x == c->x && p->creature[j].y == c->y)
                breaks++;
        }
    }
    for (y = g->y0; y < g->y0 + g->ny; y++) {
        for (x = g->x0; x < g->x0 + g->nx; x++) {
            long long dx = x - p->found_x, dy = y - p->found_y;
            long long far = dx * dx + dy * dy;
            int held = 0, at = (y - g->y0) * g->nx + (x - g->x0);

            if (far > farthest || (far == farthest && at > last) ||
                !hamlet_plate_standable(p, x, y) ||
                hamlet_plate_reach(p, x, y) !=
                    hamlet_plate_reach(p, p->found_x, p->found_y))
                continue;
            for (i = 0; i < p->ncreature; i++)
                held |= p->creature[i].x == x && p->creature[i].y == y;
            if (!held)
                breaks++;
        }
    }
    return breaks;
}

static int mode_found(int a, int b)
{
    long long refused = 0, breaks = 0;
    int seed;

    for (seed = a; seed <= b; seed++) {
        hamlet_plate p;
        int why;

        if (hamlet_plate_open(&p, (uint32_t)seed, NULL, &why) != 0) {
            if (why != HAMLET_PERR_FOUNDING)
                return die("a plate could not be made");
            refused++;
            continue;
        }
        breaks += founding_breaks(&p);
        if (hamlet_plate_sound(&p, 1, stderr) != 0)
            breaks++;
        hamlet_plate_close(&p);
    }
    printf("refused %lld\n", refused);
    printf("found %lld\n", breaks);
    return 0;
}

static int mode_untouched(int seed, long long days)
{
    const hamlet_tab_time *tm;
    hamlet_plate p;
    long long was[HAMLET_DEFS_MAX], now[HAMLET_DEFS_MAX], breaks = 0;
    int i, nodes;

    if (hamlet_plate_open(&p, (uint32_t)seed, NULL, NULL) != 0)
        return die("a plate could not be made");
    tm = hamlet_tab_time_get();
    /* Nobody wakes within the span. */
    for (i = 0; i < p.ncreature; i++)
        p.creature[i].due = HAMLET_PLATE_TICKS_MAX - 1;
    hamlet_plate_matter(&p, was);
    nodes = p.nsite;
    if (hamlet_plate_run(&p, days * tm->ticks_per_day) !=
        days * tm->ticks_per_day)
        return die("an untouched plate stopped");
    hamlet_plate_matter(&p, now);
    for (i = 0; i < hamlet_defs_material_count(); i++)
        breaks += was[i] != now[i];
    /* No node has a record: each is its seed. */
    breaks += p.nnode != 0;
    breaks += p.nthing != 0;
    breaks += p.nevent != 0;
    breaks += p.nsite != nodes;
    breaks += hamlet_plate_sound(&p, 1, stderr) != 0;
    printf("untouched %lld\n", breaks);
    printf("nodes %d\n", nodes);
    hamlet_plate_close(&p);
    return 0;
}

/* 1 if the ground of a column suits a kind of node, by the tables'
 * words: its top is one of the kind's materials and the tile above
 * is air. */
static int suits(const hamlet_plate *p, const hamlet_node_kind *k, int x,
                 int y)
{
    const hamlet_tab_world *w = hamlet_tab_world_get();
    int top = hamlet_ground_top(&p->ground, x, y), j;
    int kind = hamlet_ground_kind(&p->ground, x, y, top);

    if (hamlet_ground_kind(&p->ground, x, y, top + 1) != CHUNK_AIR)
        return 0;
    for (j = 0; j < k->nground; j++) {
        if (k->ground[j] == w->kind_material[kind])
            return 1;
    }
    return 0;
}

static int mode_sites(int a, int b)
{
    long long near_breaks = 0, claim_breaks = 0, sites = 0;
    int seed;

    for (seed = a; seed <= b; seed++) {
        hamlet_plate p;
        const hamlet_ground *g;
        int i, j, x, y, kind, nkind;

        if (hamlet_plate_open(&p, (uint32_t)seed, NULL, NULL) != 0)
            return die("a plate could not be made");
        g = &p.ground;
        nkind = hamlet_tab_node_count();
        sites += p.nsite;
        /* No two sites of one kind are nearer than its spacing. */
        for (i = 0; i < p.nsite; i++) {
            int ci = p.site_col[i];

            for (j = i + 1; j < p.nsite; j++) {
                int cj = p.site_col[j];
                int dx = ci % g->nx - cj % g->nx, dy = ci / g->nx - cj / g->nx;
                int s = hamlet_tab_node(p.site[ci])->spacing;

                if (p.site[ci] != p.site[cj])
                    continue;
                if (dx < 0)
                    dx = -dx;
                if (dy < 0)
                    dy = -dy;
                if ((dx > dy ? dx : dy) <= s)
                    near_breaks++;
            }
        }
        /* What holds a column, worked out by the seed alone: over
         * the whole box for the first two seeds, and a box about the
         * origin for the rest. */
        for (y = g->y0; y < g->y0 + g->ny; y++) {
            for (x = g->x0; x < g->x0 + g->nx; x++) {
                int want = -1, col = (y - g->y0) * g->nx + (x - g->x0);

                if (seed > a + 1 && (x < -24 || x >= 24 || y < -24 || y >= 24))
                    continue;
                for (kind = 0; kind < nkind && want < 0; kind++) {
                    if (hamlet_plate_is_site((uint32_t)seed, kind, x, y) &&
                        suits(&p, hamlet_tab_node(kind), x, y))
                        want = kind;
                }
                if (p.site[col] != want)
                    claim_breaks++;
            }
        }
        hamlet_plate_close(&p);
    }
    printf("near %lld\n", near_breaks);
    printf("claims %lld\n", claim_breaks);
    printf("sites %lld\n", sites);
    return 0;
}

static int mode_sites_dump(int seed, int nname, char **name)
{
    int i, x, y;

    if (hamlet_tables_load() != 0)
        return die("the tables did not load");
    for (i = 0; i < nname; i++) {
        int kind = hamlet_tab_node_id(name[i]);

        if (kind < 0)
            return die("no such kind of node");
        for (y = -40; y < 40; y++) {
            for (x = -40; x < 40; x++) {
                if (hamlet_plate_is_site((uint32_t)seed, kind, x, y))
                    printf("%s %d %d\n", name[i], x, y);
            }
        }
    }
    return 0;
}

static int g_bare;

static void print_event(const hamlet_pevent *e, void *arg)
{
    FILE *out = arg;

    if (!g_bare) {
        hamlet_plate_event_row(e, out);
        return;
    }
    fprintf(out, "%lld\t%lld\t%d\t%d\t%d\t", e->seq, e->tick, e->verb, e->who,
            e->job);
    if (e->node)
        fprintf(out, "%d,%d,%d", e->nx, e->ny, e->nz);
    else
        putc('-', out);
    fprintf(out, "\t%d\t%ld\t%lld\t%d\t%d\t%d\t%d\n", e->thing, e->count,
            e->ml, e->owner, e->x, e->y, e->z);
}

/* The scenario, to the tick its node comes up again. bare is 1 for
 * the events with every name left out, and 2 for those up to the
 * first choice to wait only: the day a node comes up is a draw named
 * by its kind, so it is not the same day under other names. */
static int mode_scenario(int bare)
{
    const hamlet_tab_time *tm;
    hamlet_plate p;
    plate_ledger ledger;
    const hamlet_node_kind *k;
    long long i, limit, wood;
    long long sum[HAMLET_DEFS_MAX];
    int done = 0;

    if (board_scenario(&p, 1) != 0)
        return die("the board could not be laid");
    tm = hamlet_tab_time_get();
    k = board_kind(0);
    g_bare = bare != 0;
    if (!g_bare)
        hamlet_plate_event_header(stdout);
    hamlet_plate_watching(&p, print_event, stdout);
    plate_ledger_begin(&ledger, &p);
    wood = 2 * k->piece_ml;
    /* A wait runs from half the kind's to three halves of it. */
    limit = ((long long)k->wait * 3 / 2 + 2) * tm->ticks_per_day;
    for (i = 0; i < limit && !done; i++) {
        const hamlet_pevent *ev;
        int n, j;

        if (hamlet_plate_tick(&p) != 0)
            return die("the scenario's plate stopped");
        if (plate_ledger_step(&ledger, &p) != 0)
            return die("the scenario's books do not balance");
        if (hamlet_plate_sound(&p, i < 1000, stderr) != 0)
            return die("the scenario's plate is unsound");
        hamlet_plate_matter(&p, sum);
        {
            /* The two pieces are conserved as node + things + root
             * fill (H4a: roots are wood in the ground). */
            long long fill[HAMLET_DEFS_MAX];

            memset(fill, 0, sizeof fill);
            plate_ledger_fills(&p, fill);
            if (sum[k->material] + fill[k->material] != wood)
                return die("the scenario's matter is not two pieces");
        }
        n = hamlet_plate_events(&p, &ev);
        for (j = 0; j < n; j++) {
            done |= ev[j].verb == HAMLET_PEV_SPROUT;
            done |= bare == 2 && ev[j].verb == HAMLET_PEV_IDLE;
        }
    }
    hamlet_plate_close(&p);
    return done ? 0 : die("no node came up within the kind's wait");
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "laws") == 0 && argc == 6)
        return mode_laws(atoi(argv[2]), atoi(argv[3]), atoll(argv[4]),
                         atol(argv[5]));
    if (strcmp(mode, "watch") == 0 && argc == 7)
        return mode_watch(atoi(argv[2]), atoi(argv[3]), atoll(argv[4]),
                          atol(argv[5]), atol(argv[6]));
    if (strcmp(mode, "found") == 0 && argc == 4)
        return mode_found(atoi(argv[2]), atoi(argv[3]));
    if (strcmp(mode, "untouched") == 0 && argc == 4)
        return mode_untouched(atoi(argv[2]), atoll(argv[3]));
    if (strcmp(mode, "sites") == 0 && argc == 4)
        return mode_sites(atoi(argv[2]), atoi(argv[3]));
    if (strcmp(mode, "sites-dump") == 0 && argc >= 4)
        return mode_sites_dump(atoi(argv[2]), argc - 3, argv + 3);
    if (strcmp(mode, "scenario") == 0 && argc == 2)
        return mode_scenario(0);
    if (strcmp(mode, "scenario") == 0 && argc == 3 &&
        strcmp(argv[2], "bare") == 0)
        return mode_scenario(2);
    return die("usage: plate laws A B DAYS EVERY | watch A B DAYS EVERY MAPS "
               "| found|sites A B | untouched SEED DAYS | "
               "sites-dump SEED NAME... | scenario [bare]");
}
