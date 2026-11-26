/*
 * hamlet_plate.h -- the plate: a world of tiles made from a seed, in
 * which a founding party gathers into a stockpile (request E1-01).
 * Working names. The old world is hamlet_world.h and is not this.
 *
 * Provides: the plate's types; making and releasing one; its tick;
 * reads for a view, a test or a tool (the map, a look at a tile, the
 * events, the matter in it); and its state as one canonical text with
 * a hash. Everything a plate is lives in the hamlet_plate the caller
 * holds: the files of the plate keep nothing between calls but the
 * tables (hamlet_tables.h), and the same seed gives the same plate
 * tick for tick. Whole numbers only. ISO C99 and libc. Nothing here
 * ends the process: a plate that cannot go on stops, and says why
 * (hamlet_plate_error).
 */
#ifndef HAMLET_PLATE_H
#define HAMLET_PLATE_H

/* Local Headers */
#include "hamlet_ground.h"
#include "hamlet_matter.h"
#include "hamlet_skill.h"
#include "hamlet_path.h"

/* Standard Headers */
#include <stdint.h>
#include <stdio.h>

enum {
    HAMLET_PLATE_CREATURES = 64,    /* most creatures on a plate */
    HAMLET_PLATE_RING = 256,        /* events kept for a reader */
    HAMLET_PLATE_TICKS_MAX = 2000000000,
    HAMLET_RATE_PLAIN = 1000,       /* a rate, per mille (MAKE-3) */
    HAMLET_HANDS = 2,               /* a creature's hands (THING-8) */
    /* Ruled: a stockpile cell holds this many occupancy units
     * (Solomon, 21 November 2026, 1:57 PM CT). */
    HAMLET_STOCK_UNITS = 64
};

/* Why a plate stopped (hamlet_plate_error). 0 means it has not. */
enum {
    HAMLET_PERR_NONE = 0,
    HAMLET_PERR_TABLES,             /* the tables were refused */
    HAMLET_PERR_EDITION,            /* no such edition */
    HAMLET_PERR_MEMORY,             /* out of memory */
    HAMLET_PERR_FOUNDING,           /* no place for a stockpile and its
                                     * founders in the box */
    HAMLET_PERR_BOARD,              /* a hand-laid board that cannot be */
    HAMLET_PERR_STATE,              /* an invariant of the plate broke */
    HAMLET_PERR_CLOCK,              /* the clock has run out */
    HAMLET_NPERR
};

/* What an event did. The numbers are append-only. */
enum {
    HAMLET_PEV_JOB = 0,             /* a creature took up a job */
    HAMLET_PEV_TAKE,                /* a piece came free of a node */
    HAMLET_PEV_LIFT,                /* things went from a tile to hands */
    HAMLET_PEV_PUT,                 /* things went from hands to a tile */
    HAMLET_PEV_SPENT,               /* a node gave its last and is gone */
    HAMLET_PEV_SPROUT,              /* a node came up on an open site */
    HAMLET_PEV_GROW,                /* a node grew by a piece */
    HAMLET_PEV_BEAR,                /* what was taken from a node is back */
    HAMLET_PEV_IDLE,                /* a creature found nothing to do */
    HAMLET_PEV_DROP,                /* a creature gave a job up: a step
                                     * of it could not be done */
    HAMLET_PEV_BUILD,               /* the stockpile grew */
    HAMLET_PEV_MINE,                /* stone units left a tile */
    HAMLET_PEV_FELL,                /* a tree came down; a trunk was laid */
    HAMLET_PEV_FISH,                /* a fish was taken at the shore */
    HAMLET_PEV_PLANT,               /* a bush was planted */
    HAMLET_PEV_CHOP,                /* a log came free of a trunk or stump */
    HAMLET_NPEV
};

