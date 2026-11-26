/*
 * test/plate_fall.c -- a felled tree's fall: the hinged-rod stepper
 * (hamlet_hinge_fall_*, hamlet_hinge_sincos, hamlet_hinge_dir) against
 * a plain double-precision integration and libm, and the record the
 * plate keeps of each cut (hamlet_pfall) against the events. The
 * harness may use double; the library does not. Compiled by test.sh.
 */
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hamlet_defs.h"
#include "hamlet_hinge.h"
#include "hamlet_plate.h"
#include "hamlet_plate_in.h"

static int fails;

static void bad(const char *what)
{
    fprintf(stderr, "plate-fall: fail: %s\n", what);
    fails++;
}

#define PI 3.14159265358979323846

static void t_trig(void)
{
    int32_t s, c, x, y;
    long th, h;
    int worst = 0;

    for (th = -617661; th <= 617661; th += 997) {
        double a = (double)th / 65536.0;
        int es, ec;

        hamlet_hinge_sincos((int32_t)th, &s, &c);
        es = abs((int)s - (int)lround(65536.0 * sin(a)));
        ec = abs((int)c - (int)lround(65536.0 * cos(a)));
        if (es > worst)
            worst = es;
        if (ec > worst)
            worst = ec;
    }
    if (worst > 3)
        bad("sine or cosine is more than 3 units of 1/65536 off libm");
    worst = 0;
    for (h = 0; h < 65536; h += 61) {
        double a = (double)h * 2.0 * PI / 65536.0;
        int ex, ey;

        hamlet_hinge_dir((hamlet_heading)h, &x, &y);
        ex = abs((int)x - (int)lround(65536.0 * cos(a)));
        ey = abs((int)y - (int)lround(65536.0 * sin(a)));
        if (ex > worst)
            worst = ex;
        if (ey > worst)
            worst = ey;
    }
    if (worst > 4)
        bad("a heading's unit vector is more than 4 units off libm");
    hamlet_hinge_dir(0, &x, &y);
    if (x != 65536 || y != 0)
        bad("east is not (1, 0)");
    hamlet_hinge_dir(16384, &x, &y);
    if (x != 0 || y != 65536)
        bad("a quarter turn is not north");
    hamlet_hinge_dir(32768, &x, &y);
    if (x != -65536 || y != 0)
        bad("a half turn is not west");
    hamlet_hinge_dir(49152, &x, &y);
    if (x != 0 || y != -65536)
        bad("three quarters is not south");
    hamlet_hinge_sincos(0, &s, &c);
    if (s != 0 || c != 65536)
        bad("sin 0, cos 0");
    hamlet_hinge_sincos(0, NULL, NULL);
    hamlet_hinge_dir(0, NULL, NULL);
}

static void t_ground(void)
{
    static const unsigned L[5] = { 5600, 5600, 5600, 2000, 1000 };
    static const unsigned H[5] = { 0, 400, 1400, 500, 500 };
    int i;

    for (i = 0; i < 5; i++) {
        double want = (PI / 2.0 + asin((double)H[i] / (double)L[i])) * 65536.0;
        int got = hamlet_hinge_theta_ground(L[i], H[i]);

        if (abs(got - (int)lround(want)) > 10)
            bad("the landing angle is not pi / 2 + asin(stump / length)");
    }
    if (hamlet_hinge_theta_ground(499, 0) != 0 ||
        hamlet_hinge_theta_ground(64001, 0) != 0 ||
        hamlet_hinge_theta_ground(1000, 501) != 0 ||
        hamlet_hinge_fall_ms(499, 0, 6554) != 0 ||
        hamlet_hinge_fall_ms(1000, 501, 6554) != 0 ||
        hamlet_hinge_fall_theta(499, 0, 6554, 100) != 0)
        bad("a rod outside the supported range was not refused with 0");
    if (hamlet_hinge_theta_ground(500, 250) == 0 ||
        hamlet_hinge_theta_ground(64000, 32000) == 0)
        bad("the edges of the supported range were refused");
}

/* theta'' = k sin theta by plain double RK2 at 10 us, in rad, from a
 * tilt of tilt/65536 rad to the landing angle; time in ms, and the
 * angle at a time asked. */
