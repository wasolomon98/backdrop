/*
 * test/tuning.c -- request 05: the world's tunables and the view that
 * carries them. Compiled by test.sh; not part of the hamlet binary.
 * Modes, one law each:
 *   table    the tunables by number and by name: defaults, ranges,
 *            get and set
 *   same     a world with no tuning, with NULL and with the defaults
 *            is one world
 *   effect   each tunable changes the thing it names, and no other
 *            world
 *   refuse   a value out of range: no world, no view change, no crash
 *   view     a view carries its tuning into every cycle, and a cycle
 *            is cycle_ticks long
 *   noworld  a view with no world retries its load once per cycle of
 *            its own tuned length
 *   sizes    prints sizeof hamlet_world and hamlet_view (for a packet)
 */

/* Standard Headers */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Local Headers */
#include "cage.h"
#include "hamlet_defs.h"
#include "hamlet_view.h"
#include "hamlet_world.h"

enum {
    SETUP_FAILED = 90,
    BAD_MODE = 91
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "tuning: %s\n", what);
    return code;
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

static int living(const hamlet_world *w)
{
    int i, n = 0;

    for (i = 0; i < HAMLET_MAX_ACTORS; i++)
        n += w->actors[i].alive != 0;
    return n;
}

/* How many events of this verb the log holds with this subject. */
static int did(const hamlet_world *w, int verb, int subj)
{
    hamlet_log_event e;
    int i, n = 0;

    for (i = 0; i < hamlet_log_len(w); i++) {
        if (hamlet_log_event_at(w, i, &e) == 0 && e.verb == verb &&
            e.subj == subj)
            n++;
    }
    return n;
}

/* The tick of the first fight event, looking after every tick up to
 * `ticks`; -1 if there was none. */
static long long first_fight(hamlet_world *w, int ticks)
{
    hamlet_log_event e;
    int t, i;

    for (t = 0; t < ticks; t++) {
        hamlet_world_tick(w);
        for (i = 0; i < hamlet_log_len(w); i++) {
            if (hamlet_log_event_at(w, i, &e) == 0 &&
                e.verb == HAMLET_VERB_FIGHT)
                return e.tick;
        }
    }
    return -1;
}

/* --------------------------------------------------------------------------- */