/* A creature's job (design G), and the act it is at. */
enum {
    HAMLET_JOB_NONE = 0,
    HAMLET_JOB_TAKE,                /* work a node */
    HAMLET_JOB_HAUL,                /* carry a stack to the stockpile */
    HAMLET_JOB_STOCK,               /* carry what it holds to the
                                     * stockpile, or put it down */
    HAMLET_JOB_BUILD,               /* grow the stockpile by a tile-strip */
    HAMLET_JOB_MINE,                /* take stone or ore units out of a tile */
    HAMLET_JOB_FELL,                /* cut a tree; a trunk lands, a stump stays */
    HAMLET_JOB_FISH,                /* take a fish at the shore */
    HAMLET_JOB_PLANT,               /* plant a bush on dirt */
    HAMLET_JOB_CHOP,                /* process a fallen trunk or a stump into logs */
    HAMLET_NJOB
};

enum {
    HAMLET_ACT_NONE = 0,            /* between steps */
    HAMLET_ACT_WALK,
    HAMLET_ACT_WORK,                /* take */
    HAMLET_ACT_LIFTING,
    HAMLET_ACT_PUTTING,
    HAMLET_ACT_WAITING,
    HAMLET_NACT
};

/* One event: what happened, when and where. An event that moves or
 * declares matter names the material and the millilitres. */
typedef struct {
    long long seq;                  /* events before it; the first is 0 */
    long long tick;
    int verb;                       /* HAMLET_PEV_ */
    int who;                        /* a creature's id, or 0 */
    int job;                        /* HAMLET_JOB_, for JOB and DROP */
    int node;                       /* 1: nx, ny, nz name a node */
    int nx, ny, nz;
    int thing;                      /* a thing's id, or 0 */
    int form;                       /* its form, or -1 */
    int material;                   /* or -1 */
    long count;                     /* things moved, or pieces grown */
    long long ml;                   /* their volume; for GROW and BEAR the
                                     * volume that entered the plate */
    int owner;                      /* PUT: 1 if now the settlement's */
    int x, y, z;                    /* the tile it happened in or to */
} hamlet_pevent;

/* A node that is no longer as its seed made it: worked, spent, or
 * come up since. A node nobody has touched has no record: it is its
 * seed (GAME-33). */
typedef struct {
    int x, y;                       /* its column; it stands on the ground */
    int kind;                       /* its kind of node */
    int standing;                   /* 0: spent, and the site is empty */
    long long born;                 /* the day it came up; -1: made by the
                                     * seed, and full grown */
    long long grown;                /* ml it has grown to */
    long long taken;                /* ml taken that have not come back */
    long long banked;               /* work units toward its next piece */
    long long bear_day;             /* the day what was taken is back; -1 */
    long long sprout_day;           /* an empty site: the day a node comes
                                     * up; -1 while it is shut */
    int reserved;                   /* the creature working it, or 0 */
} hamlet_pnode;

/* A tree that was cut: what a view needs to show it going over. It is
 * written once, when the cut is made, and nothing in the plate reads
 * it back: the trunk and the stump are laid at that tick, and the fall
 * is a picture (hamlet_hinge_fall_theta) of the time between the cut
 * and the trunk lying. Not state: it is no part of hamlet_plate_write
 * or the hash, and a plate made fresh has none. */
enum { HAMLET_PLATE_FALLS = 32 };
typedef struct {
    long long tick;                 /* the tick that made the cut */
    int x, y;                       /* the tree's column */
    int kind;                       /* its node's kind */
    long long ml;                   /* what it held, in ml */
    uint16_t heading;               /* 1/65536 turn; 0 is east */
    uint16_t tilt;                  /* the first lean, 1/65536 rad */
    int stump_mm;                   /* the cut's height above the ground */
    int tx, ty;                     /* the tile the trunk was laid in */
    int trunk_form;                 /* its form, or -1 */
    int ntrunk;                     /* and how many pieces were laid */
} hamlet_pfall;

