/*
 * hamlet_tables.h -- the plate's tables, loaded from defs/ (request
 * E1-01). Working names.
 *
 * Provides: world, time, forms, nodes, verbs and editions as plain
 * records with every name resolved to an id and every figure that
 * follows from another worked out once; the calendar that time gives;
 * and the tables as one canonical text, with its hash. The old seven
 * tables are hamlet_defs.h's and load as they always did: these six,
 * and the plate's fields of materials and kinds, are asked for only
 * here, so a folder without them still serves the old world. ISO C99
 * and libc. Nothing here ends the process: a bad table is refused by
 * name on stderr and the load returns -1.
 *
 * And a seventh, marks (request E1-01a): how the plate is drawn. It
 * is asked for only by what draws (hamlet_marks_load), so a folder
 * without it still makes a plate, and it is no part of the tables'
 * text: a state does not depend on how it is drawn.
 */
#ifndef HAMLET_TABLES_H
#define HAMLET_TABLES_H

/* Local Headers */
#include "hamlet_defs.h"

/* Standard Headers */
#include <stdio.h>

enum {
    HAMLET_TAB_MAX = 64,            /* records in one table */
    HAMLET_TAB_GROUND = 8,          /* materials a node may come up on */
    HAMLET_TAB_KINDS = 5,           /* athanor's kinds of cell */
    HAMLET_PARTS = 64,              /* parts in a tile (WORLD-5) */
    HAMLET_ML_PER_PART = 15625,     /* a part: a 64th of a cubic metre */
    HAMLET_ML_PER_TILE = 1000000,   /* a tile: a cubic metre */
    HAMLET_CELL_MM = 250,           /* athanor's cell (chunk.h) */
    HAMLET_CELLS_PER_TILE = 4,      /* cells along a tile (WORLD-3) */
    HAMLET_WORK_UNIT = 1000         /* work units in a tick of plain
                                     * labour (TIME-6) */
};

/* world: the grid and the first land. */
typedef struct {
    int tile_edge;                  /* mm */
    int chunk_edge;                 /* tiles */
    int reach, relief, sea, soil;   /* tiles (WORLD-16) */
    int kind_material[HAMLET_TAB_KINDS];    /* by athanor's code */
} hamlet_tab_world;

/* time: the clock, and what follows from it. */
typedef struct {
    int tick_ms;                    /* ms of bodies' time */
    int day_seconds;                /* s of bodies' time */
    int month_days;
    int year_months;
    long ticks_per_day;             /* day_seconds * 1000 / tick_ms */
} hamlet_tab_time;

/* forms: what a thing is. */
enum {
    HAMLET_TAG_MEAT = 1 << 0,
    HAMLET_TAG_FOOD = 1 << 1,
    HAMLET_TAG_RAW  = 1 << 2
};

typedef struct {
    char name[HAMLET_DEFS_NAME];
    int material;                   /* of its matter; -1: writes none */
    long ml;                        /* volume of its matter; 0: none */
    int size[3];                    /* mm: x, y, z */
    int hands;                      /* 0: not held */
    int fixed;                      /* 1: a fixture */
    char glyph;                     /* the map's test key; 0: none */
    long room_ml;                   /* the box of its size inside one
                                     * tile: what a fixture takes */
    int occupancy;                  /* stockpile units; 0: not written.
                                     * Stone is 2 (ruled). Others are
                                     * PLACEHOLDER until Solomon fills them. */
    unsigned tags;                  /* HAMLET_TAG_ bits; 0: none */
    int nutrition;                  /* PLACEHOLDER; 0: none */
} hamlet_form;

/* nodes: a source of pieces on the land. */
typedef struct {
    char name[HAMLET_DEFS_NAME];
    int material;
    long amount;                    /* ml, full grown */
    int piece;                      /* form id; -1: not worked */
    int work;                       /* s of plain labour a piece; 0 */
    int form;
    int grow;                       /* days to full; 0: never comes up */
    int nground;
    int ground[HAMLET_TAB_GROUND];  /* material ids */
    int spacing;                    /* tiles */
    int share;                      /* per mille of sites kept */
    int wait;                       /* days; 0: never comes back */
    int bears;                      /* days; 0: spent when empty */
    char glyph[2];                  /* full grown; come up with nothing */
    /* What follows from the rest. */
    long piece_ml;                  /* the piece's volume; 0 */
    long pieces;                    /* amount / piece_ml; 0 */
    long long work_units;           /* a piece's cost, in work units */
    int rooted;                     /* its form is a fixture */
} hamlet_node_kind;

/* verbs: a closed set, known by name as the actions are. */
enum {
    HAMLET_DO_TAKE = 0,
    HAMLET_DO_LIFT,
    HAMLET_DO_PUT,
    HAMLET_DO_WAIT,
    HAMLET_NDO
};

typedef struct {
    int stroke;                     /* s; 0: not written */
    int work;                       /* s of plain labour; 0 */
    int time;                       /* s; 0 */
    /* What follows from the rest. */
    int stroke_ticks;
    long long work_units;
    int time_ticks;
} hamlet_verb;

/* editions: what the first plate is and who founds it. */
typedef struct {
    char name[HAMLET_DEFS_NAME];
    int box[3];                     /* chunks: east, north, up */
    int kind;                       /* kind id of the founders */
    int founders;
    int stock_north, stock_east;    /* tiles */
    int mm_per_tick;                /* the kind's speed, a tick */
} hamlet_edition;

/* marks: how a view draws one sort of thing on the plate (request
 * E1-01a). */
