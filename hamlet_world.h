/*
 * hamlet_world.h -- seeded village sim used by the batch CLI and the
 * vigil hamlet scene. Working name.
 *
 * Provides: the world types, init/tick/dump, command dispatch, the
 * event log and its records, and a few read accessors for the display
 * path. ISO C99 and libc only.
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

/* Why a world stopped (hamlet_world_error). 0 means it has not. */
enum {
    HAMLET_ERR_NONE = 0,
    HAMLET_ERR_ACTORS,          /* out of actors */
    HAMLET_ERR_SCENE_SLOT,      /* no scene slot */
    HAMLET_ERR_EVICT,           /* no scene to evict */
    HAMLET_ERR_KIND,            /* unknown kind id */
    HAMLET_ERR_VIEW,            /* view scene missing */
    HAMLET_ERR_INIT             /* world not initialised */
};

/* What a log event did. The numbers are append-only: readers and
 * saved logs keep them. */
enum {
    HAMLET_VERB_SPAWN = 0,
    HAMLET_VERB_CREATE,
    HAMLET_VERB_FIGHT,
    HAMLET_VERB_DIE,
    HAMLET_VERB_GROW,
    HAMLET_VERB_EVICT,
    HAMLET_VERB_EAT,
    HAMLET_VERB_SLEEP,
    HAMLET_VERB_FLEE,
    HAMLET_NVERB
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

/* One log event: who did what, where and when, beside the text line
 * the log has always held. It is filled in when the event happens and
 * never changed. A field with nothing to say holds the "none" value
 * given below; a scene coordinate has no such value (scene -1 exists),
 * so sx and sy are always set.
 *
 * tick and seq count from the last hamlet_world_init. An event of a
 * tick carries that tick's number; one a command makes between ticks
 * (create, and the evict a step can cause) carries the number of the
 * tick already completed. */
typedef struct {
    long long tick;             /* world tick when it was logged */
    long long seq;              /* events logged before it; first is 0 */
    int verb;                   /* HAMLET_VERB_ */
    int subj;                   /* actor id; 0 = none (evict) */
    int obj;                    /* actor id; 0 = none (all but fight) */
    int subj_faction;           /* at the time; -1 = none */
    int obj_faction;
    int subj_kind;              /* defs kind id at the time; -1 = none */
    int obj_kind;
    int sx;                     /* scene: the subject's, or the one evicted */
    int sy;
    int x;                      /* tile: the subject's; -1 -1 = none (evict) */
    int y;
    char raw[HAMLET_LOG_LEN];   /* the text line, as hamlet_log_entry */
} hamlet_log_event;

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
    int err;                    /* first broken invariant; 0 = none */
    hamlet_scene scenes[HAMLET_MAX_SCENES];
    hamlet_actor actors[HAMLET_MAX_ACTORS];
    hamlet_log_event logv[HAMLET_MAX_LOG];
} hamlet_world;

int hamlet_eq(const char *a, const char *b);
/* Parse a whole number in 0..max into *out. 1 on success. On failure
 * the complaint goes to stderr and 0 comes back; cmd != 0 also counts
 * it as a refused command (hamlet_refused). Never exits. */
int hamlet_parse_u(const char *s, long long max, long long *out, int cmd);
int hamlet_refused(void);

/* -1 if defs failed to load (w is left zeroed). 0 otherwise, but the
 * world may already be stopped (an error while placing the founders),
 * so callers check hamlet_world_error after a 0 return. */
int hamlet_world_init(hamlet_world *w, int seed);
void hamlet_world_tick(hamlet_world *w);
void hamlet_world_dump(const hamlet_world *w, FILE *out);
/* Run one command line, as the batch CLI reads them: 1 to keep
 * reading, 0 on `quit`. A refused line is still 1; hamlet_refused
 * tells. line is edited in place. */
int hamlet_world_command(hamlet_world *w, char *line);

/* 0 while the world is sound. Otherwise a HAMLET_ERR_ code: the first
 * invariant found broken; or HAMLET_ERR_VIEW if the view scene is not
 * loaded; or HAMLET_ERR_INIT if no scene is, as in a world that
 * hamlet_world_init left zeroed. *why (may be NULL) gets a static
 * reason, or NULL for 0. A world with an error is stopped:
 * hamlet_world_tick and every state-changing command do nothing, and
 * the dump carries one `error <reason>` line. Nothing in this library
 * ends the process. */
int hamlet_world_error(const hamlet_world *w, const char **why);

int hamlet_village_alive(const hamlet_world *w);
const hamlet_scene *hamlet_find_scene(const hamlet_world *w, int sx, int sy);
const hamlet_actor *hamlet_actor_at(const hamlet_world *w,
                                   int sx, int sy, int x, int y);

/* The log is a ring of the newest HAMLET_MAX_LOG events. Entry 0 is
 * the oldest still held, entry hamlet_log_len - 1 the newest. */
int hamlet_log_len(const hamlet_world *w);
/* The text line of entry i, borrowed from the world until the event
 * is dropped; NULL outside the ring. */
const char *hamlet_log_entry(const hamlet_world *w, int i);
/* Copy entry i into *out. 0; or -1, with *out untouched, if i is
 * outside the ring or out is NULL. Reading never stops the world. */
int hamlet_log_event_at(const hamlet_world *w, int i, hamlet_log_event *out);
/* The seq of entry 0. For an empty ring it is the seq the next event
 * will get, so first + len is always the number of events so far.
 *
 * To take every event once, keep the seq you expect next (0 to begin
 * with) and, as often as you like:
 *     first = hamlet_log_seq_first(w);  len = hamlet_log_len(w);
 *     if (first + len < next)  next = 0;       the world began again
 *     if (first > next)        next = first;   first - next were dropped
 *     read entries next - first .. len - 1;  next = first + len;
 * hamlet_world_init starts tick and seq at 0 again, and what the old
 * world logged after the reader's last look is gone with it. The
 * first test above sees a new world only until it has logged as many
 * events as the reader had taken, so a reader that knows of a new
 * world sets next = 0 itself.
 *
 * A hamlet_view (hamlet_view.h) starts a new world at every cycle,
 * inside the seek that runs the old cycle's last tick, and again from
 * its first cycle when it is sought backwards. A reader that follows
 * one (the world is v->w) sets next = 0 when v->cycle changes and
 * after any backward seek. It can never read the events of a cycle's
 * last tick, and it loses nothing else only if it looks after every
 * tick. A reader that needs whole cycles drives the world itself. */
long long hamlet_log_seq_first(const hamlet_world *w);
/* The word a verb's text line starts with, or "?" for a number that
 * is not a verb. */
const char *hamlet_log_verb_name(int verb);

/* Display-only: move the two lowest-id villagers onto a farthest
 * pair of floor tiles so they do not clash in the first ticks. */
void hamlet_world_space_village(hamlet_world *w);

#endif
