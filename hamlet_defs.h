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

typedef struct {
    char name[HAMLET_DEFS_NAME];
    int parent;                 /* kind id, or -1 */
    int attr[HAMLET_NATTR];
    unsigned flags;
    char glyph;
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
unsigned hamlet_trait_bit(const char *name);

#endif
