/*
 * test/plate_board.c -- request E1-01: the plate's laws on boards
 * laid by hand. Compiled by test.sh; not part of any binary. The laws
 * over whole runs are test/plate.c's.
 *
 * Usage: plate_board MODE
 *   work    criterion 9: a job in one go and the same job broken off
 *           and taken up again deliver the same work; half the rate
 *           takes twice as long; a piece worked half by one and half
 *           by another comes free after exactly its work
 *   room    criterion 12: things fit a tile until its room is gone,
 *           and then no body crosses it; a tile with room for one
 *           more body takes one more and no more
 *   mass    criterion 13: a thing weighs its density times its
 *           volume, and a stack is lifted as far as the load allows
 *   walk    design E.4: a walk takes the least ticks that cover its
 *           length, a diagonal step is 1,414 mm, and between ticks
 *           the body is in the tile that holds its point
 *   claim   design G.4: of two that choose one node in one tick the
 *           lower id has it, and the other chooses again
 *   drop    design G.5: a step that fails drops the job and frees
 *           what it reserved; what is left in hand is stored, or put
 *           down
 *   wild    criterion 6: a site comes up on the day its seed says,
 *           whoever stands near
 *   map     the scenario's map at three ticks
 * Every tick of every board is counted over (hamlet_plate_sound) and
 * its ledger held. Prints a line and exits 0, or says what broke and
 * exits 1.
 */

/* Local Headers */
#include "board.h"
#include "hamlet_plate.h"
#include "hamlet_roll.h"
#include "tools/plate_check.h"

/* Standard Headers */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    ASLEEP = HAMLET_PLATE_TICKS_MAX - 1     /* a due nobody reaches */
};

static const char *g_mode = "";

static int fail(const char *fmt, ...)
{
    va_list ap;

    fprintf(stderr, "plate_board %s: ", g_mode);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    return 1;
}

/* A board being run: the plate, its ledger, and the events of each
 * verb counted. */
typedef struct {
    hamlet_plate p;
    plate_ledger ledger;
    long long seen[HAMLET_NPEV];
} board;

static void board_begin(board *b)
{
    memset(b->seen, 0, sizeof b->seen);
    plate_ledger_begin(&b->ledger, &b->p);
}

/* One tick, held to the plate's own rules: every column counted
 * over if deep, and what follows from the things and the creatures
 * either way. 0, or -1 having said why. */
static int step_at(board *b, int deep)
{
    const hamlet_pevent *ev;
    int i, n;

    if (hamlet_plate_tick(&b->p) != 0)
        return -fail("the plate stopped at tick %lld: %s", b->p.tick,
                     hamlet_plate_error_text(hamlet_plate_error(&b->p, NULL)));
    if (hamlet_plate_sound(&b->p, deep, stderr) != 0)
        return -fail("unsound after tick %lld", b->p.tick - 1);
    if (plate_ledger_step(&b->ledger, &b->p) != 0)
        return -fail("the books do not balance after tick %lld",
                     b->p.tick - 1);
    n = hamlet_plate_events(&b->p, &ev);
    for (i = 0; i < n; i++)
        b->seen[ev[i].verb]++;
    return 0;
}

static int step(board *b)
{
    return step_at(b, 1);
}

/* The event of a verb by a creature in the tick just run, or NULL. */
static const hamlet_pevent *event_now(const board *b, int verb, int who)
{
    const hamlet_pevent *ev;
    int i, n = hamlet_plate_events(&b->p, &ev);

    for (i = 0; i < n; i++) {
        if (ev[i].verb == verb && (who == 0 || ev[i].who == who))
            return &ev[i];
    }
    return NULL;
}

/* Runs until a creature's event of a verb, for limit ticks at most.
 * The tick it carries, or -1 (having said why if the plate broke). */
static long long until(board *b, int verb, int who, long long limit)
{
    while (limit-- > 0) {
        if (step(b) != 0)
            return -1;
        if (event_now(b, verb, who) != NULL)
            return b->p.tick - 1;
    }
    return -1;
}

/* The record of the node at a column, or NULL. */
static const hamlet_pnode *node_at(const hamlet_plate *p, int x, int y)
{
    int col = (y - p->ground.y0) * p->ground.nx + (x - p->ground.x0);

    return p->node_at[col] < 0 ? NULL : &p->node[p->node_at[col]];
}

/* The work the scenario's node has had put into it since it was
 * laid: what is banked, and a piece's cost for each piece taken. It
 * is laid two pieces short of spent. */
static long long work_in(const hamlet_plate *p, int x, int y)
{
    const hamlet_pnode *n = node_at(p, x, y);
    const hamlet_node_kind *k;

    if (n == NULL)
        return 0;
    k = hamlet_tab_node(n->kind);
    return n->banked +
           (n->taken - (k->amount - 2 * k->piece_ml)) / k->piece_ml *
               k->work_units;
}

static long long ceil_div(long long a, long long b)
{
    return (a + b - 1) / b;
}

/* Puts a creature of a board where the test wants it, at a tile's
 * centre. Writing the plate's fields is the tests'. */
static void move_to(hamlet_plate *p, int id, int x, int y)
{
    hamlet_creature *c = &p->creature[id - 1];

    c->x = x;
    c->y = y;
    c->mx = x * 1000 + 500;
    c->my = y * 1000 + 500;
}


/* The scenario's layout, but with a kind that is still taken piece
 * by piece (a bush). Trees are felled as a whole. */
static int board_take_scenario(hamlet_plate *p, uint32_t seed)
{
    const hamlet_node_kind *k = board_kind(1);

    if (board_new(p, seed, 8, 5) != 0)
        return -1;
    if (k == NULL || hamlet_board_stock(p, 0, 2, 1, 1) != 0 ||
        hamlet_board_node(p, 6, 2, k->name, 2 * k->piece_ml) != 0 ||
        hamlet_board_creature(p, 2, 2) != 1) {
        hamlet_plate_close(p);
        return -1;
    }
    return 0;
}

