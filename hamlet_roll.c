/*
 * hamlet_roll.c -- the world's dice: a pure function, with no state.
 * Provides: hamlet_roll, the keys that name a scene or a tile, and
 * hamlet_roll_at, the roll at a place.
 * Assumptions: ISO C99 only; uint64_t arithmetic wraps, as the
 * standard says it does. hamlet_roll.h says how a roll is worked out;
 * the sheet holds this file to a model written from that description
 * alone.
 */

/* Local Headers */
#include "hamlet_roll.h"

/* Standard Headers */
#include <stddef.h>

/* The key's fields (hamlet_roll.h). */
enum {
    COORD_MASK = 0x7ff,         /* 11 bits */
    PART_MASK = 0x3ff,          /* 10 bits */
    SX_SHIFT = 21,
    SY_SHIFT = 10
};

/* SplitMix64's increment, the golden ratio in 64 bits: where the hash
 * starts. Started from 0 it would give the all-zero name the hash 0,
 * and so the roll 0 for every n; seed 0 is a seed like any other. */
static const uint64_t START = 0x9e3779b97f4a7c15ULL;

/* SplitMix64's finaliser, with Stafford's "Mix13" constants. */
static uint64_t mix(uint64_t z)
{
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

static uint32_t key(int sx, int sy, uint32_t part)
{
    return (((uint32_t)sx & COORD_MASK) << SX_SHIFT) |
           (((uint32_t)sy & COORD_MASK) << SY_SHIFT) |
           (part & PART_MASK);
}

uint32_t hamlet_roll_scene_key(int sx, int sy)
{
    return key(sx, sy, 0);
}

uint32_t hamlet_roll_tile_key(int sx, int sy, int index)
{
    return key(sx, sy, (uint32_t)index + 1u);
}

uint32_t hamlet_roll(uint32_t seed, int64_t tick, uint32_t who,
                     uint32_t why, uint32_t n)
{
    uint64_t h = START;

    h = mix(h ^ (uint64_t)seed);
    h = mix(h ^ (uint64_t)tick);
    h = mix(h ^ (uint64_t)who);
    h = mix(h ^ (uint64_t)why);
    /* The top half of the hash is a fraction of 2^32; times n, its
     * whole part is below n. With n of 0 that is 0. */
    return (uint32_t)(((h >> 32) * (uint64_t)n) >> 32);
}

/* A word no byte is: it ends a name, so that no name is the start of
 * another. */
static const uint64_t NAME_END = 0x100;

uint32_t hamlet_roll_at(uint32_t seed, int64_t tick, int32_t x, int32_t y,
                        int32_t z, uint32_t why, const char *name,
                        uint32_t n)
{
    uint64_t h = START;
    const unsigned char *p;

    h = mix(h ^ (uint64_t)seed);
    h = mix(h ^ (uint64_t)tick);
    h = mix(h ^ (uint64_t)(int64_t)x);
    h = mix(h ^ (uint64_t)(int64_t)y);
    h = mix(h ^ (uint64_t)(int64_t)z);
    h = mix(h ^ (uint64_t)why);
    if (name != NULL) {
        for (p = (const unsigned char *)name; *p != 0; p++)
            h = mix(h ^ (uint64_t)*p);
        h = mix(h ^ NAME_END);
    }
    return (uint32_t)(((h >> 32) * (uint64_t)n) >> 32);
}

int hamlet_lucky_percent(int rank)
{
    static const int L[5] = { 5, 10, 15, 20, 25 };

    if (rank < 1 || rank > 5)
        return -1;
    return L[rank - 1];
}

static unsigned class_weight(unsigned char cls, unsigned lucky_percent)
{
    if (lucky_percent > 100)
        lucky_percent = 100;
    if (cls == HAMLET_ROLL_POS)
        return 100u + lucky_percent;
    if (cls == HAMLET_ROLL_NEG)
        return 100u - lucky_percent;
    return 100u;
}

uint32_t hamlet_roll_classed(uint32_t seed, int64_t tick, uint32_t who,
                             uint32_t why, uint32_t n,
                             const unsigned char *cls,
                             unsigned lucky_percent)
{
    uint64_t total, acc, pick;
    uint32_t i;

    if (n == 0)
        return 0;
    if (cls == NULL || lucky_percent == 0)
        return hamlet_roll(seed, tick, who, why, n);
    total = 0;
    for (i = 0; i < n; i++)
        total += class_weight(cls[i], lucky_percent);
    if (total == 0 || total > 0xffffffffULL)
        return hamlet_roll(seed, tick, who, why, n);
    /* The same named draw, scaled to the weight sum; walk the
     * cumulative weights to pick a slot. */
    pick = hamlet_roll(seed, tick, who, why, (uint32_t)total);
    acc = 0;
    for (i = 0; i < n; i++) {
        acc += class_weight(cls[i], lucky_percent);
        if (pick < acc)
            return i;
    }
    return n - 1;
}
