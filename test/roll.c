/*
 * test/roll.c -- request 06: hamlet_roll taken by itself. Compiled by
 * test.sh with hamlet_roll.c and nothing else; not part of the hamlet
 * binary.
 *
 * Modes, one law each:
 *   known   answers worked out before hamlet_roll.c was written, by
 *           the model in test.sh (Python, written from hamlet_roll.h,
 *           sharing no code with the C). Any change to the mixer, to
 *           the start, to the order or the width of the arguments
 *           moves them.
 *   table   prints names, n and the roll, for that model to work out
 *           again: the known answers, then 40,000 more (whole 64-bit
 *           words, small numbers, and the names a world draws with
 *           over its whole life); and 3,000 scenes and tiles with
 *           their keys.
 *   dist    criterion 5: each outcome of n = 7 turns up as often as
 *           the others when one argument counts up and the rest stay;
 *           n = 1 gives 0; a large n stays below n and uses its range.
 *   pairs   a roll says nothing of the next tick's, or the next
 *           actor's: ticks and ids count up by one, so those are the
 *           neighbours a rule meets.
 *   bits    every bit of every argument counts, and who is not why.
 *   scale   n is not part of the name: the same name with twice the n
 *           is the same draw on a range twice as fine.
 *   keys    scene and tile keys are distinct in their range, laid out
 *           as the header says, and wrap outside it as it says.
 */

/* Local Headers */
#include "hamlet_roll.h"

/* Standard Headers */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    BAD_MODE = 91,
    SWEEP = 1000000,            /* calls in one sweep */
    BASES = 4096,
    TABLE_MORE = 40000,
    TABLE_KEYS = 3000
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "roll: %s\n", what);
    return code;
}

/* --------------------------------------------------------------------------- */

typedef struct {
    uint32_t seed;
    int64_t tick;
    uint32_t who;
    uint32_t why;
    uint32_t n;
    uint32_t want;
} answer;

static const answer KNOWN[] = {
    /* The all-zero name is not 0: the hash does not start at 0. */
    { 0x0u, 0LL, 0x0u, 0x0u, 0xffffffffu, 425174879u },
    { 0x0u, 0LL, 0x0u, 0x0u, 0x7u, 0u },
    { 0x0u, 0LL, 0x0u, 0x0u, 0x1u, 0u },
    { 0x0u, 0LL, 0x0u, 0x0u, 0x2u, 0u },
    { 0x0u, 0LL, 0x0u, 0x0u, 0x80000000u, 212587440u },
    /* Seed 0 is a seed: its village's spawn gate at tick 1. */
    { 0x0u, 1LL, 0x0u, 0x4u, 0x8u, 4u },
    /* A tick below 0, and the top bit of each argument. */
    { 0x1u, -1LL, 0x0u, 0x4u, 0x80000000u, 1434601263u },
    { 0x1u, INT64_MIN, 0x0u, 0x4u, 0x80000000u, 506335054u },
    { 0x80000000u, 0LL, 0x0u, 0x0u, 0x80000000u, 746482509u },
    { 0x0u, 0LL, 0x80000000u, 0x0u, 0x80000000u, 2109717898u },
    { 0x0u, 0LL, 0x0u, 0x80000000u, 0x80000000u, 2016277837u },
    /* Bit 32 of tick, which no other argument has. */
    { 0x0u, 0x100000000LL, 0x0u, 0x0u, 0x80000000u, 964118598u },
    /* Every bit of every argument. Each goes in as one 64-bit word,
     * the 32-bit ones with zeros above: an implementation that packs
     * two of them into a word, or extends a sign, gives another
     * number, and so would a wider who or why that did not keep
     * today's values where they are. */
    { 0xffffffffu, -1LL, 0xffffffffu, 0xffffffffu, 0xffffffffu, 141656398u },
    /* One name, each n the request names; and n of 0. */
    { 0x1u, 200LL, 0x5u, 0x3u, 0x1u, 0u },
    { 0x1u, 200LL, 0x5u, 0x3u, 0x2u, 1u },
    { 0x1u, 200LL, 0x5u, 0x3u, 0x7u, 6u },
    { 0x1u, 200LL, 0x5u, 0x3u, 0x80000000u, 1990939523u },
    { 0x1u, 200LL, 0x5u, 0x3u, 0xffffffffu, 3981879046u },
    { 0x1u, 200LL, 0x5u, 0x3u, 0x0u, 0u },
    /* Seed 1's village: its gate opens at tick 3, and the newborn is
     * of faction 1; tile 1,1 is no wall; and the scene to the west
     * has no brush on its tile 1,1. */
    { 0x1u, 3LL, 0x0u, 0x4u, 0x8u, 0u },
    { 0x1u, 3LL, 0x0u, 0x6u, 0x2u, 1u },
    { 0x1u, 0LL, 0xdu, 0x1u, 0x7u, 4u },
    { 0x1u, 0LL, 0xffe0000du, 0x2u, 0x5u, 2u }
};
#define NKNOWN ((int)(sizeof KNOWN / sizeof KNOWN[0]))

