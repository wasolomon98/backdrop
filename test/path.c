/*
 * test/path.c -- reach and routes against a plain, slow search.
 * Not part of the hamlet binary.
 *
 * Usage: path [GRIDS]
 * First the step rule itself, on five grids of two by two written
 * out by hand (WORLD-8): a side step needs both columns open and
 * within a step; a diagonal one needs that of its ends, and both
 * columns it passes between open and within a step of both. Then it
 * makes GRIDS (default 400) small grids of open and shut columns at
 * several heights, from a counter of its own, and on each one holds
 * hamlet_path.h to its word:
 *   - a step that may be taken may be taken back;
 *   - hamlet_path_from gives every column the distance a plain
 *     relaxing of every step gives it, and a way that adds up;
 *   - hamlet_path_reach puts two columns in one group exactly when
 *     there is a way between them;
 *   - hamlet_path_near returns the distance of the nearest wanted
 *     column, knows every wanted column at that distance, and gives
 *     no column a distance at or under it that is not its own; with a
 *     place to head toward it returns the same;
 *   - one search serves them all, each after the last, and a column
 *     the last one looked at and this one did not is far again.
 * Prints one line and exits 0, or says what broke and exits 1.
 */

/* Local Headers */
#include "hamlet_path.h"

/* Standard Headers */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long g_state = 12345;

/* A whole number from 0 to n - 1, from the test's own counter. */
static int draw(int n)
{
    g_state = g_state * 6364136223846793005UL + 1442695040888963407UL;
    return (int)((g_state >> 33) % (unsigned long)n);
}

static int cost(const hamlet_grid *g, int a, int b)
{
    return (a % g->nx != b % g->nx && a / g->nx != b / g->nx)
               ? HAMLET_STEP_DIAGONAL : HAMLET_STEP_SIDE;
}

/* Every column's distance from one, by relaxing every step until
 * nothing falls. */
static void plain(const hamlet_grid *g, int from, int *bf)
{
    int n = g->nx * g->ny, i, j, changed;

    for (i = 0; i < n; i++)
        bf[i] = HAMLET_PATH_FAR;
    bf[from] = 0;
    do {
        changed = 0;
        for (i = 0; i < n; i++) {
            if (bf[i] == HAMLET_PATH_FAR)
                continue;
            for (j = 0; j < n; j++) {
                if (!hamlet_path_step(g, i, j))
                    continue;
                if (bf[i] + cost(g, i, j) < bf[j]) {
                    bf[j] = bf[i] + cost(g, i, j);
                    changed = 1;
                }
            }
        }
    } while (changed);
}

/* 1 if prev leads from col back to from by steps that add up to
 * dist[col]. */
static int adds_up(const hamlet_grid *g, int from, int col, const int *dist,
                   const int *prev)
{
    int sum = 0, at = col, guard = g->nx * g->ny + 1;

    while (at != from && guard-- > 0) {
        int pv = prev[at];

        if (pv < 0 || !hamlet_path_step(g, pv, at))
            return 0;
        sum += cost(g, pv, at);
        at = pv;
    }
    return at == from && sum == dist[col];
}

static int fail(int grid, const char *what)
{
    printf("path: grid %d: %s\n", grid, what);
    return 1;
}

/* The step rule on a grid of two by two: columns 0 and 1 in the south
 * row, 2 and 3 in the north. What each case must say is written here
 * by hand, not worked out. */