/* Criterion 9 */
static int mode_work(void)
{
    const hamlet_node_kind *k;
    const hamlet_verb *take, *lift;
    board b;
    long long walk, per, strokes, fell_strokes, at, t_one, t_half, t_two, job_two;
    long long lift_one, lift_half;
    int s;

    /* (a) In one go. The founder walks 3,000 mm, then fells the tree
     * in one job: both pieces' work, then the fall. */
    if (board_scenario(&b.p, 1) != 0)
        return fail("the board could not be laid");
    board_begin(&b);
    k = board_kind(0);
    take = hamlet_tab_verb(HAMLET_DO_TAKE);
    lift = hamlet_tab_verb(HAMLET_DO_LIFT);
    (void)lift;
    s = take->stroke_ticks;
    walk = ceil_div(3000, b.p.speed);
    per = (long long)HAMLET_RATE_PLAIN * s;
    strokes = ceil_div(k->work_units, per);
    fell_strokes = ceil_div(2 * k->work_units, per);
    if (s < 3 || strokes < 8 || strokes % 2 != 0)
        return fail("the tables' strokes are too few or too short for "
                    "this check");
    for (at = 0; ; at++) {
        long long before = work_in(&b.p, 6, 2);

        if (step(&b) != 0)
            return 1;
        if (event_now(&b, HAMLET_PEV_FELL, 1) != NULL)
            break;
        /* Work is banked at strokes and at no other tick, a stroke's
         * worth at a time (MAKE-4). The last stroke is the fall, and
         * the node is then gone. */
        if (work_in(&b.p, 6, 2) != before &&
            (work_in(&b.p, 6, 2) != before + per || at < walk ||
             (at - walk + 1) % s != 0))
            return fail("work was banked off a stroke at tick %lld", at);
        if (at > walk + fell_strokes * s)
            return fail("no piece came free in one go");
    }
    t_one = at;
    if (t_one != walk + fell_strokes * s - 1)
        return fail("in one go the piece came at tick %lld, not %lld", t_one,
                    walk + fell_strokes * s - 1);
    if (node_at(&b.p, 6, 2) == NULL || node_at(&b.p, 6, 2)->standing != 0)
        return fail("in one go the tree was not spent");
    /* The lift that follows, for (b). */
    /* A fell now leaves a trunk; a later chop yields the log that is
     * lifted. Wait long enough for that chop. */
    lift_one = until(&b, HAMLET_PEV_LIFT, 1, 10000);
    if (lift_one < 0)
        return fail("the piece was not lifted");
    lift_one -= t_one;
    hamlet_plate_close(&b.p);

    /* (a) Broken off two ticks into the fourth stroke, and taken up
     * again. Work up to the last stroke stays (TIME-8). */
    if (board_scenario(&b.p, 1) != 0)
        return fail("the board could not be laid");
    board_begin(&b);
    while (b.p.tick < walk + 3 * s + 2) {
        if (step(&b) != 0)
            return 1;
    }
    if (work_in(&b.p, 6, 2) != 3 * per)
        return fail("three strokes banked %lld", work_in(&b.p, 6, 2));
    if (hamlet_plate_break(&b.p, 1) != 0)
        return fail("the break was refused");
    if (b.p.creature[0].job != HAMLET_JOB_NONE ||
        b.p.creature[0].act != HAMLET_ACT_NONE ||
        node_at(&b.p, 6, 2) == NULL || node_at(&b.p, 6, 2)->reserved != 0 ||
        work_in(&b.p, 6, 2) != 3 * per ||
        hamlet_plate_sound(&b.p, 1, stderr) != 0)
        return fail("broken off, the job, the node or its work is not as "
                    "TIME-8 leaves them");
    at = b.p.tick;
    if (step(&b) != 0)
        return 1;
    if (event_now(&b, HAMLET_PEV_JOB, 1) == NULL)
        return fail("it did not choose again at the next tick");
    t_half = until(&b, HAMLET_PEV_FELL, 1, fell_strokes * s + 10);
    if (t_half != at + (fell_strokes - 3) * s - 1)
        return fail("taken up again the piece came at tick %lld, not %lld",
                    t_half, at + (fell_strokes - 3) * s - 1);
    if (node_at(&b.p, 6, 2) == NULL || node_at(&b.p, 6, 2)->standing != 0)
        return fail("broken off and taken up, the tree was not spent");
    hamlet_plate_close(&b.p);

    /* (b) At half the rate the same act takes exactly twice as long:
     * the felling and the lifting. */
    if (board_scenario(&b.p, 1) != 0)
        return fail("the board could not be laid");
    board_begin(&b);
    b.p.creature[0].rate = HAMLET_RATE_PLAIN / 2;
    t_half = until(&b, HAMLET_PEV_FELL, 1, walk + 2 * fell_strokes * s + 10);
    if (t_half - walk + 1 != 2 * (t_one - walk + 1))
        return fail("at half the rate the taking took %lld ticks to the "
                    "plain rate's %lld", t_half - walk + 1, t_one - walk + 1);
    lift_half = until(&b, HAMLET_PEV_LIFT, 1, 20000);
    /* The span from fell to lift includes a chop whose work scales
     * with rate, and any walk that does not. It must still take
     * longer at half the rate. */
    if (lift_half < 0 || lift_half - t_half <= lift_one)
        return fail("at half the rate the chop and lift took %lld ticks to "
                    "the plain rate's %lld", lift_half - t_half, lift_one);
    hamlet_plate_close(&b.p);

    /* (c) Half by one and half by another. Two stand beside a tree of
     * one log; the lower id has it, and is broken off and put to
     * sleep when half the strokes are in. The other then finds the
     * node free, and the fall comes after exactly the other half. */
    if (board_new(&b.p, 1, 9, 5) != 0 ||
        hamlet_board_stock(&b.p, 0, 2, 1, 1) != 0 ||
        hamlet_board_node(&b.p, 6, 2, k->name, k->piece_ml) != 0 ||
        hamlet_board_creature(&b.p, 5, 2) != 1 ||
        hamlet_board_creature(&b.p, 7, 2) != 2)
        return fail("the board could not be laid");
    board_begin(&b);
    while (b.p.tick < strokes / 2 * s) {
        if (step(&b) != 0)
            return 1;
        if (event_now(&b, HAMLET_PEV_JOB, 2) != NULL)
            return fail("the higher id had the node");
    }
    if (node_at(&b.p, 6, 2) == NULL ||
        node_at(&b.p, 6, 2)->banked != strokes / 2 * per)
        return fail("half the strokes did not bank half the work");
    hamlet_plate_break(&b.p, 1);
    b.p.creature[0].due = ASLEEP;
    job_two = until(&b, HAMLET_PEV_JOB, 2, 4 * s + 40);
    if (job_two < 0)
        return fail("the other did not take the node up");
    t_two = until(&b, HAMLET_PEV_FELL, 2, strokes * s);
    if (t_two - job_two + 1 != strokes / 2 * s)
        return fail("the other half took %lld ticks, not %lld",
                    t_two - job_two + 1, strokes / 2 * s);
    if (b.seen[HAMLET_PEV_FELL] != 1 || b.seen[HAMLET_PEV_SPENT] != 1)
        return fail("the node gave %lld falls", b.seen[HAMLET_PEV_FELL]);
    hamlet_plate_close(&b.p);

    printf("work: one go at tick %lld; %lld strokes of %lld units; a lift "
           "of %lld ticks\n", t_one, fell_strokes, per, lift_one);
    return 0;
}