static int mode_known(void)
{
    int i;

    for (i = 0; i < NKNOWN; i++) {
        const answer *k = &KNOWN[i];

        if (hamlet_roll(k->seed, k->tick, k->who, k->why, k->n) != k->want) {
            fprintf(stderr, "roll: known answer %d: got %" PRIu32 ", want %"
                    PRIu32 "\n", i, hamlet_roll(k->seed, k->tick, k->who,
                                                k->why, k->n), k->want);
            return 1;
        }
    }
    /* The whys are these numbers and no others, for good. */
    if (HAMLET_WHY_TERRAIN_WALL != 1 || HAMLET_WHY_TERRAIN_BRUSH != 2 ||
        HAMLET_WHY_WANDER_DIR != 3 || HAMLET_WHY_SPAWN_GATE != 4 ||
        HAMLET_WHY_SPAWN_PICK != 5 || HAMLET_WHY_SPAWN_FACTION != 6 ||
        HAMLET_WHY_TEST != 255)
        return fail(2, "a why changed its number");
    return 0;
}

/* A stream of 64-bit words to make names from: Knuth's MMIX linear
 * congruence. It has nothing of hamlet_roll in it. */
static uint64_t lcg_next(uint64_t *x)
{
    *x = *x * 6364136223846793005ULL + 1442695040888963407ULL;
    return *x;
}

/* The tick whose bits are v, by arithmetic the standard defines (a
 * cast of a value past INT64_MAX is the compiler's to choose). */
static int64_t as_tick(uint64_t v)
{
    return v <= (uint64_t)INT64_MAX ? (int64_t)v : -(int64_t)(~v) - 1;
}

/* Likewise an int from 32 bits. */
static int as_int(uint32_t v)
{
    return v <= (uint32_t)INT32_MAX ? (int)v : -(int)(~v) - 1;
}

static void print_line(uint32_t seed, int64_t tick, uint32_t who,
                       uint32_t why, uint32_t n)
{
    printf("%" PRIu32 "\t%" PRId64 "\t%" PRIu32 "\t%" PRIu32 "\t%" PRIu32
           "\t%" PRIu32 "\n", seed, tick, who, why, n,
           hamlet_roll(seed, tick, who, why, n));
}

/* The known answers' names, then names of every size: whole words,
 * and the small numbers a world draws with. */
