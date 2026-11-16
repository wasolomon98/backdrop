/*
 * test/batch_unit.c -- request 05: the batch runner's own laws, on
 * traces and boards made by hand. Compiled by test.sh; not part of
 * any binary. The runner is one file with a main, so it is included
 * here with its main renamed, as test/dump_cli.c takes hamlet.c.
 * Modes, one law each:
 *   lead        when the lead changes hands
 *   percentile  the rule the summary's percentiles follow
 *   stuck       criterion 4: who is stuck, and when it is said
 *   osc         criterion 4: a two-tile shuffle, said once an episode
 *   monitor     the runner's cycle is hamlet_view's cycle, to its end
 *   conserve    a row counts every event and every creature
 *   ends        how a cycle ended, and from which tick a side was gone
 *   collect     what workers write down their pipes, whole or cut short
 *   world       world mode is a plain world
 *   stopped     a world that stops ends its cycle as an error
 *   rows DIR    a rows file read back; one with a column missing; ones
 *               that are not rows files
 */

#define main batch_main
#include "../tools/batch.c"
#undef main

/* Standard Headers */
#include <signal.h>

/* Local Headers */
#include "cage.h"

enum {
    SETUP_FAILED = 90,
    BAD_MODE = 91
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "batch_unit: %s\n", what);
    return code;
}

static void config_default(config *c)
{
    memset(c, 0, sizeof *c);
    c->mode = MODE_DISPLAY;
    c->seed_lo = 1;
    c->seed_hi = 1;
    c->cycles = 1;
    c->ticks = 5000;
    c->jobs = 1;
    c->stuck_k = 100;
    c->osc_m = 8;
    c->want_reports = 1;
    hamlet_tuning_default(&c->tune);
}

static hamlet_scene *village(hamlet_world *w)
{
    int i;

    for (i = 0; i < HAMLET_MAX_SCENES; i++) {
        if (w->scenes[i].used && w->scenes[i].sx == 0 && w->scenes[i].sy == 0)
            return &w->scenes[i];
    }
    return NULL;
}

/* Founder 1 alone on a board of walls, on the one floor tile (2, 2). */
static hamlet_actor *walled_in(hamlet_world *w, const hamlet_tuning *t)
{
    hamlet_scene *s;

    if (hamlet_world_init_tuned(w, 1, t) != 0 || cage_set(w) != 0)
        return NULL;
    s = village(w);
    cage_actor(w, 2)->alive = 0;
    s->tile[2][3] = '#';
    return cage_actor(w, 1);
}

static void sink_clear(sink *s)
{
    free(s->rows);
    free(s->reps);
    memset(s, 0, sizeof *s);
}

/* --------------------------------------------------------------------------- */

static int lead_changes(const int (*pop)[2], int n)
{
    int leader = -1, changes = 0, i;

    for (i = 0; i < n; i++)
        changes += lead_step(&leader, pop[i][0], pop[i][1]);
    return changes;
}

static int mode_lead(void)
{
    /* A tie is nobody's lead and leaves the last leader standing. */
    static const int twice[6][2] = {
        { 1, 1 }, { 2, 1 }, { 2, 2 }, { 2, 3 }, { 3, 3 }, { 4, 3 }
    };
    static const int never[4][2] = { { 1, 1 }, { 2, 1 }, { 1, 1 }, { 2, 1 } };
    static const int once[3][2] = { { 0, 5 }, { 0, 5 }, { 5, 0 } };
    static const int first[3][2] = { { 2, 2 }, { 3, 2 }, { 9, 2 } };
    static const int swing[5][2] = {
        { 1, 0 }, { 0, 1 }, { 1, 0 }, { 0, 1 }, { 1, 0 }
    };
    static const int ties[2][2] = { { 0, 0 }, { 4, 4 } };

    if (lead_changes(twice, 6) != 2)
        return fail(1, "a lead won back through a tie is not two changes");
    if (lead_changes(never, 4) != 0)
        return fail(2, "a lead kept through a tie counted as a change");
    if (lead_changes(once, 3) != 1)
        return fail(3, "one change of lead is not one");
    if (lead_changes(first, 3) != 0)
        return fail(4, "the first lead counted as a change");
    if (lead_changes(swing, 5) != 4)
        return fail(5, "a lead that swings each tick was miscounted");
    if (lead_changes(ties, 2) != 0)
        return fail(6, "ties alone made a lead");
    return 0;
}

static int mode_percentile(void)
{
    long long five[5] = { 5, 1, 4, 2, 3 };
    long long ten[10] = { 10, 9, 8, 7, 6, 5, 4, 3, 2, 1 };
    long long one[1] = { 42 };
    long long two[2] = { 7, 3 };

    /* sorted[n * p / 100], the rule of test/faction_cycle.c's median. */
    if (percentile(five, 5, 50) != 3 || percentile(five, 5, 10) != 1 ||
        percentile(five, 5, 90) != 5)
        return fail(1, "the percentiles of five values are wrong");
    if (percentile(ten, 10, 50) != 6 || percentile(ten, 10, 10) != 2 ||
        percentile(ten, 10, 90) != 10)
        return fail(2, "the percentiles of ten values are wrong");
    if (percentile(one, 1, 10) != 42 || percentile(one, 1, 90) != 42)
        return fail(3, "one value is not its own percentile");
    if (percentile(two, 2, 50) != 7 || percentile(two, 2, 10) != 3)
        return fail(4, "the median of two is not the upper one");
    if (milli(1, 3) != 333 || milli(2, 3) != 667 || milli(1, 2) != 500 ||
        milli(5, 1) != 5000 || milli(0, 9) != 0)
        return fail(5, "a share is not rounded to the nearest thousandth");
    /* Rows are ordered by seed and then by cycle; reports by seed,
     * cycle, tick, detector and id. Nothing is left to the sort's own
     * handling of ties. */
    {
        row a, b;
        report p, q;

        memset(&a, 0, sizeof a);
        memset(&b, 0, sizeof b);
        a.v[C_SEED] = b.v[C_SEED] = 1;
        a.v[C_CYCLE] = 3;
        b.v[C_CYCLE] = 2;
        if (cmp_row(&a, &b) <= 0 || cmp_row(&b, &a) >= 0 || cmp_row(&a, &a) != 0)
            return fail(6, "rows of one seed are not ordered by cycle");
        b.v[C_SEED] = 2;
        if (cmp_row(&a, &b) >= 0)
            return fail(6, "rows are not ordered by seed first");
        memset(&p, 0, sizeof p);
        q = p;
        p.id = 2;
        q.id = 1;
        if (cmp_report(&p, &q) <= 0)
            return fail(6, "reports of one tick are not ordered by id");
        q.det = DET_OSC;
        if (cmp_report(&p, &q) >= 0)
            return fail(6, "reports are not ordered by detector before id");
        p.tick = 9;
        if (cmp_report(&p, &q) <= 0)
            return fail(6, "reports are not ordered by tick before detector");
        q.cycle = 2;
        if (cmp_report(&p, &q) >= 0)
            return fail(6, "reports are not ordered by cycle before tick");
        p.seed = 5;
        if (cmp_report(&p, &q) <= 0)
            return fail(6, "reports are not ordered by seed first");
    }
    /* A run makes a row for each cycle of each seed; a bare world is
     * one row a seed whatever --cycles holds. */
    {
        config c;

        config_default(&c);
        c.seed_lo = 3;
        c.seed_hi = 5;
        c.cycles = 5;
        if (rows_asked(&c) != 15)
            return fail(6, "three seeds of five cycles are not fifteen rows");
        c.mode = MODE_WORLD;
        if (rows_asked(&c) != 3)
            return fail(6, "three bare worlds are not three rows");
        c.mode = MODE_DISPLAY;
        c.seed_lo = 0;
        c.seed_hi = INT_MAX;
        c.cycles = 1000000;
        if (rows_asked(&c) != 2147483648LL * 1000000)
            return fail(6, "a great many rows were miscounted");
    }
    /* A million rows is a run; one more is not. */
    if (over_limit(ROWS_MAX) || !over_limit((long long)ROWS_MAX + 1) ||
        over_limit(1) || ROWS_MAX != 1000000)
        return fail(6, "the limit on rows is not a million, inclusive");
    /* One cycle whose world stopped is enough to fail a run. */
    {
        row three[3];

        memset(three, 0, sizeof three);
        three[0].v[C_OUTCOME] = OUT_BOTH;
        three[1].v[C_OUTCOME] = OUT_NONE;
        three[2].v[C_OUTCOME] = OUT_F1;
        if (rows_have_error(three, 3) || rows_have_error(three, 0))
            return fail(6, "rows with no stopped world were called an error");
        three[2].v[C_OUTCOME] = OUT_ERROR;
        if (!rows_have_error(three, 3) || rows_have_error(three, 2))
            return fail(6, "a stopped world among the rows was not seen");
    }
    /* A name that does not fit its 40 bytes is noticed, not cut in
     * silence: 39 letters fit, 40 do not. */
    {
        char name[NAME_CAP];

        names_cut = 0;
        name3(name, "per_1000_ticks_", "a_verb_of_twenty_four_ch", "");
        if (names_cut || strlen(name) != 39)
            return fail(6, "a name of 39 letters was not taken whole");
        name3(name, "per_1000_ticks_", "a_verb_of_twenty_four_ch", "r");
        if (!names_cut)
            return fail(6, "a name of 40 letters was cut and not noticed");
        names_cut = 0;
    }
    return 0;
}