/* A thing, or a stack of things alike (THING-5, THING-6). */
typedef struct {
    int id;                         /* 0: the slot is free */
    int form;
    int material;
    long count;
    int holder;                     /* the creature holding it; 0: it lies */
    int x, y, z;                    /* where it lies */
    int owner;                      /* 0: no one; 1: the settlement */
    int reserved;                   /* the creature coming for it, or 0 */
} hamlet_thing;

/* A creature of the plate. Its place is a point in whole millimetres
 * (WORLD-2); the tile that holds the point is the tile it is in. */
typedef struct {
    int id;                         /* from 1; 0: the slot is free */
    int kind;
    int x, y, z;                    /* the tile it is in */
    int mx, my, mz;                 /* its point, in mm */
    int rate;                       /* per mille of plain (MAKE-3) */
    int holds;                      /* the thing in its hands, or 0 */
    /* Its mind (design G). */
    int job;                        /* HAMLET_JOB_ */
    int stage;                      /* how far through the job's steps */
    int job_x, job_y;               /* the node's column, or the stack's */
    int job_thing;                  /* the stack hauled, or 0 */
    int stock;                      /* the stockpile tile to fill, or -1 */
    long long stock_ml;             /* occupancy units reserved there */
    long long freed_mg;             /* TAKE: mass of the pieces freed */
    int idle;                       /* 1: has said it has nothing to do */
    hamlet_skills skills;           /* PF2e ranks; Adaptable unspent */
    /* The act in hand. */
    int act;                        /* HAMLET_ACT_ */
    long long act_begin;            /* the tick it began */
    long long act_banked;           /* LIFT and PUT: work so far */
    long long due;                  /* the tick it is next due */
    /* A walk: the route's columns, as indices into the box, the point
     * it set out from, and how far along the route the point is. The
     * first leg runs from that point and the rest from centre to
     * centre. */
    int *route;                     /* nroute columns; ours (malloc) */
    int nroute, caproute;
    int ox, oy;                     /* where the walk began, in mm */
    long long route_mm;             /* the route's length */
    long long walked_mm;            /* how far along it */
    int blocked;                    /* ticks in a row a tile had no room */
} hamlet_creature;

/* What a creature chose at a decision, before it is taken up. */
typedef struct {
    int job;                        /* HAMLET_JOB_; NONE: wait */
    int col;                        /* the node's column, or the stack's */
    int thing;                      /* the stack, or 0 */
    int stock;                      /* the stockpile tile, or -1 */
    long long stock_ml;             /* occupancy units it would reserve there */
} hamlet_proposal;

/* What a reader may ask of a tick while it runs: called once for each
 * event of a tick, in order, when the tick is done. It may read the
 * plate and may not change it. */
typedef void (*hamlet_plate_watch)(const hamlet_pevent *e, void *arg);

struct hamlet_plate;
/* Called each time a creature finds nothing to do and waits, before
 * it does, with the plate as that creature saw it. For the sheet's
 * second opinion (design H.6); it may not change the plate. */
typedef void (*hamlet_plate_probe)(const struct hamlet_plate *p, int id,
                                   void *arg);

/* A plate. The caller holds it; hamlet_plate_close releases what it
 * owns. Reading its fields is fine; writing them is the tests'. */
