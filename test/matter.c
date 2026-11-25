/*
 * test/matter.c -- fill, layout, convert, falls, items, carry, and
 * fall heading. Compiled by test.sh; not part of the hamlet binary.
 * Invocation: matter [name]. With no name, every case is run.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hamlet_matter.h"
#include "hamlet_fell.h"
#include "hamlet_hinge.h"

static int fails;

static void bad(const char *what)
{
    fprintf(stderr, "matter: fail: %s\n", what);
    fails++;
}

static uint32_t dens(uint16_t mat)
{
    /* Test densities only; not a material roster. */
    if (mat == 1)
        return 2;
    if (mat == 2)
        return 5;
    if (mat == 3)
        return 1;
    return 1;
}

static int layout_counts_ok(const hamlet_fill *f, const uint16_t *layout)
{
    unsigned i, c[256];
    unsigned m, n;

    memset(c, 0, sizeof(c));
    for (i = 0; i < HAMLET_TILE_UNITS; i++) {
        if (layout[i] != 0 && layout[i] < 256)
            c[layout[i]]++;
        else if (layout[i] >= 256)
            return 0;
    }
    n = 0;
    for (i = 0; i < f->nmat; i++) {
        m = f->slot[i].mat;
        if (m >= 256 || c[m] != f->slot[i].n)
            return 0;
        n += f->slot[i].n;
    }
    return n == f->used;
}

static int t_fill(void)
{
    hamlet_fill f;

    hamlet_fill_clear(&f);
    if (hamlet_fill_used(&f) != 0 || hamlet_fill_room(&f) != 64)
        bad("empty fill");
    if (hamlet_fill_add(&f, 1, 10) != 0)
        bad("add 10");
    if (hamlet_fill_add(&f, 2, 20) != 0)
        bad("add 20");
    if (hamlet_fill_add(&f, 1, 5) != 0)
        bad("add more of 1");
    if (hamlet_fill_count(&f, 1) != 15 || hamlet_fill_count(&f, 2) != 20)
        bad("counts after add");
    if (hamlet_fill_used(&f) != 35 || hamlet_fill_room(&f) != 29)
        bad("used/room");
    if (f.nmat != 2 || f.slot[0].mat != 1 || f.slot[1].mat != 2)
        bad("slots packed by id");
    if (hamlet_fill_add(&f, 3, 30) == 0)
        bad("should refuse 65th unit");
    if (hamlet_fill_add(&f, 3, 29) != 0)
        bad("fill to 64");
    if (hamlet_fill_room(&f) != 0)
        bad("full tile");
    if (hamlet_fill_add(&f, 3, 1) == 0)
        bad("refuse overfull");
    if (hamlet_fill_sub(&f, 2, 5) != 0)
        bad("sub");
    if (hamlet_fill_count(&f, 2) != 15 || hamlet_fill_used(&f) != 59)
        bad("after sub");
    if (hamlet_fill_sub(&f, 2, 16) == 0)
        bad("refuse over-sub");
    if (hamlet_fill_add(&f, 0, 1) == 0)
        bad("refuse mat 0");
    if (hamlet_fill_sub(&f, 2, 15) != 0)
        bad("clear mat 2");
    if (hamlet_fill_count(&f, 2) != 0 || f.nmat != 2)
        bad("mat 2 gone, 1 and 3 remain");
    return 0;
}

static int t_layout(void)
{
    hamlet_fill a, c;
    uint16_t la[HAMLET_TILE_UNITS], lb[HAMLET_TILE_UNITS], lc[HAMLET_TILE_UNITS];
    unsigned i, same, differ;

    hamlet_fill_clear(&a);
    hamlet_fill_add(&a, 1, 20);
    hamlet_fill_add(&a, 2, 13);
    c = a;
    hamlet_fill_layout(&a, la, 1, 3, 4, 5);
    hamlet_fill_layout(&a, lb, 1, 3, 4, 5);
    if (!layout_counts_ok(&a, la))
        bad("layout counts");
    same = 0;
    for (i = 0; i < HAMLET_TILE_UNITS; i++) {
        if (la[i] == lb[i])
            same++;
    }
    if (same != HAMLET_TILE_UNITS)
        bad("same seed and counts, same layout");
    hamlet_fill_layout(&c, lc, 2, 3, 4, 5);
    if (!layout_counts_ok(&c, lc))
        bad("other seed counts");
    differ = 0;
    for (i = 0; i < HAMLET_TILE_UNITS; i++) {
        if (la[i] != lc[i])
            differ++;
    }
    if (differ == 0)
        bad("different seed should differ");
    /* Changing counts changes the layout of the same seed. */
    if (hamlet_fill_add(&a, 3, 1) != 0)
        bad("add 3");
    hamlet_fill_layout(&a, lb, 1, 3, 4, 5);
    if (!layout_counts_ok(&a, lb) || hamlet_fill_count(&a, 3) != 1)
        bad("layout after count change");
    return 0;
}

