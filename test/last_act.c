/*
 * test/last_act.c -- request 05: the two fields a reader gets, what a
 * creature's mind chose on its last turn (last_act) and what refused
 * the first step it then tried (last_block). Compiled by test.sh; not
 * part of the hamlet binary. One run, one law after another, on
 * boards made by hand.
 */

/* Standard Headers */
#include <stdio.h>
#include <string.h>

/* Local Headers */
#include "cage.h"
#include "hamlet_defs.h"
#include "hamlet_world.h"

enum {
    SETUP_FAILED = 90
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "last_act: %s\n", what);
    return code;
}

static hamlet_scene *village(hamlet_world *w)
{
    int i;

    for (i = 0; i < HAMLET_MAX_SCENES; i++) {
        if (w->scenes[i].used && w->scenes[i].sx == 0 && w->scenes[i].sy == 0)
            return &w->scenes[i];
    }
    return NULL;
}

/* One founder alone on a board of walls, with the tiles in `open`
 * (x, y pairs) cleared to floor and the founder on the first. */
static hamlet_actor *alone(hamlet_world *w, const int *open, int n)
{
    hamlet_scene *s;
    hamlet_actor *a;
    int i;

    if (hamlet_world_init(w, 1) != 0 || cage_set(w) != 0)
        return NULL;
    s = village(w);
    a = cage_actor(w, 1);
    cage_actor(w, 2)->alive = 0;
    s->tile[2][2] = '#';
    s->tile[2][3] = '#';
    for (i = 0; i < n; i++)
        s->tile[open[2 * i + 1]][open[2 * i]] = '.';
    a->x = open[0];
    a->y = open[1];
    return a;
}