static double ref_run(double len, double stump, double tilt, double at_ms,
                      double *theta_at)
{
    double k = 3.0 * 9.807 / (2.0 * len / 1000.0);
    double tg = PI / 2.0 + asin(stump / len), th = tilt, w = 0.0, t = 0.0;
    double dt = 1e-5;

    *theta_at = -1.0;
    while (th < tg) {
        double a1 = k * sin(th), w2 = w + 0.5 * dt * a1;
        double th2 = th + 0.5 * dt * w;
        double a2 = k * sin(th2);

        th += dt * w2;
        w += dt * a2;
        t += dt;
        if (*theta_at < 0.0 && t * 1000.0 >= at_ms)
            *theta_at = th;
    }
    if (*theta_at < 0.0)
        *theta_at = tg;
    return t * 1000.0;
}

static void t_time(void)
{
    static const unsigned L[3] = { 2000, 5600, 20000 };
    static const unsigned tilts[4] = { 655, 6554, 13107, 20000 };
    int i, j, s;

    for (i = 0; i < 3; i++) {
        uint32_t last = 0xFFFFFFFFu;

        for (j = 0; j < 4; j++) {
            for (s = 0; s < 3; s++) {
                unsigned stump = s == 0 ? 0 : s == 1 ? 400 : L[i] / 4;
                double th_at;
                double want = ref_run((double)L[i], (double)stump,
                                      (double)tilts[j] / 65536.0, 0.0,
                                      &th_at);
                uint32_t got = hamlet_hinge_fall_ms(L[i], stump,
                                                    (uint16_t)tilts[j]);

                if (got == 0 || got % HAMLET_HINGE_DT_MS != 0 ||
                    got >= HAMLET_HINGE_MS_MAX)
                    bad("a fall's time is zero, off the step, or at the cap");
                if (fabs((double)got - want) > 30.0 + want * 0.03)
                    bad("a fall's time is more than 3% and 30 ms off a plain integration");
                if (s == 1) {
                    if (got >= last)
                        bad("a bigger first tilt did not fall sooner");
                    last = got;
                }
            }
        }
    }
    /* A tilt of 0 is the least tilt, not a tree that never falls. */
    if (hamlet_hinge_fall_ms(5600, 400, 0) !=
        hamlet_hinge_fall_ms(5600, 400, HAMLET_HINGE_TILT_MIN) ||
        hamlet_hinge_fall_ms(5600, 400, 0) == 0)
        bad("a tilt of 0 did not fall as the least tilt");
    /* Pinned: the figures the view and the packet quote. */
    if (hamlet_hinge_fall_ms(5600, 400, 6554) != 2190)
        bad("the 5.6 m, 0.4 m, 0.1 rad fall is not 2190 ms");
}

static void t_theta(void)
{
    const uint32_t L = 5600, H = 400;
    const uint16_t tilt = 6554;
    uint32_t land = hamlet_hinge_fall_ms(L, H, tilt), t;
    int32_t last = -1, tg = hamlet_hinge_theta_ground(L, H), w;
    int worst = 0, i;
    static const double at[4] = { 400.0, 900.0, 1400.0, 1900.0 };

    if (hamlet_hinge_fall_theta(L, H, tilt, 0) != tilt)
        bad("a fall does not start at its tilt");
    for (t = 0; t <= land + 50; t++) {
        int32_t th = hamlet_hinge_fall_theta(L, H, tilt, t);

        if (th < last)
            bad("the tilt went back");
        if (last >= 0 && th - last > 320)
            bad("the tilt jumped more than 320 units in a millisecond");
        last = th;
    }
    if (hamlet_hinge_fall_theta(L, H, tilt, land) != tg ||
        hamlet_hinge_fall_theta(L, H, tilt, land + 60000u) != tg ||
        hamlet_hinge_fall_theta(L, H, tilt, 0xFFFFFFFFu) != tg)
        bad("a landed rod is not at the landing angle");
    if (hamlet_hinge_fall_theta(L, H, tilt, land - HAMLET_HINGE_DT_MS) >=
        tg)
        bad("the rod was down a step early");
    for (i = 0; i < 4; i++) {
        double th_at, ref;

        (void)ref_run((double)L, (double)H, (double)tilt / 65536.0, at[i],
                      &th_at);
        ref = th_at * 65536.0;
        w = abs(hamlet_hinge_fall_theta(L, H, tilt, (uint32_t)at[i]) -
                (int)lround(ref));
        if (w > worst)
            worst = w;
    }
    if (worst > 600)
        bad("the angle is more than 600 units (0.009 rad) off a plain integration");
    if (hamlet_hinge_fall_theta(L, H, tilt, 1000) != 17246)
        bad("theta at 1000 ms is not the pinned 17246");
}