static int t_convert(void)
{
    hamlet_fill f;

    hamlet_fill_clear(&f);
    hamlet_fill_add(&f, 1, 8);
    /* 8 of 1 -> 5 of 2, leftover 0. */
    if (hamlet_fill_convert(&f, 1, 2, 8, 5, 2) != 0)
        bad("convert all");
    if (hamlet_fill_count(&f, 1) != 0 || hamlet_fill_count(&f, 2) != 5)
        bad("convert result");
    hamlet_fill_clear(&f);
    hamlet_fill_add(&f, 1, 8);
    /* Convert 6, leftover 2, waste_min 3: expend leftover. */
    if (hamlet_fill_convert(&f, 1, 2, 6, 4, 3) != 0)
        bad("convert with waste");
    if (hamlet_fill_count(&f, 1) != 0 || hamlet_fill_count(&f, 2) != 4)
        bad("residue expended");
    hamlet_fill_clear(&f);
    hamlet_fill_add(&f, 1, 8);
    /* leftover 3, waste_min 3: keep leftover (not strictly smaller). */
    if (hamlet_fill_convert(&f, 1, 2, 5, 2, 3) != 0)
        bad("convert keep residue");
    if (hamlet_fill_count(&f, 1) != 3 || hamlet_fill_count(&f, 2) != 2)
        bad("residue kept");
    hamlet_fill_clear(&f);
    hamlet_fill_add(&f, 1, 4);
    if (hamlet_fill_convert(&f, 1, 2, 5, 1, 0) == 0)
        bad("refuse short source");
    hamlet_fill_clear(&f);
    hamlet_fill_add(&f, 1, 60);
    hamlet_fill_add(&f, 3, 4);
    /* 60 -> 8 would need used 4+8=12, fine; 60 -> 20 would be 4+20=24. */
    if (hamlet_fill_convert(&f, 1, 2, 60, 8, 0) != 0)
        bad("convert with room");
    hamlet_fill_clear(&f);
    hamlet_fill_add(&f, 1, 60);
    hamlet_fill_add(&f, 3, 4);
    /* used 64, convert 1 unit of 1 into 2 of 2: used becomes 65, refuse. */
    if (hamlet_fill_convert(&f, 1, 2, 1, 2, 0) == 0)
        bad("refuse convert over capacity");
    return 0;
}

