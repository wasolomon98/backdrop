/*
 * hamlet_fell.h -- a tree's lean, and the fall heading the game
 * hands to athanor's hinge stepper.
 *
 * Chopping narrows the heading roll. It does not decide whether
 * the tree falls (MAKE-6). Headings are 1/65536 of a turn.
 * Integer math only. athanor is not called from here.
 */
#ifndef HAMLET_FELL_H
#define HAMLET_FELL_H

#include <stdint.h>

typedef uint16_t hamlet_heading;

typedef struct {
    hamlet_heading heading;
    uint16_t magnitude; /* 0..65535; 65535 leans fully toward heading */
} hamlet_lean;

/* Seeded at growth from the world's seed and the tree's place. */
hamlet_lean hamlet_tree_lean(uint32_t seed, int32_t x, int32_t y, int32_t z);

/* Planned heading: away from the chopper, in the x-y plane
 * (z is up). The zero heading is +x (east). */
hamlet_heading hamlet_heading_away(int32_t tree_x, int32_t tree_y,
                                   int32_t chopper_x, int32_t chopper_y);

/* Fall heading: planned + lean bias + a hamlet_roll whose spread
 * is base_spread * 8 / (8 + chopping_bonus), then a uniform draw
 * in [-spread, +spread]. chopping_bonus is 0, 2, 4, 6 or 8.
 * Always returns a heading; there is no failure. */
hamlet_heading hamlet_fell_heading(hamlet_heading planned,
                                   hamlet_lean lean,
                                   uint32_t seed, int64_t tick,
                                   uint32_t who, uint32_t why,
                                   int chopping_bonus,
                                   uint16_t base_spread);

/*
 * athanor's hinge stepper (GREY GOO) is to receive only:
 *     heading  — the value hamlet_fell_heading returns
 *     tilt     — starting tilt, units athanor chooses
 * It is not invoked here.
 */

#endif