static int mode_table(void)
{
    static const struct {
        const char *name;
        int lo, hi, def;
    } want[HAMLET_NTUNE] = {
        { "hp_start", 1, 1000, 6 },
        { "str_start", 0, 1000, 2 },
        { "grow_every", 1, 1000000, 10 },
        { "spawn_mod", 1, 1000000, 8 },
        { "village_cap", 0, 64, 16 },
        { "agg_fight", 0, 101, 50 },
        { "cycle_ticks", 1, 10000000, 600 }
    };
    hamlet_tuning t, keep;
    int i, lo, hi;

    if (HAMLET_NTUNE != 7 || sizeof t != HAMLET_NTUNE * sizeof(int))
        return fail(1, "the struct is not seven numbers");
    if (HAMLET_HP_START != 6 || HAMLET_STR_START != 2 ||
        HAMLET_GROW_EVERY != 10 || HAMLET_SPAWN_MOD != 8 ||
        HAMLET_VILLAGE_CAP != 16 || HAMLET_AGG_FIGHT != 50 ||
        HAMLET_CYCLE_TICKS != 600)
        return fail(1, "a default constant moved");
    memset(&t, 0x55, sizeof t);
    hamlet_tuning_default(&t);
    if (t.hp_start != 6 || t.str_start != 2 || t.grow_every != 10 ||
        t.spawn_mod != 8 || t.village_cap != 16 || t.agg_fight != 50 ||
        t.cycle_ticks != 600)
        return fail(2, "the defaults are not today's constants");
    for (i = 0; i < HAMLET_NTUNE; i++) {
        if (hamlet_tuning_name(i) == NULL ||
            strcmp(hamlet_tuning_name(i), want[i].name) != 0 ||
            hamlet_tuning_find(want[i].name) != i ||
            hamlet_tuning_get(&t, i) != want[i].def)
            return fail(3, "a tunable is not at its number and name");
        lo = hi = -7;
        if (hamlet_tuning_range(i, &lo, &hi) != 0 || lo != want[i].lo ||
            hi != want[i].hi || hamlet_tuning_range(i, NULL, NULL) != 0)
            return fail(4, "a tunable's range changed");
        /* Both ends are taken, one past either is not, and a refusal
         * leaves the struct as it was. */
        keep = t;
        if (hamlet_tuning_set(&t, i, (long long)lo - 1) != -1 ||
            hamlet_tuning_set(&t, i, (long long)hi + 1) != -1 ||
            hamlet_tuning_set(&t, i, 1LL << 40) != -1 ||
            memcmp(&t, &keep, sizeof t) != 0)
            return fail(5, "a value out of range was set");
        if (hamlet_tuning_set(&t, i, lo) != 0 ||
            hamlet_tuning_get(&t, i) != lo || hamlet_tuning_check(&t) != -1 ||
            hamlet_tuning_set(&t, i, hi) != 0 ||
            hamlet_tuning_get(&t, i) != hi || hamlet_tuning_check(&t) != -1)
            return fail(6, "an end of a range was not taken");
        t = keep;
    }
    if (t.hp_start != hamlet_tuning_get(&t, 0) ||
        t.cycle_ticks != hamlet_tuning_get(&t, HAMLET_NTUNE - 1))
        return fail(7, "a number does not reach its field");
    if (hamlet_tuning_name(-1) != NULL ||
        hamlet_tuning_name(HAMLET_NTUNE) != NULL ||
        hamlet_tuning_find("hp") != -1 || hamlet_tuning_find("") != -1 ||
        hamlet_tuning_find(NULL) != -1 ||
        hamlet_tuning_get(&t, HAMLET_NTUNE) != 0 ||
        hamlet_tuning_get(NULL, 0) != 0 ||
        hamlet_tuning_range(-1, &lo, &hi) != -1 ||
        hamlet_tuning_range(HAMLET_NTUNE, &lo, &hi) != -1 ||
        hamlet_tuning_set(&t, -1, 5) != -1 ||
        hamlet_tuning_set(&t, HAMLET_NTUNE, 5) != -1 ||
        hamlet_tuning_set(NULL, 0, 5) != -1)
        return fail(8, "a number that is not a tunable was taken for one");
    /* check names the first value that is out of range. */
    t.spawn_mod = 0;
    t.agg_fight = 102;
    if (hamlet_tuning_check(&t) != 3)
        return fail(9, "check did not name the first bad value");
    t.spawn_mod = 8;
    if (hamlet_tuning_check(&t) != 5)
        return fail(9, "check did not name the bad value");
    return 0;
}

static int mode_same(void)
{
    static hamlet_world a, b, c, d;
    hamlet_tuning def;
    int t;

    hamlet_tuning_default(&def);
    if (hamlet_world_init(&a, 1) != 0 ||
        hamlet_world_init_tuned(&b, 1, NULL) != 0 ||
        hamlet_world_init_tuned(&c, 1, &def) != 0)
        return fail(SETUP_FAILED, "a world did not begin");
    if (memcmp(&a.tune, &def, sizeof def) != 0)
        return fail(1, "a world with no tuning does not hold the defaults");
    for (t = 0; t <= 700; t++) {
        if (memcmp(&a, &b, sizeof a) != 0 || memcmp(&a, &c, sizeof a) != 0)
            return fail(2, "no tuning, NULL and the defaults are not one world");
        hamlet_world_tick(&a);
        hamlet_world_tick(&b);
        hamlet_world_tick(&c);
    }
    /* A world may be begun again from its own tuning. */
    def.hp_start = 9;
    if (hamlet_world_init_tuned(&d, 5, &def) != 0 ||
        hamlet_world_init_tuned(&d, 5, &d.tune) != 0 || d.tune.hp_start != 9 ||
        cage_actor(&d, 1) == NULL || cage_actor(&d, 1)->hp != 9)
        return fail(3, "a world could not begin again from its own tuning");
    /* And a plain init goes back to the defaults. */
    if (hamlet_world_init(&d, 5) != 0 || d.tune.hp_start != 6 ||
        cage_actor(&d, 1)->hp != 6)
        return fail(4, "a plain init kept the last tuning");
    return 0;
}