static int t_fall(void)
{
    hamlet_mgrid g;
    hamlet_fill *c;
    hamlet_items it;
    hamlet_stack st;
    unsigned moved;

    if (hamlet_mgrid_init(&g, 3, 3, 4, dens) != 0) {
        bad("grid init");
        return 0;
    }
    /* Column at (1,1): z=0 full of 1, z=2 holds 10 of heavy 2 and
     * 10 of light 3, z=1 and z=3 empty. z=2 should pour into z=1
     * and rest there, because z=0 is full. Heaviest first. */
    c = hamlet_mgrid_at(&g, 1, 1, 0);
    hamlet_fill_add(c, 1, 64);
    c = hamlet_mgrid_at(&g, 1, 1, 2);
    hamlet_fill_add(c, 2, 10);
    hamlet_fill_add(c, 3, 10);
    hamlet_mgrid_touch(&g, 1, 1, 2);
    moved = hamlet_mgrid_settle(&g);
    if (moved != 20)
        bad("column poured 20 units");
    c = hamlet_mgrid_at(&g, 1, 1, 2);
    if (hamlet_fill_used(c) != 0)
        bad("source emptied");
    c = hamlet_mgrid_at(&g, 1, 1, 1);
    if (hamlet_fill_count(c, 2) != 10 || hamlet_fill_count(c, 3) != 10)
        bad("landed on the mid tile");
    c = hamlet_mgrid_at(&g, 1, 1, 0);
    if (hamlet_fill_used(c) != 64)
        bad("floor still full");
    if (g.harm_n == 0 || g.harm[0].mass != (5u * 10 + 1u * 10) ||
        g.harm[0].drop != 1 || g.harm[0].z != 1)
        bad("harm mass and drop");

    /* Partial room below: 4 room at z=0, 10 heavy + 10 light at z=1.
     * Heaviest take the room first. */
    hamlet_mgrid_free(&g);
    if (hamlet_mgrid_init(&g, 1, 1, 2, dens) != 0) {
        bad("grid init 2");
        return 0;
    }
    c = hamlet_mgrid_at(&g, 0, 0, 0);
    hamlet_fill_add(c, 1, 60);
    c = hamlet_mgrid_at(&g, 0, 0, 1);
    hamlet_fill_add(c, 2, 10);
    hamlet_fill_add(c, 3, 10);
    hamlet_mgrid_touch(&g, 0, 0, 1);
    hamlet_mgrid_settle(&g);
    c = hamlet_mgrid_at(&g, 0, 0, 0);
    if (hamlet_fill_count(c, 2) != 4 || hamlet_fill_count(c, 3) != 0)
        bad("heaviest took the four rooms");
    c = hamlet_mgrid_at(&g, 0, 0, 1);
    if (hamlet_fill_count(c, 2) != 6 || hamlet_fill_count(c, 3) != 10)
        bad("light left above");

    /* Items rest on the tile above their support, or at g->z0. */
    if (hamlet_items_init(&it, 4) != 0)
        bad("items init");
    memset(&st, 0, sizeof(st));
    st.form = 1;
    st.count = 1;
    st.volume = 3;
    st.place = HAMLET_PLACE_TILE;
    st.x = 0;
    st.y = 0;
    st.z = 1;
    st.ncomp = 1;
    st.comp[0].mat = 2;
    st.comp[0].n = 2;
    if (hamlet_items_add(&it, &st) < 0)
        bad("add item");
    /* z=0 is full; clearing z=1 leaves z=1 resting above z=0. */
    c = hamlet_mgrid_at(&g, 0, 0, 1);
    hamlet_fill_sub(c, 2, hamlet_fill_count(c, 2));
    hamlet_fill_sub(c, 3, hamlet_fill_count(c, 3));
    if (hamlet_items_fall(&it, &g) != 0 || it.s[0].z != 1)
        bad("item rests above filled z=0");
    /* Clear z=0 as well; item falls to the floor g->z0 (0). */
    c = hamlet_mgrid_at(&g, 0, 0, 0);
    hamlet_fill_sub(c, 1, hamlet_fill_count(c, 1));
    hamlet_fill_sub(c, 2, hamlet_fill_count(c, 2));
    if (hamlet_items_fall(&it, &g) != 1 || it.s[0].z != 0)
        bad("item fell to z=0 floor");
    hamlet_items_free(&it);
    hamlet_mgrid_free(&g);

    /* Negative z0 grid: both pour_down and hamlet_items_fall use g->z0. */
    if (hamlet_mgrid_init_at(&g, 1, 1, 4, 0, 0, -2, dens) != 0) {
        bad("grid init neg z0");
        return 0;
    }
    c = hamlet_mgrid_at(&g, 0, 0, -2);
    hamlet_fill_add(c, 1, 64);
    c = hamlet_mgrid_at(&g, 0, 0, 0);
    hamlet_fill_add(c, 2, 10);
    hamlet_mgrid_touch(&g, 0, 0, 0);
    if (hamlet_mgrid_settle(&g) != 10)
        bad("pour_down into negative z=-1");
    c = hamlet_mgrid_at(&g, 0, 0, -1);
    if (hamlet_fill_count(c, 2) != 10)
        bad("matter landed at z=-1 above full z=-2");
    /* Empty z=-2 and settle: matter at z=-1 pours down to g->z0 (-2). */
    c = hamlet_mgrid_at(&g, 0, 0, -2);
    hamlet_fill_sub(c, 1, 64);
    hamlet_mgrid_touch(&g, 0, 0, -1);
    if (hamlet_mgrid_settle(&g) != 10)
        bad("pour_down to z0=-2");
    c = hamlet_mgrid_at(&g, 0, 0, -2);
    if (hamlet_fill_count(c, 2) != 10)
        bad("matter landed at floor z0=-2");

    if (hamlet_items_init(&it, 4) != 0)
        bad("items init neg z0");
    st.z = 1;
    if (hamlet_items_add(&it, &st) < 0)
        bad("add item neg z0");
    /* z=-2 is non-empty (10 units), z=-1..1 are empty: falls to z=-1. */
    if (hamlet_items_fall(&it, &g) != 1 || it.s[0].z != -1)
        bad("item fell to z=-1 above support at z=-2");
    if (g.harm_n == 0 || g.harm[g.harm_n - 1].z != -1 ||
        g.harm[g.harm_n - 1].drop != 2)
        bad("harm recorded drop to z=-1");
    /* Clear z=-2: item falls to g->z0 = -2. */
    c = hamlet_mgrid_at(&g, 0, 0, -2);
    hamlet_fill_sub(c, 2, 10);
    if (hamlet_items_fall(&it, &g) != 1 || it.s[0].z != -2)
        bad("item fell to z0=-2 floor");
    hamlet_items_free(&it);
    hamlet_mgrid_free(&g);
    return 0;
}

