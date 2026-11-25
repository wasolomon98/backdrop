/*
 * test/plate_matter.c -- H2: the plate holds per-material counts,
 * a smooth surface, and neighbour-update falls. Compiled by test.sh.
 */
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>

#include "hamlet_plate.h"
#include "vendor/athanor/chunk.h"

static int fails;

static void bad(const char *what)
{
    fprintf(stderr, "plate-matter: fail: %s\n", what);
    fails++;
}

static int dirt_mat(const hamlet_plate *p, int x, int y, int z)
{
    const hamlet_fill *f = hamlet_plate_fill(p, x, y, z);
    const hamlet_tab_world *wd = hamlet_tab_world_get();
    unsigned i;

    if (f == NULL || wd == NULL)
        return 0;
    for (i = 0; i < f->nmat; i++) {
        if (f->slot[i].n == 64)
            return (int)f->slot[i].mat;
    }
    return 0;
}

int main(void)
{
    hamlet_plate p;
    const hamlet_fill *f;
    const hamlet_tab_world *wd;
    int why, mat, top, x, y;
    long long h, ha, hb, corner;
    unsigned moved;

    fails = 0;
    if (hamlet_plate_board(&p, 1, NULL, 8, 5, &why) != 0) {
        fprintf(stderr, "plate-matter: no board (%d)\n", why);
        return 1;
    }
    f = hamlet_plate_fill(&p, 1, 1, 0);
    if (f == NULL || f->used != 64)
        bad("board top tile is 64 units");
    if (hamlet_plate_column_mm(&p, 1, 1) != 1000)
        bad("flat board surface is 1 m");
    if (hamlet_plate_corner_mm(&p, 1, 1) != 1000 ||
        hamlet_plate_surface_mm(&p, 1500, 1500) != 1000)
        bad("flat corners and centre are 1 m");
    mat = dirt_mat(&p, 3, 3, 0);
    if (mat <= 0)
        bad("top material");
    /* Dig the top soil tile, drop a block of the same material two
     * metres up, and watch it fall back into the hole. */
    if (mat > 0) {
        if (hamlet_plate_fill_sub(&p, 3, 3, 0, (uint16_t)mat, 64) != 0)
            bad("dig z=0");
        if (hamlet_plate_column_mm(&p, 3, 3) != 0)
            bad("hole surface is 0 mm");
        if (hamlet_plate_fill_add(&p, 3, 3, 2, (uint16_t)mat, 64) != 0)
            bad("place a floating block");
        moved = hamlet_plate_settle(&p);
        if (moved != 64 * 2)
            bad("the block fell two tiles");
        f = hamlet_plate_fill(&p, 3, 3, 0);
        if (f == NULL || hamlet_fill_count(f, (uint16_t)mat) != 64)
            bad("landed in the hole");
        if (hamlet_plate_fill(&p, 3, 3, 2) != NULL &&
            hamlet_plate_fill(&p, 3, 3, 2)->used != 0)
            bad("the source emptied");
        if (hamlet_plate_column_mm(&p, 3, 3) != 1000)
            bad("surface is 1 m again");
        /* Dig down into negative z (-1, z0 = -32) and settle from z=1. */
        if (hamlet_plate_fill_sub(&p, 3, 3, 0, (uint16_t)mat, 64) != 0 ||
            hamlet_plate_fill_sub(&p, 3, 3, -1, (uint16_t)mat, 64) != 0 ||
            hamlet_plate_fill_add(&p, 3, 3, 1, (uint16_t)mat, 64) != 0)
            bad("dig z=-1 and place at z=1");
        moved = hamlet_plate_settle(&p);
        if (moved != 64 * 2)
            bad("the block fell two tiles into z=-1");
        f = hamlet_plate_fill(&p, 3, 3, -1);
        if (f == NULL || hamlet_fill_count(f, (uint16_t)mat) != 64)
            bad("landed in negative z=-1");
        if (hamlet_plate_column_mm(&p, 3, 3) != 0)
            bad("surface is 0 m with z=-1 filled");
    }
    hamlet_plate_close(&p);

    if (hamlet_plate_open(&p, 1, NULL, &why) != 0) {
        fprintf(stderr, "plate-matter: no plate (%d)\n", why);
        return 1;
    }
    wd = hamlet_tab_world_get();
    /* A dry land tile is a full 64 of a solid, and its column height
     * matches the land rule. */
    x = p.found_x;
    y = p.found_y;
    top = hamlet_ground_top(&p.ground, x, y);
    f = hamlet_plate_fill(&p, x, y, top);
    if (f == NULL || f->used != 64)
        bad("founding column top is 64");
    h = hamlet_plate_column_mm(&p, x, y);
    if (h != (long long)(top + 1) * 1000)
        bad("founding column height matches the land rule");
    /* A step of one tile makes a sloped corner between the two
     * heights, not a cliff. */
    ha = hamlet_plate_column_mm(&p, x, y);
    hb = LLONG_MIN;
    for (why = -1; why <= 1 && hb == LLONG_MIN; why += 2) {
        long long n = hamlet_plate_column_mm(&p, x + why, y);
        if (n != LLONG_MIN && n != ha)
            hb = n;
        n = hamlet_plate_column_mm(&p, x, y + why);
        if (n != LLONG_MIN && n != ha && hb == LLONG_MIN)
            hb = n;
    }
    /* Search a little further if the founding spot is on a flat. */
    if (hb == LLONG_MIN) {
        int dx, dy;
        for (dy = -3; dy <= 3 && hb == LLONG_MIN; dy++) {
            for (dx = -3; dx <= 3; dx++) {
                long long n = hamlet_plate_column_mm(&p, x + dx, y + dy);
                long long m;
                if (n == LLONG_MIN)
                    continue;
                m = hamlet_plate_column_mm(&p, x + dx + 1, y + dy);
                if (m != LLONG_MIN && m != n) {
                    ha = n;
                    hb = m;
                    x = x + dx + (m > n ? 1 : 0);
                    y = y + dy;
                    break;
                }
            }
        }
    }
    if (hb == LLONG_MIN)
        bad("no height step near the founding spot");
    else {
        int cx = ha > hb ? x : x + 1;
        /* pick the shared corner between the two columns we found */
        (void)cx;
        corner = hamlet_plate_corner_mm(&p, x + 1, y);
        /* Any neighbouring step: the corner is strictly between. */
        if (!((corner > ha && corner < hb) || (corner > hb && corner < ha) ||
              corner == (ha + hb) / 2))
            bad("step corner is not between the two columns");
        if (corner == ha || corner == hb)
            bad("step is still a cliff");
    }
    if (wd != NULL && hamlet_plate_fill(&p, x, y, top + 4) != NULL &&
        hamlet_plate_fill(&p, x, y, top + 4)->used != 0)
        bad("air is empty");
    hamlet_plate_close(&p);
    return fails != 0;
}