/* --------------------------------------------------------------------------- */

static int mode_stuck(void)
{
    static hamlet_world w;
    static meter m;
    const hamlet_tile *brush;
    hamlet_tuning t;
    hamlet_actor *a;
    config c;
    sink keep;
    const row *r;
    const report *p;

    memset(&keep, 0, sizeof keep);
    config_default(&c);

    /* A creature that cannot sleep, walled into one tile with nothing
     * to eat and no enemy: all it can do is wander into walls. It
     * grows every ten ticks all the same, which is not its doing. It
     * is said to be stuck at tick k, once. */
    a = walled_in(&w, NULL);
    if (a == NULL)
        return fail(SETUP_FAILED, "the board was not made");
    a->actions &= ~(unsigned)HAMLET_ACT_SLEEP;
    measure(&c, 1, 1, &w, &m, &keep, 400);
    if (keep.nrows != 1 || keep.nreps != 1)
        return fail(1, "a walled-in creature was not reported once");
    r = &keep.rows[0];
    p = &keep.reps[0];
    if (p->det != DET_STUCK || p->tick != 100 || p->id != 1 || p->x != 2 ||
        p->y != 2 || p->seed != 1 || p->cycle != 1 ||
        p->chose != HAMLET_CHOSE_WANDER || p->block != HAMLET_BLOCK_WALL ||
        p->kind != a->kind)
        return fail(2, "the report is not: stuck at tick 100, wander, wall");
    if (r->v[C_STUCK] != 1 || r->v[C_STUCK_LONGEST] != 400 ||
        r->v[C_STUCK_TICKS] != 400 || r->v[C_OSC] != 0 ||
        r->v[C_STUCK_ACT + HAMLET_CHOSE_WANDER] != 1 ||
        r->v[C_STUCK_BY + HAMLET_BLOCK_WALL] != 1 ||
        r->v[C_STUCK_ACT + HAMLET_CHOSE_EAT] != 0 ||
        r->v[C_STUCK_BY + HAMLET_BLOCK_CREATURE] != 0 ||
        r->v[C_VERB + HAMLET_VERB_GROW] != 40 || r->v[C_END_TICK] != 400)
        return fail(3, "the row does not count one run of 400 ticks");
    /* One creature of faction 0 for 400 ticks: the other faction was
     * never there. */
    if (r->v[C_CREATURE_TICKS] != 400 || r->v[C_F0_TICKS] != 400 ||
        r->v[C_F1_TICKS] != 0 || r->v[C_CREATURES] != 1 ||
        r->v[C_PEAK_POP] != 1 || r->v[C_FINAL_F0] != 1 ||
        r->v[C_FINAL_F1] != 0 || r->v[C_OUTCOME] != OUT_F0 ||
        r->v[C_FIRST_ZERO] != 0 || r->v[C_GONE] != 0 ||
        r->v[C_LEAD_CHANGES] != 0 || r->v[C_VERBS_SEEN] != 1 ||
        r->v[C_LOST] != 0)
        return fail(3, "the row's populations are not one creature's");

    /* k is the tick it is said at. */
    sink_clear(&keep);
    c.stuck_k = 30;
    a = walled_in(&w, NULL);
    a->actions &= ~(unsigned)HAMLET_ACT_SLEEP;
    measure(&c, 1, 1, &w, &m, &keep, 60);
    if (keep.nreps != 1 || keep.reps[0].tick != 30 ||
        keep.rows[0].v[C_STUCK_TICKS] != 60 ||
        keep.rows[0].v[C_STUCK_LONGEST] != 60)
        return fail(4, "with k = 30 it was not said at tick 30");
    c.stuck_k = 100;

    /* The same creature left able to sleep is not stuck: it sleeps at
     * tick 80 and every 60 after, and 79 ticks is its longest wait. */
    sink_clear(&keep);
    a = walled_in(&w, NULL);
    measure(&c, 1, 1, &w, &m, &keep, 400);
    if (keep.nreps != 0 || keep.rows[0].v[C_STUCK] != 0 ||
        keep.rows[0].v[C_STUCK_LONGEST] != 79 ||
        keep.rows[0].v[C_STUCK_TICKS] != 0 ||
        keep.rows[0].v[C_VERB + HAMLET_VERB_SLEEP] != 6)
        return fail(5, "a creature that sleeps in place was called stuck");

    /* With k = 50 the sleeper is said in each of its waits, once: the
     * first 79 ticks, then the 59 between one sleep and the next. */
    sink_clear(&keep);
    c.stuck_k = 50;
    a = walled_in(&w, NULL);
    measure(&c, 1, 1, &w, &m, &keep, 400);
    if (keep.nreps != 6 || keep.reps[0].tick != 50 ||
        keep.reps[1].tick != 130 || keep.reps[2].tick != 190 ||
        keep.reps[5].tick != 370 || keep.rows[0].v[C_STUCK] != 6 ||
        keep.rows[0].v[C_STUCK_TICKS] != 79 + 5 * 59 ||
        keep.rows[0].v[C_STUCK_LONGEST] != 79)
        return fail(5, "a creature that waits six times was not said six "
                    "times");
    c.stuck_k = 100;

    /* Eating is its own doing: walled in on food and unable to sleep,
     * it eats when it is hungry and never waits 100 ticks. */
    sink_clear(&keep);
    hamlet_tuning_default(&t);
    t.village_cap = 1;
    a = walled_in(&w, &t);
    brush = hamlet_defs_tile(hamlet_defs_tile_id("brush"));
    if (brush == NULL)
        return fail(SETUP_FAILED, "the tables have no brush");
    village(&w)->tile[2][2] = brush->glyph;
    a->actions &= ~(unsigned)HAMLET_ACT_SLEEP;
    measure(&c, 1, 1, &w, &m, &keep, 400);
    if (keep.nreps != 0 || keep.rows[0].v[C_VERB + HAMLET_VERB_EAT] < 5 ||
        keep.rows[0].v[C_STUCK_LONGEST] >= 60 ||
        keep.rows[0].v[C_STUCK_LONGEST] < 20)
        return fail(5, "a creature that eats in place was called stuck");

    /* So is fleeing, even into a wall: two caged enemies at a full
     * health of 3 flee each other on every tick and never fight. */
    sink_clear(&keep);
    hamlet_tuning_default(&t);
    t.hp_start = 3;
    t.agg_fight = 101;
    if (hamlet_world_init_tuned(&w, 1, &t) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "the cage was not made");
    measure(&c, 1, 1, &w, &m, &keep, 300);
    if (keep.nreps != 0 || keep.rows[0].v[C_STUCK_LONGEST] != 0 ||
        keep.rows[0].v[C_VERB + HAMLET_VERB_FLEE] != 600 ||
        keep.rows[0].v[C_VERB + HAMLET_VERB_FIGHT] != 0)
        return fail(5, "a creature that flees in place was called stuck");

    /* Food it can see and cannot reach: it never sleeps, for hunger
     * outweighs rest, and it is stuck on the way to eat. This is the
     * case the live village is full of. (The village is capped at one
     * so that nothing spawns onto the food, the one free tile.) */
    sink_clear(&keep);
    hamlet_tuning_default(&t);
    t.village_cap = 1;
    a = walled_in(&w, &t);
    brush = hamlet_defs_tile(hamlet_defs_tile_id("brush"));
    if (brush == NULL)
        return fail(SETUP_FAILED, "the tables have no brush");
    village(&w)->tile[2][4] = brush->glyph;
    measure(&c, 1, 1, &w, &m, &keep, 400);
    if (keep.nreps != 1 || keep.reps[0].tick != 100 ||
        keep.reps[0].chose != HAMLET_CHOSE_EAT ||
        keep.reps[0].block != HAMLET_BLOCK_WALL ||
        keep.rows[0].v[C_STUCK_ACT + HAMLET_CHOSE_EAT] != 1 ||
        keep.rows[0].v[C_VERB + HAMLET_VERB_SLEEP] != 0 ||
        keep.rows[0].v[C_VERB + HAMLET_VERB_EAT] != 0 ||
        keep.rows[0].v[C_CREATURES] != 1)
        return fail(6, "a creature walled off from its food is not stuck, "
                    "eat, wall");

    /* Being fought is a creature's own business as much as fighting
     * is: two caged enemies, too strong to die and unable to flee,
     * trade blows on every tick from tick 50. The log names the one as
     * the fight's subject and the other as its object, and neither
     * waits longer than the 49 ticks before. */
    sink_clear(&keep);
    c.stuck_k = 60;
    hamlet_tuning_default(&t);
    t.hp_start = 1000;
    if (hamlet_world_init_tuned(&w, 1, &t) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "the cage was not made");
    cage_actor(&w, 1)->actions &= ~(unsigned)HAMLET_ACT_FLEE;
    cage_actor(&w, 2)->actions &= ~(unsigned)HAMLET_ACT_FLEE;
    measure(&c, 1, 1, &w, &m, &keep, 100);
    if (keep.nreps != 0 || keep.rows[0].v[C_STUCK_LONGEST] != 49 ||
        keep.rows[0].v[C_VERB + HAMLET_VERB_FIGHT] != 51 ||
        keep.rows[0].v[C_VERB + HAMLET_VERB_FLEE] != 0 ||
        keep.rows[0].v[C_VERB + HAMLET_VERB_DIE] != 0)
        return fail(7, "a creature that is fought every tick was left "
                    "counting");
    /* And with k under the 49 both are said, at tick k. */
    sink_clear(&keep);
    c.stuck_k = 40;
    if (hamlet_world_init_tuned(&w, 1, &t) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "the cage was not made");
    cage_actor(&w, 1)->actions &= ~(unsigned)HAMLET_ACT_FLEE;
    cage_actor(&w, 2)->actions &= ~(unsigned)HAMLET_ACT_FLEE;
    measure(&c, 1, 1, &w, &m, &keep, 100);
    if (keep.nreps != 2 || keep.reps[0].tick != 40 || keep.reps[1].tick != 40 ||
        keep.reps[0].id + keep.reps[1].id != 3 ||
        keep.rows[0].v[C_STUCK] != 2 || keep.rows[0].v[C_STUCK_TICKS] != 98)
        return fail(8, "two caged creatures were not both said at tick 40");

    /* The player's creature is nobody's to report. */
    sink_clear(&keep);
    c.stuck_k = 100;
    a = walled_in(&w, NULL);
    a->actions &= ~(unsigned)HAMLET_ACT_SLEEP;
    w.player = 1;
    measure(&c, 1, 1, &w, &m, &keep, 300);
    if (keep.nreps != 0 || keep.rows[0].v[C_STUCK_LONGEST] != 0 ||
        keep.rows[0].v[C_PEAK_POP] != 1 || keep.rows[0].v[C_CREATURES] != 0)
        return fail(9, "the player's creature was followed");
    sink_clear(&keep);
    return 0;
}