static int fills_equal(const hamlet_fill *a, const hamlet_fill *b)
{
    unsigned i;

    if (a->nmat != b->nmat || a->used != b->used)
        return 0;
    for (i = 0; i < a->nmat; i++) {
        if (a->slot[i].mat != b->slot[i].mat || a->slot[i].n != b->slot[i].n)
            return 0;
    }
    return 1;
}

static int t_fall_det(void)
{
    hamlet_mgrid a, b;
    hamlet_fill *c;
    unsigned i, n;
    int ok;

    if (hamlet_mgrid_init(&a, 4, 1, 5, dens) != 0 ||
        hamlet_mgrid_init(&b, 4, 1, 5, dens) != 0) {
        bad("det init");
        hamlet_mgrid_free(&a);
        hamlet_mgrid_free(&b);
        return 0;
    }
    /* Two isolated columns, x=0 and x=3, same marks in the same order. */
    for (n = 0; n < 2; n++) {
        hamlet_mgrid *g = n == 0 ? &a : &b;

        c = hamlet_mgrid_at(g, 0, 0, 0);
        hamlet_fill_add(c, 1, 64);
        c = hamlet_mgrid_at(g, 0, 0, 3);
        hamlet_fill_add(c, 2, 16);
        c = hamlet_mgrid_at(g, 3, 0, 4);
        hamlet_fill_add(c, 3, 8);
        hamlet_mgrid_touch(g, 0, 0, 3);
        hamlet_mgrid_touch(g, 3, 0, 4);
        hamlet_mgrid_settle(g);
    }
    ok = 1;
    for (i = 0; i < a.w * a.d * a.h; i++) {
        if (!fills_equal(&a.tile[i], &b.tile[i]))
            ok = 0;
    }
    if (!ok)
        bad("two runs, same fills");
    if (a.harm_n != b.harm_n)
        bad("two runs, same harm count");
    else {
        for (i = 0; i < a.harm_n; i++) {
            if (a.harm[i].x != b.harm[i].x || a.harm[i].y != b.harm[i].y ||
                a.harm[i].z != b.harm[i].z ||
                a.harm[i].mass != b.harm[i].mass ||
                a.harm[i].drop != b.harm[i].drop)
                ok = 0;
        }
        if (!ok)
            bad("two runs, same harm order");
    }
    /* Isolated: matter from x=0 never appears at x=3's original
     * empty neighbours, and vice versa. x=0's 2 should be at z=1
     * (z=0 full). x=3's 3 should be at z=0. */
    c = hamlet_mgrid_at(&a, 0, 0, 1);
    if (hamlet_fill_count(c, 2) != 16 || hamlet_fill_count(c, 3) != 0)
        bad("column 0 stayed isolated");
    c = hamlet_mgrid_at(&a, 3, 0, 0);
    if (hamlet_fill_count(c, 3) != 8 || hamlet_fill_count(c, 2) != 0)
        bad("column 3 stayed isolated");
    hamlet_mgrid_free(&a);
    hamlet_mgrid_free(&b);
    return 0;
}