/* Criterion 12 */
static int mode_room(void)
{
    const hamlet_form *piece;
    const hamlet_node_kind *k, *block;
    board b;
    long long room, fitted = 0, most_with_body, at;
    int i, t_blocked = 0;

    k = NULL;
    /* Things are added to one tile until no more fit. */
    if (board_new(&b.p, 1, 7, 1) != 0)
        return fail("the board could not be laid");
    board_begin(&b);
    piece = board_piece(0);
    room = hamlet_plate_room(&b.p, 3, 0);
    most_with_body = (HAMLET_ML_PER_TILE - b.p.body_ml) / piece->ml;
    while (hamlet_board_thing(&b.p, 3, 0, piece->name, 1) > 0) {
        fitted++;
        /* A body may stand there while what lies there leaves it
         * room, and no longer (WORLD-7). */
        if (hamlet_plate_standable(&b.p, 3, 0) != (fitted <= most_with_body))
            return fail("with %lld lying, a body %s stand there", fitted,
                        fitted <= most_with_body ? "may not" : "may");
        if (fitted > 1000)
            return fail("the tile never filled");
    }
    if (fitted * piece->ml != room || hamlet_plate_room(&b.p, 3, 0) != 0)
        return fail("%lld fitted, of %ld ml each, in a room of %lld", fitted,
                    piece->ml, room);
    /* And then no body crosses it: the two sides do not connect. */
    if (hamlet_plate_reach(&b.p, 1, 0) == 0 ||
        hamlet_plate_reach(&b.p, 5, 0) == 0 ||
        hamlet_plate_reach(&b.p, 1, 0) == hamlet_plate_reach(&b.p, 5, 0) ||
        hamlet_plate_reach(&b.p, 3, 0) != 0)
        return fail("a full tile can be crossed");
    if (hamlet_plate_sound(&b.p, 1, stderr) != 0)
        return fail("the filled board is unsound");
    hamlet_plate_close(&b.p);

    /* A tile with room for one more body. A way one tile wide runs
     * through it, between two blocks; a sleeper stands in it. Two
     * workers go through to a node each, the second a tick behind
     * the first: it waits at the tile's edge until the first is out.
     * At no tick does the tile hold more than its room. */
    k = board_kind(0);
    block = board_block();
    if (block == NULL || board_new(&b.p, 1, 10, 3) != 0 ||
        hamlet_board_stock(&b.p, 0, 1, 1, 1) != 0 ||
        hamlet_board_node(&b.p, 4, 0, block->name, block->amount) != 0 ||
        hamlet_board_node(&b.p, 4, 2, block->name, block->amount) != 0 ||
        hamlet_board_node(&b.p, 8, 0, k->name, k->amount) != 0 ||
        hamlet_board_node(&b.p, 8, 2, k->name, k->amount) != 0 ||
        hamlet_board_creature(&b.p, 2, 1) != 1 ||
        hamlet_board_creature(&b.p, 2, 1) != 2 ||
        hamlet_board_creature(&b.p, 4, 1) != 3)
        return fail("the board could not be laid");
    b.p.creature[2].due = ASLEEP;
    board_begin(&b);
    for (at = 0; at < 3000; at++) {
        if (step(&b) != 0)
            return 1;
        if (hamlet_plate_room(&b.p, 4, 1) < 0)
            return fail("the tile held more than its room after tick %lld",
                        at);
        for (i = 0; i < 2; i++)
            t_blocked += b.p.creature[i].blocked > 0;
    }
    if (t_blocked == 0)
        return fail("nobody ever waited at the tile's edge, so the check "
                    "saw nothing");
    if (b.seen[HAMLET_PEV_PUT] < 4 || b.seen[HAMLET_PEV_DROP] != 0)
        return fail("the workers did not get through: %lld puts, %lld drops",
                    b.seen[HAMLET_PEV_PUT], b.seen[HAMLET_PEV_DROP]);
    hamlet_plate_close(&b.p);

    printf("room: %lld fitted a tile; a body stands with %lld; %d ticks "
           "waited at an edge\n", fitted, most_with_body, t_blocked);
    return 0;
}