/* --------------------------------------------------------------------------- */

/* Put the creature on each of the tiles of `path` in turn, a tick
 * apart by the world's own count, and let the meter look after each. */
static void walk(hamlet_world *w, meter *m, const config *c, sink *out,
                 hamlet_actor *a, const int (*path)[2], int n)
{
    int i;

    for (i = 0; i < n; i++) {
        a->x = path[i][0];
        a->y = path[i][1];
        meter_sample(m, c, w, 1, out);
        w->tick++;
    }
}

static int mode_osc(void)
{
    static hamlet_world w;
    static meter m;
    static const int ab[12][2] = {
        { 2, 2 }, { 3, 2 }, { 2, 2 }, { 3, 2 }, { 2, 2 }, { 3, 2 },
        { 2, 2 }, { 3, 2 }, { 2, 2 }, { 3, 2 }, { 2, 2 }, { 3, 2 }
    };
    static const int still[2][2] = { { 3, 2 }, { 3, 2 } };
    static const int abc[12][2] = {
        { 2, 2 }, { 3, 2 }, { 3, 3 }, { 2, 2 }, { 3, 2 }, { 3, 3 },
        { 2, 2 }, { 3, 2 }, { 3, 3 }, { 2, 2 }, { 3, 2 }, { 3, 3 }
    };
    static const int abab_c[9][2] = {
        { 2, 2 }, { 3, 2 }, { 2, 2 }, { 3, 2 }, { 2, 2 }, { 3, 2 },
        { 2, 2 }, { 4, 2 }, { 2, 2 }
    };
    hamlet_actor *a;
    config c;
    sink keep;

    memset(&keep, 0, sizeof keep);
    config_default(&c);

    /* A shuffle between two tiles is said once, when the eighth
     * position makes it A B A B A B A B, and not again while it goes
     * on. */
    a = walled_in(&w, NULL);
    if (a == NULL)
        return fail(SETUP_FAILED, "the board was not made");
    meter_begin(&m, 1, 1, 1);
    walk(&w, &m, &c, &keep, a, ab, 7);
    if (keep.nreps != 0)
        return fail(1, "seven positions were called an oscillation");
    walk(&w, &m, &c, &keep, a, ab + 7, 5);
    if (keep.nreps != 1 || keep.reps[0].det != DET_OSC ||
        keep.reps[0].tick != 7 || keep.reps[0].id != 1 ||
        keep.reps[0].x != 3 || keep.reps[0].y != 2 || m.r.v[C_OSC] != 1)
        return fail(2, "a twelve-step shuffle is not one oscillation, said "
                    "at its eighth position");
    /* Standing still ends the episode; the shuffle taken up again is a
     * second one, once eight positions alternate again. The tile it
     * stood on last is the first of those eight. */
    walk(&w, &m, &c, &keep, a, still, 2);
    walk(&w, &m, &c, &keep, a, ab, 6);
    if (keep.nreps != 1)
        return fail(3, "a shuffle that paused was said again too soon");
    walk(&w, &m, &c, &keep, a, ab + 6, 2);
    if (keep.nreps != 2 || keep.reps[1].tick != 20 || m.r.v[C_OSC] != 2)
        return fail(4, "a second episode was not said");

    /* Three tiles in turn, and a shuffle with a third tile in it, are
     * not an oscillation. */
    sink_clear(&keep);
    a = walled_in(&w, NULL);
    meter_begin(&m, 1, 1, 1);
    walk(&w, &m, &c, &keep, a, abc, 12);
    walk(&w, &m, &c, &keep, a, abab_c, 9);
    if (keep.nreps != 0 || m.r.v[C_OSC] != 0)
        return fail(5, "a walk over three tiles was called an oscillation");

    /* Up and down is a shuffle as much as left and right, and each
     * step of it is a move: nobody on it stands still. */
    sink_clear(&keep);
    a = walled_in(&w, NULL);
    meter_begin(&m, 1, 1, 1);
    {
        static const int updown[10][2] = {
            { 2, 2 }, { 2, 3 }, { 2, 2 }, { 2, 3 }, { 2, 2 }, { 2, 3 },
            { 2, 2 }, { 2, 3 }, { 2, 2 }, { 2, 3 }
        };
        /* The same columns in turn, but the left one a row lower every
         * other time: four tiles, not two. */
        static const int zig[8][2] = {
            { 2, 2 }, { 3, 2 }, { 2, 3 }, { 3, 2 }, { 2, 2 }, { 3, 2 },
            { 2, 3 }, { 3, 2 }
        };

        walk(&w, &m, &c, &keep, a, updown, 10);
        if (keep.nreps != 1 || keep.reps[0].tick != 7 ||
            m.r.v[C_STUCK_LONGEST] != 0)
            return fail(5, "a shuffle up and down was not seen, or was "
                        "taken for standing still");
        sink_clear(&keep);
        a = walled_in(&w, NULL);
        meter_begin(&m, 1, 1, 1);
        walk(&w, &m, &c, &keep, a, zig, 8);
        walk(&w, &m, &c, &keep, a, zig, 8);
        if (keep.nreps != 0)
            return fail(5, "a walk over four tiles was called a shuffle");
    }

    /* m is how many positions it takes. */
    sink_clear(&keep);
    c.osc_m = 4;
    a = walled_in(&w, NULL);
    meter_begin(&m, 1, 1, 1);
    walk(&w, &m, &c, &keep, a, ab, 3);
    if (keep.nreps != 0)
        return fail(6, "three positions made an oscillation of four");
    walk(&w, &m, &c, &keep, a, ab + 3, 1);
    if (keep.nreps != 1 || keep.reps[0].tick != 3)
        return fail(6, "with m = 4 it was not said at the fourth position");

    /* The longest shuffle that can be asked for, 64 positions: 63 are
     * not one, the 64th makes it, and it is said once however long it
     * goes on. */
    sink_clear(&keep);
    c.osc_m = 64;
    a = walled_in(&w, NULL);
    meter_begin(&m, 1, 1, 1);
    {
        int i;

        for (i = 0; i < 63; i++)
            walk(&w, &m, &c, &keep, a, ab + i % 2, 1);
        if (keep.nreps != 0)
            return fail(6, "63 positions made an oscillation of 64");
        for (i = 63; i < 200; i++)
            walk(&w, &m, &c, &keep, a, ab + i % 2, 1);
        if (keep.nreps != 1 || keep.reps[0].tick != 63 || m.r.v[C_OSC] != 1)
            return fail(6, "a long shuffle is not one oscillation of 64, "
                        "said at its 64th position");
    }

    /* Two tiles, but not turn and turn about: A A B B is no shuffle. */
    sink_clear(&keep);
    c.osc_m = 4;
    a = walled_in(&w, NULL);
    meter_begin(&m, 1, 1, 1);
    {
        static const int aabb[8][2] = {
            { 2, 2 }, { 2, 2 }, { 3, 2 }, { 3, 2 }, { 2, 2 }, { 2, 2 },
            { 3, 2 }, { 3, 2 }
        };

        walk(&w, &m, &c, &keep, a, aabb, 8);
    }
    if (keep.nreps != 0)
        return fail(7, "a slow walk between two tiles was called a shuffle");
    sink_clear(&keep);
    return 0;
}

