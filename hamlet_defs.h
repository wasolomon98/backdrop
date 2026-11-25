/*
 * hamlet_defs.h -- lexicon tables loaded from defs/.
 * Working name. Names resolve to integer ids; systems check
 * traits, never kind or category name strings.
 */
#ifndef HAMLET_DEFS_H
#define HAMLET_DEFS_H

enum {
    HAMLET_DEFS_NAME = 32,
    HAMLET_DEFS_MAX = 64,
    HAMLET_NATTR = 7,
    HAMLET_NNEED = 5
};

enum {
    HAMLET_ATTR_STR = 0,
    HAMLET_ATTR_AGI,
    HAMLET_ATTR_TOU,
    HAMLET_ATTR_INT,
    HAMLET_ATTR_WIS,
    HAMLET_ATTR_SPI,
    HAMLET_ATTR_EGO
};

enum {
    HAMLET_NEED_HUNGER = 0,
    HAMLET_NEED_REST,
    HAMLET_NEED_SAFETY,
    HAMLET_NEED_SOCIAL,
    HAMLET_NEED_AGGRESSION
};

enum {
    HAMLET_TRAIT_LIVING     = 1u << 0,
    HAMLET_TRAIT_SAPIENT    = 1u << 1,
    HAMLET_TRAIT_INCOMPLETE = 1u << 2,
    HAMLET_TRAIT_AWAKE      = 1u << 3,
    HAMLET_TRAIT_UNSTABLE   = 1u << 4,
    HAMLET_TRAIT_MADE       = 1u << 5,
    HAMLET_TRAIT_POSSESSED  = 1u << 6
};

enum {
    HAMLET_ACT_MOVE  = 1u << 0,
    HAMLET_ACT_WAIT  = 1u << 1,
    HAMLET_ACT_LOOK  = 1u << 2,
    HAMLET_ACT_EAT   = 1u << 3,
    HAMLET_ACT_SLEEP = 1u << 4,
    HAMLET_ACT_FIGHT = 1u << 5,
    HAMLET_ACT_FLEE  = 1u << 6,
    HAMLET_ACT_HIDE  = 1u << 7,
    HAMLET_ACT_TALK  = 1u << 8,
    /* The plate's verbs of work (request E1-01). The old world reads
     * none of them. */
    HAMLET_ACT_TAKE  = 1u << 9,
    HAMLET_ACT_LIFT  = 1u << 10,
    HAMLET_ACT_PUT   = 1u << 11
};

enum {
    HAMLET_TEMPER_BOLD = 0,
    HAMLET_TEMPER_CURIOUS,
    HAMLET_TEMPER_SOCIAL,
    HAMLET_TEMPER_GREEDY,
    HAMLET_NTEMPER
};

typedef struct {
    int present;
    int rate;
    unsigned satisfied_by;      /* action bits */
} hamlet_need_spec;

typedef struct {
    char name[HAMLET_DEFS_NAME];
    int parent;                 /* kind id, or -1 */
    int attr[HAMLET_NATTR];
    unsigned flags;
    char glyph;
    hamlet_need_spec need[HAMLET_NNEED];
    unsigned actions;
    int temper[HAMLET_NTEMPER];
    /* The plate's four (request E1-01), each -1 where no record in
     * the kind's line of parents writes it. The old world reads none. */
    int speed;                  /* mm a second (TIME-9) */
    int step;                   /* mm it steps without climbing (WORLD-8) */
    int room;                   /* parts of a tile it needs (WORLD-7) */
    int carry;                  /* grams it bears freely (THING-9) */
} hamlet_kind;

typedef struct {
    char name[HAMLET_DEFS_NAME];
    char glyph;                 /* fallback; a stray still uses its kind */
} hamlet_category;

typedef struct {
    char name[HAMLET_DEFS_NAME];
    char glyph;
    int walkable;               /* 0 or 1 */
    int material;               /* material id, or -1 */
} hamlet_tile;

/* Load from dir, or from $HAMLET_DEFS, or from "./defs".
 * 0 on success, -1 on failure (stderr says why). Idempotent. */
int hamlet_defs_load(const char *dir);

int hamlet_defs_kind_id(const char *name);
const hamlet_kind *hamlet_defs_kind(int id);
int hamlet_defs_category_id(const char *name);
const hamlet_category *hamlet_defs_category(int id);
int hamlet_defs_tile_id(const char *name);
const hamlet_tile *hamlet_defs_tile(int id);
const hamlet_tile *hamlet_defs_tile_by_glyph(char glyph);
int hamlet_defs_material_id(const char *name);
int hamlet_defs_feat_id(const char *name);
int hamlet_defs_calling_id(const char *name);
int hamlet_defs_flag_id(const char *name);
int hamlet_defs_material_plant(int id);          /* 0, 1, or -1 if missing */
/* The plate's reads (request E1-01). The materials are ids 0 to
 * count - 1, in the table's order. density is kilograms for a cubic
 * metre, or 0 where the record writes none; glyph is the map's
 * character, or 0 likewise. NULL, -1 and 0 for an id outside the
 * table. */
int hamlet_defs_material_count(void);
const char *hamlet_defs_material_name(int id);
int hamlet_defs_material_density(int id);
int hamlet_defs_material_weight(int id);   /* 0..10 scale, or -1 */
char hamlet_defs_material_glyph(int id);
/* The folder the tables were read from, or NULL for the ones baked
 * into the binary (and before any load). The plate's own tables are
 * read from the same place. */
const char *hamlet_defs_dir(void);
unsigned hamlet_trait_bit(const char *name);
unsigned hamlet_action_bit(const char *name);

/* After kind resolve, apply flags.txt additives for present traits.
 * Need rates and actions are filled in only when missing. */
void hamlet_defs_apply_flag_adds(unsigned traits,
                                 int present[HAMLET_NNEED],
                                 int rate[HAMLET_NNEED],
                                 unsigned *actions);

#endif
