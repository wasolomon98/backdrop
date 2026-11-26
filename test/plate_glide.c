/*
 * test/plate_glide.c -- the walk rate future movement animations sync
 * to, and the integer pose between two ticks. Compiled by test.sh.
 * The tick itself is unchanged.
 */
#include <stdio.h>
#include <string.h>

#include "hamlet_defs.h"
#include "hamlet_plate.h"

static int fails;

static void bad(const char *what)
{
    fprintf(stderr, "plate-glide: fail: %s\n", what);
    fails++;
}

/* Folk walk at 1400 mm a second: kind speed, and mm_per_tick * 1000
 * / tick_ms on the plate. */
static void t_rate(void)
{
    hamlet_plate p;
    const hamlet_tab_time *tm;
    const hamlet_edition *e;
    int folk, why = 0;

    folk = hamlet_defs_kind_id("folk");
    if (hamlet_tab_glide_mm_s(folk) != 1400)
        bad("folk glide is not 1400 mm a second");
    if (hamlet_tab_glide_mm_s(-1) != 0)
        bad("a missing kind was given a rate");
    memset(&p, 0, sizeof p);
    if (hamlet_plate_open(&p, 1, "e1", &why) != 0) {
        bad("open");
        return;
    }
    tm = hamlet_tab_time_get();
    e = hamlet_tab_edition(0);
    if (tm == NULL || e == NULL || tm->tick_ms != 250 ||
        e->mm_per_tick != 350)
        bad("the time table or the edition is not as worked by hand");
    if (hamlet_plate_glide_mm_s(&p) != 1400)
        bad("the plate's glide is not 1400 mm a second");
    if (e->mm_per_tick * 1000 / tm->tick_ms !=
        hamlet_plate_glide_mm_s(&p))
        bad("the plate's glide is not mm_per_tick * 1000 / tick_ms");
    hamlet_plate_close(&p);
}

/* Integer lerp: mid-phases sit between the points, and the last
 * phase is the current point exactly. */
static void t_point(void)
{
    hamlet_creature c;
    int x, y, z, k;

    memset(&c, 0, sizeof c);
    c.id = 1;
    c.mx = 1500;
    c.my = 2500;
    c.mz = 1000;
    hamlet_plate_glide_point(&c, 1, 500, 2500, 1000, 1, 1, &x, &y, &z);
    if (x != 1500 || y != 2500 || z != 1000)
        bad("phases 1 is not the current point");
    hamlet_plate_glide_point(&c, 2, 500, 2500, 1000, 2, 4, &x, &y, &z);
    if (x != 1500 || y != 2500 || z != 1000)
        bad("a previous id that is not this body still interpolated");
    for (k = 1; k <= 4; k++) {
        int want = 500 + (1500 - 500) * k / 4;

        hamlet_plate_glide_point(&c, 1, 500, 2500, 1000, k, 4, &x, &y, &z);
        if (x != want || y != 2500 || z != 1000) {
            bad("a forward phase is not the integer point");
            break;
        }
    }
    if (x != 1500)
        bad("phase == phases is not the current point exactly");
    /* Back the other way, through zero. */
    hamlet_plate_glide_point(&c, 1, 1500, 2500, 1000, 1, 4, &x, &y, &z);
    /* current is 1500; this call uses c->mx as the end, prev 1500:
     * stays put. Set current back. */
    c.mx = 500;
    hamlet_plate_glide_point(&c, 1, 1500, 2500, 1000, 1, 4, &x, &y, &z);
    if (x != 1500 + (500 - 1500) * 1 / 4)
        bad("a backward phase is not the integer point");
    hamlet_plate_glide_point(&c, 1, 1500, 2500, 1000, 4, 4, &x, &y, &z);
    if (x != 500)
        bad("the last backward phase is not the current point");
}

/* Two silent day-long runs of seed 1 stay byte-identical; reading
 * the glide point does not change the tick. */
static void t_tick_unchanged(void)
{
    hamlet_plate a, b;
    char ha[65], hb[65];
    const hamlet_creature *c;
    int why = 0, x, y, z;
    long long t;

    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    if (hamlet_plate_open(&a, 1, "e1", &why) != 0 ||
        hamlet_plate_open(&b, 1, "e1", &why) != 0) {
        bad("open seed");
        return;
    }
    for (t = 0; t < 16; t++) {
        int px = 0, py = 0, pz = 0, pid = 0;

        c = a.ncreature > 0 ? &a.creature[0] : NULL;
        if (c != NULL && c->id != 0) {
            pid = c->id;
            px = c->mx;
            py = c->my;
            pz = c->mz;
        }
        if (hamlet_plate_tick(&a) != 0 || hamlet_plate_tick(&b) != 0) {
            bad("tick");
            hamlet_plate_close(&a);
            hamlet_plate_close(&b);
            return;
        }
        if (c != NULL)
            hamlet_plate_glide_point(c, pid, px, py, pz, 2, 4, &x, &y, &z);
    }
    hamlet_plate_hash(&a, ha);
    hamlet_plate_hash(&b, hb);
    if (strcmp(ha, hb) != 0)
        bad("reading a glide point changed the tick");
    hamlet_plate_close(&a);
    hamlet_plate_close(&b);
}

int main(void)
{
    if (hamlet_tables_load() != 0) {
        fprintf(stderr, "plate-glide: the tables did not load\n");
        return 1;
    }
    t_rate();
    t_point();
    t_tick_unchanged();
    return fails != 0;
}