/* --------------------------------------------------------------------------- */

/* For one base seed and tuning, eight cycles: the world the runner
 * ends each cycle with is the view's world of the tick before, ticked
 * once; and the view begins its next cycle on that very tick. */
static int monitor_one(int seed, const hamlet_tuning *t, int want_short)
{
    static hamlet_world w, next;
    static hamlet_view v;
    static meter m;
    config c;
    sink keep;
    long long total = 0, end;
    int cycle, shorts = 0;

    memset(&keep, 0, sizeof keep);
    config_default(&c);
    c.tune = *t;
    hamlet_view_open(&v, seed);
    if (hamlet_view_tune(&v, t) != 0)
        return fail(SETUP_FAILED, "the view refused the tuning");
    for (cycle = 1; cycle <= 8; cycle++) {
        if (run_cycle(&c, seed, cycle, &w, &m, &keep) != 0 ||
            keep.nrows != (size_t)cycle)
            return fail(SETUP_FAILED, "the runner did not play the cycle");
        end = keep.rows[cycle - 1].v[C_END_TICK];
        if (end < 1 || end > t->cycle_ticks || end != w.tick ||
            keep.rows[cycle - 1].v[C_CYCLE_SEED] != hamlet_cycle_seed(seed, cycle))
            return fail(1, "a cycle's end tick or seed is not the view's");
        shorts += end < t->cycle_ticks;
        hamlet_view_seek(&v, total + end - 1);
        if (v.cycle != cycle || v.w.tick != end - 1)
            return fail(2, "the view is not in the runner's cycle");
        next = v.w;
        hamlet_world_tick(&next);
        if (memcmp(&next, &w, sizeof w) != 0)
            return fail(3, "the runner's last world is not the view's, one "
                        "tick on");
        hamlet_view_seek(&v, total + end);
        if (v.cycle != cycle + 1 || v.w.tick != 0)
            return fail(4, "the view did not begin its next cycle there");
        total += end;
    }
    if (want_short && shorts == 0)
        return fail(5, "no cycle ended early, so the early end went untried");
    sink_clear(&keep);
    return 0;
}