/* Criterion 13 */
static int mode_mass(void)
{
    const hamlet_node_kind *bush = board_kind(1), *tree = board_kind(0);
    const hamlet_form *bunch, *log;
    board b;
    const hamlet_pevent *e;
    long long each, most, n, carry;
    long big;

    if (bush == NULL || tree == NULL)
        return fail("the tables lack a kind that bears or one that does not");
    bunch = hamlet_tab_form(bush->piece);
    log = hamlet_tab_form(tree->piece);

    /* A thing weighs its material's density times its volume,
     * exactly: the pieces freed from one node, in milligrams. */
    if (board_new(&b.p, 1, 8, 3) != 0 ||
        hamlet_board_stock(&b.p, 0, 1, 1, 1) != 0 ||
        hamlet_board_node(&b.p, 5, 1, bush->name, bush->amount) != 0 ||
        hamlet_board_creature(&b.p, 4, 1) != 1)
        return fail("the board could not be laid");
    board_begin(&b);
    carry = b.p.carry_mg;
    each = (long long)hamlet_defs_material_density(bush->material) * bunch->ml;
    for (n = 1; n < bush->pieces; n++) {
        if (until(&b, HAMLET_PEV_TAKE, 1, 10000) < 0)
            return fail("piece %lld did not come free", n);
        if (b.p.creature[0].freed_mg != n * each)
            return fail("%lld pieces weigh %lld mg, not %lld", n,
                        b.p.creature[0].freed_mg, n * each);
    }
    /* All of them are within the load, and are lifted in one act. */
    if (until(&b, HAMLET_PEV_LIFT, 1, 10000) < 0)
        return fail("the pieces were not lifted");
    e = event_now(&b, HAMLET_PEV_LIFT, 1);
    if (bush->pieces * each > b.p.carry_mg || e->count != bush->pieces ||
        e->ml != bush->pieces * bunch->ml)
        return fail("%ld were lifted of %ld", e->count, bush->pieces);
    hamlet_plate_close(&b.p);

    /* A stack one piece over the limit is not lifted whole: as many
     * as the load allows, and the rest lies. */
    each = (long long)hamlet_defs_material_density(tree->material) * log->ml;
    most = carry / each;
    if (most < 1 || most > 100)
        return fail("the tables' load takes no piece, or too many for this "
                    "check");
    if (board_new(&b.p, 1, 8, 3) != 0 ||
        hamlet_board_stock(&b.p, 0, 1, 1, 1) != 0 ||
        hamlet_board_thing(&b.p, 5, 1, log->name, (long)most + 1) < 0 ||
        hamlet_board_creature(&b.p, 2, 1) != 1)
        return fail("the board could not be laid");
    board_begin(&b);
    if (until(&b, HAMLET_PEV_LIFT, 1, 1000) < 0)
        return fail("the stack was not lifted");
    e = event_now(&b, HAMLET_PEV_LIFT, 1);
    if (e->count != most)
        return fail("%ld were lifted where the load allows %lld", e->count,
                    most);
    if (until(&b, HAMLET_PEV_LIFT, 1, 1000) < 0)
        return fail("the rest was not lifted");
    e = event_now(&b, HAMLET_PEV_LIFT, 1);
    if (e->count != 1)
        return fail("%ld were lifted of the one that was left", e->count);
    hamlet_plate_close(&b.p);

    /* The same with a stack of small things. */
    each = (long long)hamlet_defs_material_density(bush->material) * bunch->ml;
    big = (long)(carry / each) + 7;
    if (big * bunch->ml > HAMLET_ML_PER_TILE / 2)
        return fail("the tables' small pieces do not fit this check");
    if (board_new(&b.p, 1, 8, 3) != 0 ||
        hamlet_board_stock(&b.p, 0, 1, 1, 1) != 0 ||
        hamlet_board_thing(&b.p, 5, 1, bunch->name, big) < 0 ||
        hamlet_board_creature(&b.p, 2, 1) != 1)
        return fail("the board could not be laid");
    board_begin(&b);
    if (until(&b, HAMLET_PEV_LIFT, 1, 1000) < 0)
        return fail("the stack was not lifted");
    e = event_now(&b, HAMLET_PEV_LIFT, 1);
    {
        long want = big - 7;
        int occ = hamlet_tab_occupancy(bush->piece);
        long cell;

        if (occ < 1)
            occ = 1;
        cell = (long)(HAMLET_STOCK_UNITS / occ);
        /* A lift is also capped by one stockpile cell's occupancy. */
        if (want > cell)
            want = cell;
        if (e->count != want || e->count * each > carry)
            return fail("%ld small things were lifted of %ld", e->count, big);
        if (want == big - 7 && (e->count + 1) * each <= carry)
            return fail("%ld small things were lifted of %ld", e->count, big);
    }
    hamlet_plate_close(&b.p);

    printf("mass: a piece of %lld mg; %lld to a load; a lift also fits "
           "a stockpile cell\n",
           (long long)hamlet_defs_material_density(tree->material) * log->ml,
           most);
    return 0;
}

