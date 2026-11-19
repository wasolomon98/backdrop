/*
 * hamlet_path.h -- reach and routes over the plate's surface (request
 * E1-01, design E.2, E.4 and E.5). Working names.
 *
 * Provides: which open columns connect (WORLD-21), and the shortest
 * way from one column to others, in millimetres. Both work on a plain
 * grid the caller fills in: which columns a body may stand in, how
 * high each stands, and the bank it steps (WORLD-8). They know
 * nothing of the plate. A step to a side is 1,000 mm and a diagonal
 * one 1,414; a diagonal step also needs both columns it passes
 * between to be open and within a step. Whole numbers only; ISO C99.
 */
#ifndef HAMLET_PATH_H
#define HAMLET_PATH_H

enum {
    HAMLET_STEP_SIDE = 1000,        /* mm between neighbouring centres */
    HAMLET_STEP_DIAGONAL = 1414,
    HAMLET_PATH_FAR = 0x7fffffff    /* a distance: cannot be reached */
};

/* A grid of columns, nx by ny, a column at index y * nx + x. */
typedef struct {
    int nx, ny;
    const unsigned char *open;      /* 1: a body may stand there */
    const signed char *top;         /* the height it stands on, in tiles */
    int step;                       /* the most a step may rise or fall,
                                     * in tiles */
} hamlet_grid;

/* A search's answers and its scratch. One is opened for a grid's
 * size and serves search after search: each begins by forgetting
 * what the last one looked at, so a search costs what it looks at and
 * not the size of the grid. */
typedef struct {
    int n;                          /* columns */
    int *dist;                      /* each column's distance in mm, or
                                     * HAMLET_PATH_FAR */
    int *prev;                      /* the column before it on the way
                                     * there, or -1 */
    int *heap, *where, *key;        /* the search's own */
    int *seen;                      /* the columns the last search
                                     * looked at */
    int nseen;
    int *block;                     /* what all of the above lie in */
} hamlet_search;

/* A search for a grid of n columns: every distance far and every way
 * unknown. 0, or -1 out of memory. */
int hamlet_search_open(hamlet_search *s, int n);
/* Releases it; fine on a zeroed one. */
void hamlet_search_close(hamlet_search *s);

/* 1 if a body standing at a may step to b: b is one of a's eight
 * neighbours, both are open, the heights differ by no more than the
 * step, and for a diagonal the two columns between are open and
 * within a step of both. A step that may be taken may be taken back. */
int hamlet_path_step(const hamlet_grid *g, int a, int b);

/* Labels every open column with the number of its group, from 1, and
 * every other column 0: two columns have one label when a body can
 * walk from one to the other. Groups are numbered in the order their
 * lowest column comes. label and queue (scratch) hold nx * ny numbers
 * each. */
void hamlet_path_reach(const hamlet_grid *g, int *label, int *queue);

/* The shortest way from one column to every column it can reach.
 * s->dist gets each column's distance in mm (HAMLET_PATH_FAR where
 * there is no way) and s->prev the column before it on that way (-1
 * for from, and where there is no way). Of two ways of one length,
 * the one found first by a search that takes columns in order of
 * distance and then of index. s was opened for nx * ny columns. 0,
 * or -1 if from is not open. */
int hamlet_path_from(const hamlet_grid *g, int from, hamlet_search *s);

/* The nearest of the wanted columns, and no more of the grid than
 * finding it needs. want holds nx * ny flags. The distance to the
 * nearest is returned, or HAMLET_PATH_FAR if none can be reached or
 * from is not open. After it, a column whose s->dist is no more than
 * the number returned is exactly that far, and its s->prev is the
 * column before it on a shortest way; every other column's dist is
 * greater than the number returned and says nothing more. So the
 * wanted columns at the distance returned are all known, and the
 * caller picks among them.
 *
 * toward is -1, or a column that every wanted column is, or is one
 * step from. The search then takes columns in order of the distance
 * run plus the least that could be left (the diagonal-and-straight
 * distance to toward, less one diagonal step, and never under 0),
 * and looks at far fewer of them; what it returns is as exact. With
 * -1 it takes them in order of distance and then of index, as
 * hamlet_path_from does. */
int hamlet_path_near(const hamlet_grid *g, int from,
                     const unsigned char *want, int toward, hamlet_search *s);

#endif
