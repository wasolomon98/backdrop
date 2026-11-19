/*
 * hamlet_path.c -- reach and routes (request E1-01, design E.2, E.4
 * and E.5).
 * Provides: what hamlet_path.h declares. Reach is a flood over the
 * steps a body may take. A route is Dijkstra's search with a heap of
 * (key, column), which takes columns in a fixed order, so the same
 * grid gives the same routes on every machine; toward a known place
 * the key adds the least that could be left to go, which is A* with
 * an estimate that never overshoots and never falls by more than a
 * step costs, so a column's distance is settled when it is taken.
 * Assumptions: ISO C99; a search was opened for the grid's size.
 */

/* Local Headers */
#include "hamlet_path.h"

/* Standard Headers */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* The eight neighbours, in the order every search takes them: the
 * four sides, then the four corners. */
static const int DX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
static const int DY[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };

static int level(const hamlet_grid *g, int a, int b)
{
    int d = g->top[a] - g->top[b];

    return (d < 0 ? -d : d) <= g->step;
}

/* The column a body at a, which is (ax, ay), steps to in a direction,
 * or -1 if it may not. */
static int may_step(const hamlet_grid *g, int a, int ax, int ay, int dir)
{
    int x = ax + DX[dir], y = ay + DY[dir], b;

    if (x < 0 || x >= g->nx || y < 0 || y >= g->ny)
        return -1;
    b = y * g->nx + x;
    if (!g->open[a] || !g->open[b] || !level(g, a, b))
        return -1;
    if (dir >= 4) {
        /* A corner is not cut: the body could have gone round by
         * either side, stepping onto it and off it again. That is
         * the same asked from b, so a step can always be taken back
         * and reach is a matter of groups. */
        int s = ay * g->nx + x, t = y * g->nx + ax;

        if (!g->open[s] || !g->open[t] || !level(g, a, s) ||
            !level(g, a, t) || !level(g, s, b) || !level(g, t, b))
            return -1;
    }
    return b;
}

int hamlet_path_step(const hamlet_grid *g, int a, int b)
{
    int dir;

    if (a < 0 || b < 0 || a >= g->nx * g->ny || b >= g->nx * g->ny)
        return 0;
    for (dir = 0; dir < 8; dir++) {
        if (may_step(g, a, a % g->nx, a / g->nx, dir) == b)
            return 1;
    }
    return 0;
}

void hamlet_path_reach(const hamlet_grid *g, int *label, int *queue)
{
    int n = g->nx * g->ny, a, next = 0;

    for (a = 0; a < n; a++)
        label[a] = 0;
    for (a = 0; a < n; a++) {
        int head = 0, tail = 0;

        if (!g->open[a] || label[a] != 0)
            continue;
        /* A flood from a: the lowest column of a group not yet seen. */
        next++;
        label[a] = next;
        queue[tail++] = a;
        while (head < tail) {
            int at = queue[head++], dir;
            int ax = at % g->nx, ay = at / g->nx;

            for (dir = 0; dir < 8; dir++) {
                int b = may_step(g, at, ax, ay, dir);

                if (b < 0 || label[b] != 0)
                    continue;
                label[b] = next;
                queue[tail++] = b;
            }
        }
    }
}

int hamlet_search_open(hamlet_search *s, int n)
{
    int a;

    memset(s, 0, sizeof *s);
    if (n < 1)
        return -1;
    s->block = malloc((6 * (size_t)n + 1) * sizeof *s->block);
    if (s->block == NULL)
        return -1;
    s->n = n;
    s->dist = s->block;
    s->prev = s->dist + n;
    s->where = s->prev + n;
    s->key = s->where + n;
    s->seen = s->key + n;
    s->heap = s->seen + n;
    for (a = 0; a < n; a++) {
        s->dist[a] = HAMLET_PATH_FAR;
        s->prev[a] = -1;
        s->where[a] = 0;
    }
    return 0;
}

void hamlet_search_close(hamlet_search *s)
{
    free(s->block);
    memset(s, 0, sizeof *s);
}

/* A binary heap of columns, least (key, column) first. heap[0] is its
 * size and heap[1..] the columns. where is each column's place in the
 * heap (0: not looked at; -1: taken, and its distance settled), and
 * key each column's key. */
static int before(const int *key, int a, int b)
{
    return key[a] < key[b] || (key[a] == key[b] && a < b);
}

static void rise(int *heap, int *where, const int *key, int at)
{
    int col = heap[at];

    while (at > 1 && before(key, col, heap[at / 2])) {
        heap[at] = heap[at / 2];
        where[heap[at]] = at;
        at /= 2;
    }
    heap[at] = col;
    where[col] = at;
}