static int mode_table(void)
{
    uint64_t x = 2026;
    int i;

    for (i = 0; i < NKNOWN; i++)
        print_line(KNOWN[i].seed, KNOWN[i].tick, KNOWN[i].who, KNOWN[i].why,
                   KNOWN[i].n);
    for (i = 0; i < TABLE_MORE; i++) {
        uint32_t seed = (uint32_t)(lcg_next(&x) >> 32);
        int64_t tick = as_tick(lcg_next(&x));
        uint32_t who = (uint32_t)(lcg_next(&x) >> 32);
        uint32_t why = (uint32_t)(lcg_next(&x) >> 32);
        uint32_t n = (uint32_t)(lcg_next(&x) >> 32);

        if (i % 4 == 1) {
            seed %= 16;
            tick = (int64_t)((uint64_t)tick % 3000);
            who %= 4096;
            why = 1 + why % 6;
            n = 1 + n % 16;
        } else if (i % 4 == 3) {
            /* A world's draws over its whole life: any seed an int
             * can be, any tick a run can reach, ids and keys, the six
             * purposes, and the n a rule asks with. */
            seed &= 0x7fffffffu;
            tick = (int64_t)((uint64_t)tick % 10000001u);
            who = (i % 8 == 3) ? who % 100000u :
                hamlet_roll_tile_key(as_int(who) % 9, as_int(who >> 8) % 9,
                                     (int)(who % 122u) - 1);
            why = 1 + why % 6;
            n = 1 + n % 64;
        }
        print_line(seed, tick, who, why, n);
    }
    /* Keys: scenes and tiles near the village, at the edge of the
     * range and past it, and anywhere an int can be. */
    for (i = 0; i < TABLE_KEYS; i++) {
        int sx = as_int((uint32_t)(lcg_next(&x) >> 32));
        int sy = as_int((uint32_t)(lcg_next(&x) >> 32));
        int index = as_int((uint32_t)(lcg_next(&x) >> 32));

        if (i % 3 == 1) {
            sx = sx % 9;
            sy = sy % 9;
            index = (int)((unsigned)index % 1034u) - 3;
        } else if (i % 3 == 2) {
            sx = HAMLET_ROLL_COORD_MIN - 2 + (int)((unsigned)sx % 5u) +
                 (i % 2) * (HAMLET_ROLL_COORD_MAX - HAMLET_ROLL_COORD_MIN);
            sy = HAMLET_ROLL_COORD_MIN - 2 + (int)((unsigned)sy % 5u) +
                 (i % 4 / 2) * (HAMLET_ROLL_COORD_MAX - HAMLET_ROLL_COORD_MIN);
            index = (int)((unsigned)index % 1034u) - 3;
        }
        printf("scene\t%d\t%d\t%" PRIu32 "\n", sx, sy,
               hamlet_roll_scene_key(sx, sy));
        printf("tile\t%d\t%d\t%d\t%" PRIu32 "\n", sx, sy, index,
               hamlet_roll_tile_key(sx, sy, index));
    }
    return ferror(stdout) ? 1 : 0;
}

/* --------------------------------------------------------------------------- */

/* The roll for the fixed name of the sweeps, with one argument put to
 * i: 0 the tick, 1 who, 2 the seed, 3 why. */
static uint32_t swept(int which, uint32_t i, uint32_t n)
{
    uint32_t seed = 1, who = 5, why = HAMLET_WHY_TEST;
    int64_t tick = 200;

    switch (which) {
    case 0:
        tick = (int64_t)i;
        break;
    case 1:
        who = i;
        break;
    case 2:
        seed = i;
        break;
    default:
        why = i;
        break;
    }
    return hamlet_roll(seed, tick, who, why, n);
}