static int corners(void)
{
    static const struct {
        unsigned char open[4];
        signed char top[4];
        int step;
        int side;               /* 0 to 1 */
        int diagonal;           /* 0 to 3 */
        const char *what;
    } c[] = {
        { { 1, 1, 1, 1 }, { 0, 0, 0, 0 }, 1, 1, 1, "flat and open" },
        { { 1, 0, 1, 1 }, { 0, 0, 0, 0 }, 1, 0, 0, "a side shut: no corner "
                                                  "is cut" },
        { { 1, 1, 0, 1 }, { 0, 0, 0, 0 }, 1, 1, 0, "the other side shut" },
        { { 1, 1, 1, 1 }, { 0, 2, 0, 0 }, 1, 0, 0, "a side two tiles up" },
        { { 1, 1, 1, 1 }, { 0, 2, 0, 0 }, 2, 1, 1, "and a step of two" },
        { { 1, 1, 1, 1 }, { 0, 1, 1, 2 }, 1, 1, 0, "the ends two tiles "
                                                  "apart" },
        { { 1, 1, 1, 0 }, { 0, 0, 0, 0 }, 1, 1, 0, "the far end shut" }
    };
    size_t i;

    for (i = 0; i < sizeof c / sizeof c[0]; i++) {
        hamlet_grid g;

        g.nx = 2;
        g.ny = 2;
        g.open = c[i].open;
        g.top = c[i].top;
        g.step = c[i].step;
        if (hamlet_path_step(&g, 0, 1) != c[i].side ||
            hamlet_path_step(&g, 0, 3) != c[i].diagonal ||
            hamlet_path_step(&g, 3, 0) != c[i].diagonal) {
            printf("path: the step rule: %s\n", c[i].what);
            return 1;
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    int grids = argc > 1 ? atoi(argv[1]) : 400, t, nears = 0;

    if (corners() != 0)
        return 1;
    for (t = 0; t < grids; t++) {
        int nx = 3 + draw(14), ny = 3 + draw(14), n = nx * ny, i, j, from;
        int round;
        unsigned char *open = malloc((size_t)n), *want = malloc((size_t)n);
        signed char *top = malloc((size_t)n);
        hamlet_search look;
        const int *dist, *prev;
        int *bf = malloc((size_t)n * sizeof *bf);
        int *label = malloc((size_t)n * sizeof *label);
        int *queue = malloc((size_t)n * sizeof *queue);
        hamlet_grid g;

        if (!open || !want || !top || !bf || !label || !queue ||
            hamlet_search_open(&look, n) != 0)
            return fail(t, "out of memory");
        dist = look.dist;
        prev = look.prev;
        g.nx = nx;
        g.ny = ny;
        g.open = open;
        g.top = top;
        g.step = draw(2);
        for (i = 0; i < n; i++) {
            open[i] = (unsigned char)(draw(5) != 0);
            top[i] = (signed char)draw(3);
        }
        from = draw(n);
        open[from] = 1;

        for (i = 0; i < n; i++) {
            for (j = 0; j < n; j++) {
                if (hamlet_path_step(&g, i, j) != hamlet_path_step(&g, j, i))
                    return fail(t, "a step cannot be taken back");
            }
        }

        if (hamlet_path_from(&g, from, &look) != 0)
            return fail(t, "an open column was refused");
        plain(&g, from, bf);
        for (i = 0; i < n; i++) {
            if (bf[i] != dist[i])
                return fail(t, "a distance is not the plain search's");
            if (dist[i] != HAMLET_PATH_FAR && !adds_up(&g, from, i, dist, prev))
                return fail(t, "a way does not add up");
        }

        hamlet_path_reach(&g, label, queue);
        for (i = 0; i < n; i++) {
            if (!open[i]) {
                if (label[i] != 0)
                    return fail(t, "a shut column has a group");
                continue;
            }
            if (label[i] == 0)
                return fail(t, "an open column has no group");
            if ((label[i] == label[from]) != (bf[i] != HAMLET_PATH_FAR))
                return fail(t, "reach and routes disagree");
        }

        /* The nearest of some wanted columns: first any columns, then
         * the columns about one place, headed for. */
        for (round = 0; round < 4; round++) {
            int toward = -1, least = HAMLET_PATH_FAR, d;

            memset(want, 0, (size_t)n);
            if (round < 2) {
                int k = 1 + draw(4);

                while (k-- > 0)
                    want[draw(n)] = 1;
            } else {
                int tx, ty, dx, dy;

                toward = draw(n);
                tx = toward % nx;
                ty = toward / nx;
                for (dy = -1; dy <= 1; dy++) {
                    for (dx = -1; dx <= 1; dx++) {
                        if (tx + dx < 0 || tx + dx >= nx || ty + dy < 0 ||
                            ty + dy >= ny || draw(4) == 0)
                            continue;
                        want[(ty + dy) * nx + tx + dx] = 1;
                    }
                }
            }
            for (i = 0; i < n; i++) {
                if (want[i] && bf[i] < least)
                    least = bf[i];
            }
            d = hamlet_path_near(&g, from, want, toward, &look);
            if (d != least)
                return fail(t, toward < 0 ? "the nearest is not the nearest"
                                          : "headed for a place, the nearest "
                                            "is not the nearest");
            if (d == HAMLET_PATH_FAR)
                continue;
            nears++;
            for (i = 0; i < n; i++) {
                if (want[i] && bf[i] == d && dist[i] != d)
                    return fail(t, "a wanted column at the nearest distance "
                                   "is not known");
                if (dist[i] <= d && dist[i] != bf[i])
                    return fail(t, "a distance within the nearest is not the "
                                   "column's own");
                if (dist[i] <= d && !adds_up(&g, from, i, dist, prev))
                    return fail(t, "a way within the nearest does not add up");
                /* Nothing is left over from the search before: a
                 * number that is not far is a way's length, so it is
                 * no less than the shortest. */
                if (dist[i] != HAMLET_PATH_FAR &&
                    (bf[i] == HAMLET_PATH_FAR || dist[i] < bf[i]))
                    return fail(t, "a number was left from the search "
                                   "before");
                /* Headed for a place, the search may leave a column
                 * that lies the other way unlooked at. */
                if (toward < 0 && dist[i] > d && bf[i] <= d)
                    return fail(t, "a column within the nearest is not known");
            }
        }
        free(open);
        free(want);
        free(top);
        hamlet_search_close(&look);
        free(bf);
        free(label);
        free(queue);
    }
    printf("path: %d grids and %d nearest searches agree with a plain "
           "search\n", grids, nears);
    return 0;
}
