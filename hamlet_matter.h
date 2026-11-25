/*
 * hamlet_matter.h -- per-material tile counts, neighbour-update
 * falls, and the item-stack layer.
 *
 * The game owns this data. athanor is not called from here. Material
 * identifiers are integers; none are named. Integer math only.
 */
#ifndef HAMLET_MATTER_H
#define HAMLET_MATTER_H

#include <stdint.h>

#define HAMLET_TILE_UNITS 64
#define HAMLET_MAT_SLOTS 16
#define HAMLET_STACK_COMP_MAX 8

enum {
    HAMLET_PLACE_TILE = 0,
    HAMLET_PLACE_HELD = 1,
    HAMLET_PLACE_WORN = 2,
    HAMLET_PLACE_IN = 3,
    HAMLET_PLACE_BUILT = 4
};

typedef struct {
    uint16_t mat;   /* 0 is an empty slot, never a material */
    uint8_t n;      /* 1..64 when mat != 0 */
} hamlet_mcount;

typedef struct {
    uint8_t nmat;
    uint8_t used;   /* 0..HAMLET_TILE_UNITS */
    hamlet_mcount slot[HAMLET_MAT_SLOTS];
} hamlet_fill;

typedef uint32_t (*hamlet_density_fn)(uint16_t mat);

typedef struct {
    int32_t x, y, z;
    uint32_t mass;
    uint32_t drop;
} hamlet_harm;

typedef struct {
    uint16_t form;
    uint16_t ncomp;
    hamlet_mcount comp[HAMLET_STACK_COMP_MAX];
    uint32_t count;
    uint32_t volume;     /* size of one item */
    uint32_t capacity;   /* 0: not a container; else volume it may hold */
    uint8_t place;
    uint16_t part;       /* body part if worn or attached; else 0 */
    uint32_t parent;     /* container index + 1, or 0 */
    int32_t x, y, z;     /* tile when place is HAMLET_PLACE_TILE */
} hamlet_stack;

typedef struct {
    unsigned w, d, h;    /* x, y, z extents */
    int32_t x0, y0, z0;  /* world origin of tile[0,0,0] */
    hamlet_fill *tile;
    unsigned qhead, qn, qcap;
    int32_t (*q)[3];
    uint8_t *qflag;
    unsigned harm_n, harm_cap;
    hamlet_harm *harm;
    hamlet_density_fn density;
} hamlet_mgrid;

typedef struct {
    unsigned n, cap;
    hamlet_stack *s;
} hamlet_items;

/* Fill */
void hamlet_fill_clear(hamlet_fill *f);
unsigned hamlet_fill_used(const hamlet_fill *f);
unsigned hamlet_fill_room(const hamlet_fill *f);
unsigned hamlet_fill_count(const hamlet_fill *f, uint16_t mat);
uint32_t hamlet_fill_mass(const hamlet_fill *f, hamlet_density_fn density);
/* 0 on success, -1 if it will not fit, mat is 0, or n is 0. */
int hamlet_fill_add(hamlet_fill *f, uint16_t mat, unsigned n);
int hamlet_fill_sub(hamlet_fill *f, uint16_t mat, unsigned n);
/* Derive a 64-unit layout from (seed, x, y, z) and the counts.
 * The same inputs always give the same layout. */
void hamlet_fill_layout(const hamlet_fill *f, uint16_t layout[HAMLET_TILE_UNITS],
                        uint32_t seed, int32_t x, int32_t y, int32_t z);
/* Turn n_in of src into n_out of dst. Leftover src smaller than
 * waste_min is expended. 0 on success, -1 otherwise. */
int hamlet_fill_convert(hamlet_fill *f, uint16_t src, uint16_t dst,
                        unsigned n_in, unsigned n_out, unsigned waste_min);

/* Grid of tiles, z up. Origin is (0,0,0). 0 on success, -1 on bad size
 * or no memory. */
int hamlet_mgrid_init(hamlet_mgrid *g, unsigned w, unsigned d, unsigned h,
                     hamlet_density_fn density);
/* The same, with tile[0,0,0] at world (x0,y0,z0). */
int hamlet_mgrid_init_at(hamlet_mgrid *g, unsigned w, unsigned d, unsigned h,
                        int32_t x0, int32_t y0, int32_t z0,
                        hamlet_density_fn density);
void hamlet_mgrid_free(hamlet_mgrid *g);
hamlet_fill *hamlet_mgrid_at(hamlet_mgrid *g, int32_t x, int32_t y, int32_t z);
const hamlet_fill *hamlet_mgrid_look(const hamlet_mgrid *g, int32_t x, int32_t y,
                                    int32_t z);
/* Mark this tile and its six neighbours as dirty. */
void hamlet_mgrid_touch(hamlet_mgrid *g, int32_t x, int32_t y, int32_t z);
/* Process the dirty queue until it is empty. Returns unit-steps poured. */
unsigned hamlet_mgrid_settle(hamlet_mgrid *g);

/* Items */
int hamlet_items_init(hamlet_items *it, unsigned cap);
void hamlet_items_free(hamlet_items *it);
/* Append a stack. Returns its index, or -1. */
int hamlet_items_add(hamlet_items *it, const hamlet_stack *st);
uint32_t hamlet_items_held_volume(const hamlet_items *it, unsigned parent);
/* 0 if parent is a container that can take vol more, -1 if not. */
int hamlet_items_can_put(const hamlet_items *it, unsigned parent, uint32_t vol);
/* Stacks above the floor (z > g->z0) fall while the tile below (z - 1)
 * is empty, resting on the tile above the support (or at g->z0).
 * Returns how many stacks moved at least once. */
unsigned hamlet_items_fall(hamlet_items *it, hamlet_mgrid *g);

/* Carry: allowance at baseline strength 10 is kind_carry_at_10.
 * Excess is 0 when load <= allowance, else load - allowance. */
uint32_t hamlet_carry_allowance(uint32_t strength, uint32_t kind_carry_at_10);
uint32_t hamlet_carry_excess(uint32_t load, uint32_t allowance);

#endif