typedef struct hamlet_plate {
    uint32_t seed;
    long long tick;
    int edition;                    /* which record of editions */
    int err;                        /* HAMLET_PERR_; sticky */
    hamlet_ground ground;
    int board;                      /* 1: hand-laid (hamlet_plate_board) */
    char tables_sha[65];            /* the tables it was made under */

    /* The seed's nodes: for each column the kind of node whose site
     * it is, or -1; and the columns that are sites, in order. A cache
     * of the seed (on a board, of what was laid), never state. */
    signed char *site;
    int *site_col;
    int nsite, capsite;
    /* Nodes that are not as the seed made them, and where each
     * column's is (-1: none). */
    hamlet_pnode *node;
    int nnode, capnode;
    int *node_at;

    hamlet_thing *thing;
    int nthing, capthing;           /* slots in use, and held */
    int next_thing;                 /* the next thing's id */
    long long *lying_ml;            /* per column: room its lying things
                                     * take. Follows from thing[] */

    hamlet_creature creature[HAMLET_PLATE_CREATURES];
    int ncreature;

    /* The stockpile: a strip of tiles east of the founding spot
     * (design G.1), and the room reserved in each. */
    int found_x, found_y;
    int stock_x, stock_y;           /* its south-west tile */
    int stock_east, stock_north;    /* tiles; 0: no stockpile */
    long long *stock_reserved;      /* stock_east * stock_north */

    /* Reach: which columns a body may stand in, and which of those
     * connect (WORLD-21). Both follow from the rest, and are redrawn
     * when a column opens or closes. */
    unsigned char *open;
    int *reach;
    int reach_stale;
    /* What follows from the tables, kept so that no rule asks twice. */
    long long body_ml;              /* the room a founder takes */
    long long carry_mg;             /* the load it bears */
    int step_tiles;                 /* the bank it steps */
    int speed;                      /* mm a tick */
    /* Scratch for a decision and a route search. Never state. */
    hamlet_search search;
    int *queue;
    unsigned char *open2, *want;
    long long *mine_need;           /* cached hamlet_plate_mine_need per col */
    int *mine_units;                /* cached occupancy units of a stroke */
    int mine_stale;                 /* 1: rebuild mine cache on next use */
    hamlet_proposal prop[HAMLET_PLATE_CREATURES];
    unsigned char asked[HAMLET_PLATE_CREATURES];
    unsigned char decided[HAMLET_PLATE_CREATURES];
    int *due_node;
    int ndue, capdue;

    /* The wheel (TIME-7): what is due, by tick. */
    struct hamlet_wheel_entry *wheel;
    int nwheel, capwheel;
    int ask_everyone;               /* 1: no wheel; every creature and
                                     * every node is asked every tick.
                                     * For the sheet: the state hash at
                                     * every tick must be the same */

    /* Events: this tick's, a ring of the newest, and a count. */
    hamlet_pevent *now;
    int nnow, capnow;
    hamlet_pevent ring[HAMLET_PLATE_RING];
    hamlet_pevent spare;            /* written to when memory is out */
    long long nevent;               /* events ever */
    hamlet_plate_watch watch;
    void *watch_arg;
    hamlet_plate_probe probe;
    void *probe_arg;

    /* Counts a batch reads (design H.6). None is state. */
    long long waited;               /* ticks of waiting begun */
    long long drops;                /* jobs given up */
    long long spent, sprouts;       /* nodes gone, and come up */
    long long searches;             /* route searches run */

    /* The newest cuts, for a view (see hamlet_pfall); nfall counts all
     * cuts ever, and the one numbered n is fall[n % HAMLET_PLATE_FALLS]
     * while it is among the newest HAMLET_PLATE_FALLS. Not state. */
    hamlet_pfall fall[HAMLET_PLATE_FALLS];
    long long nfall;

    /* Matter core (H2): per-material counts for every tile, the
     * neighbour-update queue, and harm records. The land rule fills
     * it at open; athanor's chunks are not written back. */
    hamlet_mgrid matter;
} hamlet_plate;

/* What a look at a tile found (hamlet_plate_look). */
typedef struct {
    int kind;                       /* athanor's kind of the tile, read
                                     * out of its box; -1: not all 64
                                     * cells are one kind */
    int node;                       /* the kind of node standing in it,
                                     * or -1 */
    long long node_ml;              /* what that node holds */
    int things;                     /* stacks lying in it */
    long long things_ml;            /* and their volume */
    int creatures;                  /* bodies in it */
    int stock;                      /* 1: a stockpile tile */
    long long room;                 /* ml left in it; -1 where nothing
                                     * could be: solid, or outside */
} hamlet_look;