static int t_items(void)
{
    hamlet_items it;
    hamlet_stack bag, stone, extra;
    int bag_i, st_i;

    if (hamlet_items_init(&it, 8) != 0) {
        bad("items init");
        return 0;
    }
    memset(&bag, 0, sizeof(bag));
    bag.form = 10;
    bag.count = 1;
    bag.volume = 20;
    bag.capacity = 50;
    bag.place = HAMLET_PLACE_HELD;
    bag_i = hamlet_items_add(&it, &bag);
    if (bag_i < 0)
        bad("add bag");
    memset(&stone, 0, sizeof(stone));
    stone.form = 11;
    stone.count = 2;
    stone.volume = 10;
    stone.place = HAMLET_PLACE_IN;
    stone.parent = (uint32_t)bag_i + 1;
    stone.ncomp = 1;
    stone.comp[0].mat = 2;
    stone.comp[0].n = 4;
    if (hamlet_items_can_put(&it, (unsigned)bag_i, stone.volume * stone.count) != 0)
        bad("20 should fit in 50");
    st_i = hamlet_items_add(&it, &stone);
    if (st_i < 0)
        bad("add stone");
    if (hamlet_items_held_volume(&it, (unsigned)bag_i) != 20)
        bad("held volume 20");
    memset(&extra, 0, sizeof(extra));
    extra.form = 12;
    extra.count = 1;
    extra.volume = 40;
    extra.place = HAMLET_PLACE_IN;
    extra.parent = (uint32_t)bag_i + 1;
    if (hamlet_items_can_put(&it, (unsigned)bag_i, extra.volume) == 0)
        bad("40 more should not fit");
    /* A worn slot stores its part. */
    memset(&extra, 0, sizeof(extra));
    extra.form = 13;
    extra.count = 1;
    extra.volume = 5;
    extra.place = HAMLET_PLACE_WORN;
    extra.part = 7;
    if (hamlet_items_add(&it, &extra) < 0)
        bad("add worn");
    if (it.s[it.n - 1].part != 7 || it.s[it.n - 1].place != HAMLET_PLACE_WORN)
        bad("worn part stored");
    /* A non-container refuses a put. */
    if (hamlet_items_can_put(&it, (unsigned)st_i, 1) == 0)
        bad("non-container has no capacity");
    hamlet_items_free(&it);
    return 0;
}

static int t_carry(void)
{
    uint32_t allow;

    allow = hamlet_carry_allowance(10, 30000);
    if (allow != 30000)
        bad("allowance at baseline 10");
    allow = hamlet_carry_allowance(12, 30000);
    if (allow != 36000)
        bad("allowance scales with strength");
    allow = hamlet_carry_allowance(5, 30000);
    if (allow != 15000)
        bad("allowance at strength 5");
    if (hamlet_carry_excess(15000, 15000) != 0)
        bad("excess at the cap is 0");
    if (hamlet_carry_excess(14999, 15000) != 0)
        bad("excess under the cap is 0");
    if (hamlet_carry_excess(16000, 15000) != 1000)
        bad("excess past the cap");
    if (hamlet_carry_allowance(0, 30000) != 0)
        bad("zero strength");
    return 0;
}

static int ang_near(hamlet_heading got, hamlet_heading want, unsigned slop)
{
    int32_t d;

    d = (int32_t)((int16_t)(got - want));
    if (d < 0)
        d = -d;
    return (unsigned)d <= slop;
}

