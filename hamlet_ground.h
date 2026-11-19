/*
 * hamlet_ground.h -- the plate's ground: athanor's box of chunks, and
 * the first land (request E1-01, design C.1 to C.4). Working names.
 *
 * Provides: the land rule, a pure function of the seed and a place in
 * whole numbers; a generator that fills athanor's chunks by it, a tile
 * at a time; and reads of the box by tile. A tile is four of athanor's
 * cells on a side (WORLD-3), and in this request all 64 cells of a
 * tile are one kind (WORLD-9): nothing here writes a cell once the
 * generator has. Needs the plate's tables loaded (hamlet_tables.h).
 * ISO C99 and libc; no fraction anywhere. Nothing here ends the
 * process.
 */
#ifndef HAMLET_GROUND_H
#define HAMLET_GROUND_H

/* Local Headers */
#include "hamlet_tables.h"
#include "vendor/athanor/chunk.h"

/* Standard Headers */
#include <stdint.h>

/* A box of ground. Owns athanor's box and one cache; release it with
 * hamlet_ground_close. A tile is (x, y, z): x east, y north, z up
 * (WORLD-2). */
typedef struct {
    chunk_box box;              /* athanor's; a chunk is made on first look */
    uint32_t seed;
    int x0, y0, z0;             /* the tile at the box's lowest corner */
    int nx, ny, nz;             /* tiles along each axis */
    signed char *top;           /* nx * ny: the land's height at each
                                 * column. A copy of the rule, kept so
                                 * that a look costs no draw; never
                                 * state, and never saved */
    int flat;                   /* 1: a board (hamlet_ground_flat) */
} hamlet_ground;

/* The land rule (WORLD-12, WORLD-16) */
/* The height of the column at (x, y): the z of its top solid tile, a
 * whole number from 0 to world: land.relief. A function of the seed,
 * x and y alone. Two columns that share a face differ by at most 1. */
int hamlet_land_height(uint32_t seed, int x, int y);
/* Athanor's kind of the tile at height z in a column of height h:
 * stone, with soil tiles of dirt on top (sand where h is at or below
 * the sea); above the ground, water up to the sea and then air. */
int hamlet_land_kind(int h, int z);

/* The box */
/* A box of east by north by up chunks: centred on the origin in x and
 * y, its lower half below z = 0. 0, or -1 (no tables, a size out of
 * range, no memory). */
int hamlet_ground_open(hamlet_ground *g, uint32_t seed, int east, int north,
                       int up);
/* A board for the sheet, which no seed makes: w by h columns from
 * (0, 0), every one with its top at z = 0, the land's soil of dirt
 * over stone, and no water anywhere. 0, or -1 as above. */
int hamlet_ground_flat(hamlet_ground *g, int w, int h);
/* Release everything; g is zeroed. Fine on a zeroed g. */
void hamlet_ground_close(hamlet_ground *g);
/* athanor's generator for this ground: fills a chunk by the land
 * rule, whole tiles at a time. */
int hamlet_ground_gen(chunk *out, unsigned long long seed, int32_t cx,
                      int32_t cy, int32_t cz);

/* Reading by tile */
/* 1 if the column (x, y) is in the box. */
int hamlet_ground_has(const hamlet_ground *g, int x, int y);
/* The land's height at a column of the box, from the cache; -1
 * outside the box. */
int hamlet_ground_top(const hamlet_ground *g, int x, int y);
/* 1 if the tile above the ground of a column of the box is air: the
 * column is not under water. 0 otherwise, and outside the box. */
int hamlet_ground_dry(const hamlet_ground *g, int x, int y);
/* Athanor's kind of what a column shows from above: water where it
 * is under water, else its top solid tile's. -1 outside the box. */
int hamlet_ground_face(const hamlet_ground *g, int x, int y);
/* Athanor's kind of the tile (x, y, z) by the rule that made this
 * ground: the land rule, or a board's. -1 outside the box. Reads no
 * chunk. */
int hamlet_ground_kind(const hamlet_ground *g, int x, int y, int z);
/* Reads the tile (x, y, z) out of athanor's box, cell by cell: how
 * many of its 64 cells are of each kind. Makes the chunk if nobody
 * has looked at it yet. 0, or -1 outside the box or out of memory. */
int hamlet_ground_cells(hamlet_ground *g, int x, int y, int z,
                        int count[HAMLET_TAB_KINDS]);

#endif
