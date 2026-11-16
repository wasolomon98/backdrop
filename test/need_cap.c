/*
 * test/need_cap.c -- N107: needs clamp at 100; hunger at the
 * cap does no damage (starvation is not simulated yet).
 */
#include <stdio.h>
#include <string.h>

#include "hamlet_world.h"

int main(void)
{
    hamlet_world w;
    hamlet_actor *a;
    char cmd[] = "create";
    int i, ticks = 50;
    unsigned eat;

    if (hamlet_world_init(&w, 1) != 0) {
        fprintf(stderr, "need_cap: init failed\n");
        return 1;
    }
    if (!hamlet_world_command(&w, cmd)) {
        fprintf(stderr, "need_cap: create failed\n");
        return 2;
    }
    a = NULL;
    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        if (w.actors[i].alive && w.actors[i].id == w.player) {
            a = &w.actors[i];
            break;
        }
    }
    if (a == NULL) {
        fprintf(stderr, "need_cap: player missing\n");
        return 3;
    }
    /* Hold hunger at the cap and disable eat so forage cannot relieve it. */
    eat = hamlet_action_bit("eat");
    if (eat)
        a->actions &= ~eat;
    a->need[HAMLET_NEED_HUNGER] = 100;
    a->need_rate[HAMLET_NEED_HUNGER] = 1;
    for (i = 0; i < ticks; i++)
        hamlet_world_tick(&w);
    if (a->need[HAMLET_NEED_HUNGER] > 100 ||
        a->need[HAMLET_NEED_REST] > 100 ||
        a->need[HAMLET_NEED_SAFETY] > 100 ||
        a->need[HAMLET_NEED_AGGRESSION] > 100) {
        fprintf(stderr, "need_cap: a need exceeded 100\n");
        return 4;
    }
    if (a->need[HAMLET_NEED_HUNGER] != 100) {
        fprintf(stderr, "need_cap: hunger %d, want 100 after %d ticks at cap\n",
                a->need[HAMLET_NEED_HUNGER], ticks);
        return 5;
    }
    /* Hunger stuck at 100 must not reduce hp; starvation is not simulated. */
    if (a->hp != HAMLET_HP_START) {
        fprintf(stderr, "need_cap: hp %d after hunger cap, want %d\n",
                a->hp, HAMLET_HP_START);
        return 6;
    }
    return 0;
}