static int t_fell_heading(void)
{
    hamlet_heading away, h0, h1, h2;
    hamlet_lean lean, none;
    int i;
    int32_t d0, d2, abs0, abs2;

    away = hamlet_heading_away(5, 0, 0, 0);
    if (!ang_near(away, 0, 32))
        bad("away east");
    away = hamlet_heading_away(0, 5, 0, 0);
    if (!ang_near(away, 16384, 32))
        bad("away north");
    away = hamlet_heading_away(-5, 0, 0, 0);
    if (!ang_near(away, 32768, 32))
        bad("away west");
    away = hamlet_heading_away(0, -5, 0, 0);
    if (!ang_near(away, 49152, 32))
        bad("away south");
    /* Diagonals in all four quadrants (3-4-5 triangle: ~53.13 deg = 9671). */
    away = hamlet_heading_away(3, 4, 0, 0);
    if (!ang_near(away, 9671, 64))
        bad("away Q0 (3,4)");
    away = hamlet_heading_away(-3, 4, 0, 0);
    if (!ang_near(away, 23097, 64))
        bad("away Q1 (-3,4)");
    away = hamlet_heading_away(-3, -4, 0, 0);
    if (!ang_near(away, 42440, 64))
        bad("away Q2 (-3,-4)");
    away = hamlet_heading_away(3, -4, 0, 0);
    if (!ang_near(away, 55865, 64))
        bad("away Q3 (3,-4)");

    none.heading = 0;
    none.magnitude = 0;
    /* Same inputs, same heading. */
    h0 = hamlet_fell_heading(0, none, 1, 10, 3, 9, 0, 2000);
    h1 = hamlet_fell_heading(0, none, 1, 10, 3, 9, 0, 2000);
    if (h0 != h1)
        bad("fell heading deterministic");

    /* Lean biases toward its heading: planned 0, lean a quarter turn,
     * full magnitude, bonus 0, spread 0 => exactly a quarter turn. */
    lean.heading = 16384;
    lean.magnitude = 65535;
    h0 = hamlet_fell_heading(0, lean, 1, 0, 0, 1, 0, 0);
    if (h0 != 16384)
        bad("full lean, no spread, heading is the lean");

    /* Higher Chopping never widens the spread: compare max |roll|
     * over many who-values at bonus 0 vs bonus 8. */
    abs0 = 0;
    abs2 = 0;
    for (i = 0; i < 64; i++) {
        h0 = hamlet_fell_heading(0, none, 7, 1, (uint32_t)i, 4, 0, 4000);
        h2 = hamlet_fell_heading(0, none, 7, 1, (uint32_t)i, 4, 8, 4000);
        d0 = (int32_t)((int16_t)h0);
        d2 = (int32_t)((int16_t)h2);
        if (d0 < 0)
            d0 = -d0;
        if (d2 < 0)
            d2 = -d2;
        if (d0 > abs0)
            abs0 = d0;
        if (d2 > abs2)
            abs2 = d2;
    }
    if (abs2 > abs0)
        bad("Chopping 8 widened the spread");
    if (abs2 == 0 && abs0 == 0)
        bad("expected some spread at bonus 0");
    /* At bonus 8, spread is half of bonus 0: 4000*8/16 = 2000,
     * vs 4000. The observed max should respect those caps. */
    if (abs0 > 4000)
        bad("bonus 0 exceeded base_spread");
    if (abs2 > 2000)
        bad("bonus 8 exceeded half base_spread");

    /* There is no failure path: a heading is always returned.
     * (MAKE-6: felling has no failure.) */
    (void)hamlet_tree_lean(1, 2, 3, 4);
    {
        hamlet_lean a, b;

        a = hamlet_tree_lean(9, 1, 2, 3);
        b = hamlet_tree_lean(9, 1, 2, 3);
        if (a.heading != b.heading || a.magnitude != b.magnitude)
            bad("lean is deterministic");
        b = hamlet_tree_lean(10, 1, 2, 3);
        if (a.heading == b.heading && a.magnitude == b.magnitude)
            bad("different seed should change the lean");
    }
    return 0;
}


