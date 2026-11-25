/*
 * hamlet_roll.h -- the world's dice: a pure function, with no state.
 *
 * Provides: hamlet_roll, a whole number from 0 to n - 1 that depends
 * on its five arguments and on nothing else, the same on every
 * machine and in every build; the reasons a draw is made (why); the
 * keys that name a scene or a tile (who); and hamlet_roll_at, the
 * same roll for a place in a world of tiles. Nothing is kept between
 * calls: one draw cannot move another, there is nothing to save, and
 * any draw can be worked out again from its name. ISO C99 only, no
 * allocation, no way to fail. hamlet_world.c needs this file wherever
 * it is linked, vigil's build included.
 */
#ifndef HAMLET_ROLL_H
#define HAMLET_ROLL_H

/* Standard Headers */
#include <stdint.h>

/* Why a draw is made. One number for each purpose, part of the
 * draw's name. The list only grows: a number is never used again for
 * another purpose and never changes, or every world would change. 0
 * is not used. A tile's draw is named by the tile's key, a scene's by
 * the scene's key and a creature's by its id (who, below). */
enum {
    HAMLET_WHY_TERRAIN_WALL = 1,    /* a tile: is it a wall? (tick 0) */
    HAMLET_WHY_TERRAIN_BRUSH = 2,   /* a tile: does brush grow? (tick 0) */
    HAMLET_WHY_WANDER_DIR = 3,      /* a creature: which way it steps */
    HAMLET_WHY_SPAWN_GATE = 4,      /* a scene: does it spawn this tick? */
    HAMLET_WHY_SPAWN_PICK = 5,      /* a scene: on which free tile */
    HAMLET_WHY_SPAWN_FACTION = 6,   /* a scene: of which faction */
    /* The plate's draws, each through hamlet_roll_at, below. */
    HAMLET_WHY_LAND = 7,            /* a point of the land's lattice: its
                                     * height (tick 0) */
    HAMLET_WHY_SITE = 8,            /* a column: its draw as a site of a
                                     * kind of node (tick 0; the kind's
                                     * name) */
    HAMLET_WHY_SITE_KEPT = 9,       /* a column: is that site kept?
                                     * (tick 0; the kind's name) */
    HAMLET_WHY_SPROUT = 10,         /* a site: the days it waits before
                                     * a node comes up (the first tick
                                     * of the day it fell open; the
                                     * kind's name) */
    HAMLET_WHY_ADAPTABLE = 11,      /* a creature: which untrained skill
                                     * Adaptable trains (tick 0; who is
                                     * the creature's id) */
    HAMLET_WHY_TEST = 255           /* for tests; no rule draws with it */
};

/* The key of a scene or of one of its tiles: 32 bits, most
 * significant first,
 *     11 bits  sx, as two's complement
 *     11 bits  sy, as two's complement
 *     10 bits  the part: 0 for the scene itself, 1 + index for a tile
 * that is, in unsigned 32-bit arithmetic,
 *     (((uint32_t)sx & 0x7ff) << 21) | (((uint32_t)sy & 0x7ff) << 10)
 *         | (part & 0x3ff)
 * Keys are distinct for scene coordinates from HAMLET_ROLL_COORD_MIN
 * to HAMLET_ROLL_COORD_MAX and tile indices from 0 to
 * HAMLET_ROLL_TILES - 1. Outside that range nothing fails and the
 * key wraps, for any int: a coordinate counts modulo 2048, so a scene
 * 2,048 scenes away has this scene's keys and its terrain; and a
 * tile's part is 1 + index modulo 1024, so index HAMLET_ROLL_TILES,
 * like index -1, has the key of the scene itself. */
enum {
    HAMLET_ROLL_COORD_MIN = -1024,
    HAMLET_ROLL_COORD_MAX = 1023,
    HAMLET_ROLL_TILES = 1023
};

/* Keys */
uint32_t hamlet_roll_scene_key(int sx, int sy);
/* index is the tile's place in row order: y * (the plate's width) + x. */
uint32_t hamlet_roll_tile_key(int sx, int sy, int index);