static int mode_effect(void)
{
    static hamlet_world w, plain;
    const hamlet_tile *brush;
    hamlet_tuning t;
    hamlet_actor *a, *b;
    int i, peak;

    /* hp_start and str_start: what a founder begins with. */
    hamlet_tuning_default(&t);
    t.hp_start = 9;
    t.str_start = 5;
    if (hamlet_world_init_tuned(&w, 1, &t) != 0)
        return fail(SETUP_FAILED, "a world did not begin");
    a = cage_actor(&w, 1);
    b = cage_actor(&w, 2);
    if (a == NULL || b == NULL || a->hp != 9 || b->hp != 9 || a->str != 5 ||
        b->str != 5)
        return fail(1, "hp_start or str_start did not reach the founders");

    /* hp_start is also where healing stops: a hurt creature left
     * alone gains 1 every 20 ticks up to it, and no further. (Alone:
     * the village is capped at one, or a newborn takes the cage's
     * other tile, and whether it is friend or enemy is the dice's.) */
    hamlet_tuning_default(&t);
    t.hp_start = 9;
    t.village_cap = 1;
    if (hamlet_world_init_tuned(&w, 1, &t) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "a caged world did not begin");
    cage_actor(&w, 2)->alive = 0;
    a = cage_actor(&w, 1);
    a->hp = 5;
    for (i = 0; i < 100; i++)
        hamlet_world_tick(&w);
    if (a->hp != 9)
        return fail(1, "a hurt creature did not heal up to hp_start");
    t.hp_start = 4;
    if (hamlet_world_init_tuned(&w, 1, &t) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "a caged world did not begin");
    cage_actor(&w, 2)->alive = 0;
    a = cage_actor(&w, 1);
    for (i = 0; i < 100; i++)
        hamlet_world_tick(&w);
    if (a->hp != 4)
        return fail(1, "a creature healed past its hp_start");

    /* It is what a mind measures its hurt by. Badly hurt beside an
     * enemy, a creature flees the harder the further it is below full
     * health: at 2 of 3 that is less than a great hunger with food
     * underfoot, and it eats; at 2 of 6 it would have fled. */
    hamlet_tuning_default(&t);
    t.hp_start = 3;
    if (hamlet_world_init_tuned(&w, 1, &t) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "a caged world did not begin");
    brush = hamlet_defs_tile(hamlet_defs_tile_id("brush"));
    if (brush == NULL)
        return fail(SETUP_FAILED, "the tables have no brush");
    village(&w)->tile[2][2] = brush->glyph;
    a = cage_actor(&w, 1);
    a->hp = 2;
    a->need[HAMLET_NEED_HUNGER] = 100;
    hamlet_world_tick(&w);
    if (did(&w, HAMLET_VERB_EAT, 1) != 1 || did(&w, HAMLET_VERB_FLEE, 1) != 0)
        return fail(1, "the urge to flee was not measured from hp_start");
    /* And, afraid and only lightly hurt, it flees if it is under full
     * health at all: 7 of 9 is, though 7 is over the old 6. */
    hamlet_tuning_default(&t);
    t.hp_start = 9;
    if (hamlet_world_init_tuned(&w, 1, &t) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "a caged world did not begin");
    a = cage_actor(&w, 1);
    a->hp = 7;
    a->need[HAMLET_NEED_SAFETY] = 60;
    hamlet_world_tick(&w);
    if (did(&w, HAMLET_VERB_FLEE, 1) != 1)
        return fail(1, "a creature under its hp_start and afraid did not flee");

    /* grow_every: ticks of age for one more strength. */
    hamlet_tuning_default(&t);
    t.grow_every = 3;
    if (hamlet_world_init_tuned(&w, 1, &t) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "a caged world did not begin");
    cage_actor(&w, 2)->alive = 0;
    for (i = 0; i < 7; i++)
        hamlet_world_tick(&w);
    if (cage_actor(&w, 1) == NULL || cage_actor(&w, 1)->str != 2 + 7 / 3)
        return fail(2, "grow_every did not set the pace of growing");

    /* spawn_mod 1 spawns on every tick; village_cap stops it there. */
    hamlet_tuning_default(&t);
    t.spawn_mod = 1;
    t.village_cap = 5;
    t.agg_fight = 101;
    if (hamlet_world_init_tuned(&w, 1, &t) != 0)
        return fail(SETUP_FAILED, "a world did not begin");
    peak = living(&w);
    for (i = 0; i < 3; i++)
        hamlet_world_tick(&w);
    if (living(&w) != 5)
        return fail(3, "spawn_mod 1 did not spawn on each of three ticks");
    for (i = 0; i < 40; i++) {
        hamlet_world_tick(&w);
        if (living(&w) > peak)
            peak = living(&w);
    }
    if (peak != 5)
        return fail(4, "village_cap did not stop the spawning at 5");
    t.village_cap = 0;
    if (hamlet_world_init_tuned(&w, 1, &t) != 0)
        return fail(SETUP_FAILED, "a world did not begin");
    for (i = 0; i < 40; i++)
        hamlet_world_tick(&w);
    if (living(&w) > 2 || w.next_id != 3)
        return fail(5, "a village_cap of 0 let something spawn");

    /* agg_fight: two caged enemies at full health trade blows from
     * the tick their aggression reaches it. It gains 1 a tick. */
    for (i = 0; i < 4; i++) {
        static const int at[4] = { 50, 30, 0, 101 };
        static const long long tick[4] = { 50, 30, 1, -1 };

        hamlet_tuning_default(&t);
        t.agg_fight = at[i];
        if (hamlet_world_init_tuned(&w, 1, &t) != 0 || cage_set(&w) != 0)
            return fail(SETUP_FAILED, "a caged world did not begin");
        if (first_fight(&w, 120) != tick[i])
            return fail(6, "agg_fight did not set the tick of the first blow");
    }

    /* It is also the aggression from which a creature goes for its
     * enemy. At 40, with agg_fight at 30, one at the end of a row of
     * four tiles walks straight down it, a tile a tick, toward an
     * enemy walled in far off; under the old 50 it would wander. */
    hamlet_tuning_default(&t);
    t.agg_fight = 30;
    if (hamlet_world_init_tuned(&w, 1, &t) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "a caged world did not begin");
    a = cage_actor(&w, 1);
    b = cage_actor(&w, 2);
    village(&w)->tile[2][1] = '.';
    village(&w)->tile[2][4] = '.';
    village(&w)->tile[9][9] = '.';
    a->x = 1;
    b->x = 9;
    b->y = 9;
    a->need[HAMLET_NEED_AGGRESSION] = 40;
    for (i = 0; i < 3; i++)
        hamlet_world_tick(&w);
    if (a->x != 4 || a->y != 2)
        return fail(6, "agg_fight did not set when a creature goes for its "
                    "enemy");

    /* cycle_ticks is carried by the world and read by none of its
     * rules: but for that one number, it is the plain world. */
    hamlet_tuning_default(&t);
    t.cycle_ticks = 50;
    if (hamlet_world_init_tuned(&w, 3, &t) != 0 ||
        hamlet_world_init(&plain, 3) != 0)
        return fail(SETUP_FAILED, "a world did not begin");
    for (i = 0; i < 300; i++) {
        hamlet_world_tick(&w);
        hamlet_world_tick(&plain);
    }
    if (w.tune.cycle_ticks != 50 || w.tick != 300)
        return fail(7, "the world lost its cycle_ticks, or stopped at it");
    w.tune.cycle_ticks = plain.tune.cycle_ticks;
    if (memcmp(&w, &plain, sizeof w) != 0)
        return fail(8, "cycle_ticks changed how the world played");
    return 0;
}