static int mode_dist(void)
{
    /* Seven outcomes over a million calls: 142,857 each, give or take
     * a standard deviation of 350 (the square root of 10^6 * 1/7 *
     * 6/7). The band is five of those, which a fair roll leaves about
     * once in 1.7 million counts. (The request's "within 0.5% of 1/7"
     * is 714 counts if it is a share of the count, two standard
     * deviations, which a fair roll leaves in one sweep in four; the
     * band here is 1.2% of the count.) */
    enum { MEAN = 142857, BAND = 1750 };
    long count[7];
    uint32_t i, r, low, high;
    int which, v;

    for (which = 0; which < 4; which++) {
        memset(count, 0, sizeof count);
        for (i = 0; i < SWEEP; i++) {
            r = swept(which, i, 7);
            if (r >= 7)
                return fail(1, "a roll of 7 is not below 7");
            count[r]++;
        }
        for (v = 0; v < 7; v++) {
            if (count[v] < MEAN - BAND || count[v] > MEAN + BAND) {
                fprintf(stderr, "roll: sweep %d: outcome %d came up %ld "
                        "times, outside %d to %d\n", which, v, count[v],
                        MEAN - BAND, MEAN + BAND);
                return 2;
            }
        }
        /* n of 1 leaves one outcome; a large n stays below n, and
         * reaches both halves of its range. */
        low = high = 0;
        for (i = 0; i < SWEEP; i++) {
            if (swept(which, i, 1) != 0)
                return fail(3, "a roll of 1 is not 0");
            r = swept(which, i, 0x80000000u);
            if (r >= 0x80000000u)
                return fail(4, "a roll of 2^31 is not below it");
            low += r < 0x40000000u;
            high += r >= 0x40000000u;
            if (swept(which, i, 0xffffffffu) >= 0xffffffffu)
                return fail(4, "a roll of 2^32 - 1 is not below it");
        }
        if (low < SWEEP / 2 - 2500 || high < SWEEP / 2 - 2500)
            return fail(5, "a roll of 2^31 does not use both halves of "
                        "its range");
    }
    return 0;
}

/* The joint counts of a roll and its neighbour's, for n outcomes each:
 * n * n cells of a million pairs. A cell's standard deviation is the
 * square root of 10^6 * p * (1 - p) with p = 1 / (n * n): 433 for n =
 * 2 and 242 for n = 4; the band is five of those. */
static int pair_sweep(int which, uint32_t n, long band)
{
    long count[16];
    long mean = SWEEP / (long)(n * n);
    uint32_t i, a, b;
    int v;

    memset(count, 0, sizeof count);
    a = swept(which, 0, n);
    for (i = 0; i < SWEEP; i++) {
        b = swept(which, i + 1, n);
        if (a >= n || b >= n)
            return fail(1, "a roll is not below its n");
        count[a * n + b]++;
        a = b;
    }
    for (v = 0; v < (int)(n * n); v++) {
        if (count[v] < mean - band || count[v] > mean + band) {
            fprintf(stderr, "roll: argument %d, n %u: the pair %d then %d "
                    "came up %ld times, outside %ld to %ld\n", which,
                    (unsigned)n, v / (int)n, v % (int)n, count[v],
                    mean - band, mean + band);
            return 2;
        }
    }
    return 0;
}

static int mode_pairs(void)
{
    int which, rc;

    for (which = 0; which < 2; which++) {
        if ((rc = pair_sweep(which, 2, 2165)) != 0 ||
            (rc = pair_sweep(which, 4, 1211)) != 0)
            return rc;
    }
    return 0;
}

/* --------------------------------------------------------------------------- */

