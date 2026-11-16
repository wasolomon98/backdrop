/*
 * test/cage.h -- a hand-worked board for the test harnesses: the two
 * village founders walled in side by side. Not part of the hamlet
 * binary.
 *
 * Provides: cage_actor, cage_set. Uses only the public fields of the
 * world. After cage_set, actor 1 (faction 0) stands at (2, 2) and
 * actor 2 (faction 1) at (3, 2), every other tile of the village is
 * wall, and neither can move, eat or be joined by a spawn.
 */
#ifndef TEST_CAGE_H
#define TEST_CAGE_H

/* Local Headers */
#include "hamlet_world.h"

/* Standard Headers */
#include <stddef.h>

/* The living actor with this id, or NULL. Borrowed from the world. */
static inline hamlet_actor *cage_actor(hamlet_world *w, int id)
{
    int i;

    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        if (w->actors[i].alive && w->actors[i].id == id)
            return &w->actors[i];
    }
    return NULL;
}

/* 0 on success, -1 if the world has no village or no founders. */
static inline int cage_set(hamlet_world *w)
{
    hamlet_scene *s = NULL;
    hamlet_actor *a = cage_actor(w, 1), *b = cage_actor(w, 2);
    int i, x, y;

    for (i = 0; i < HAMLET_MAX_SCENES; i++) {
        if (w->scenes[i].used && w->scenes[i].sx == 0 && w->scenes[i].sy == 0)
            s = &w->scenes[i];
    }
    if (s == NULL || a == NULL || b == NULL)
        return -1;
    for (y = 0; y < HAMLET_H; y++) {
        for (x = 0; x < HAMLET_W; x++)
            s->tile[y][x] = '#';
    }
    s->tile[2][2] = '.';
    s->tile[2][3] = '.';
    a->x = 2;
    a->y = 2;
    b->x = 3;
    b->y = 2;
    return 0;
}

#endif