/* FELL events, and the plate's record of each, as the ticks run. */
typedef struct {
    hamlet_plate *p;
    long long seen;
    int bad_record, bad_thing;
    struct {
        long long tick;
        int nx, ny, form;
        long count;
    } ev[128];
} spy;

static void on_event(const hamlet_pevent *e, void *arg)
{
    spy *s = arg;
    const hamlet_pfall *f;
    const hamlet_thing *t;

    if (e->verb != HAMLET_PEV_FELL)
        return;
    if (s->seen < 128) {
        s->ev[s->seen].tick = e->tick;
        s->ev[s->seen].nx = e->nx;
        s->ev[s->seen].ny = e->ny;
        s->ev[s->seen].form = e->form;
        s->ev[s->seen].count = e->count;
    }
    s->seen++;
    /* The record is written by the cut, before the events are told. */
    if (s->p->nfall != s->seen)
        s->bad_record = 1;
    f = &s->p->fall[(s->p->nfall - 1) % HAMLET_PLATE_FALLS];
    if (f->tick != e->tick || f->x != e->nx || f->y != e->ny ||
        f->trunk_form != e->form || f->ntrunk != e->count ||
        f->ml != e->ml)
        s->bad_record = 1;
    t = hamlet_pl_thing(s->p, e->thing);
    if (t == NULL || t->x != f->tx || t->y != f->ty ||
        t->form != f->trunk_form || t->count < f->ntrunk)
        s->bad_thing = 1;
}

/* While a bar is going over (its fall and the second it lies), no
 * piece of its trunk has been chopped: the view leaves that many
 * pieces out of the stack in the trunk's tile, and they are there. */
static int trunk_whole(hamlet_plate *p, uint32_t length_mm)
{
    const hamlet_tab_time *tm = hamlet_tab_time_get();
    long long q, first = p->nfall > HAMLET_PLATE_FALLS
                             ? p->nfall - HAMLET_PLATE_FALLS : 0;

    for (q = first; q < p->nfall; q++) {
        const hamlet_pfall *f = &p->fall[q % HAMLET_PLATE_FALLS];
        long long age_ms = (p->tick - (f->tick + 1)) * tm->tick_ms;
        uint32_t land = hamlet_hinge_fall_ms(length_mm,
                                             (uint32_t)f->stump_mm, f->tilt);
        long count = 0;
        int i;

        if (age_ms >= (long long)land + 1000)
            continue;
        for (i = 0; i < p->nthing; i++) {
            const hamlet_thing *t = &p->thing[i];

            if (t->id != 0 && t->holder == 0 && t->x == f->tx &&
                t->y == f->ty && t->form == f->trunk_form)
                count += t->count;
        }
        if (count < f->ntrunk)
            return 0;
    }
    return 1;
}