static int t_hinge(void)
{
    hamlet_hinge_in in;
    hamlet_hinge_out a, b;
    unsigned i;

    memset(&in, 0, sizeof(in));
    in.hinge_x = 0;
    in.hinge_y = 0;
    in.hinge_z = 1000;
    in.heading = 0;
    in.length_mm = 6000;
    in.nlogs = 3;
    hamlet_hinge_land(&in, &a);
    hamlet_hinge_land(&in, &b);
    if (a.n != 3 || b.n != 3)
        bad("hinge nlogs");
    if (memcmp(&a, &b, sizeof(a)) != 0)
        bad("hinge deterministic");
    if (a.log[0].z != 1000 || a.log[0].y != 0 || a.log[2].x <= a.log[0].x)
        bad("hinge east along +x");
    for (i = 0; i < a.n; i++) {
        if (a.log[i].heading != 0)
            bad("hinge heading kept");
    }
    in.heading = 16384;
    hamlet_hinge_land(&in, &a);
    if (a.log[0].x != 0 || a.log[2].y <= a.log[0].y)
        bad("hinge north along +y");
    in.tilt = 5000;
    hamlet_hinge_land(&in, &b);
    if (memcmp(&a, &b, sizeof(a)) != 0)
        bad("stub landing ignores tilt");
    in.heading = 0;
    in.nlogs = 1;
    in.length_mm = 4000;
    hamlet_hinge_land(&in, &a);
    if (a.n != 1 || a.log[0].x != 2000)
        bad("one log at half the length");

    /* Multi-angle checks across all four quadrants (length 10000 -> mid 5000). */
    in.tilt = 0;
    in.length_mm = 10000;
    in.nlogs = 1;
    {
        /* 100 deg ~ 18204 -> x ~ -868; 104.99 deg ~ 19113 -> x ~ -1293. */
        hamlet_hinge_out q1a, q1b, q1c;
        int32_t dx;

        in.heading = 18204;
        hamlet_hinge_land(&in, &q1a);
        if (q1a.log[0].x > -800 || q1a.log[0].x < -950 || q1a.log[0].y <= 4800)
            bad("hinge 100 deg Q1");
        in.heading = 19113;
        hamlet_hinge_land(&in, &q1b);
        if (q1b.log[0].x > -1200 || q1b.log[0].x < -1400)
            bad("hinge 104.99 deg Q1");
        in.heading = 19117;
        hamlet_hinge_land(&in, &q1c);
        dx = q1c.log[0].x - q1b.log[0].x;
        if (dx < -40 || dx > 40)
            bad("hinge continuous across 105 deg");
    }
    /* Four-quadrant sign + mirror symmetry + continuity around 360 deg. */
    {
        static const uint16_t ang[4] = { 4096, 12288, 20000, 30000 };
        int32_t prev_x = 0, prev_y = 0;
        uint32_t h;

        for (i = 0; i < 4; i++) {
            hamlet_hinge_out q0, q1, q2, q3;
            uint16_t th = (uint16_t)(ang[i] % 16384u);

            if (th == 0)
                continue;
            in.heading = th;
            hamlet_hinge_land(&in, &q0);
            in.heading = (uint16_t)(32768u - th);
            hamlet_hinge_land(&in, &q1);
            in.heading = (uint16_t)(32768u + th);
            hamlet_hinge_land(&in, &q2);
            in.heading = (uint16_t)(65536u - th);
            hamlet_hinge_land(&in, &q3);
            if (q0.log[0].x <= 0 || q0.log[0].y <= 0)
                bad("Q0 signs");
            if (q1.log[0].x != -q0.log[0].x || q1.log[0].y != q0.log[0].y)
                bad("Q1 mirror symmetry");
            if (q2.log[0].x != -q0.log[0].x || q2.log[0].y != -q0.log[0].y)
                bad("Q2 mirror symmetry");
            if (q3.log[0].x != q0.log[0].x || q3.log[0].y != -q0.log[0].y)
                bad("Q3 mirror symmetry");
        }
        for (h = 0; h <= 65536u; h += 256u) {
            in.heading = (hamlet_heading)(uint16_t)h;
            hamlet_hinge_land(&in, &a);
            if (h > 0) {
                int32_t dx = a.log[0].x - prev_x;
                int32_t dy = a.log[0].y - prev_y;
                if (dx < -200 || dx > 200 || dy < -200 || dy > 200)
                    bad("hinge jump around circle");
            }
            prev_x = a.log[0].x;
            prev_y = a.log[0].y;
        }
    }
    return 0;
}

static const struct {
    const char *name;
    int (*fn)(void);
} cases[] = {
    { "fill", t_fill },
    { "layout", t_layout },
    { "convert", t_convert },
    { "fall", t_fall },
    { "fall-det", t_fall_det },
    { "items", t_items },
    { "carry", t_carry },
    { "fell-heading", t_fell_heading },
    { "hinge", t_hinge }
};

int main(int argc, char **argv)
{
    const char *which;
    unsigned i, ran;

    which = argc > 1 ? argv[1] : "all";
    ran = 0;
    fails = 0;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        if (strcmp(which, "all") != 0 && strcmp(which, cases[i].name) != 0)
            continue;
        cases[i].fn();
        ran++;
    }
    if (ran == 0) {
        fprintf(stderr, "matter: unknown test %s\n", which);
        return 1;
    }
    return fails != 0;
}
