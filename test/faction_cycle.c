/*
 * test/faction_cycle.c -- N: both factions should last into a cycle.
 * Compiled by test.sh; not part of the hamlet binary.
 * Display mode (spaced founders), 8 hours = 192 cycles of 600 ticks.
 */
#include <stdio.h>
#include <stdlib.h>

#include "hamlet_view.h"

static void counts(const hamlet_world *w, int *n0, int *n1)
{
    int i;

    *n0 = *n1 = 0;
    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        const hamlet_actor *a = &w->actors[i];
        if (!a->alive || a->sx != 0 || a->sy != 0)
            continue;
        if (a->faction == 0)
            (*n0)++;
        else if (a->faction == 1)
            (*n1)++;
    }
}

static int cmpint(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

int main(void)
{
    hamlet_view v;
    int c, t, n0, n1, elim, both600 = 0, win0 = 0, win1 = 0, wipe = 0;
    int early = 0, nelim = 0, mid = 0;
    int elims[256];
    const int cycles = 192;
    const int len = HAMLET_CYCLE_TICKS;

    hamlet_view_open(&v, 1);
    for (c = 0; c < cycles; c++) {
        elim = -1;
        for (t = 0; t < len; t++) {
            hamlet_view_seek(&v, (long long)c * len + t);
            counts(&v.w, &n0, &n1);
            if (elim < 0 && (n0 == 0 || n1 == 0))
                elim = t;
        }
        hamlet_view_seek(&v, (long long)c * len + (len - 1));
        counts(&v.w, &n0, &n1);
        if (n0 > 0 && n1 > 0)
            both600++;
        else if (n0 > 0 && n1 == 0)
            win0++;
        else if (n1 > 0 && n0 == 0)
            win1++;
        else
            wipe++;
        if (elim >= 0) {
            elims[nelim++] = elim;
            if (elim < 50)
                early++;
        }
        hamlet_view_seek(&v, (long long)(c + 1) * len);
    }
    if (nelim > 0) {
        qsort(elims, (size_t)nelim, sizeof elims[0], cmpint);
        mid = elims[nelim / 2];
    }
    printf("cycles %d\n", cycles);
    printf("both_survive_600 %d\n", both600);
    printf("win_faction0 %d\n", win0);
    printf("win_faction1 %d\n", win1);
    printf("both_dead %d\n", wipe);
    printf("cycles_with_elim %d\n", nelim);
    printf("elim_before_50 %d\n", early);
    if (nelim > 0)
        printf("median_elim_tick %d\n", mid);
    else
        printf("median_elim_tick none\n");
    /* Goals: both sides usually last the cycle; early wipes are rare. */
    if (both600 < 173)
        return 2;
    if (early > 19)
        return 3;
    if (nelim > 0 && mid < 80)
        return 4;
    return 0;
}