static int mode_refuse(void)
{
    static hamlet_world w, zero;
    static hamlet_view v, keep;
    hamlet_tuning t;
    int i, lo, hi, end;

    for (i = 0; i < HAMLET_NTUNE; i++) {
        (void)hamlet_tuning_range(i, &lo, &hi);
        for (end = 0; end < 2; end++) {
            hamlet_tuning_default(&t);
            /* Past the end by hand: set would refuse it. */
            if (i == 0)
                t.hp_start = end ? hi + 1 : lo - 1;
            else if (i == 1)
                t.str_start = end ? hi + 1 : lo - 1;
            else if (i == 2)
                t.grow_every = end ? hi + 1 : lo - 1;
            else if (i == 3)
                t.spawn_mod = end ? hi + 1 : lo - 1;
            else if (i == 4)
                t.village_cap = end ? hi + 1 : lo - 1;
            else if (i == 5)
                t.agg_fight = end ? hi + 1 : lo - 1;
            else
                t.cycle_ticks = end ? hi + 1 : lo - 1;
            if (hamlet_tuning_check(&t) != i)
                return fail(1, "check passed a value out of range");
            memset(&w, 0x5a, sizeof w);
            if (hamlet_world_init_tuned(&w, 1, &t) != -1 ||
                memcmp(&w, &zero, sizeof w) != 0)
                return fail(2, "a bad tuning made a world");
            hamlet_view_open(&v, 1);
            hamlet_view_seek(&v, 33);
            keep = v;
            if (hamlet_view_tune(&v, &t) != -1 ||
                memcmp(&v, &keep, sizeof v) != 0)
                return fail(3, "a bad tuning changed a view");
        }
    }
    /* The two that would divide by nothing. */
    hamlet_tuning_default(&t);
    t.spawn_mod = 0;
    if (hamlet_world_init_tuned(&w, 1, &t) != -1)
        return fail(4, "a spawn_mod of 0 made a world");
    hamlet_tuning_default(&t);
    t.grow_every = 0;
    if (hamlet_world_init_tuned(&w, 1, &t) != -1)
        return fail(4, "a grow_every of 0 made a world");
    /* A world that was refused is stopped, not broken. */
    hamlet_world_tick(&w);
    if (hamlet_world_error(&w, NULL) != HAMLET_ERR_INIT || w.tick != 0)
        return fail(5, "a refused world ticked");
    return 0;
}