static void sink(int *heap, int *where, const int *key, int at)
{
    int col = heap[at], size = heap[0];

    for (;;) {
        int kid = 2 * at;

        if (kid > size)
            break;
        if (kid < size && before(key, heap[kid + 1], heap[kid]))
            kid++;
        if (!before(key, heap[kid], col))
            break;
        heap[at] = heap[kid];
        where[heap[at]] = at;
        at = kid;
    }
    heap[at] = col;
    where[col] = at;
}

/* The least that could be left from (x, y) to a column one step from
 * toward, or toward itself: never more than the truth, and 0 at every
 * such column. */
static int least_left(const hamlet_grid *g, int x, int y, int toward)
{
    int dx, dy, h;

    if (toward < 0)
        return 0;
    dx = x - toward % g->nx;
    dy = y - toward / g->nx;
    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;
    h = (dx < dy ? dx : dy) * HAMLET_STEP_DIAGONAL +
        (dx < dy ? dy - dx : dx - dy) * HAMLET_STEP_SIDE -
        HAMLET_STEP_DIAGONAL;
    return h > 0 ? h : 0;
}

/* A column the search looks at for the first time. */
static void look(hamlet_search *s, int a)
{
    s->seen[s->nseen++] = a;
}

/* The search. -1 if from is not open; else the distance of the
 * nearest wanted column, HAMLET_PATH_FAR for none or for no want. */
static int search(const hamlet_grid *g, int from, const unsigned char *want,
                  int toward, hamlet_search *s)
{
    int n = g->nx * g->ny, a, i, found = HAMLET_PATH_FAR;
    int *dist = s->dist, *prev = s->prev, *heap = s->heap;
    int *where = s->where, *key = s->key;

    /* What the last search looked at is forgotten; nothing else was
     * written. */
    for (i = 0; i < s->nseen; i++) {
        a = s->seen[i];
        dist[a] = HAMLET_PATH_FAR;
        prev[a] = -1;
        where[a] = 0;
    }
    s->nseen = 0;
    heap[0] = 0;
    if (n != s->n || from < 0 || from >= n || !g->open[from])
        return -1;
    dist[from] = 0;
    key[from] = least_left(g, from % g->nx, from / g->nx, toward);
    heap[0] = 1;
    heap[1] = from;
    where[from] = 1;
    look(s, from);
    while (heap[0] > 0) {
        int dir, ax, ay;

        a = heap[1];
        /* Everything no farther than the nearest wanted column is
         * settled once a key passes that distance: a wanted column's
         * key is its distance. */
        if (key[a] > found)
            break;
        where[a] = -1;
        heap[1] = heap[heap[0]];
        heap[0]--;
        if (heap[0] > 0)
            sink(heap, where, key, 1);
        if (want != NULL && want[a] && found == HAMLET_PATH_FAR)
            found = dist[a];
        ax = a % g->nx;
        ay = a / g->nx;
        for (dir = 0; dir < 8; dir++) {
            int b = may_step(g, a, ax, ay, dir);
            int d;

            if (b < 0 || where[b] < 0)
                continue;
            d = dist[a] + (dir < 4 ? HAMLET_STEP_SIDE : HAMLET_STEP_DIAGONAL);
            if (d >= dist[b])
                continue;
            dist[b] = d;
            prev[b] = a;
            key[b] = d + least_left(g, ax + DX[dir], ay + DY[dir], toward);
            if (where[b] == 0) {
                heap[0]++;
                heap[heap[0]] = b;
                where[b] = heap[0];
                look(s, b);
            }
            rise(heap, where, key, where[b]);
        }
    }
    /* What was reached and not settled is farther than what was
     * found; say so, so that a reader of dist cannot take a number
     * that might still have fallen for the truth. */
    if (want != NULL) {
        for (a = 1; a <= heap[0]; a++) {
            if (dist[heap[a]] <= found) {
                dist[heap[a]] = found == HAMLET_PATH_FAR ? HAMLET_PATH_FAR
                                                         : found + 1;
                prev[heap[a]] = -1;
            }
        }
    }
    return found;
}

int hamlet_path_from(const hamlet_grid *g, int from, hamlet_search *s)
{
    return search(g, from, NULL, -1, s) < 0 ? -1 : 0;
}

int hamlet_path_near(const hamlet_grid *g, int from,
                     const unsigned char *want, int toward, hamlet_search *s)
{
    int found;

    if (want == NULL)
        return HAMLET_PATH_FAR;
    found = search(g, from, want, toward, s);
    return found < 0 ? HAMLET_PATH_FAR : found;
}
