/*
 * test/roll_at.c -- request E1-01: hamlet_roll_at, the roll at a
 * place, taken by itself. Compiled by test.sh with hamlet_roll.c and
 * nothing else; not part of the hamlet binary.
 *
 * Modes, one law each:
 *   known   answers worked out by the model in test.sh (Python,
 *           written from hamlet_roll.h, sharing no code with the C)
 *           before this file was. Any change to the mixing, to the
 *           order or the width of the words, or to how a name ends
 *           moves them.
 *   table   prints names, n and the roll for that model to work out
 *           again: the known answers and 20,000 more.
 *   place   x, y and z each count, bit by bit, and none stands for
 *           another: a draw is its own place's.
 *   name    a name is part of the draw's name: no name is not the
 *           empty name, a name is not its own beginning, and two
 *           kinds do not share a draw.
 *   dist    the outcomes of n = 7 come up evenly as a place walks
 *           along x, along y and along z.
 */

/* Local Headers */
#include "hamlet_roll.h"

/* Standard Headers */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum {
    BAD_MODE = 91,
    TABLE_MORE = 20000,
    SWEEP = 700000
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "roll_at: %s\n", what);
    return code;
}

typedef struct {
    uint32_t seed;
    int64_t tick;
    int32_t x, y, z;
    uint32_t why;
    const char *name;           /* NULL: no name */
    uint32_t n;
    uint32_t want;
} answer;

static const answer KNOWN[] = {
    /* No name is not the empty name. */
    { 0x0u, 0LL, 0, 0, 0, 0x0u, NULL, 0xffffffffu, 1488908171u },
    { 0x0u, 0LL, 0, 0, 0, 0x0u, "", 0xffffffffu, 1645077495u },
    /* The land's lattice at the corner of the first box. */
    { 0x1u, 0LL, -64, 63, 0, 0x7u, NULL, 65536u, 19960u },
    /* A site: two kinds at one place, and a name cut short. */
    { 0x1u, 0LL, 5, -3, 1, 0x8u, "tree", 0x80000000u, 789889301u },
    { 0x1u, 0LL, 5, -3, 1, 0x8u, "bush", 0x80000000u, 57986020u },
    { 0x1u, 0LL, 5, -3, 1, 0x8u, "tre", 0x80000000u, 1115510487u },
    /* x is not y. */
    { 0x1u, 0LL, -3, 5, 1, 0x8u, "tree", 0x80000000u, 1710519607u },
    { 0x1u, 0LL, 5, -3, 1, 0x9u, "tree", 1000u, 494u },
    { 0x7u, 5760LL, 6, 2, 1, 0xau, "tree", 91u, 75u },
    /* Every bit of every word, and the ends of the range of a place. */
    { 0xffffffffu, -1LL, INT32_MIN, INT32_MAX, -1, 0xffffffffu, "a",
      0xffffffffu, 914220391u },
    /* Bit 32 of tick. */
    { 0x1u, 0x100000000LL, 0, 0, 0, 0x7u, NULL, 0x80000000u, 1107768538u }
};

enum { NKNOWN = (int)(sizeof KNOWN / sizeof KNOWN[0]) };

static uint32_t call(const answer *a)
{
    return hamlet_roll_at(a->seed, a->tick, a->x, a->y, a->z, a->why,
                          a->name, a->n);
}

static int mode_known(void)
{
    int i;

    for (i = 0; i < NKNOWN; i++) {
        uint32_t got = call(&KNOWN[i]);

        if (got != KNOWN[i].want) {
            fprintf(stderr, "roll_at: known %d: want %" PRIu32 " got %"
                    PRIu32 "\n", i, KNOWN[i].want, got);
            return 1;
        }
    }
    return 0;
}

/* A small generator for the table's arguments: the test's own, and
 * nothing the roll is made of (a 64-bit LCG, Knuth's MMIX constants). */
static uint64_t g_lcg = 0x243f6a8885a308d3ULL;

static uint64_t next(void)
{
    g_lcg = g_lcg * 6364136223846793005ULL + 1442695040888963407ULL;
    return g_lcg >> 11;
}

static void put_line(const answer *a)
{
    printf("%" PRIu32 " %" PRId64 " %" PRId32 " %" PRId32 " %" PRId32
           " %" PRIu32 " %s %" PRIu32 " %" PRIu32 "\n",
           a->seed, a->tick, a->x, a->y, a->z, a->why,
           a->name == NULL ? "-" : (a->name[0] == '\0' ? "=" : a->name),
           a->n, call(a));
}

static int mode_table(void)
{
    static const char *const names[] = {
        NULL, "", "a", "tree", "bush", "boulder", "node_of_31_characters_abcdefghi"
    };
    int i;

    for (i = 0; i < NKNOWN; i++)
        put_line(&KNOWN[i]);
    for (i = 0; i < TABLE_MORE; i++) {
        answer a;
        uint64_t r = next();

        a.seed = (uint32_t)next();
        a.tick = (r & 3) == 0 ? (int64_t)next() - (1LL << 40)
                              : (int64_t)(next() % 10000000u);
        a.x = (r & 4) ? (int32_t)(next() % 257u) - 128
                      : (int32_t)(uint32_t)next();
        a.y = (r & 8) ? (int32_t)(next() % 257u) - 128
                      : (int32_t)(uint32_t)next();
        a.z = (r & 16) ? (int32_t)(next() % 65u) - 32
                       : (int32_t)(uint32_t)next();
        a.why = (r & 32) ? (uint32_t)(next() % 16u) : (uint32_t)next();
        a.name = names[next() % (sizeof names / sizeof names[0])];
        a.n = (r & 64) ? (uint32_t)(next() % 1001u) : (uint32_t)next();
        a.want = 0;
        put_line(&a);
    }
    return 0;
}