/* Design E.4 (TIME-9) */
static int mode_walk(void)
{
    const hamlet_node_kind *k = board_kind(0);
    const hamlet_creature *c;
    board b;
    long long ticks, at;
    int was;

    /* Three diagonal steps to the tile beside a node. */
    if (board_new(&b.p, 1, 8, 8) != 0 ||
        hamlet_board_stock(&b.p, 0, 7, 1, 1) != 0 ||
        hamlet_board_node(&b.p, 5, 5, k->name, k->amount) != 0 ||
        hamlet_board_creature(&b.p, 1, 1) != 1)
        return fail("the board could not be laid");
    board_begin(&b);
    c = &b.p.creature[0];
    was = c->mx;
    if (step(&b) != 0)
        return 1;
    if (c->act != HAMLET_ACT_WALK || c->nroute != 4 ||
        c->route_mm != 3 * HAMLET_STEP_DIAGONAL)
        return fail("the way to the node is %lld mm in %d tiles, not three "
                    "diagonal steps", c->route_mm, c->nroute);
    ticks = ceil_div(c->route_mm, b.p.speed);
    for (at = 1; at < ticks; at++) {
        /* On the way it moves each tick, along the diagonal, and is
         * in the tile that holds its point (WORLD-2). */
        if (c->mx != c->my || c->mx <= was || c->x != c->mx / 1000 ||
            c->y != c->my / 1000 || c->act != HAMLET_ACT_WALK)
            return fail("at tick %lld the body is at %d, %d in tile %d, %d",
                        at, c->mx, c->my, c->x, c->y);
        was = c->mx;
        if (step(&b) != 0)
            return 1;
    }
    /* The walk took the least ticks that cover it; the next step
     * begins the tick after. */
    if (c->act != HAMLET_ACT_NONE || c->x != 4 || c->y != 4 ||
        c->mx != 4500 || c->my != 4500 || c->due != ticks)
        return fail("after %lld ticks the body is at %d, %d and due at %lld",
                    ticks, c->mx, c->my, c->due);
    if (step(&b) != 0)
        return 1;
    if (c->act != HAMLET_ACT_WORK || c->act_begin != ticks)
        return fail("the work did not begin the tick after the walk");
    hamlet_plate_close(&b.p);
    printf("walk: three diagonal steps, %d mm, in %lld ticks\n",
           3 * HAMLET_STEP_DIAGONAL, ticks);
    return 0;
}

/* Design G.4 */
static int mode_claim(void)
{
    const hamlet_node_kind *k = board_kind(0);
    board b;

    /* Two beside one node. */
    if (board_new(&b.p, 1, 9, 3) != 0 ||
        hamlet_board_stock(&b.p, 0, 1, 1, 1) != 0 ||
        hamlet_board_node(&b.p, 4, 0, k->name, k->amount) != 0 ||
        hamlet_board_creature(&b.p, 3, 1) != 1 ||
        hamlet_board_creature(&b.p, 5, 1) != 2)
        return fail("the board could not be laid");
    board_begin(&b);
    if (step(&b) != 0)
        return 1;
    if (event_now(&b, HAMLET_PEV_JOB, 1) == NULL ||
        event_now(&b, 0, 2) != NULL || b.p.nnow != 1 ||
        b.p.creature[1].job != HAMLET_JOB_NONE || b.p.creature[1].due != 1)
        return fail("of two that chose one node, the lower id did not have "
                    "it alone");
    if (step(&b) != 0)
        return 1;
    if (event_now(&b, HAMLET_PEV_IDLE, 2) == NULL &&
        event_now(&b, HAMLET_PEV_JOB, 2) == NULL)
        return fail("the other did not choose again at the next tick");
    if ((b.p.creature[1].job == HAMLET_JOB_TAKE ||
         b.p.creature[1].job == HAMLET_JOB_FELL) &&
        b.p.creature[1].job_x == 4 && b.p.creature[1].job_y == 0)
        return fail("the other took the node the lower id already has");
    hamlet_plate_close(&b.p);

    /* With a second node farther off, the other takes that one up a
     * tick later. */
    if (board_new(&b.p, 1, 9, 3) != 0 ||
        hamlet_board_stock(&b.p, 0, 1, 1, 1) != 0 ||
        hamlet_board_node(&b.p, 4, 0, k->name, k->amount) != 0 ||
        hamlet_board_node(&b.p, 8, 0, k->name, k->amount) != 0 ||
        hamlet_board_creature(&b.p, 3, 1) != 1 ||
        hamlet_board_creature(&b.p, 5, 1) != 2)
        return fail("the board could not be laid");
    board_begin(&b);
    if (step(&b) != 0 || step(&b) != 0)
        return 1;
    if (event_now(&b, HAMLET_PEV_JOB, 2) == NULL ||
        b.p.creature[1].job_x != 8 || b.p.creature[0].job_x != 4)
        return fail("the other did not take the second node at the next "
                    "tick");
    hamlet_plate_close(&b.p);
    printf("claim: the lower id has it; the other chooses again a tick "
           "later\n");
    return 0;
}