enum {
    HAMLET_MARK_GROUND = 0,         /* a column's face, by its material */
    HAMLET_MARK_STOCK,              /* a tile of the stockpile */
    HAMLET_MARK_NODE_FULL,          /* a node with something to take */
    HAMLET_MARK_NODE_BARE,          /* a node standing with nothing */
    HAMLET_MARK_THING,              /* a stack lying in a tile, by form */
    HAMLET_MARK_HELD,               /* a stack in hands, by form */
    HAMLET_MARK_CREATURE,           /* a creature, by kind */
    HAMLET_NMARK_OF
};

enum {
    HAMLET_SHAPE_DISC = 0,          /* scry's two kinds: from above a
                                     * round or a square, in the round a
                                     * drum or a box */
    HAMLET_SHAPE_RECT
};

typedef struct {
    char name[HAMLET_DEFS_NAME];
    int of;                         /* HAMLET_MARK_ */
    int ref;                        /* the material, node, form or kind
                                     * it draws; -1 for the stockpile */
    int shape;                      /* HAMLET_SHAPE_ */
    int size[3];                    /* mm: x, y, z; 0 for ground and stock */
    int least;                      /* mm; 0: always its size */
    int depth;
    unsigned long fill;             /* 0xRRGGBB */
} hamlet_mark;

/* A date of the calendar (TIME-12, TIME-23). year, month and day
 * count from 1. */
typedef struct {
    long long year;
    int month, day;
    int hour, minute, second;
} hamlet_date;

/* Loading */
/* Reads the six tables from where hamlet_defs_load(NULL) read the old
 * seven (which it loads first if nobody has): $HAMLET_DEFS, or the
 * ones baked in. 0 on success, -1 on a refusal (stderr names the
 * table, the record and the fault). A good load is kept: the next
 * call returns 0 and reads nothing. */
int hamlet_tables_load(void);

/* The records. NULL or -1 before a good load, and for an id or a
 * name the table lacks. */
const hamlet_tab_world *hamlet_tab_world_get(void);
const hamlet_tab_time *hamlet_tab_time_get(void);
int hamlet_tab_form_count(void);
const hamlet_form *hamlet_tab_form(int id);
int hamlet_tab_form_id(const char *name);
/* Occupancy units of a form; 1 if none was written, 0 if no form. */
int hamlet_tab_occupancy(int form);
/* 1 if the form has this HAMLET_TAG_ bit. */
int hamlet_tab_form_has_tag(int form, unsigned tag);
/* weight/occupancy in milli-units, or -1. Formula ruled; values may be PLACEHOLDER. */
int hamlet_tab_form_bulk_density_milli(int form);
int hamlet_tab_node_count(void);
const hamlet_node_kind *hamlet_tab_node(int id);
int hamlet_tab_node_id(const char *name);
const hamlet_verb *hamlet_tab_verb(int verb);
const char *hamlet_tab_verb_name(int verb);
int hamlet_tab_edition_count(void);
const hamlet_edition *hamlet_tab_edition(int id);
int hamlet_tab_edition_id(const char *name);
/* Millimetres a second a body of this kind walks (TIME-9): the kind's
 * speed, and equal to the edition's mm_per_tick * 1000 / tick_ms.
 * Walk and default movement animations sync to this rate once we
 * move past pawn marks. 0 if the kind is not loaded. */
int hamlet_tab_glide_mm_s(int kind);

/* The marks */
/* Reads marks from where the six were read, loading those first if
 * nobody has. It holds the table to the others: every material the
 * ground can show, the stockpile, every node (bare as well, for a
 * kind that is worked), every form that is some node's piece, lying
 * and held, and every kind an edition founds has one mark and no
 * more. 0, or -1 on a refusal (stderr names the mark and the fault).
 * A good load is kept. */
int hamlet_marks_load(void);
int hamlet_tab_mark_count(void);
const hamlet_mark *hamlet_tab_mark(int id);
/* The mark of a subject: of is a HAMLET_MARK_ and ref the id it
 * draws (any for the stockpile). NULL before a good load, and for a
 * subject no mark draws. */
const hamlet_mark *hamlet_tab_mark_of(int of, int ref);

/* The tables as text */
/* Everything the plate reads, in a fixed order with every name
 * written out: the six tables, and of materials and kinds the fields
 * the plate reads. Two folders that differ only in comments, spacing
 * or a field the plate does not read give the same text. The marks
 * are not in it. */
void hamlet_tables_write(FILE *out);
/* The sha256 of that text, as 64 hex digits and a NUL. A state names
 * the tables it was made under by this. */
void hamlet_tables_sha256(char hex[65]);
/* Each key the loader takes, one to a line as "table key", in the
 * tables' load order and the keys' order, the marks last: what the
 * .fields files are held to. */
void hamlet_tables_schema(FILE *out);

/* The calendar */
/* Whole days since the plate began; tick 0 is in day 0. */
long long hamlet_cal_day(long long tick);
/* The first tick of a day. */
long long hamlet_cal_day_tick(long long day);
/* The date and the time of day at a tick. Tick 0 is midnight on day
 * 1 of month 1 of year 1. A tick before 0 gives that date. */
void hamlet_cal_date(long long tick, hamlet_date *out);
/* The first tick at or after a date; -1 for a date that is none. */
long long hamlet_cal_tick(const hamlet_date *d);
/* "Y-MM-DD HH:MM:SS"; buf holds at least 40 bytes. */
void hamlet_cal_stamp(long long tick, char *buf, size_t cap);

#endif