static int mode_bits(void)
{
    /* With n = 2^31 two unrelated rolls agree once in 2^31 tries, so
     * a bit that counts changes all 4,096 rolls, give or take none. */
    enum { BIG = 0x40000000, ENOUGH = 4000 };
    static uint32_t seed[BASES], who[BASES], why[BASES], base[BASES];
    static int64_t tick[BASES];
    const uint32_t n = 2u * (uint32_t)BIG;
    uint64_t x = 6;
    int i, bit, changed;

    for (i = 0; i < BASES; i++) {
        seed[i] = (uint32_t)(lcg_next(&x) >> 32);
        tick[i] = as_tick(lcg_next(&x));
        who[i] = (uint32_t)(lcg_next(&x) >> 32);
        why[i] = (uint32_t)(lcg_next(&x) >> 32);
        if (who[i] == why[i])
            why[i] ^= 1u;
        base[i] = hamlet_roll(seed[i], tick[i], who[i], why[i], n);
    }
    for (bit = 0; bit < 32 + 64 + 32 + 32; bit++) {
        changed = 0;
        for (i = 0; i < BASES; i++) {
            uint32_t s = seed[i], o = who[i], y = why[i];
            uint64_t t = (uint64_t)tick[i];

            if (bit < 32)
                s ^= (uint32_t)1 << bit;
            else if (bit < 96)
                t ^= (uint64_t)1 << (bit - 32);
            else if (bit < 128)
                o ^= (uint32_t)1 << (bit - 96);
            else
                y ^= (uint32_t)1 << (bit - 128);
            changed += hamlet_roll(s, as_tick(t), o, y, n) != base[i];
        }
        if (changed < ENOUGH) {
            fprintf(stderr, "roll: bit %d of the name (seed 0..31, tick "
                    "32..95, who 96..127, why 128..159) changed %d of %d "
                    "rolls\n", bit, changed, BASES);
            return 1;
        }
    }
    /* Who and why are two arguments, not one: changed about, the
     * same two numbers are another name. */
    changed = 0;
    for (i = 0; i < BASES; i++)
        changed += hamlet_roll(seed[i], tick[i], why[i], who[i], n) != base[i];
    if (changed < ENOUGH)
        return fail(2, "who and why changed about gave the same rolls");
    return 0;
}

static int mode_scale(void)
{
    static const uint32_t ns[] = { 1, 2, 7, 8, 1000, 0x40000000u };
    uint64_t x = 15;
    int i, k;

    /* The roll is the whole part of a fraction of n, and the fraction
     * is the name's alone: on a range twice as fine it falls in one
     * of the two halves of where it fell. */
    for (i = 0; i < 100000; i++) {
        uint32_t seed = (uint32_t)(lcg_next(&x) >> 32);
        int64_t tick = (int64_t)(lcg_next(&x) >> 40);
        uint32_t who = (uint32_t)(lcg_next(&x) >> 48);
        uint32_t why = 1 + (uint32_t)(lcg_next(&x) >> 61);

        for (k = 0; k < (int)(sizeof ns / sizeof ns[0]); k++) {
            if (hamlet_roll(seed, tick, who, why, 2 * ns[k]) / 2 !=
                hamlet_roll(seed, tick, who, why, ns[k]))
                return fail(1, "n is part of a draw's name");
        }
        if (hamlet_roll(seed, tick, who, why, 0) != 0)
            return fail(2, "a roll of 0 is not 0");
    }
    return 0;
}

/* --------------------------------------------------------------------------- */

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;

    return (x > y) - (x < y);
}

