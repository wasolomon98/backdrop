/*
 * test/roll_static.c -- request 06: the one place the world draws,
 * called directly. Compiled by test.sh; not part of the hamlet
 * binary.
 *
 * No rule can ask for a roll with no outcomes: every n is a constant,
 * a tunable the tuning holds to 1 or more, or a count the rule has
 * just found to be over 0. So hamlet_world.c is included, statics and
 * all, and its roll is handed one: it gives 0 and stops the world, by
 * name, for good.
 */

/* Standard Headers */
#include <stdio.h>
#include <string.h>

/* The module under test, statics and all. */
#include "hamlet_world.c"

static int fail(int code, const char *what)
{
    fprintf(stderr, "roll_static: %s\n", what);
    return code;
}

int main(void)
{
    static world w, was, big;
    const char *why = "";
    uint32_t r;
    int i;

    if (hamlet_world_init(&w, 7) != 0)
        return fail(90, "a world did not begin");

    /* The codes a stopped world gives are numbers a host may keep:
     * the new one is the last, and no older one moved. */
    if (HAMLET_ERR_NONE != 0 || HAMLET_ERR_ACTORS != 1 ||
        HAMLET_ERR_SCENE_SLOT != 2 || HAMLET_ERR_EVICT != 3 ||
        HAMLET_ERR_KIND != 4 || HAMLET_ERR_VIEW != 5 ||
        HAMLET_ERR_INIT != 6 || HAMLET_ERR_ROLL != 7)
        return fail(6, "an error code changed its number");

    /* A roll with outcomes is hamlet_roll's, named by the world's own
     * seed, and changes nothing in the world. */
    was = w;
    for (i = 0; i < 1000; i++) {
        r = roll(&w, i, (uint32_t)i * 3u, HAMLET_WHY_TEST, 5);
        if (r >= 5 || r != hamlet_roll(7, i, (uint32_t)i * 3u,
                                       HAMLET_WHY_TEST, 5))
            return fail(1, "the world's roll is not hamlet_roll with its "
                        "seed");
    }
    if (memcmp(&w, &was, sizeof w) != 0 || hamlet_world_error(&w, NULL) != 0)
        return fail(2, "a roll changed the world");
    /* So is the seed, every bit of it: the largest an int can be is
     * not the seed its low bits spell. */
    if (hamlet_world_init(&big, 0x7fffffff) != 0)
        return fail(90, "a world did not begin");
    for (i = 0; i < 100; i++) {
        if (roll(&big, i, 9, HAMLET_WHY_TEST, 0x80000000u) !=
                hamlet_roll(0x7fffffffu, i, 9, HAMLET_WHY_TEST, 0x80000000u) ||
            roll(&big, i, 9, HAMLET_WHY_TEST, 0x80000000u) ==
                hamlet_roll(0x7fffu, i, 9, HAMLET_WHY_TEST, 0x80000000u) ||
            roll(&big, i, 9, HAMLET_WHY_TEST, 0x80000000u) ==
                hamlet_roll(0xffffffu, i, 9, HAMLET_WHY_TEST, 0x80000000u))
            return fail(2, "the world's roll cut its seed short");
    }
    /* The tick goes to the roll whole: one past 32 bits is not the
     * tick its low bits spell. */
    if (roll(&w, 0x100000005LL, 9, HAMLET_WHY_TEST, 0x80000000u) !=
            hamlet_roll(7, 0x100000005LL, 9, HAMLET_WHY_TEST, 0x80000000u) ||
        roll(&w, 0x100000005LL, 9, HAMLET_WHY_TEST, 0x80000000u) ==
            roll(&w, 5, 9, HAMLET_WHY_TEST, 0x80000000u))
        return fail(2, "the world's roll cut its tick short");

    /* A roll with none gives 0 and stops the world. */
    if (roll(&w, 1, 2, HAMLET_WHY_TEST, 0) != 0)
        return fail(3, "a roll with no outcomes is not 0");
    if (hamlet_world_error(&w, &why) != HAMLET_ERR_ROLL || why == NULL ||
        strcmp(why, "a roll with no outcomes") != 0)
        return fail(4, "a roll with no outcomes did not stop the world by "
                    "name");
    /* For good: the world does not tick, and a later roll with
     * outcomes does not mend it. */
    was = w;
    hamlet_world_tick(&w);
    (void)roll(&w, 1, 2, HAMLET_WHY_TEST, 3);
    if (memcmp(&w, &was, sizeof w) != 0 ||
        hamlet_world_error(&w, NULL) != HAMLET_ERR_ROLL)
        return fail(5, "a world stopped by a roll went on");
    return 0;
}
