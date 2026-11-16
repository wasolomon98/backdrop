/*
 * hamlet_world.h -- seeded village sim used by the batch CLI and the
 * vigil hamlet scene. Working name.
 *
 * Provides: the world types, init/tick/dump, command dispatch, the
 * input queue and its frame step, the event log and its records, the
 * numbers an experiment may tune, and a few read accessors for the
 * display path. ISO C99 and libc only.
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
    HAMLET_INPUT_QMAX = 32,     /* commands a world holds for a frame */
    HAMLET_FRAME_CAP = HAMLET_INPUT_QMAX * HAMLET_LINE_CAP,
    HAMLET_FRAME_TICKS_MAX = 600,   /* most a `tick N` may ask in a frame */
    HAMLET_HP_START = 6,        /* these seven are the defaults of */
    HAMLET_STR_START = 2,       /* hamlet_tuning, below */
    HAMLET_GROW_EVERY = 10,
    HAMLET_SPAWN_MOD = 8,
    HAMLET_VILLAGE_CAP = 16,
    HAMLET_AGG_FIGHT = 50,
    HAMLET_CYCLE_TICKS = 600,   /* a display cycle (hamlet_view.h) */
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
    HAMLET_ERR_INIT,            /* world not initialised */
    HAMLET_ERR_ROLL             /* a roll with no outcomes */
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

/* What a creature's mind chose on its last turn (hamlet_actor.last_act),
 * and what refused the first step it then tried (last_block). Both are
 * written for a reader, a detector or an inspector: no rule reads
 * them, and the dump does not print them. The numbers are append-only. */
enum {
    HAMLET_CHOSE_NONE = 0,      /* no turn yet; the player's is not kept */
    HAMLET_CHOSE_FLEE,
    HAMLET_CHOSE_EAT,           /* eat, or walk to the nearest food */
    HAMLET_CHOSE_SLEEP,
    HAMLET_CHOSE_FIGHT,         /* close with the nearest enemy */
    HAMLET_CHOSE_WANDER,
    HAMLET_NCHOSE
};
enum {
    HAMLET_BLOCK_NONE = 0,      /* nothing did, or it tried no step */
    HAMLET_BLOCK_WALL,          /* a tile that cannot be walked on */
    HAMLET_BLOCK_CORRIDOR,      /* the door cross, kept clear of creatures */
    HAMLET_BLOCK_CREATURE,      /* another creature on the tile */
    HAMLET_BLOCK_EDGE,          /* the edge of the scene */
    HAMLET_NBLOCK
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
    int last_act;               /* HAMLET_CHOSE_ */
    int last_block;             /* HAMLET_BLOCK_ */
} hamlet_actor;