/* Making */
/* A plate of the named edition (NULL: the first) from a seed: the
 * ground, the seed's nodes, the stockpile and the founders, at tick
 * 0. 0 on success. On failure it returns -1 and the plate is closed;
 * *why, if not NULL, is the HAMLET_PERR_ reason. */
int hamlet_plate_open(hamlet_plate *p, uint32_t seed, const char *edition,
                      int *why);
void hamlet_plate_close(hamlet_plate *p);
/* The reason a plate stopped, and its words. 0 and NULL for none. */
int hamlet_plate_error(const hamlet_plate *p, const char **why);
const char *hamlet_plate_error_text(int why);

/* The tick (TIME-3) */
/* One tick: what is due is handed over, creatures with no step in
 * hand decide from the state as the tick began, acts are applied in
 * order of id, growth and its like run, and the events are written.
 * 0, or -1 for a plate that has stopped. */
int hamlet_plate_tick(hamlet_plate *p);
/* n ticks; stops early if the plate does. The ticks run. */
long long hamlet_plate_run(hamlet_plate *p, long long n);
/* Break off what a creature is at (TIME-8): the act ends at this
 * tick, work up to its last stroke stays where it was banked, its job
 * is dropped, and it decides again at the next tick. 0, or -1 for no
 * such creature. */
int hamlet_plate_break(hamlet_plate *p, int id);

/* Reads */
/* The creature with an id, or NULL. */
const hamlet_creature *hamlet_plate_creature(const hamlet_plate *p, int id);
/* A node at a column, as it stands now: its kind (-1: none), its
 * amount in ml, and whether it has yet to grow to its full amount.
 * Reads the seed for a node nobody has touched. */
int hamlet_plate_node(const hamlet_plate *p, int x, int y, long long *ml,
                      int *young);
/* 1 if the column is a site of a kind of node by the seed alone: its
 * draw is the greatest within the kind's spacing, and it is kept
 * (WORLD-32). Says nothing of the ground there, or of what claimed
 * it. A function of the seed, the kind's name and the place. */
int hamlet_plate_is_site(uint32_t seed, int kind, int x, int y);
/* The room left in the tile a body would stand in at a column, in
 * ml: a tile's, less what lies there, the node there and the bodies
 * there. -1 for a column nothing can stand in: outside the box, or
 * under water. */
long long hamlet_plate_room(const hamlet_plate *p, int x, int y);
/* 1 if a tile is one of the stockpile's. */
int hamlet_plate_is_stock(const hamlet_plate *p, int x, int y);
/* The occupancy units no one has reserved in a stockpile tile
 * (capacity is HAMLET_STOCK_UNITS); -1 for a tile that is not one. */
long long hamlet_plate_stock_free(const hamlet_plate *p, int x, int y);
/* The matter on the plate, in ml for each material id (design H.2):
 * every node of the box, every lying thing and every hand, counted
 * afresh. sum holds hamlet_defs_material_count() numbers. */
void hamlet_plate_matter(const hamlet_plate *p, long long *sum);
/* The events of the tick just run, oldest first. */
int hamlet_plate_events(const hamlet_plate *p, const hamlet_pevent **out);
/* The event with a number, if it is among the newest
 * HAMLET_PLATE_RING the plate keeps; else NULL. */
const hamlet_pevent *hamlet_plate_event(const hamlet_plate *p, long long seq);
/* Have fn called for each event of a tick. NULL: nobody. */
void hamlet_plate_watching(hamlet_plate *p, hamlet_plate_watch fn, void *arg);
/* Have fn called at each decision to wait. NULL: nobody. */
void hamlet_plate_probing(hamlet_plate *p, hamlet_plate_probe fn, void *arg);
/* 1 if a body of the founders' kind may stand in a column: it is in
 * the box and dry, it is no stockpile tile, and what lies and stands
 * there leaves a body room. Other bodies are not counted. */