static int mode_place(void)
{
    const uint32_t n = 0x80000000u;
    uint32_t base = hamlet_roll_at(1, 0, 0, 0, 0, HAMLET_WHY_TEST, "k", n);
    int b;

    for (b = 0; b < 32; b++) {
        int32_t v = (int32_t)(1u << b);

        if (hamlet_roll_at(1, 0, v, 0, 0, HAMLET_WHY_TEST, "k", n) == base ||
            hamlet_roll_at(1, 0, 0, v, 0, HAMLET_WHY_TEST, "k", n) == base ||
            hamlet_roll_at(1, 0, 0, 0, v, HAMLET_WHY_TEST, "k", n) == base)
            return fail(1, "a bit of a place does not count");
        if (hamlet_roll_at(1, 0, v, 0, 0, HAMLET_WHY_TEST, "k", n) ==
            hamlet_roll_at(1, 0, 0, v, 0, HAMLET_WHY_TEST, "k", n) ||
            hamlet_roll_at(1, 0, 0, v, 0, HAMLET_WHY_TEST, "k", n) ==
            hamlet_roll_at(1, 0, 0, 0, v, HAMLET_WHY_TEST, "k", n))
            return fail(1, "one axis stands for another");
    }
    /* A place below zero is not the place above it. */
    if (hamlet_roll_at(1, 0, -5, 0, 0, HAMLET_WHY_TEST, "k", n) ==
        hamlet_roll_at(1, 0, 5, 0, 0, HAMLET_WHY_TEST, "k", n))
        return fail(1, "-5 and 5 share a draw");
    return 0;
}

static int mode_name(void)
{
    const uint32_t n = 0x80000000u;
    uint32_t none = hamlet_roll_at(3, 0, 1, 2, 3, HAMLET_WHY_TEST, NULL, n);
    uint32_t empty = hamlet_roll_at(3, 0, 1, 2, 3, HAMLET_WHY_TEST, "", n);
    uint32_t a = hamlet_roll_at(3, 0, 1, 2, 3, HAMLET_WHY_TEST, "a", n);
    uint32_t ab = hamlet_roll_at(3, 0, 1, 2, 3, HAMLET_WHY_TEST, "ab", n);
    uint32_t ba = hamlet_roll_at(3, 0, 1, 2, 3, HAMLET_WHY_TEST, "ba", n);
    char hi[2];

    if (none == empty || empty == a || a == ab || ab == ba || none == a)
        return fail(1, "two names share a draw");
    /* A byte above 127 goes in as 128 to 255, whatever char is. */
    hi[0] = (char)0xe9;
    hi[1] = '\0';
    if (hamlet_roll_at(0, 0, 0, 0, 0, 0, hi, 0xffffffffu) != 3185090082u)
        return fail(1, "a high byte went in signed");
    return 0;
}

static int even(const long *count, long total)
{
    int i;

    for (i = 0; i < 7; i++) {
        long want = total / 7;

        if (count[i] < want - want / 100 || count[i] > want + want / 100)
            return 0;
    }
    return 1;
}

static int mode_dist(void)
{
    long cx[7], cy[7], cz[7];
    int32_t i;

    memset(cx, 0, sizeof cx);
    memset(cy, 0, sizeof cy);
    memset(cz, 0, sizeof cz);
    for (i = 0; i < SWEEP; i++) {
        cx[hamlet_roll_at(9, 0, i - SWEEP / 2, 4, 1, HAMLET_WHY_TEST, "k", 7)]++;
        cy[hamlet_roll_at(9, 0, 4, i - SWEEP / 2, 1, HAMLET_WHY_TEST, "k", 7)]++;
        cz[hamlet_roll_at(9, 0, 4, 1, i - SWEEP / 2, HAMLET_WHY_TEST, "k", 7)]++;
    }
    if (!even(cx, SWEEP) || !even(cy, SWEEP) || !even(cz, SWEEP))
        return fail(1, "an outcome of 7 is favoured along an axis");
    if (hamlet_roll_at(9, 0, 4, 4, 1, HAMLET_WHY_TEST, "k", 1) != 0 ||
        hamlet_roll_at(9, 0, 4, 4, 1, HAMLET_WHY_TEST, "k", 0) != 0)
        return fail(1, "n of 1 or of 0 did not give 0");
    return 0;
}

int main(int argc, char **argv)
{
    const char *m = argc > 1 ? argv[1] : "";

    if (strcmp(m, "known") == 0)
        return mode_known();
    if (strcmp(m, "table") == 0)
        return mode_table();
    if (strcmp(m, "place") == 0)
        return mode_place();
    if (strcmp(m, "name") == 0)
        return mode_name();
    if (strcmp(m, "dist") == 0)
        return mode_dist();
    return fail(BAD_MODE, "unknown mode");
}