static int mode_keys(void)
{
    enum { SPAN = 17, PARTS = HAMLET_ROLL_TILES + 1 };
    static uint32_t keys[SPAN * SPAN * PARTS];
    size_t n = 0, i;
    int sx, sy, t;

    /* The layout the header gives. */
    if (hamlet_roll_scene_key(0, 0) != 0 ||
        hamlet_roll_tile_key(0, 0, 0) != 1 ||
        hamlet_roll_scene_key(1, 0) != (uint32_t)1 << 21 ||
        hamlet_roll_scene_key(0, 1) != (uint32_t)1 << 10 ||
        hamlet_roll_scene_key(-1, 0) != (uint32_t)0x7ff << 21 ||
        hamlet_roll_scene_key(0, -1) != (uint32_t)0x7ff << 10 ||
        hamlet_roll_tile_key(-1, -1, HAMLET_ROLL_TILES - 1) != 0xffffffffu ||
        hamlet_roll_tile_key(3, -2, 120) !=
            (((uint32_t)3 << 21) | ((uint32_t)0x7fe << 10) | 121u))
        return fail(1, "a key is not laid out as the header says");
    if (HAMLET_ROLL_COORD_MIN != -1024 || HAMLET_ROLL_COORD_MAX != 1023 ||
        HAMLET_ROLL_TILES != 1023)
        return fail(1, "the key's range changed");

    /* Every key of the scenes from -8 to 8 each way: the scene's own
     * and each of its tiles'. None twice. */
    for (sy = -8; sy <= 8; sy++) {
        for (sx = -8; sx <= 8; sx++) {
            keys[n++] = hamlet_roll_scene_key(sx, sy);
            for (t = 0; t < HAMLET_ROLL_TILES; t++)
                keys[n++] = hamlet_roll_tile_key(sx, sy, t);
        }
    }
    qsort(keys, n, sizeof keys[0], cmp_u32);
    for (i = 1; i < n; i++) {
        if (keys[i] == keys[i - 1])
            return fail(2, "two keys of the scenes near the village are "
                        "the same");
    }

    /* The corners of the range are four scenes, and their neighbours
     * inside it are others. */
    n = 0;
    for (sy = HAMLET_ROLL_COORD_MIN; sy <= HAMLET_ROLL_COORD_MAX;
         sy += HAMLET_ROLL_COORD_MAX - HAMLET_ROLL_COORD_MIN) {
        for (sx = HAMLET_ROLL_COORD_MIN; sx <= HAMLET_ROLL_COORD_MAX;
             sx += HAMLET_ROLL_COORD_MAX - HAMLET_ROLL_COORD_MIN) {
            keys[n++] = hamlet_roll_scene_key(sx, sy);
            keys[n++] = hamlet_roll_scene_key(sx < 0 ? sx + 1 : sx - 1, sy);
            keys[n++] = hamlet_roll_scene_key(sx, sy < 0 ? sy + 1 : sy - 1);
            keys[n++] = hamlet_roll_tile_key(sx, sy, 0);
            keys[n++] = hamlet_roll_tile_key(sx, sy, HAMLET_ROLL_TILES - 1);
        }
    }
    qsort(keys, n, sizeof keys[0], cmp_u32);
    for (i = 1; i < n; i++) {
        if (keys[i] == keys[i - 1])
            return fail(3, "two keys at the edge of the range are the same");
    }

    /* Past the edge a key wraps, as the header says: one scene more
     * is the scene 2,048 back, and the tile after the last has the
     * scene's own key. */
    if (hamlet_roll_scene_key(HAMLET_ROLL_COORD_MAX + 1, 0) !=
            hamlet_roll_scene_key(HAMLET_ROLL_COORD_MIN, 0) ||
        hamlet_roll_scene_key(0, HAMLET_ROLL_COORD_MIN - 1) !=
            hamlet_roll_scene_key(0, HAMLET_ROLL_COORD_MAX) ||
        hamlet_roll_tile_key(5, 7, 2 * 1024 + 3) !=
            hamlet_roll_tile_key(5, 7, 3) ||
        hamlet_roll_tile_key(-4, 9, HAMLET_ROLL_TILES) !=
            hamlet_roll_scene_key(-4, 9) ||
        hamlet_roll_tile_key(-4, 9, -1) != hamlet_roll_scene_key(-4, 9))
        return fail(4, "a key past the range is not the one the header "
                    "says");
    return 0;
}

/* --------------------------------------------------------------------------- */

int main(int argc, char **argv)
{
    const char *mode = argc == 2 ? argv[1] : "";

    if (strcmp(mode, "known") == 0)
        return mode_known();
    if (strcmp(mode, "table") == 0)
        return mode_table();
    if (strcmp(mode, "dist") == 0)
        return mode_dist();
    if (strcmp(mode, "pairs") == 0)
        return mode_pairs();
    if (strcmp(mode, "bits") == 0)
        return mode_bits();
    if (strcmp(mode, "scale") == 0)
        return mode_scale();
    if (strcmp(mode, "keys") == 0)
        return mode_keys();
    fprintf(stderr, "usage: roll known|table|dist|pairs|bits|scale|keys\n");
    return BAD_MODE;
}
