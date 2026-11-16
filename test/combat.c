/*
 * test/combat.c -- N: trapped hostiles trade blows and die at hp 0.
 * Compiled by test.sh; not part of the hamlet binary.
 * Starting hp 6, strength 2: three clashes kill both.
 */
#include <stdio.h>
#include <stdlib.h>

#include "hamlet_world.h"

static hamlet_actor *by_id(hamlet_world *w, int id)
{
    int i;

    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        if (w->actors[i].alive && w->actors[i].id == id)
            return &w->actors[i];
    }
    return NULL;
}

static hamlet_scene *village(hamlet_world *w)
{
    int i;

    for (i = 0; i < HAMLET_MAX_SCENES; i++) {
        if (w->scenes[i].used &&
            w->scenes[i].sx == 0 && w->scenes[i].sy == 0)
            return &w->scenes[i];
    }
    return NULL;
}

static void cage(hamlet_world *w)
{
    hamlet_scene *s;
    hamlet_actor *a, *b;
    int x, y;

    s = village(w);
    a = by_id(w, 1);
    b = by_id(w, 2);
    if (s == NULL || a == NULL || b == NULL)
        exit(1);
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
    a->need[HAMLET_NEED_AGGRESSION] = 100;
    b->need[HAMLET_NEED_AGGRESSION] = 100;
    a->hp = HAMLET_HP_START;
    b->hp = HAMLET_HP_START;
}

static int saw_fight(const hamlet_world *w)
{
    int i;
    const char *line;

    for (i = 0; i < hamlet_log_len(w); i++) {
        line = hamlet_log_entry(w, i);
        if (line != NULL && line[0] == 'f' &&
            line[1] == 'i' && line[2] == 'g' && line[3] == 'h' &&
            line[4] == 't')
            return 1;
    }
    return 0;
}

int main(void)
{
    hamlet_world w;
    hamlet_actor *a, *b;

    hamlet_world_init(&w, 1);
    cage(&w);

    hamlet_world_tick(&w);
    a = by_id(&w, 1);
    b = by_id(&w, 2);
    if (a == NULL || b == NULL || a->hp != 4 || b->hp != 4) {
        fprintf(stderr, "after 1 fight want hp 4 4, got %d %d\n",
                a ? a->hp : -1, b ? b->hp : -1);
        return 2;
    }
    if (!saw_fight(&w)) {
        fprintf(stderr, "no fight line after the first clash\n");
        return 5;
    }

    hamlet_world_tick(&w);
    a = by_id(&w, 1);
    b = by_id(&w, 2);
    if (a == NULL || b == NULL || a->hp != 2 || b->hp != 2) {
        fprintf(stderr, "after 2 fights want hp 2 2, got %d %d\n",
                a ? a->hp : -1, b ? b->hp : -1);
        return 3;
    }

    hamlet_world_tick(&w);
    a = by_id(&w, 1);
    b = by_id(&w, 2);
    if (a != NULL || b != NULL) {
        fprintf(stderr, "after 3 fights both should be dead\n");
        return 4;
    }
    return 0;
}
