/*
 * test/seed_cycle.c -- N48: hamlet.seed is re-read at cycle start.
 * Compiled by test.sh; not part of the hamlet binary.
 */
#include <stdio.h>

#include "hamlet_view.h"

static int write_seed(int n)
{
    FILE *fp;

    fp = fopen(HAMLET_SEED_FILE, "w");
    if (!fp)
        return -1;
    fprintf(fp, "%d\n", n);
    if (fclose(fp) != 0)
        return -1;
    return 0;
}

int main(void)
{
    hamlet_view v;
    int want;

    if (write_seed(7) != 0)
        return 1;
    hamlet_view_open_default(&v);
    hamlet_view_seek(&v, 100);
    if (v.base_seed != 7 || v.cycle != 1 || v.w.seed != 7)
        return 2;

    if (write_seed(11) != 0)
        return 1;
    hamlet_view_seek(&v, 200);
    if (v.base_seed != 7 || v.cycle != 1 || v.w.seed != 7)
        return 3;

    hamlet_view_seek(&v, HAMLET_CYCLE_TICKS);
    want = hamlet_cycle_seed(11, 2);
    if (v.base_seed != 11 || v.cycle != 2 || v.w.seed != want)
        return 4;
    return 0;
}