/* The roll */
/* A whole number from 0 to n - 1; 0 if n is 0. The draw's name is
 * (seed, tick, who, why):
 *     seed  the world's seed
 *     tick  the world's tick at the draw; 0 for terrain, which may not
 *           depend on when a scene is first walked into
 *     who   whose draw it is: an actor's id, or a key from above.
 *           Which of the two follows from why.
 *     why   one of HAMLET_WHY_
 * n is not part of the name. It is the number of outcomes, and scales
 * the same underlying draw: the same name with another n is the same
 * fraction of the way from 0 to n. A run that changes only an n (the
 * spawn gate under another spawn_mod) therefore finds every other
 * name giving the number it gave; which names come to be drawn is
 * the rules' business, and may change with what the gate lets in.
 *
 * How it is worked out, in 64-bit unsigned arithmetic:
 *     h = 0x9e3779b97f4a7c15
 *     for each of seed, tick, who, why, in that order: h = mix(h ^ word)
 *     the roll is ((h >> 32) * n) >> 32
 * where
 *     mix(z):  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9
 *              z = (z ^ (z >> 27)) * 0x94d049bb133111eb
 *              the result is z ^ (z >> 31)
 * Each argument goes in as one whole 64-bit word: seed, who and why
 * with zeros above their 32 bits, tick as its two's complement bits.
 * A later version may therefore take a wider who or why, and every
 * draw made with today's values will still be the draw it is now.
 *
 * mix is the finaliser of SplitMix64 (Steele, Lea and Flood, "Fast
 * splittable pseudorandom number generators", OOPSLA 2014) with the
 * constants of Vigna's public-domain splitmix64.c, which are
 * Stafford's "Mix13"; the start is that generator's increment, the
 * golden ratio in 64 bits. No constant was chosen here. The roll
 * hides nothing and is not meant to: anyone can work a draw out,
 * which is the point. */
uint32_t hamlet_roll(uint32_t seed, int64_t tick, uint32_t who,
                     uint32_t why, uint32_t n);

/* The roll at a place */
/* The same roll, for a draw that belongs to a place in a world of
 * tiles, where the 32 bits of who cannot name the place. A whole
 * number from 0 to n - 1; 0 if n is 0. The draw's name is (seed,
 * tick, x, y, z, why) and, when name is not NULL, the bytes of that
 * string too. name is the name of a record of the tables: a draw
 * made for one kind of thing is then not another kind's draw at the
 * same place, and it does not move when the table gains a row, as it
 * would if the kind were named by its place in the table.
 *
 * How it is worked out, with hamlet_roll's start and its mix:
 *     h = 0x9e3779b97f4a7c15
 *     for each of seed, tick, x, y, z, why, in that order:
 *         h = mix(h ^ word)
 *     if name is not NULL: for each byte of it, in order,
 *         h = mix(h ^ byte); and then h = mix(h ^ 0x100), a word no
 *         byte is, which ends the name
 *     the roll is ((h >> 32) * n) >> 32
 * seed and why go in with zeros above their 32 bits; tick, x, y and
 * z as their two's complement bits in 64; a byte as 0 to 255. An
 * empty name is not no name: it is ended like any other. hamlet_roll
 * is not a case of this one, since its who is one word where this
 * has three. n scales the draw as it does there. */
uint32_t hamlet_roll_at(uint32_t seed, int64_t tick, int32_t x, int32_t y,
                        int32_t z, uint32_t why, const char *name,
                        uint32_t n);


/* INTERIM Lucky (Solomon, 21 November 2026, 2:00 PM CT). He will do a
 * full feat pass later. Ranks I to V give L = 5, 10, 15, 20 and 25
 * percent. Current rolls are a uniform draw of 0..n-1 and have no
 * outcome classes, so this is the smallest hook that applies Lucky:
 * the caller names each of the n equally likely slots as positive,
 * negative or neutral. Positive slots are weighted by (100+L),
 * negative by (100-L), neutral by 100, and a deterministic
 * hamlet_roll over the total weight picks the slot (the total is
 * then 1). L of 0, or a NULL class list, is hamlet_roll itself.
 * Nobody is given the feat by default. Integer math only. */
enum {
    HAMLET_ROLL_NEUTRAL = 0,
    HAMLET_ROLL_POS = 1,
    HAMLET_ROLL_NEG = 2
};

/* Rank 1..5 -> 5, 10, 15, 20, 25; otherwise -1. */
int hamlet_lucky_percent(int rank);

/* A classed draw, as above. cls[i] is HAMLET_ROLL_POS, NEG or
 * NEUTRAL. lucky_percent is 0 or a value from hamlet_lucky_percent.
 * Returns 0..n-1; 0 if n is 0. */
uint32_t hamlet_roll_classed(uint32_t seed, int64_t tick, uint32_t who,
                             uint32_t why, uint32_t n,
                             const unsigned char *cls,
                             unsigned lucky_percent);

#endif