static int mode_monitor(void)
{
    hamlet_tuning t;
    int rc;

    hamlet_tuning_default(&t);
    if ((rc = monitor_one(1, &t, 0)) != 0 || (rc = monitor_one(7, &t, 0)) != 0)
        return rc;
    /* Short cycles and another health. */
    t.cycle_ticks = 50;
    t.hp_start = 4;
    if ((rc = monitor_one(3, &t, 0)) != 0)
        return rc;
    /* A village that empties itself: everyone will fight, one blow
     * kills, and few are born, so some cycles end before their ticks
     * are up (seed 2's fourth ends at tick 89). */
    hamlet_tuning_default(&t);
    t.agg_fight = 0;
    t.str_start = 50;
    t.spawn_mod = 100;
    return monitor_one(2, &t, 1);
}

static int mode_conserve(void)
{
    static hamlet_world w;
    static meter m;
    config c;
    sink keep;
    const row *r;
    long long events;
    int seed, cycle, i, alive, n = 0;

    memset(&keep, 0, sizeof keep);
    config_default(&c);
    for (seed = 1; seed <= 5; seed++) {
        for (cycle = 1; cycle <= 3; cycle++) {
            if (run_cycle(&c, seed, cycle, &w, &m, &keep) != 0)
                return fail(SETUP_FAILED, "the runner did not play the cycle");
            r = &keep.rows[n++];
            events = 0;
            for (i = 0; i < HAMLET_NVERB; i++)
                events += r->v[C_VERB + i];
            /* Every event the world logged is in the row, the last
             * tick's too, though the ring holds 256 of some 1,300:
             * each cycle fills it twice over at the least. */
            if (events + r->v[C_LOST] != w.nlog_all || r->v[C_LOST] != 0 ||
                events < 2 * HAMLET_MAX_LOG)
                return fail(1, "the row does not count every event");
            /* Every creature the world made lived in the village. */
            if (r->v[C_CREATURES] != w.next_id - 1)
                return fail(2, "the row does not count every creature");
            alive = 0;
            for (i = 0; i < HAMLET_MAX_ACTORS; i++)
                alive += w.actors[i].alive != 0;
            if (r->v[C_FINAL_F0] + r->v[C_FINAL_F1] != alive ||
                r->v[C_F0_TICKS] + r->v[C_F1_TICKS] != r->v[C_CREATURE_TICKS] ||
                r->v[C_PEAK_POP] < alive || r->v[C_PEAK_POP] > 16 ||
                r->v[C_CREATURE_TICKS] > 16 * r->v[C_END_TICK] ||
                r->v[C_CREATURE_TICKS] < r->v[C_END_TICK] ||
                r->v[C_STUCK_TICKS] > r->v[C_CREATURE_TICKS])
                return fail(3, "the row's populations do not add up");
            if (r->v[C_VERB + HAMLET_VERB_SPAWN] != r->v[C_CREATURES] - 2 ||
                r->v[C_VERB + HAMLET_VERB_DIE] != r->v[C_CREATURES] - alive)
                return fail(4, "spawns and deaths do not account for the "
                            "creatures");
            if (r->v[C_SEED] != seed || r->v[C_CYCLE] != cycle ||
                r->v[C_END_TICK] != 600)
                return fail(5, "the row is not its cycle's");
        }
    }
    /* A reader that looks too seldom loses what the ring let go, and
     * says how much: after 300 ticks unread the log holds its last
     * 256 events, and the rest are counted as lost, not guessed. */
    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "a world did not begin");
    meter_begin(&m, 1, 1, 1);
    meter_events(&m, &w);
    for (i = 0; i < 300; i++)
        hamlet_world_tick(&w);
    meter_events(&m, &w);
    events = 0;
    for (i = 0; i < HAMLET_NVERB; i++)
        events += m.r.v[C_VERB + i];
    if (w.nlog_all <= 256 || events != 256 ||
        m.r.v[C_LOST] != w.nlog_all - 256)
        return fail(6, "events the ring dropped were not counted as lost");
    sink_clear(&keep);
    return 0;
}

/* How a cycle ended, from populations put there by hand: who is
 * alive after each tick, for faction 0 and for faction 1. */
static int ends_one(const int (*alive)[2], int n, int outcome,
                    long long first_zero, long long gone, long long leads)
{
    static hamlet_world w;
    static meter m;
    hamlet_actor *a, *b;
    config c;
    sink keep;
    int i;

    memset(&keep, 0, sizeof keep);
    config_default(&c);
    if (hamlet_world_init(&w, 1) != 0 || cage_set(&w) != 0)
        return -1;
    a = cage_actor(&w, 1);
    b = cage_actor(&w, 2);
    meter_begin(&m, 1, 1, 1);
    for (i = 0; i < n; i++) {
        a->alive = alive[i][0];
        b->alive = alive[i][1];
        meter_sample(&m, &c, &w, i > 0, &keep);
        if (i + 1 < n)
            w.tick++;
    }
    meter_end(&m, &w, &keep);
    i = keep.nrows == 1 && keep.rows[0].v[C_OUTCOME] == outcome &&
        keep.rows[0].v[C_FIRST_ZERO] == first_zero &&
        keep.rows[0].v[C_GONE] == gone &&
        keep.rows[0].v[C_LEAD_CHANGES] == leads &&
        keep.rows[0].v[C_END_TICK] == n - 1;
    sink_clear(&keep);
    return i ? 0 : 1;
}