int hamlet_plate_standable(const hamlet_plate *p, int x, int y);
/* The reach group of a column a body may stand in, from 1; 0 for a
 * column it may not. Two columns share a group when a body can walk
 * from one to the other with nobody in the way. Redraws reach if it
 * is stale. */
int hamlet_plate_reach(hamlet_plate *p, int x, int y);
/* Creature-ticks spent waiting with nothing to do, up to now. */
long long hamlet_plate_idle_ticks(const hamlet_plate *p);
/* 1 if the stockpile cannot take more and every living creature has
 * said it has nothing to do: the stockpile is full and cannot grow,
 * and each body is idle with no job. A read; it changes nothing. */
int hamlet_plate_halted(const hamlet_plate *p);
/* Millimetres a second bodies walk on this plate: the edition's
 * mm_per_tick * 1000 / tick_ms, the same rate hamlet_tab_glide_mm_s
 * names for the founding kind. Walk and default movement animations
 * sync to this rate once we move past pawn marks. 0 if the plate or
 * the time table is not ready. A read; it changes nothing. */
int hamlet_plate_glide_mm_s(const hamlet_plate *p);
/* The millimetre point at which to draw this body, phase/phases of
 * the way from a previous point to the current one. A read; it
 * changes nothing. phases < 2, phase out of 1..phases, or a previous
 * id that is not this body's, yields the current point. phase ==
 * phases is the current point exactly. Integer only. */
void hamlet_plate_glide_point(const hamlet_creature *c,
                              int prev_id, int prev_mx, int prev_my,
                              int prev_mz, int phase, int phases,
                              int *mx, int *my, int *mz);
/* Looks at one tile: reads it out of athanor's box, which makes its
 * chunk if nobody has looked there yet, and counts what is in it. A
 * chunk made by looking is not state (GAME-50i). 0, or -1 outside the
 * box. */
int hamlet_plate_look(hamlet_plate *p, int x, int y, int z, hamlet_look *out);
/* Counts everything that follows from something else over again, and
 * holds the plate to its own rules: no thing in two places or in
 * none, no reservation without its job, nothing overdue. With deep,
 * every column as well. 0, or -1 with a line on err (if not NULL)
 * saying what is wrong. */
int hamlet_plate_sound(const hamlet_plate *p, int deep, FILE *err);

/* Text (hamlet_plate_text.c) */
/* The map: w columns by h rows about a centre, north at the top, a
 * glyph to a column. What is printed is the first of: a creature, a
 * lying thing, a node, an empty stockpile tile, the ground. Reads the
 * plate and changes nothing (GAME-50i). */
void hamlet_plate_map(const hamlet_plate *p, int cx, int cy, int w, int h,
                      FILE *out);
/* The whole state as text, in a fixed order (WORLD-27): what a save
 * would hold. No chunk is in it, and nothing that only a look made. */
void hamlet_plate_write(const hamlet_plate *p, FILE *out);
/* The sha256 of that text, as 64 hex digits and a NUL. */
void hamlet_plate_hash(const hamlet_plate *p, char hex[65]);
/* The dump the command prints: the seed, the tick and its date, the
 * creatures, the things by form in the stockpile and outside it, and
 * the nodes spent and come up. */
void hamlet_plate_dump(const hamlet_plate *p, FILE *out);
/* The header of the events table, and one event as a row of it. */
void hamlet_plate_event_header(FILE *out);
void hamlet_plate_event_row(const hamlet_pevent *e, FILE *out);
const char *hamlet_plate_verb_name(int verb);
const char *hamlet_plate_job_name(int job);
const char *hamlet_plate_act_name(int act);

/* Boards (for the sheet) */
/* A hand-laid plate, as test/cage.h lays a village for the old
 * world: flat ground w by h columns from (0, 0) with its top at
 * z = 0, no node, no founder and no stockpile, on the named edition's
 * tables. The test then sets nodes, founders and a stockpile with the
 * calls below. 0, or -1 and *why. */
