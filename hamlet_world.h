/*
 * hamlet_world.h -- seeded village sim used by the batch CLI and the
 * vigil hamlet scene. Working name.
 *
 * Provides: the world types, init/tick/dump, command dispatch, and
 * a few read accessors for the display path. ISO C99 and libc only.
 */
#ifndef HAMLET_WORLD_H
#define HAMLET_WORLD_H

#include "hamlet_defs.h"
#include <stdio.h>
#include <stdint.h>

enum {
    HAMLET_W = 11,
    HAMLET_H = 11,
    HAMLET_CX = 5,
    HAMLET_CY = 5,
    HAMLET_MAX_LIVE = 3,
    HAMLET_MAX_SCENES = 4,      /* village plus three transients */
    HAMLET_MAX_ACTORS = 64,
    HAMLET_MAX_LOG = 256,
    HAMLET_LOG_LEN = 96,
    HAMLET_LINE_CAP = 256,
    HAMLET_HP_START = 6,
    HAMLET_STR_START = 2,
    HAMLET_GROW_EVERY = 10,
    HAMLET_SPAWN_MOD = 8,
    HAMLET_VILLAGE_CAP = 16,
    HAMLET_TICKS_MAX = 10000000
};

typedef struct {
    int id;
    int faction;
    long long age;
    int str;
    int hp;
    int x;
    int y;
    int sx;
    int sy;
    int alive;
    int kind;                   /* defs id */
    unsigned traits;            /* bitset; systems check these */
    int attr[HAMLET_NATTR];
    int need[HAMLET_NNEED];
    unsigned need_mask;         /* which needs are present */
    int need_rate[HAMLET_NNEED];
    unsigned actions;
} hamlet_actor;

typedef struct {
    int used;
    int sx;
    int sy;
    long long last_visit;
    uint32_t rng;
    char tile[HAMLET_H][HAMLET_W];
} hamlet_scene;

typedef struct {
    int seed;
    long long tick;
    long long visit_seq;
    int next_id;
    int player;                 /* 0 = none */
    int view_sx;
    int view_sy;
    int nlog;                   /* entries currently in the ring */
    int log_head;               /* next write index */
    long long nlog_all;         /* events ever, including dropped */
    hamlet_scene scenes[HAMLET_MAX_SCENES];
    hamlet_actor actors[HAMLET_MAX_ACTORS];
    char logv[HAMLET_MAX_LOG][HAMLET_LOG_LEN];
} hamlet_world;

void hamlet_die(const char *msg);
int hamlet_eq(const char *a, const char *b);
int hamlet_parse_u(const char *s, long long max, long long *out, int cmd);
int hamlet_parse_nonneg(const char *s);
int hamlet_refused(void);

/* 0 on success, -1 if defs failed to load (w is left zeroed). */
int hamlet_world_init(hamlet_world *w, int seed);
void hamlet_world_tick(hamlet_world *w);
void hamlet_world_dump(const hamlet_world *w, FILE *out);
int hamlet_world_command(hamlet_world *w, char *line);

int hamlet_village_alive(const hamlet_world *w);
const hamlet_scene *hamlet_find_scene(const hamlet_world *w, int sx, int sy);
const hamlet_actor *hamlet_actor_at(const hamlet_world *w,
                                   int sx, int sy, int x, int y);
int hamlet_log_len(const hamlet_world *w);
const char *hamlet_log_entry(const hamlet_world *w, int i);

/* Display-only: move the two lowest-id villagers onto a farthest
 * pair of floor tiles so they do not clash in the first ticks. */
void hamlet_world_space_village(hamlet_world *w);

#endif