static int mode_view(void)
{
    static hamlet_view v, plain, nul;
    hamlet_tuning t;
    hamlet_actor *a;

    /* An open sets the defaults, and a cycle is 600 ticks. */
    hamlet_view_open(&v, 1);
    hamlet_tuning_default(&t);
    if (memcmp(&v.tune, &t, sizeof t) != 0 ||
        memcmp(&v.w.tune, &t, sizeof t) != 0)
        return fail(1, "an open view does not hold the defaults");
    hamlet_view_seek(&v, 599);
    if (v.cycle != 1 || v.w.tick != 599)
        return fail(2, "a plain cycle is not 600 ticks");
    hamlet_view_seek(&v, 600);
    if (v.cycle != 2 || v.w.tick != 0)
        return fail(2, "a plain cycle is not 600 ticks");

    /* A view opened from the seed file holds them too. */
    hamlet_view_open_default(&plain);
    if (memcmp(&plain.tune, &t, sizeof t) != 0 ||
        memcmp(&plain.w.tune, &t, sizeof t) != 0 || !plain.ready)
        return fail(1, "a view opened by default does not hold the defaults");

    /* Tuned: the view begins again, and every cycle's world plays by
     * the tuning and lasts cycle_ticks. */
    t.cycle_ticks = 50;
    t.hp_start = 9;
    if (hamlet_view_tune(&v, &t) != 0 || v.cycle != 1 || v.total_ticks != 0 ||
        !v.ready || v.w.tick != 0 || memcmp(&v.tune, &t, sizeof t) != 0 ||
        memcmp(&v.w.tune, &t, sizeof t) != 0)
        return fail(3, "tuning a view did not begin it again with the tuning");
    a = cage_actor(&v.w, 1);
    if (a == NULL || a->hp != 9)
        return fail(3, "the first cycle's founders do not have the tuned hp");
    hamlet_view_seek(&v, 49);
    if (v.cycle != 1 || v.w.tick != 49)
        return fail(4, "a tuned cycle ended before its cycle_ticks");
    hamlet_view_seek(&v, 50);
    a = cage_actor(&v.w, 1);
    if (v.cycle != 2 || v.w.tick != 0 ||
        v.w.seed != hamlet_cycle_seed(1, 2) || a == NULL || a->hp != 9 ||
        memcmp(&v.w.tune, &t, sizeof t) != 0)
        return fail(5, "the second cycle did not reuse the tuning");
    hamlet_view_seek(&v, 149);
    if (v.cycle != 3 || v.w.tick != 49)
        return fail(6, "the third cycle is not 50 ticks on");
    /* A backward seek begins again and keeps the tuning. */
    hamlet_view_seek(&v, 10);
    if (v.cycle != 1 || v.w.tick != 10 || v.w.tune.hp_start != 9 ||
        v.tune.cycle_ticks != 50)
        return fail(7, "a backward seek lost the tuning");
    /* NULL takes a tuned view back to the defaults. */
    if (hamlet_view_tune(&v, NULL) != 0 || v.tune.cycle_ticks != 600 ||
        v.tune.hp_start != 6 || v.w.tune.hp_start != 6 || v.cycle != 1 ||
        v.total_ticks != 0)
        return fail(7, "NULL did not take a tuned view back to the defaults");
    hamlet_view_seek(&v, 599);
    if (v.cycle != 1)
        return fail(7, "a view back at the defaults has a short cycle");
    t.cycle_ticks = 50;
    t.hp_start = 9;
    if (hamlet_view_tune(&v, &t) != 0)
        return fail(SETUP_FAILED, "the view refused the tuning");
    /* A world that stops is timed on the display clock, and by the
     * tuned length too: its cycle is rerolled 50 ticks after it began. */
    hamlet_view_seek(&v, 60);
    if (v.cycle != 2 || v.w.tick != 10)
        return fail(7, "the view is not ten ticks into its second cycle");
    v.w.err = HAMLET_ERR_EVICT;
    hamlet_view_seek(&v, 99);
    if (v.cycle != 2 || v.w.tick != 10)
        return fail(7, "a stopped world's cycle ended early, or it ticked");
    hamlet_view_seek(&v, 100);
    if (v.cycle != 3 || v.w.tick != 0 || hamlet_world_error(&v.w, NULL) != 0)
        return fail(7, "a stopped world's tuned cycle was not rerolled on "
                    "time");
    /* NULL is the defaults again; and a view tuned with them, or with
     * NULL, is the view that was never tuned. */
    hamlet_view_open(&plain, 4);
    hamlet_view_open(&nul, 4);
    hamlet_view_open(&v, 4);
    hamlet_tuning_default(&t);
    if (hamlet_view_tune(&nul, NULL) != 0 || hamlet_view_tune(&v, &t) != 0)
        return fail(8, "the defaults were refused");
    hamlet_view_seek(&plain, 1300);
    hamlet_view_seek(&nul, 1300);
    hamlet_view_seek(&v, 1300);
    if (memcmp(&plain, &nul, sizeof plain) != 0 ||
        memcmp(&plain, &v, sizeof plain) != 0 || plain.cycle != 3)
        return fail(9, "a view tuned with the defaults is another view");
    return 0;
}