static int mode_ends(void)
{
    static const int both[4][2] = { { 1, 1 }, { 1, 1 }, { 1, 1 }, { 1, 1 } };
    static const int f0[5][2] = {
        { 1, 1 }, { 1, 1 }, { 1, 0 }, { 1, 0 }, { 1, 0 }
    };
    static const int f1[4][2] = { { 1, 1 }, { 0, 1 }, { 0, 1 }, { 0, 1 } };
    /* Faction 0 goes at tick 1 and faction 1 at tick 3: the village is
     * empty, and the first to go went at 1. */
    static const int none[5][2] = {
        { 1, 1 }, { 0, 1 }, { 0, 1 }, { 0, 0 }, { 0, 0 }
    };
    static const int none_rev[5][2] = {
        { 1, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 }, { 0, 0 }
    };
    /* A side that is gone at tick 1 and back at tick 3 was at zero
     * once, and is not gone at the end. */
    static const int back[5][2] = {
        { 1, 1 }, { 1, 0 }, { 1, 0 }, { 1, 1 }, { 1, 1 }
    };
    /* Gone, back, and gone again for good at tick 4. */
    static const int again[6][2] = {
        { 1, 1 }, { 1, 0 }, { 1, 1 }, { 1, 1 }, { 1, 0 }, { 1, 0 }
    };

    /* The lead goes to faction 1 at tick 1, back to faction 0 at tick
     * 3 and to faction 1 again at tick 5: the first is a lead taken,
     * the other two are changes. */
    static const int swings[6][2] = {
        { 1, 1 }, { 0, 1 }, { 1, 1 }, { 1, 0 }, { 1, 1 }, { 0, 1 }
    };

    if (ends_one(both, 4, OUT_BOTH, -1, -1, 0) != 0)
        return fail(1, "two factions alive to the end is not `both`");
    if (ends_one(f0, 5, OUT_F0, 2, 2, 0) != 0)
        return fail(2, "faction 1 gone at tick 2 is not f0, 2, 2");
    if (ends_one(f1, 4, OUT_F1, 1, 1, 0) != 0)
        return fail(3, "faction 0 gone at tick 1 is not f1, 1, 1");
    if (ends_one(none, 5, OUT_NONE, 1, 1, 0) != 0 ||
        ends_one(none_rev, 5, OUT_NONE, 2, 2, 0) != 0)
        return fail(4, "an emptied village is not `none` from its first loss");
    if (ends_one(back, 5, OUT_BOTH, 1, -1, 0) != 0)
        return fail(5, "a side that came back was counted as gone");
    if (ends_one(again, 6, OUT_F0, 1, 4, 0) != 0)
        return fail(6, "a side gone for good at tick 4 is not f0, 1, 4");
    if (ends_one(swings, 6, OUT_F1, 1, 5, 2) != 0)
        return fail(6, "a lead that changed hands twice was not counted so "
                    "in the row");
    /* The village is what is counted: a creature that is alive in
     * another scene is not one of its factions' living members, and
     * is followed by no detector. */
    {
        static hamlet_world w;
        static meter m;
        config c;
        sink keep;
        int i;

        memset(&keep, 0, sizeof keep);
        config_default(&c);
        c.stuck_k = 3;
        if (hamlet_world_init(&w, 1) != 0 || cage_set(&w) != 0)
            return fail(SETUP_FAILED, "the cage was not made");
        meter_begin(&m, 1, 1, 1);
        for (i = 0; i < 8; i++) {
            if (i == 2)
                cage_actor(&w, 2)->sx = 1;
            meter_sample(&m, &c, &w, i > 0, &keep);
            if (i < 7)
                w.tick++;
        }
        meter_end(&m, &w, &keep);
        if (keep.rows[0].v[C_OUTCOME] != OUT_F0 ||
            keep.rows[0].v[C_GONE] != 2 || keep.rows[0].v[C_FINAL_F1] != 0 ||
            keep.rows[0].v[C_F1_TICKS] != 1 || keep.rows[0].v[C_STUCK] != 1 ||
            keep.nreps != 1 || keep.reps[0].id != 1)
            return fail(7, "a creature in another scene was counted in the "
                        "village");
        sink_clear(&keep);
    }
    return 0;
}

static int mode_world(void)
{
    static hamlet_world w, plain;
    static meter m;
    config c;
    sink keep;
    int i;

    memset(&keep, 0, sizeof keep);
    config_default(&c);
    c.mode = MODE_WORLD;
    c.ticks = 200;
    if (run_cycle(&c, 1, 1, &w, &m, &keep) != 0 ||
        hamlet_world_init(&plain, 1) != 0)
        return fail(SETUP_FAILED, "a world did not begin");
    for (i = 0; i < 200; i++)
        hamlet_world_tick(&plain);
    /* No spacing of founders, no reroll: the world bin/hamlet ticks. */
    if (memcmp(&w, &plain, sizeof w) != 0)
        return fail(1, "world mode did not play the plain world");
    if (keep.rows[0].v[C_END_TICK] != 200 || keep.rows[0].v[C_CYCLE] != 1 ||
        keep.rows[0].v[C_CYCLE_SEED] != 1)
        return fail(2, "world mode's row is not one run of 200 ticks");
    sink_clear(&keep);
    return 0;
}

static int mode_stopped(void)
{
    static hamlet_world w;
    static meter m;
    config c;
    sink keep;

    memset(&keep, 0, sizeof keep);
    config_default(&c);
    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "a world did not begin");
    hamlet_world_tick(&w);
    hamlet_world_tick(&w);
    w.err = HAMLET_ERR_EVICT;
    measure(&c, 1, 1, &w, &m, &keep, 600);
    if (keep.nrows != 1 || keep.rows[0].v[C_OUTCOME] != OUT_ERROR ||
        keep.rows[0].v[C_END_TICK] != 2 || keep.rows[0].v[C_GONE] != -1)
        return fail(1, "a stopped world's cycle is not an error at its tick");
    sink_clear(&keep);
    return 0;
}

/* --------------------------------------------------------------------------- */

static int write_text(const char *path, const char *text)
{
    FILE *out = fopen(path, "w");
    int bad;

    if (out == NULL)
        return -1;
    bad = fputs(text, out) == EOF;
    return fclose(out) != 0 || bad ? -1 : 0;
}