/* Design G.5 */
static int mode_drop(void)
{
    const hamlet_node_kind *k = board_kind(1), *block = board_block();
    const hamlet_form *piece = board_piece(1);
    const hamlet_verb *wait = hamlet_tab_verb(HAMLET_DO_WAIT);
    const hamlet_verb *take;
    const hamlet_pevent *e;
    board b;
    long long at, still_from = -1, t_drop, t_job, t_take, t_lift, t_put;
    long long fill;
    int was_x = 0;

    if (k == NULL || block == NULL || wait == NULL)
        return fail("the tables lack what this check lays");
    take = hamlet_tab_verb(HAMLET_DO_TAKE);

    /* (1) A walk that is blocked. A way one tile wide, a sleeper in
     * it; a second sleeper is set down there once the worker is on
     * its way. The worker waits at the tile's edge for as long as a
     * creature with nothing to do waits, then gives the job up; the
     * node is free again, and nothing is reserved. When the way is
     * clear it takes the node up again, from where it stopped. */
    if (board_new(&b.p, 1, 9, 3) != 0 ||
        hamlet_board_stock(&b.p, 0, 1, 1, 1) != 0 ||
        hamlet_board_node(&b.p, 4, 0, block->name, block->amount) != 0 ||
        hamlet_board_node(&b.p, 4, 2, block->name, block->amount) != 0 ||
        hamlet_board_node(&b.p, 8, 1, k->name, k->amount) != 0 ||
        hamlet_board_creature(&b.p, 1, 1) != 1 ||
        hamlet_board_creature(&b.p, 4, 1) != 2 ||
        hamlet_board_creature(&b.p, 6, 0) != 3)
        return fail("the board could not be laid");
    b.p.creature[1].due = ASLEEP;
    b.p.creature[2].due = ASLEEP;
    board_begin(&b);
    t_drop = -1;
    for (at = 0; at < 200 && t_drop < 0; at++) {
        if (at == 2)
            move_to(&b.p, 3, 4, 1);
        was_x = b.p.creature[0].mx;
        if (step(&b) != 0)
            return 1;
        if (b.p.creature[0].act == HAMLET_ACT_WALK &&
            b.p.creature[0].mx == was_x && still_from < 0)
            still_from = at;
        if (event_now(&b, HAMLET_PEV_DROP, 1) != NULL)
            t_drop = at;
    }
    if (still_from < 0 || t_drop != still_from + wait->time_ticks - 1)
        return fail("blocked from tick %lld, the job was dropped at %lld, "
                    "not %lld", still_from, t_drop,
                    still_from + wait->time_ticks - 1);
    e = event_now(&b, HAMLET_PEV_DROP, 1);
    if (e->job != HAMLET_JOB_TAKE || b.p.creature[0].job != HAMLET_JOB_NONE ||
        node_at(&b.p, 8, 1) != NULL || b.p.creature[0].x != 3 ||
        b.p.creature[0].mx % 1000 == 500)
        return fail("after the drop the job, the node or the place is not "
                    "as design G.5 leaves them");
    if (step(&b) != 0)
        return 1;
    if (event_now(&b, HAMLET_PEV_IDLE, 1) == NULL)
        return fail("with the way shut it did not wait");
    while (b.p.tick < 60) {
        if (step(&b) != 0)
            return 1;
    }
    move_to(&b.p, 2, 5, 0);
    move_to(&b.p, 3, 5, 2);
    t_job = until(&b, HAMLET_PEV_JOB, 1, 2 * wait->time_ticks);
    if (t_job < 0)
        return fail("with the way clear it did not take the node up");
    /* It walks from where it stopped, not from a centre, and the
     * walk takes the ticks its length needs (TIME-9). */
    was_x = b.p.creature[0].mx;
    at = ceil_div(b.p.creature[0].route_mm, b.p.speed);
    if (b.p.creature[0].route_mm % 1000 == 0)
        return fail("the walk did not begin where it stopped");
    t_take = until(&b, HAMLET_PEV_TAKE, 1, 100000);
    if (t_take != t_job + at +
                  ceil_div(k->work_units, (long long)HAMLET_RATE_PLAIN *
                                              take->stroke_ticks) *
                      take->stroke_ticks - 1)
        return fail("the piece came at tick %lld after a job at %lld and a "
                    "walk of %lld ticks", t_take, t_job, at);
    if (b.seen[HAMLET_PEV_DROP] != 1)
        return fail("%lld jobs were dropped", b.seen[HAMLET_PEV_DROP]);
    hamlet_plate_close(&b.p);

    /* (2) A haul whose way to the stockpile is taken up. The one
     * tile beside the stockpile is filled by two sleepers after the
     * lift is chosen: the walk there cannot begin, the job is
     * dropped, and the hauler waits with the thing in its hands.
     * When they are gone it is put in the stockpile. */
    if (board_new(&b.p, 1, 9, 1) != 0 ||
        hamlet_board_stock(&b.p, 0, 0, 1, 1) != 0 ||
        hamlet_board_thing(&b.p, 6, 0, piece->name, 1) < 0 ||
        hamlet_board_creature(&b.p, 4, 0) != 1 ||
        hamlet_board_creature(&b.p, 8, 0) != 2 ||
        hamlet_board_creature(&b.p, 8, 0) != 3)
        return fail("the board could not be laid");
    b.p.creature[1].due = ASLEEP;
    b.p.creature[2].due = ASLEEP;
    board_begin(&b);
    if (step(&b) != 0)
        return 1;
    if (event_now(&b, HAMLET_PEV_JOB, 1) == NULL ||
        b.p.creature[0].job != HAMLET_JOB_HAUL)
        return fail("it did not take the haul up");
    move_to(&b.p, 2, 1, 0);
    move_to(&b.p, 3, 1, 0);
    t_lift = until(&b, HAMLET_PEV_LIFT, 1, 100);
    if (t_lift < 0 || step(&b) != 0)
        return fail("the thing was not lifted");
    e = event_now(&b, HAMLET_PEV_DROP, 1);
    if (e == NULL || e->job != HAMLET_JOB_HAUL || b.p.creature[0].holds == 0 ||
        b.p.stock_reserved[0] != 0)
        return fail("with no way to the stockpile the haul was not dropped "
                    "at the next tick, or its room was not freed");
    if (step(&b) != 0)
        return 1;
    if (event_now(&b, HAMLET_PEV_IDLE, 1) == NULL ||
        b.p.creature[0].holds == 0)
        return fail("it did not wait with the thing in hand");
    while (b.p.tick < 40) {
        if (step(&b) != 0)
            return 1;
        if (b.p.nnow != 0)
            return fail("something happened while the way was shut");
    }
    move_to(&b.p, 2, 8, 0);
    move_to(&b.p, 3, 8, 0);
    t_job = until(&b, HAMLET_PEV_JOB, 1, 2 * wait->time_ticks);
    if (t_job < 0 || b.p.creature[0].job != HAMLET_JOB_STOCK)
        return fail("with the way clear it did not take it to the stockpile");
    t_put = until(&b, HAMLET_PEV_PUT, 1, 200);
    e = event_now(&b, HAMLET_PEV_PUT, 1);
    if (t_put < 0 || e->owner != 1 || e->x != 0 || e->count != 1 ||
        b.p.creature[0].holds != 0)
        return fail("the thing did not reach the stockpile");
    hamlet_plate_close(&b.p);

    /* (3) No stockpile: what is in hand is put down where it stands,
     * and is nobody's. */
    if (board_new(&b.p, 1, 5, 1) != 0 ||
        hamlet_board_creature(&b.p, 2, 0) != 1 ||
        hamlet_board_give(&b.p, 1, piece->name, 1) < 0)
        return fail("the board could not be laid");
    board_begin(&b);
    t_put = until(&b, HAMLET_PEV_PUT, 1, 100);
    e = event_now(&b, HAMLET_PEV_PUT, 1);
    if (t_put < 0 || e->owner != 0 || e->x != 2 ||
        b.seen[HAMLET_PEV_JOB] != 1)
        return fail("with no stockpile the thing was not put down underfoot");
    if (step(&b) != 0)
        return 1;
    if (event_now(&b, HAMLET_PEV_IDLE, 1) == NULL)
        return fail("with no stockpile it did not then wait");
    hamlet_plate_close(&b.p);

    /* (4) No room underfoot either: it carries the thing to the
     * nearest tile with room, the lower address of two. */
    if (board_new(&b.p, 1, 5, 1) != 0 ||
        hamlet_board_creature(&b.p, 2, 0) != 1)
        return fail("the board could not be laid");
    fill = (HAMLET_ML_PER_TILE - b.p.body_ml) / piece->ml;
    if (hamlet_board_thing(&b.p, 2, 0, piece->name, (long)fill) < 0 ||
        hamlet_board_give(&b.p, 1, piece->name, 1) < 0 ||
        hamlet_plate_room(&b.p, 2, 0) >= piece->ml)
        return fail("the board could not be laid");
    board_begin(&b);
    t_put = until(&b, HAMLET_PEV_PUT, 1, 100);
    e = event_now(&b, HAMLET_PEV_PUT, 1);
    if (t_put < 0 || e->owner != 0 || e->x != 1)
        return fail("with no room underfoot the thing was not put in the "
                    "nearest tile with room");
    hamlet_plate_close(&b.p);

    /* (5) A piece with nowhere to lie. While the worker is at a node
     * its tile is filled; at the stroke that owes the piece the step
     * stops, the work still banked, and the job is dropped. The
     * worker clears the tile, and when it takes the node up again
     * the piece comes at its first stroke: what is owed is not
     * worked for twice. */
    {
        int occ = hamlet_tab_occupancy(k->piece);
        int cells, work_x, node_x;

        /* The world tile is filled by volume, but the stockpile is
         * measured in occupancy units: it must be wide enough to take
         * every item so the worker can clear the tile. */
        if (occ < 1)
            occ = 1;
        cells = (int)((fill * (long long)occ + HAMLET_STOCK_UNITS - 1) /
                      HAMLET_STOCK_UNITS);
        if (cells < 1)
            cells = 1;
        work_x = cells + 5;
        node_x = work_x + 1;
        if (board_new(&b.p, 1, node_x + 3, 3) != 0 ||
            hamlet_board_stock(&b.p, 0, 1, cells, 1) != 0 ||
            hamlet_board_node(&b.p, node_x, 1, k->name, k->amount) != 0 ||
            hamlet_board_creature(&b.p, work_x, 1) != 1)
            return fail("the board could not be laid");
        board_begin(&b);
        /* Mid-way through the first stroke, while the piece is not yet
         * owed: a bush is quicker than a tree, so this is a few ticks,
         * not a hundred. */
        while (b.p.tick < 2) {
            if (step(&b) != 0)
                return 1;
        }
        if (hamlet_board_thing(&b.p, work_x, 1, piece->name, (long)fill) < 0)
            return fail("the worker's tile could not be filled");
        /* What a hand lays is on no event: the books begin again. */
        plate_ledger_begin(&b.ledger, &b.p);
        t_drop = until(&b, HAMLET_PEV_DROP, 1, k->work_units);
        if (t_drop != ceil_div(k->work_units, (long long)HAMLET_RATE_PLAIN *
                                                  take->stroke_ticks) *
                          take->stroke_ticks - 1)
            return fail("the job was dropped at tick %lld", t_drop);
        if (b.seen[HAMLET_PEV_TAKE] != 0 ||
            node_at(&b.p, node_x, 1) == NULL ||
            node_at(&b.p, node_x, 1)->banked != k->work_units ||
            node_at(&b.p, node_x, 1)->reserved != 0)
            return fail("the piece's work is not banked on the node, or the "
                        "node is not free");
        do {
            t_job = until(&b, HAMLET_PEV_JOB, 1, 200);
            if (t_job < 0)
                return fail("the worker stopped choosing");
        } while (b.p.creature[0].job != HAMLET_JOB_TAKE);
        /* A bush's bunches go many to a load: the tile is clear when
         * they take the node up again, which is the law. */
        if (b.p.lying_ml[(1 - b.p.ground.y0) * b.p.ground.nx +
                         (work_x - b.p.ground.x0)] != 0)
            return fail("it took the node up with %lld of %lld things in "
                        "the stockpile",
                        b.seen[HAMLET_PEV_PUT], fill);
        at = ceil_div(b.p.creature[0].route_mm, b.p.speed);
        t_take = until(&b, HAMLET_PEV_TAKE, 1, 1000);
        if (t_take != t_job + at + take->stroke_ticks - 1 ||
            node_at(&b.p, node_x, 1)->banked != 0)
            return fail("the owed piece came at tick %lld after a job at %lld, "
                        "or its work was counted twice", t_take, t_job);
        hamlet_plate_close(&b.p);
    }

    printf("drop: a blocked walk gives up after %d ticks; what is in hand "
           "is put in the stockpile or put down\n", wait->time_ticks);
    return 0;
}

