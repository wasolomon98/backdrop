/*
 * hamlet_plate_in.h -- what the plate's own files share (request
 * E1-01). Not for callers: hamlet_plate.h is the plate.
 *
 * Provides: the wheel's entry, columns by index, and the handful of
 * steps that both the making of a plate (hamlet_plate.c) and its tick
 * (hamlet_plate_tick.c) take: what a node holds and the room it
 * takes, laying and lifting things, a column that changed, an event,
 * a filing on the wheel. ISO C99.
 */
#ifndef HAMLET_PLATE_IN_H
#define HAMLET_PLATE_IN_H

/* Local Headers */
#include "hamlet_path.h"
#include "hamlet_plate.h"
#include "hamlet_roll.h"

enum {
    PL_TILE_MM = HAMLET_STEP_SIDE   /* a tile's edge: four of athanor's
                                     * cells, which the tables hold the
                                     * world to */
};

/* One filing on the wheel: at a tick, a creature (key is its id) or a
 * node (key is its column). */
struct hamlet_wheel_entry {
    long long tick;
    int node;
    int key;
};

/* Columns: (x, y) of the box as one index, south to north and west to
 * east within a row. The order of indices is the order of addresses. */
static inline int pl_ncol(const hamlet_plate *p)
{
    return p->ground.nx * p->ground.ny;
}

static inline int pl_col(const hamlet_plate *p, int x, int y)
{
    const hamlet_ground *g = &p->ground;

    if (g->top == NULL || x < g->x0 || x >= g->x0 + g->nx || y < g->y0 ||
        y >= g->y0 + g->ny)
        return -1;
    return (y - g->y0) * g->nx + (x - g->x0);
}

static inline int pl_x(const hamlet_plate *p, int col)
{
    return p->ground.x0 + col % p->ground.nx;
}

static inline int pl_y(const hamlet_plate *p, int col)
{
    return p->ground.y0 + col / p->ground.nx;
}

/* The z of the tile a body stands in at a column: the one above the
 * ground's top (WORLD-8). */
static inline int pl_z(const hamlet_plate *p, int col)
{
    return p->ground.top[col] + 1;
}

/* The plate stops, for a reason. The first reason is kept. */
void hamlet_pl_fail(hamlet_plate *p, int why);

/* The stockpile's tiles, numbered in the order of their addresses. */
int hamlet_pl_nstock(const hamlet_plate *p);
int hamlet_pl_stock_index(const hamlet_plate *p, int col);  /* or -1 */
int hamlet_pl_stock_col(const hamlet_plate *p, int i);
long long hamlet_pl_stock_free(const hamlet_plate *p, int i);

/* Nodes */
/* What the node standing at a column holds, in ml, and its kind; -1
 * and kind -1 where none stands. */
long long hamlet_pl_node_amount(const hamlet_plate *p, int col, int *kind);
/* The room the node standing at a column takes from its tile. */
long long hamlet_pl_node_room(const hamlet_plate *p, int col);
/* What a node that came up has grown to after so many days. */
long long hamlet_pl_grown(const hamlet_node_kind *k, long long age);
/* The day a node next grows, or -1 if it is full or never grew. */
long long hamlet_pl_grow_day(const hamlet_node_kind *k,
                             const hamlet_pnode *n);
/* The record of the node at a column, made from the seed's if it had
 * none. NULL where the seed made no node, or out of memory (the plate
 * then stops). The pointer is good until the next call that may add
 * or drop a record. */
hamlet_pnode *hamlet_pl_node_touch(hamlet_plate *p, int col);
/* Drops the record of a node that is again as its seed made it. */
void hamlet_pl_node_settle(hamlet_plate *p, int col);

/* Room */
/* Bodies in a column, not counting the creature with id but. */
int hamlet_pl_bodies(const hamlet_plate *p, int col, int but);
/* The room left in the tile above a column's ground: a tile's, less
 * what lies there and the node there, and less the bodies there other
 * than but. May be under 0 for a tile that closed about a body. */
long long hamlet_pl_room(const hamlet_plate *p, int col, int but);
/* 1 if a body may stand in a column, other bodies aside. */
int hamlet_pl_standable(const hamlet_plate *p, int col);
/* What lies or stands in a column changed: whether a body may stand
 * there is asked again, and an empty site there opens or shuts. */
void hamlet_pl_col_changed(hamlet_plate *p, int col);

/* Things */
hamlet_thing *hamlet_pl_thing(hamlet_plate *p, int id);
/* A fresh thing with the next id, zeroed but for the id; NULL out of
 * memory (the plate then stops). Earlier pointers into the things
 * are no good after it. */
hamlet_thing *hamlet_pl_thing_new(hamlet_plate *p);
void hamlet_pl_thing_free(hamlet_plate *p, hamlet_thing *t);
/* The stack of such things lying at a column, or NULL. */
hamlet_thing *hamlet_pl_lying(hamlet_plate *p, int col, int form,
                              int material, int owner);
/* Lays count things at a column: onto the stack alike there, or as a
 * new one. The stack, or NULL out of memory. The caller has seen to
 * the room. */
hamlet_thing *hamlet_pl_lay(hamlet_plate *p, int col, int form, int material,
                            int owner, long count);
/* Takes a lying stack off its tile's books, before it is lifted
 * whole, or count of it before a part is. */
void hamlet_pl_unlay(hamlet_plate *p, hamlet_thing *t, long count);

/* The wheel and the events */
void hamlet_pl_wheel(hamlet_plate *p, long long tick, int node, int key);
/* Takes the earliest filing if it is due by a tick; 1 if it did. */
int hamlet_pl_wheel_pop(hamlet_plate *p, long long tick,
                        struct hamlet_wheel_entry *out);
/* A new event of this tick, zeroed but for the verb, the tick and the
 * fields that mean none; never NULL. */
hamlet_pevent *hamlet_pl_event(hamlet_plate *p, int verb);

/* Reach */
void hamlet_pl_grid(const hamlet_plate *p, hamlet_grid *g,
                    const unsigned char *open);
void hamlet_pl_reach_fresh(hamlet_plate *p);
/* The last day whose growth has run. */
long long hamlet_pl_day_done(const hamlet_plate *p);
/* The whole part of a square root. */
long long hamlet_pl_isqrt(long long v);
/* Floor division, for a place below zero. */
int hamlet_pl_fdiv(int a, int b);

/* Matter grid: fill from the land, or free it. 0, or -1 on memory. */
int hamlet_pl_matter_open(hamlet_plate *p);
void hamlet_pl_matter_close(hamlet_plate *p);

#endif