static int mode_rows(const char *dir)
{
    static summary s;
    char path[1024];
    unsigned char have[NCOL];
    row *back = NULL;
    size_t n = 0;
    config c;
    sink keep;
    int i, j;

    if (dir == NULL || strlen(dir) > 900)
        return fail(BAD_MODE, "usage: batch_unit rows DIR");
    memset(&keep, 0, sizeof keep);
    config_default(&c);
    c.seed_hi = 2;
    c.cycles = 2;
    if (run_seeds(&c, 1, 1, &keep) != 0 || keep.nrows != 4)
        return fail(SETUP_FAILED, "the rows were not made");
    snprintf(path, sizeof path, "%s/rows.tsv", dir);
    if (write_rows(path, &c, keep.rows, keep.nrows) != 0)
        return fail(SETUP_FAILED, "the rows were not written");

    /* What is written is read back whole, every column by its name. */
    if (read_rows(path, &back, &n, have) != 0 || n != 4)
        return fail(1, "a rows file was not read back");
    for (j = 0; j < NCOL; j++) {
        if (!have[j])
            return fail(2, "a column was not found by its name");
    }
    if (memcmp(back, keep.rows, 4 * sizeof *back) != 0)
        return fail(3, "the rows read back are not the rows written");
    free(back);

    /* A file with fewer columns, in another order, with one this
     * build does not know: what it has is read, and the summary marks
     * what it lacks as absent. */
    snprintf(path, sizeof path, "%s/old.tsv", dir);
    if (write_text(path, "# an older build\n"
                   "cycle\tseed\tfuture\toutcome\tend_tick\tfirst_zero_tick\n"
                   "1\t7\t99\tboth\t600\t-\n"
                   "2\t7\t98\tf1\t412\t77\n") != 0)
        return fail(SETUP_FAILED, "a file was not written");
    if (read_rows(path, &back, &n, have) != 0 || n != 2 ||
        !have[C_SEED] || !have[C_CYCLE] || !have[C_OUTCOME] ||
        !have[C_END_TICK] || !have[C_FIRST_ZERO] || have[C_OSC] ||
        have[C_GONE] || have[C_STUCK])
        return fail(4, "a file of fewer columns was not read by name");
    if (back[0].v[C_SEED] != 7 || back[0].v[C_CYCLE] != 1 ||
        back[0].v[C_OUTCOME] != OUT_BOTH || back[0].v[C_FIRST_ZERO] != -1 ||
        back[1].v[C_OUTCOME] != OUT_F1 || back[1].v[C_END_TICK] != 412 ||
        back[1].v[C_FIRST_ZERO] != 77)
        return fail(5, "its fields went to the wrong columns");
    if (summarize(back, n, have, &s) != 0)
        return fail(SETUP_FAILED, "no summary");
    for (i = 0; i < s.n; i++) {
        if (strcmp(s.m[i].name, "ticks") == 0 &&
            (s.m[i].absent || s.m[i].value != 1012))
            return fail(6, "a metric it has was not worked out");
        if (strcmp(s.m[i].name, "outcome_f1") == 0 &&
            (s.m[i].absent || s.m[i].value != 1))
            return fail(6, "a metric it has was not worked out");
        if (strcmp(s.m[i].name, "first_zero_median") == 0 &&
            (s.m[i].absent || s.m[i].value != 77))
            return fail(6, "a median of one was not that one");
        if ((strcmp(s.m[i].name, "osc") == 0 ||
             strcmp(s.m[i].name, "stuck_mean") == 0 ||
             strcmp(s.m[i].name, "gone_median") == 0 ||
             strcmp(s.m[i].name, "lead_changes_mean") == 0) && !s.m[i].absent)
            return fail(7, "a metric it lacks was given a number");
    }
    free(back);

    /* "Before 100" is under 100: of first zeros at ticks 99, 100 and
     * 101, one. */
    snprintf(path, sizeof path, "%s/hundred.tsv", dir);
    if (write_text(path, "seed\tcycle\tend_tick\toutcome\tfirst_zero_tick\n"
                   "1\t1\t600\tboth\t99\n1\t2\t600\tboth\t100\n"
                   "1\t3\t600\tboth\t101\n2\t1\t600\tboth\t-\n") != 0)
        return fail(SETUP_FAILED, "a file was not written");
    if (read_rows(path, &back, &n, have) != 0 || n != 4 ||
        summarize(back, n, have, &s) != 0)
        return fail(SETUP_FAILED, "a file of four rows was not read");
    for (i = 0; i < s.n; i++) {
        if (strcmp(s.m[i].name, "first_zero_before_100") == 0 &&
            s.m[i].value != 1)
            return fail(7, "a first zero at tick 100 counted as before 100");
        if (strcmp(s.m[i].name, "first_zero_before_100_share") == 0 &&
            s.m[i].value != 250)
            return fail(7, "the share before 100 is not of all the cycles");
        if (strcmp(s.m[i].name, "first_zero_cycles") == 0 && s.m[i].value != 3)
            return fail(7, "three first zeros were not counted as three");
    }
    free(back);

    /* The edges of the summary, from two rows made by hand: a mean
     * and a count of cycles are of all the cycles; a percentile keeps
     * a zero; the peak is not the final population. */
    snprintf(path, sizeof path, "%s/edges.tsv", dir);
    if (write_text(path, "seed\tcycle\tend_tick\toutcome\tpeak_pop\t"
                   "final_f0\tfinal_f1\tstuck\tstuck_longest\tosc\t"
                   "lead_changes\n"
                   "1\t1\t600\tboth\t10\t2\t3\t0\t0\t0\t0\n"
                   "1\t2\t600\tboth\t6\t1\t1\t2\t7\t1\t3\n") != 0)
        return fail(SETUP_FAILED, "a file was not written");
    if (read_rows(path, &back, &n, have) != 0 || n != 2 ||
        summarize(back, n, have, &s) != 0)
        return fail(SETUP_FAILED, "a file of two rows was not read");
    {
        static const struct {
            const char *name;
            long long value;
        } want[] = {
            { "peak_pop_mean", 8000 }, { "final_pop_mean", 3500 },
            { "stuck", 2 }, { "stuck_mean", 1000 }, { "stuck_cycles", 1 },
            { "stuck_longest_p10", 0 }, { "stuck_longest_median", 7 },
            { "stuck_longest_max", 7 }, { "osc", 1 }, { "osc_mean", 500 },
            { "osc_cycles", 1 }, { "lead_changes", 3 },
            { "lead_changes_mean", 1500 }, { "lead_change_cycles", 1 },
            { "lead_change_share", 500 }, { "cycles", 2 }, { "ticks", 1200 }
        };
        size_t k;
        int seen = 0;

        for (i = 0; i < s.n; i++) {
            for (k = 0; k < sizeof want / sizeof want[0]; k++) {
                if (strcmp(s.m[i].name, want[k].name) != 0)
                    continue;
                seen++;
                if (s.m[i].absent || s.m[i].value != want[k].value) {
                    fprintf(stderr, "batch_unit: %s is %lld\n", s.m[i].name,
                            s.m[i].value);
                    return fail(7, "a line of the summary is not what two "
                                "rows give");
                }
            }
            /* What the file has no column for has no number. */
            if ((strcmp(s.m[i].name, "gone_cycles") == 0 ||
                 strcmp(s.m[i].name, "events_lost") == 0 ||
                 strcmp(s.m[i].name, "first_zero_cycles") == 0 ||
                 strcmp(s.m[i].name, "first_zero_before_100") == 0 ||
                 strcmp(s.m[i].name, "creatures") == 0 ||
                 strcmp(s.m[i].name, "stuck_ticks") == 0 ||
                 strcmp(s.m[i].name, "dominance_median") == 0 ||
                 strcmp(s.m[i].name, "n_fight") == 0) && !s.m[i].absent)
                return fail(7, "a metric with no column was given a number");
        }
        if (seen != (int)(sizeof want / sizeof want[0]))
            return fail(7, "a line of the summary is missing");
    }
    free(back);

    /* A report is written as its ten fields say, each in its place. */
    {
        static const char want[] =
            "seed\tcycle\ttick\tdetector\tid\tkind\tx\ty\tlast_act\t"
            "blocked\n"
            "1\t1\t100\tstuck\t7\tfolk\t2\t3\twander\twall\n"
            "4\t2\t9\tosc\t12\tfolk\t8\t1\tflee\tcreature\n";
        static char got[512];
        report two[2];
        FILE *in;
        size_t len;

        memset(two, 0, sizeof two);
        two[0].seed = 1;
        two[0].cycle = 1;
        two[0].tick = 100;
        two[0].det = DET_STUCK;
        two[0].id = 7;
        two[0].kind = hamlet_defs_kind_id("folk");
        two[0].x = 2;
        two[0].y = 3;
        two[0].chose = HAMLET_CHOSE_WANDER;
        two[0].block = HAMLET_BLOCK_WALL;
        two[1] = two[0];
        two[1].seed = 4;
        two[1].cycle = 2;
        two[1].tick = 9;
        two[1].det = DET_OSC;
        two[1].id = 12;
        two[1].x = 8;
        two[1].y = 1;
        two[1].chose = HAMLET_CHOSE_FLEE;
        two[1].block = HAMLET_BLOCK_CREATURE;
        snprintf(path, sizeof path, "%s/two.rep", dir);
        if (write_reports(path, two, 2) != 0 || (in = fopen(path, "r")) == NULL)
            return fail(SETUP_FAILED, "two reports were not written");
        len = fread(got, 1, sizeof got - 1, in);
        fclose(in);
        got[len] = '\0';
        if (strcmp(got, want) != 0)
            return fail(7, "a report's fields are not each in its place");
    }

    /* Counts too large to add up are not added up: the summary says
     * so and gives no numbers. */
    snprintf(path, sizeof path, "%s/huge.tsv", dir);
    if (write_text(path, "seed\tcycle\tend_tick\toutcome\tn_fight\n"
                   "1\t1\t600\tboth\t9000000000000\n"
                   "1\t2\t600\tboth\t1\n") != 0)
        return fail(SETUP_FAILED, "a file was not written");
    if (read_rows(path, &back, &n, have) != 0 || n != 2 ||
        summarize(back, n, have, &s) != -2)
        return fail(7, "a sum past the limit was summed");
    free(back);

    /* Not rows files: each is refused, by its line. */
    {
#define CORE "seed\tcycle\tend_tick\toutcome"
        static const char *const bad[] = {
            "",                                 /* nothing at all */
            "# only a comment\n",
            "seed\tcycle\tend_tick\n1\t1\t600\n",    /* no outcome */
            "cycle\tend_tick\toutcome\n1\t600\tboth\n", /* no seed */
            "seed\tcycle\toutcome\n1\t1\tboth\n",   /* no end tick */
            "seed\tend_tick\toutcome\n1\t600\tboth\n", /* no cycle */
            CORE "\n1\t1\t-\tboth\n",              /* "-" where a count goes */
            CORE "\tpeak_pop\n1\t1\t600\tboth\t-\n",
            CORE "\n1\t1\t600\n",              /* a field short */
            CORE "\n1\t1\t600\tboth\t3\n",     /* a field over */
            CORE "\n1\tx\t600\tboth\n",        /* not a number */
            CORE "\n1\t-2\t600\tboth\n",
            CORE "\n1\t1\t600\tdraw\n",        /* not an outcome */
            CORE "\tseed\n1\t1\t600\tboth\t1\n", /* a column twice */
            CORE "\tgone_tick\n1\t1\t600\tf0\t-\n2\t1\t600\tf0\t--\n",
            CORE "\n1\t1\t600\tboth\n1\t1\t600\tboth\n",  /* a cycle twice */
            CORE "\n2\t1\t600\tboth\n1\t8\t600\tboth\n",  /* out of order */
            CORE "\tn_fight\n1\t1\t600\tboth\t9000000000001\n", /* too large */
            CORE "\n1\t1\t600\tboth"           /* no line end */
        };
#undef CORE

        for (i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++) {
            snprintf(path, sizeof path, "%s/bad%d.tsv", dir, i);
            if (write_text(path, bad[i]) != 0)
                return fail(SETUP_FAILED, "a file was not written");
            back = NULL;
            if (read_rows(path, &back, &n, have) != -1)
                return fail(8, "a file that is not rows was read as rows");
            free(back);
        }
    }
    snprintf(path, sizeof path, "%s/none.tsv", dir);
    if (read_rows(path, &back, &n, have) != -1)
        return fail(9, "a file that is not there was read");
    sink_clear(&keep);
    return 0;
}