int main(void)
{
    static hamlet_world w;
    static const int one[2] = { 2, 2 };
    static const int row3[6] = { 2, 2, 3, 2, 4, 2 };
    static const int by_cross[6] = { 4, 2, 5, 2, 6, 2 };
    static const int at_edge[4] = { 0, 2, 1, 2 };
    const hamlet_tile *brush;
    hamlet_scene *s;
    hamlet_actor *a, *b;
    char possess[] = "possess 1", north[] = "n";
    int t;

    /* The words for the numbers. */
    if (strcmp(hamlet_choice_name(HAMLET_CHOSE_NONE), "none") != 0 ||
        strcmp(hamlet_choice_name(HAMLET_CHOSE_FLEE), "flee") != 0 ||
        strcmp(hamlet_choice_name(HAMLET_CHOSE_EAT), "eat") != 0 ||
        strcmp(hamlet_choice_name(HAMLET_CHOSE_SLEEP), "sleep") != 0 ||
        strcmp(hamlet_choice_name(HAMLET_CHOSE_FIGHT), "fight") != 0 ||
        strcmp(hamlet_choice_name(HAMLET_CHOSE_WANDER), "wander") != 0 ||
        strcmp(hamlet_choice_name(HAMLET_NCHOSE), "?") != 0 ||
        strcmp(hamlet_choice_name(-1), "?") != 0 ||
        strcmp(hamlet_block_name(HAMLET_BLOCK_NONE), "none") != 0 ||
        strcmp(hamlet_block_name(HAMLET_BLOCK_WALL), "wall") != 0 ||
        strcmp(hamlet_block_name(HAMLET_BLOCK_CORRIDOR), "corridor") != 0 ||
        strcmp(hamlet_block_name(HAMLET_BLOCK_CREATURE), "creature") != 0 ||
        strcmp(hamlet_block_name(HAMLET_BLOCK_EDGE), "edge") != 0 ||
        strcmp(hamlet_block_name(HAMLET_NBLOCK), "?") != 0 ||
        strcmp(hamlet_block_name(-1), "?") != 0)
        return fail(11, "a choice or a block has another word");

    /* Before its first turn a creature has chosen nothing. */
    if (hamlet_world_init(&w, 1) != 0 || cage_actor(&w, 1) == NULL)
        return fail(SETUP_FAILED, "a world did not begin");
    if (cage_actor(&w, 1)->last_act != HAMLET_CHOSE_NONE ||
        cage_actor(&w, 1)->last_block != HAMLET_BLOCK_NONE)
        return fail(1, "a founder has a choice before its first turn");
    brush = hamlet_defs_tile(hamlet_defs_tile_id("brush"));
    if (brush == NULL)
        return fail(SETUP_FAILED, "the tables have no brush");

    /* Walled into one tile with nothing to eat: it wanders, into a
     * wall, until it is tired enough to sleep, which is no step. */
    a = alone(&w, one, 1);
    if (a == NULL)
        return fail(SETUP_FAILED, "the board was not made");
    hamlet_world_tick(&w);
    if (a->last_act != HAMLET_CHOSE_WANDER || a->last_block != HAMLET_BLOCK_WALL)
        return fail(2, "a walled-in wanderer is not wander, wall");
    for (t = 1; t < 80; t++)
        hamlet_world_tick(&w);
    if (a->last_act != HAMLET_CHOSE_SLEEP || a->last_block != HAMLET_BLOCK_NONE)
        return fail(3, "a sleeper at tick 80 is not sleep, none");

    /* Food it cannot reach, straight ahead behind a wall: it chooses
     * to eat, and the wall is in the way. */
    a = alone(&w, one, 1);
    s = village(&w);
    s->tile[2][4] = brush->glyph;
    for (t = 0; t < 30; t++)
        hamlet_world_tick(&w);
    if (a->last_act != HAMLET_CHOSE_EAT || a->last_block != HAMLET_BLOCK_WALL ||
        a->x != 2 || a->y != 2)
        return fail(4, "a creature walled off from food is not eat, wall");

    /* Food under a friend, in the cage of two tiles: the friend is in
     * the way, and has nowhere else to go. */
    if (hamlet_world_init(&w, 1) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "the cage was not made");
    s = village(&w);
    s->tile[2][3] = brush->glyph;
    a = cage_actor(&w, 1);
    b = cage_actor(&w, 2);
    b->faction = a->faction;
    for (t = 0; t < 30; t++)
        hamlet_world_tick(&w);
    if (a->last_act != HAMLET_CHOSE_EAT ||
        a->last_block != HAMLET_BLOCK_CREATURE || a->x != 2 || b->x != 3)
        return fail(5, "a creature behind a friend is not eat, creature");

    /* Food across the door cross, which creatures are kept off. */
    a = alone(&w, by_cross, 3);
    s = village(&w);
    s->tile[2][6] = brush->glyph;
    for (t = 0; t < 30; t++)
        hamlet_world_tick(&w);
    if (a->last_act != HAMLET_CHOSE_EAT ||
        a->last_block != HAMLET_BLOCK_CORRIDOR || a->x != 4)
        return fail(6, "a creature at the door cross is not eat, corridor");

    /* An enemy beside it and the edge of the scene behind it. */
    hamlet_world_init(&w, 1);
    cage_set(&w);
    s = village(&w);
    s->tile[2][2] = '#';
    s->tile[2][3] = '#';
    s->tile[at_edge[1]][at_edge[0]] = '.';
    s->tile[at_edge[3]][at_edge[2]] = '.';
    a = cage_actor(&w, 1);
    b = cage_actor(&w, 2);
    a->x = at_edge[0];
    a->y = at_edge[1];
    b->x = at_edge[2];
    b->y = at_edge[3];
    hamlet_world_tick(&w);
    if (a->last_act != HAMLET_CHOSE_WANDER || a->last_block != HAMLET_BLOCK_EDGE)
        return fail(7, "a creature backed against the edge is not wander, edge");

    /* Fleeing is a choice like the others: two caged enemies at a
     * full health of 3 flee each other, into the walls. */
    {
        hamlet_tuning t;

        hamlet_tuning_default(&t);
        t.hp_start = 3;
        t.agg_fight = 101;
        if (hamlet_world_init_tuned(&w, 1, &t) != 0 || cage_set(&w) != 0)
            return fail(SETUP_FAILED, "the cage was not made");
        hamlet_world_tick(&w);
        a = cage_actor(&w, 1);
        b = cage_actor(&w, 2);
        if (a->last_act != HAMLET_CHOSE_FLEE || b->last_act != HAMLET_CHOSE_FLEE ||
            a->last_block != HAMLET_BLOCK_WALL)
            return fail(7, "a creature that flees is not flee, wall");
    }
    /* And closing with an enemy is fight: at aggression 60 a creature
     * goes for one walled in far off, and the wall stops it. */
    if (hamlet_world_init(&w, 1) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "the cage was not made");
    s = village(&w);
    s->tile[2][3] = '#';
    s->tile[9][9] = '.';
    a = cage_actor(&w, 1);
    b = cage_actor(&w, 2);
    b->x = 9;
    b->y = 9;
    a->need[HAMLET_NEED_AGGRESSION] = 60;
    hamlet_world_tick(&w);
    if (a->last_act != HAMLET_CHOSE_FIGHT || a->last_block != HAMLET_BLOCK_WALL)
        return fail(7, "a creature going for its enemy is not fight, wall");

    /* A step that is taken leaves nothing in the way, whether it was
     * a wanderer's or a step toward the food at the row's end. */
    a = alone(&w, row3, 3);
    s = village(&w);
    s->tile[2][4] = brush->glyph;
    for (t = 0; t < 60 && a->x == 2; t++)
        hamlet_world_tick(&w);
    if (a->x != 3 || a->last_block != HAMLET_BLOCK_NONE ||
        (a->last_act != HAMLET_CHOSE_EAT && a->last_act != HAMLET_CHOSE_WANDER))
        return fail(8, "a step that was taken left something in the way");

    /* The player's turn is not kept: a possessed creature shows none. */
    a = alone(&w, one, 1);
    hamlet_world_tick(&w);
    if (a->last_act != HAMLET_CHOSE_WANDER)
        return fail(SETUP_FAILED, "the creature did not wander first");
    (void)hamlet_world_command(&w, possess);
    hamlet_world_tick(&w);
    if (w.player != 1 || a->last_act != HAMLET_CHOSE_NONE ||
        a->last_block != HAMLET_BLOCK_NONE)
        return fail(9, "the player's creature kept a choice");
    /* Nor is a step of the player's that a wall refuses. */
    (void)hamlet_world_command(&w, north);
    if (a->x != 2 || a->y != 2 || a->last_block != HAMLET_BLOCK_NONE)
        return fail(10, "a refused step of the player's was kept");
    return 0;
}