static void t_plate(void)
{
    hamlet_plate p;
    spy *s = calloc(1, sizeof *s);
    long long i, from;
    const hamlet_form *sf;
    int why = 0, first_bad = 0;

    if (s == NULL) {
        bad("no memory");
        return;
    }
    memset(&p, 0, sizeof p);
    if (hamlet_plate_open(&p, 1, "e1", &why) != 0) {
        bad("open");
        free(s);
        return;
    }
    sf = hamlet_tab_form(hamlet_tab_form_id("stump"));
    if (sf == NULL) {
        bad("no stump form");
        hamlet_plate_close(&p);
        free(s);
        return;
    }
    if (p.nfall != 0)
        bad("a fresh plate has a cut");
    s->p = &p;
    hamlet_plate_watching(&p, on_event, s);
    if (hamlet_plate_run(&p, 1757) != 1757 || s->seen != 0 || p.nfall != 0)
        bad("a cut was recorded before the first fell, tick 1757");
    if (hamlet_plate_run(&p, 1) != 1 || s->seen != 1 || p.nfall != 1)
        bad("the first fell, at tick 1757, was not recorded once");
    if (p.fall[0].tick != 1757 || p.fall[0].x != -5 || p.fall[0].y != 2 ||
        p.fall[0].ntrunk != 5 || p.fall[0].stump_mm != sf->size[2])
        bad("seed 1's first record is not tick 1757, tree (-5, 2), five pieces, the stump's height");
    if (p.fall[0].tilt < 6554 ||
        p.fall[0].tilt > 6554 + 8191)
        bad("the first lean is outside 0.1 to 0.225 rad");
    /* Six days: more cuts than the ring holds. */
    {
        const hamlet_form *tf = hamlet_tab_form(hamlet_tab_form_id("tree"));
        long long t;
        int whole = 1;

        if (tf == NULL)
            bad("no tree form");
        for (t = 1758; t < 34560 && tf != NULL; t++) {
            if (hamlet_plate_tick(&p) != 0) {
                bad("the plate stopped");
                break;
            }
            if (!trunk_whole(&p, (uint32_t)(tf->size[2] - sf->size[2])))
                whole = 0;
        }
        if (!whole)
            bad("a trunk was chopped while its tree was still going over");
    }
    if (s->seen < HAMLET_PLATE_FALLS + 1 || p.nfall != s->seen)
        bad("six days did not cut more trees than the ring holds, or the count and the events differ");
    if (s->bad_record)
        bad("a record is not its event (tick, tree, trunk, pieces, ml)");
    if (s->bad_thing)
        bad("a record's trunk tile does not hold its trunk");
    from = p.nfall - HAMLET_PLATE_FALLS;
    {
        int distinct = 0;

        for (i = from; i < p.nfall; i++)
            distinct += p.fall[i % HAMLET_PLATE_FALLS].tilt !=
                        p.fall[from % HAMLET_PLATE_FALLS].tilt;
        if (distinct == 0)
            bad("every cut leans the same: the tree's lean is not in the tilt");
    }
    for (i = from; i < p.nfall; i++) {
        const hamlet_pfall *f = &p.fall[i % HAMLET_PLATE_FALLS];

        if (f->tick != s->ev[i].tick || f->x != s->ev[i].nx ||
            f->y != s->ev[i].ny)
            first_bad = 1;
        if (f->tilt < 6554 ||
            f->tilt > 6554 + 8191 ||
            f->stump_mm != sf->size[2])
            first_bad = 1;
    }
    if (first_bad)
        bad("the ring's newest records are not the newest cuts, in order");
    hamlet_plate_close(&p);
    free(s);
}

/* The records are not state: the hash is that of a plate whose cuts
 * were forgotten, and two plates agree on them. */
static void t_not_state(void)
{
    hamlet_plate a, b;
    char ha[65], hb[65];
    int why = 0;
    long long i;

    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    if (hamlet_plate_open(&a, 1, "e1", &why) != 0 ||
        hamlet_plate_open(&b, 1, "e1", &why) != 0) {
        bad("open");
        return;
    }
    hamlet_plate_run(&a, 2000);
    hamlet_plate_run(&b, 2000);
    if (a.nfall < 1)
        bad("no cut by tick 2000");
    hamlet_plate_hash(&a, ha);
    memset(a.fall, 0xA5, sizeof a.fall);
    a.nfall = 99;
    hamlet_plate_hash(&a, hb);
    if (strcmp(ha, hb) != 0)
        bad("the state hash reads the cut records");
    hamlet_plate_hash(&b, hb);
    hamlet_plate_close(&a);
    memset(&a, 0, sizeof a);
    if (hamlet_plate_open(&a, 1, "e1", &why) != 0) {
        bad("open again");
        hamlet_plate_close(&b);
        return;
    }
    hamlet_plate_run(&a, 2000);
    for (i = 0; i < a.nfall && i < HAMLET_PLATE_FALLS; i++) {
        if (memcmp(&a.fall[i], &b.fall[i], sizeof a.fall[i]) != 0)
            bad("two plates of one seed keep different records");
    }
    if (a.nfall != b.nfall)
        bad("two plates of one seed cut different numbers of trees");
    hamlet_plate_close(&a);
    hamlet_plate_close(&b);
}

int main(void)
{
    t_trig();
    t_ground();
    t_time();
    t_theta();
    t_plate();
    t_not_state();
    return fails ? 1 : 0;
}