/* Criterion 6: one run of a board in which the worker either stays
 * by the site or is carried far off once the node is felled. What
 * the site holds at the end is written to *out. */
static int wild_run(int far, long long days, hamlet_pnode *out,
                    long long *t_sprout, long long *day_spent)
{
    const hamlet_node_kind *k = board_kind(0);
    const hamlet_form *piece = board_piece(0);
    const hamlet_tab_time *tm = hamlet_tab_time_get();
    board b;
    long long at, limit = days * tm->ticks_per_day;
    int occ = hamlet_tab_occupancy(hamlet_tab_form_id(piece->name));
    long fill;

    if (occ < 1)
        occ = 1;
    fill = (long)(HAMLET_STOCK_UNITS / occ) - 1;
    if (fill < 0)
        fill = 0;

    /* The stockpile has room for the node's one piece and no more,
     * so nothing is worked after it. Room is in occupancy units. */
    if (board_new(&b.p, 1, 40, 5) != 0 ||
        hamlet_board_stock(&b.p, 0, 2, 1, 1) != 0 ||
        hamlet_board_thing(&b.p, 0, 2, piece->name, fill) < 0 ||
        hamlet_board_node(&b.p, 6, 2, k->name, k->piece_ml) != 0 ||
        hamlet_board_creature(&b.p, 2, 2) != 1)
        return fail("the board could not be laid");
    board_begin(&b);
    *t_sprout = -1;
    *day_spent = -1;
    for (at = 0; at < limit; at++) {
        /* A year of ticks: every column is counted over through the
         * work, and then at each tick in 997. */
        if (step_at(&b, at < 1000 || at % 997 == 0) != 0)
            return 1;
        if (event_now(&b, HAMLET_PEV_SPENT, 0) != NULL)
            *day_spent = hamlet_cal_day(at);
        if (event_now(&b, HAMLET_PEV_SPROUT, 0) != NULL)
            *t_sprout = at;
        if (far && event_now(&b, HAMLET_PEV_PUT, 1) != NULL)
            move_to(&b.p, 1, 38, 2);
    }
    if (node_at(&b.p, 6, 2) == NULL || b.seen[HAMLET_PEV_SPENT] != 1 ||
        b.seen[HAMLET_PEV_FELL] != 1)
        return fail("the node was not felled once and left alone");
    *out = *node_at(&b.p, 6, 2);
    hamlet_plate_close(&b.p);
    return 0;
}

