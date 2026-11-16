/*
 * hamlet_roll.c -- the world's dice: a pure function, with no state.
 * Provides: hamlet_roll, and the keys that name a scene or a tile.
 * Assumptions: ISO C99 only; uint64_t arithmetic wraps, as the
 * standard says it does. hamlet_roll.h says how a roll is worked out;
 * the sheet holds this file to a model written from that description
 * alone.
 */

/* Local Headers */
#include "hamlet_roll.h"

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