typedef struct {
    int used;
    int sx;
    int sy;
    long long last_visit;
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

/* The numbers an experiment may change, for one run. Each is read
 * where the rules used to read a constant, and its default is that
 * constant, so a world with no tuning plays exactly as before. A
 * world keeps its own copy from hamlet_world_init_tuned to its next
 * init. The fields are numbered 0..HAMLET_NTUNE - 1 in this order,
 * and the order is append-only: the calls below reach them by number
 * or by name, which is how a tool sets one and a save can list them. */
typedef struct {
    int hp_start;       /* full health: what a creature starts with,
                         * heals up to, and is hurt below. 1..1000 */
    int str_start;      /* strength at age 0. 0..1000 */
    int grow_every;     /* ticks of age for one more strength.
                         * 1..1000000 */
    int spawn_mod;      /* the village spawns on one tick in this many,
                         * by its dice. 1..1000000 */
    int village_cap;    /* no spawn while this many live in the
                         * village. 0..HAMLET_MAX_ACTORS */
    int agg_fight;      /* aggression from which a creature closes with
                         * an enemy and a pair trades blows. 0..101;
                         * needs stop at 100, so 101 is never */
    int cycle_ticks;    /* a display cycle's length. The world does not
                         * read it; hamlet_view and the batch runner
                         * do. 1..HAMLET_TICKS_MAX */
} hamlet_tuning;

enum { HAMLET_NTUNE = 7 };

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
    /* The input queue (hamlet_input); read it through its accessors.
     * Every byte past a text's end is 0, and so is every slot that is
     * not waiting, so worlds in the same state hold the same bytes. */
    int in_n;                   /* commands waiting for the next frame */
    int in_refused;             /* commands the last frame refused */
    long long in_dropped;       /* commands a full queue turned away */
    char in_q[HAMLET_INPUT_QMAX][HAMLET_LINE_CAP];
    char in_frame[HAMLET_FRAME_CAP];    /* the last frame's text */
    hamlet_tuning tune;         /* what this world plays by */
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
/* The same, for a world that plays by *t; NULL is the defaults, and
 * then this is hamlet_world_init. Also -1, with w left zeroed, if a
 * value of *t is outside its range (hamlet_tuning_check). */
int hamlet_world_init_tuned(hamlet_world *w, int seed, const hamlet_tuning *t);

/* The defaults: today's constants. */
void hamlet_tuning_default(hamlet_tuning *t);
/* Tunable i's name, as the field is spelled; NULL outside
 * 0..HAMLET_NTUNE - 1. */
const char *hamlet_tuning_name(int i);
/* The number of the tunable with this name, or -1. */
int hamlet_tuning_find(const char *name);
/* Tunable i of *t; 0 for a number that is not a tunable. */
int hamlet_tuning_get(const hamlet_tuning *t, int i);
/* The least and greatest value tunable i may take. 0, or -1 with
 * neither written. */
int hamlet_tuning_range(int i, int *lo, int *hi);
/* Set tunable i of *t. 0; or -1, with *t as it was, if i is not a
 * tunable or value is outside its range. */
int hamlet_tuning_set(hamlet_tuning *t, int i, long long value);
/* -1 if every value of *t is in its range, else the number of the
 * first that is not. */
int hamlet_tuning_check(const hamlet_tuning *t);

/* The word for a HAMLET_CHOSE_ or a HAMLET_BLOCK_ number ("none",
 * "eat", "wall"), or "?" for a number that is not one. */
const char *hamlet_choice_name(int chose);
const char *hamlet_block_name(int block);
void hamlet_world_tick(hamlet_world *w);
void hamlet_world_dump(const hamlet_world *w, FILE *out);
/* Run one command line, as the batch CLI reads them: 1 to keep
 * reading, 0 on `quit`. A refused line is still 1; hamlet_refused
 * tells. line is edited in place. */
int hamlet_world_command(hamlet_world *w, char *line);

/* The input queue. A live source (a keyboard bridge) or a replay log
 * hands a world its commands a frame at a time: hamlet_input queues
 * them, and hamlet_input_tick, the frame step, applies them and makes
 * sure the clock moved. Each world has its own queue. Nothing here
 * reads a device or a file, and hamlet_world_tick never looks at the
 * queue: a queued command waits for a frame step. This is for a world
 * that is driven directly. A hamlet_view (hamlet_view.h) runs its
 * world from the display clock with hamlet_world_tick, and begins a
 * new world at every cycle, queue and all. Each of these calls takes
 * a NULL world: the three that return a status answer -1, and the
 * others read it as a world with nothing in it.
 *
 * hamlet_input queues one command for the next frame. cmd is a line
 * as hamlet_world_command takes one; the spaces and tabs around it
 * are dropped and the rest is kept as given. 0 if queued, else -1
 * with nothing queued: w or cmd is NULL; the text is empty, is ".",
 * is longer than HAMLET_LINE_CAP - 1 bytes, or holds ';' or a byte
 * outside 0x20..0x7e (tab, CR, newline, DEL, anything 8-bit), none of
 * which a frame's text could carry; or HAMLET_INPUT_QMAX commands are
 * waiting already. Only that last case counts in
 * hamlet_input_dropped. What the command says is not looked at here:
 * the frame step refuses an unknown one. */
int hamlet_input(hamlet_world *w, const char *cmd);
/* Commands waiting for the next frame; 0 for NULL. */
int hamlet_input_queued(const hamlet_world *w);
/* Commands a full queue has turned away since hamlet_world_init. */
long long hamlet_input_dropped(const hamlet_world *w);
/* Forget the commands waiting. The counts and the last frame's text
 * stay as they are. */
void hamlet_input_clear(hamlet_world *w);

/* The frame step. Applies the waiting commands in order, as
 * hamlet_world_command would, empties the queue, and then, if the
 * world's tick did not move during the frame, runs hamlet_world_tick
 * once. So an idle frame is one tick, a move is one tick, `tick 5` is
 * five, and a frame of nothing but refused commands is still one: the
 * clock never freezes. Returns the ticks the frame advanced, or -1 if
 * w is NULL. That is at least 1 unless the world is stopped
 * (hamlet_world_error): a stopped world's waiting commands are
 * dropped unread and its frame is 0 ticks. If a command stops the
 * world, the rest of its frame is dropped unread too, and the ticks
 * before it still count.
 *
 * Three things the batch CLI allows are refused in a frame: `look`
 * (it would print a dump on the host's stdout), `quit` (a frame has
 * no reading to stop), and `tick N` with N over
 * HAMLET_FRAME_TICKS_MAX. A refused command is skipped and complains
 * on stderr like any other (hamlet_refused turns 1 for it too), and
 * the rest of its frame still runs. A frame's refusals are told from
 * a count the process keeps, so, like the rest of this library, the
 * frame step is not for two threads at once. */
int hamlet_input_tick(hamlet_world *w);
/* Commands the last frame step refused; 0 for a frame that dropped
 * its commands unread, before the first frame, and for NULL. */
int hamlet_input_refused(const hamlet_world *w);

/* The text of the last frame, for a replay log: the commands it was
 * handed, joined by ';', or "." for a frame with none. A command the
 * frame refused is in it, and so is one a stopped world left unread;
 * one a full queue turned away never was in a frame. "" until a frame
 * has run since hamlet_world_init. Never NULL, at most
 * HAMLET_FRAME_CAP - 1 bytes, no line ending. Borrowed from the world
 * until its next frame step or init. */
const char *hamlet_input_last_frame(const hamlet_world *w);

/* Run one frame from its text: queue what line names, then
 * hamlet_input_tick. A line that is "." or empty, with any spaces and
 * tabs around that, is a frame with no commands. The whole line is
 * judged before any of it counts. If it is longer than
 * HAMLET_FRAME_CAP - 1 bytes, or names more than HAMLET_INPUT_QMAX
 * commands, or names one that hamlet_input would turn away (an empty
 * one too, as in "n;;e"), or if commands are already waiting, then
 * nothing is queued, no frame runs, the world is left as it was and
 * -1 comes back; and so for NULL. Otherwise the return is
 * hamlet_input_tick's, so 0 for a stopped world. line has no line
 * ending: the caller strips it.
 *
 * The replay law: take a world from hamlet_world_init and drive it by
 * frames alone (hamlet_input, hamlet_input_clear, hamlet_input_tick).
 * A second world from hamlet_world_init with the same seed, handed
 * the last-frame text of each of those frames in order, is then the
 * same world as the first was after its last frame step, byte for
 * byte, save for hamlet_input_dropped (a replay is handed only what
 * was queued). A tick or a command given to the first world outside
 * a frame is in no text, and the law does not cover it. */
int hamlet_input_replay_frame(hamlet_world *w, const char *line);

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