static int mode_wild(void)
{
    const hamlet_node_kind *k;
    const hamlet_tab_time *tm;
    hamlet_pnode near, far;
    long long t_near, t_far, spent_near, spent_far, wait, born, grown, age;
    long long days = 360;

    if (hamlet_tables_load() != 0)
        return fail("the tables did not load");
    k = board_kind(0);
    tm = hamlet_tab_time_get();
    if (k == NULL || k->wait <= 0 || k->wait * 3 / 2 >= days)
        return fail("the tables' wait does not fit a year");
    if (wild_run(0, days, &near, &t_near, &spent_near) != 0 ||
        wild_run(1, days, &far, &t_far, &spent_far) != 0)
        return 1;
    /* The day the seed sets: the day the site opened, and a wait of
     * half the kind's to three halves of it, drawn from the seed,
     * that day's first tick and the tile. Worked out here from the
     * words of design F.5, not asked of the plate. */
    wait = k->wait / 2 +
           hamlet_roll_at(1, spent_near * tm->ticks_per_day, 6, 2, 1,
                          HAMLET_WHY_SPROUT, k->name, (uint32_t)k->wait + 1);
    if (wait < 1)
        wait = 1;
    born = spent_near + wait;
    age = days - 1 - born;
    grown = age >= k->grow ? k->amount
                           : age * k->pieces / k->grow * k->piece_ml;
    if (spent_near != spent_far || t_near != t_far ||
        t_near != born * tm->ticks_per_day)
        return fail("the node came up at tick %lld near and %lld far; the "
                    "seed says day %lld", t_near, t_far, born);
    if (!near.standing || near.born != born || near.grown != grown ||
        near.taken != 0 || far.standing != near.standing ||
        far.born != near.born || far.grown != near.grown ||
        far.taken != near.taken || far.banked != near.banked)
        return fail("after a year the site holds a node born day %lld with "
                    "%lld ml near, and born day %lld with %lld ml far; the "
                    "seed and the calendar say day %lld and %lld ml",
                    near.born, near.grown, far.born, far.grown, born, grown);
    printf("wild: felled day %lld, up day %lld, %lld ml after a year, "
           "whoever is near\n", spent_near, born, grown);
    return 0;
}

static int mode_map(void)
{
    board b;

    if (board_scenario(&b.p, 1) != 0)
        return fail("the board could not be laid");
    board_begin(&b);
    hamlet_plate_map(&b.p, 4, 2, 8, 5, stdout);
    while (b.p.tick < 600) {
        if (step(&b) != 0)
            return 1;
        /* Still at the standing tree (the fall is at 488); still
         * at the tree; the node gone and both logs in the stockpile. */
        if (b.p.tick == 250 || b.p.tick == 300 || b.p.tick == 600) {
            putchar('\n');
            hamlet_plate_map(&b.p, 4, 2, 8, 5, stdout);
        }
    }
    hamlet_plate_close(&b.p);
    return 0;
}

int main(int argc, char **argv)
{
    g_mode = argc > 1 ? argv[1] : "";
    if (hamlet_tables_load() != 0)
        return fail("the tables did not load");
    if (strcmp(g_mode, "work") == 0)
        return mode_work();
    if (strcmp(g_mode, "room") == 0)
        return mode_room();
    if (strcmp(g_mode, "mass") == 0)
        return mode_mass();
    if (strcmp(g_mode, "walk") == 0)
        return mode_walk();
    if (strcmp(g_mode, "claim") == 0)
        return mode_claim();
    if (strcmp(g_mode, "drop") == 0)
        return mode_drop();
    if (strcmp(g_mode, "wild") == 0)
        return mode_wild();
    if (strcmp(g_mode, "map") == 0)
        return mode_map();
    return fail("usage: plate_board work|room|mass|walk|claim|drop|wild|map");
}