/* A view with no world: the tables do not load from HAMLET_DEFS, an
 * empty directory the sheet makes. The load is retried once per cycle
 * of the view's own length, so a view tuned to 40 ticks tries again
 * at 40 and not at 600. The sheet counts the attempts (the loader
 * names categories.txt once for each) and expects 4. */
static int mode_noworld(void)
{
    static hamlet_view v;
    hamlet_tuning t;
    long long k;

    hamlet_view_open(&v, 1);                            /* attempt 1 */
    if (v.ready)
        return fail(SETUP_FAILED, "the tables loaded from an empty dir");
    hamlet_tuning_default(&t);
    t.cycle_ticks = 40;
    if (hamlet_view_tune(&v, &t) != 0 || v.ready ||     /* attempt 2 */
        v.cycle != 1 || v.total_ticks != 0 || v.tune.cycle_ticks != 40)
        return fail(1, "a view with no world did not take the tuning");
    for (k = 1; k < 40; k++) {
        hamlet_view_seek(&v, k);
        if (v.ready || v.cycle != 1 || v.total_ticks != k)
            return fail(2, "the clock did not count without a world");
    }
    hamlet_view_seek(&v, 40);                           /* attempt 3 */
    if (v.ready || v.cycle != 2 || v.total_ticks != 40)
        return fail(3, "no retry at the end of the tuned cycle");
    hamlet_view_seek(&v, 79);
    if (v.ready || v.cycle != 2 || v.total_ticks != 79)
        return fail(4, "cycle 2 is not timed from its own boundary");
    /* Nine boundaries in one jump: one attempt, and cycle 11. */
    hamlet_view_seek(&v, 10 * 40 + 5);                  /* attempt 4 */
    if (v.ready || v.cycle != 11 || v.total_ticks != 10 * 40 + 5)
        return fail(5, "a long jump did not land on cycle 11");
    return 0;
}

static int mode_sizes(void)
{
    printf("hamlet_actor %zu\nhamlet_world %zu\nhamlet_view %zu\n"
           "hamlet_tuning %zu\n", sizeof(hamlet_actor), sizeof(hamlet_world),
           sizeof(hamlet_view), sizeof(hamlet_tuning));
    return 0;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "table") == 0)
        return mode_table();
    if (strcmp(mode, "same") == 0)
        return mode_same();
    if (strcmp(mode, "effect") == 0)
        return mode_effect();
    if (strcmp(mode, "refuse") == 0)
        return mode_refuse();
    if (strcmp(mode, "view") == 0)
        return mode_view();
    if (strcmp(mode, "noworld") == 0)
        return mode_noworld();
    if (strcmp(mode, "sizes") == 0)
        return mode_sizes();
    return fail(BAD_MODE, "usage: tuning table|same|effect|refuse|view|"
                "noworld|sizes");
}