int hamlet_plate_board(hamlet_plate *p, uint32_t seed, const char *edition,
                       int w, int h, int *why);
/* A node of a kind at a column of a board, holding ml: its full
 * amount, or for a kind that is worked a whole number of its pieces.
 * 0, or -1. */
int hamlet_board_node(hamlet_plate *p, int x, int y, const char *kind,
                      long long ml);
/* A creature of the edition's kind at a column; its id, or -1. */
int hamlet_board_creature(hamlet_plate *p, int x, int y);
/* The stockpile of a board: east by north tiles from a south-west
 * corner. 0, or -1. */
int hamlet_board_stock(hamlet_plate *p, int x, int y, int east, int north);
/* Things lying in a tile of a board; the stack's id, or -1 for a
 * form that cannot lie there or a tile without the room. */
int hamlet_board_thing(hamlet_plate *p, int x, int y, const char *form,
                       long count);
/* Things put straight into the hands of a creature of a board that
 * holds nothing; the thing's id, or -1. */
int hamlet_board_give(hamlet_plate *p, int id, const char *form, long count);


/* Matter (H2) */
/* The fill of the tile (x, y, z), or NULL outside the box or if the
 * matter grid was not made. */
const hamlet_fill *hamlet_plate_fill(const hamlet_plate *p, int x, int y,
                                     int z);
/* Add or take n units of mat in that tile, and mark it and its
 * neighbours for a fall. 0, or -1 if it will not fit or is outside. */
int hamlet_plate_fill_add(hamlet_plate *p, int x, int y, int z, uint16_t mat,
                          unsigned n);
int hamlet_plate_fill_sub(hamlet_plate *p, int x, int y, int z, uint16_t mat,
                          unsigned n);
/* Pour until the dirty queue is empty, then drop lying things whose
 * tile is now above the surface. Returns units poured. */
unsigned hamlet_plate_settle(hamlet_plate *p);
/* The solid surface of a column, in millimetres of z (WORLD-2).
 * LLONG_MIN outside the plate. */
long long hamlet_plate_column_mm(const hamlet_plate *p, int x, int y);
/* The shared corner at integer tile coordinates (cx, cy): the
 * south-west corner of tile (cx, cy). Land corners average the
 * columns that meet there; a corner that touches water is at sea
 * level. LLONG_MIN if no column of the plate meets it. */
long long hamlet_plate_corner_mm(const hamlet_plate *p, int cx, int cy);
/* The surface under a point, in millimetres of z: bilinear on the
 * four corners of the tile that holds (x, y). */
long long hamlet_plate_surface_mm(const hamlet_plate *p, long long x,
                                  long long y);


/* H3: construction, mining, felling, fishing, planting. 0, or -1. */
int hamlet_plate_stock_can_grow(const hamlet_plate *p);
int hamlet_plate_stock_grow(hamlet_plate *p);
int hamlet_plate_mine_at(hamlet_plate *p, int x, int y, int dest_col);
int hamlet_plate_fell_at(hamlet_plate *p, int x, int y, int who,
                         long long tick, int chopping_bonus);
int hamlet_plate_fish_at(hamlet_plate *p, int dest_col);
int hamlet_plate_plant_at(hamlet_plate *p, int x, int y);
int hamlet_plate_is_shore(const hamlet_plate *p, int x, int y);
int hamlet_plate_stone_z(const hamlet_plate *p, int x, int y); /* z, or INT_MIN */
int hamlet_plate_mine_z(const hamlet_plate *p, int x, int y);   /* stone, ore, or roots */
long long hamlet_plate_mine_need(const hamlet_plate *p, int x, int y);
/* Chop one log from a reserved trunk or stump thing. 0, or -1. */
int hamlet_plate_chop_at(hamlet_plate *p, int thing, int who);
/* Place wood roots under standing trees (vein walk). 0, or -1. */
int hamlet_plate_place_roots(hamlet_plate *p);


#endif