/* What a worker writes is a tag and a struct, again and again. The
 * process that reads them keeps each whole record and fails on a pipe
 * that ends in the middle of one, or holds something else. */
static int collect_one(const void *bytes, size_t len, size_t *rows,
                       size_t *reps)
{
    sink keep;
    int p[2], rc;

    memset(&keep, 0, sizeof keep);
    if (pipe(p) != 0 || write(p[1], bytes, len) != (ssize_t)len ||
        close(p[1]) != 0)
        return -2;
    rc = collect(&p[0], 1, &keep);
    *rows = keep.nrows;
    *reps = keep.nreps;
    sink_clear(&keep);
    return rc;
}

static int mode_collect(void)
{
    unsigned char buf[2 * (sizeof(int) + sizeof(row)) + sizeof(report)];
    size_t rows, reps, len = 0;
    int tag;
    row r;
    report p;

    memset(&r, 0, sizeof r);
    memset(&p, 0, sizeof p);
    tag = 0;
    memcpy(buf + len, &tag, sizeof tag);
    len += sizeof tag;
    memcpy(buf + len, &r, sizeof r);
    len += sizeof r;
    tag = 1;
    memcpy(buf + len, &tag, sizeof tag);
    len += sizeof tag;
    memcpy(buf + len, &p, sizeof p);
    len += sizeof p;
    if (collect_one(buf, len, &rows, &reps) != 0 || rows != 1 || reps != 1)
        return fail(1, "a row and a report down a pipe were not kept");
    if (collect_one(buf, 0, &rows, &reps) != 0 || rows != 0 || reps != 0)
        return fail(2, "a worker with nothing to say was a failure");
    /* Cut short: in a tag, and in the middle of a row. */
    if (collect_one(buf, 2, &rows, &reps) != -1)
        return fail(3, "a pipe that ends inside a tag was taken as whole");
    if (collect_one(buf, sizeof tag + sizeof r / 2, &rows, &reps) != -1)
        return fail(3, "a pipe that ends inside a row was taken as whole");
    if (collect_one(buf, len - 1, &rows, &reps) != -1 || rows != 1)
        return fail(3, "a pipe that ends inside a report was taken as whole");
    /* Something that is neither. */
    tag = 7;
    memcpy(buf, &tag, sizeof tag);
    if (collect_one(buf, len, &rows, &reps) != -1)
        return fail(4, "a tag that is neither kind was read as a record");

    /* How a worker ended is asked of the worker, not of its pipe: one
     * that left well, one that said it failed, one that a signal
     * stopped, and a good one beside a bad one. */
    {
        int pids[2], how;

        for (how = 0; how < 3; how++) {
            pids[0] = (int)fork();
            if (pids[0] < 0)
                return fail(SETUP_FAILED, "no fork");
            if (pids[0] == 0) {
                if (how == 2)
                    raise(SIGKILL);
                _exit(how);
            }
            if (reap(pids, 1) != (how == 0 ? 0 : -1))
                return fail(5, "a worker's end was misread");
        }
        for (how = 0; how < 2; how++) {
            pids[how] = (int)fork();
            if (pids[how] < 0)
                return fail(SETUP_FAILED, "no fork");
            if (pids[how] == 0)
                _exit(how);
        }
        if (reap(pids, 2) != -1 || reap(pids, 0) != 0)
            return fail(5, "a failed worker among good ones was missed");
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    columns_init();
    if (strcmp(mode, "lead") == 0)
        return mode_lead();
    if (strcmp(mode, "percentile") == 0)
        return mode_percentile();
    if (strcmp(mode, "stuck") == 0)
        return mode_stuck();
    if (strcmp(mode, "osc") == 0)
        return mode_osc();
    if (strcmp(mode, "monitor") == 0)
        return mode_monitor();
    if (strcmp(mode, "conserve") == 0)
        return mode_conserve();
    if (strcmp(mode, "ends") == 0)
        return mode_ends();
    if (strcmp(mode, "collect") == 0)
        return mode_collect();
    if (strcmp(mode, "world") == 0)
        return mode_world();
    if (strcmp(mode, "stopped") == 0)
        return mode_stopped();
    if (strcmp(mode, "rows") == 0)
        return mode_rows(argc > 2 ? argv[2] : NULL);
    return fail(BAD_MODE, "usage: batch_unit lead|percentile|stuck|osc|"
                "monitor|conserve|ends|collect|world|stopped|rows DIR");
}
