/*
 * hamlet_world.c -- the seeded village sim (working name).
 * Provides: init, tick, command dispatch, the input queue and its
 * frame step, the event log, and the text dump.
 * Assumptions: ISO C99 and libc only; tiles are integer cells;
 * the same seed and the same commands yield byte-identical dumps.
 */

/* Standard Headers */
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Local Headers */
#include "hamlet_roll.h"
#include "hamlet_world.h"

#define W           HAMLET_W
#define H           HAMLET_H
#define CX          HAMLET_CX
#define CY          HAMLET_CY
#define MAX_LIVE    HAMLET_MAX_LIVE
#define MAX_SCENES  HAMLET_MAX_SCENES
#define MAX_ACTORS  HAMLET_MAX_ACTORS
#define MAX_LOG     HAMLET_MAX_LOG
#define LOG_LEN     HAMLET_LOG_LEN
#define LINE_CAP    HAMLET_LINE_CAP
#define INPUT_QMAX  HAMLET_INPUT_QMAX
#define FRAME_CAP   HAMLET_FRAME_CAP
#define FRAME_TICKS_MAX HAMLET_FRAME_TICKS_MAX
#define TICKS_MAX   HAMLET_TICKS_MAX

typedef hamlet_actor actor;
typedef hamlet_scene scene;
typedef hamlet_world world;

/* The tunables: where each sits in hamlet_tuning, its range, and its
 * default, which is the constant the rules used to read. One row for
 * each field, in the struct's order. */
static const struct {
    const char *name;
    size_t at;
    int lo;
    int hi;
    int def;
} TUNE[] = {
    { "hp_start", offsetof(hamlet_tuning, hp_start), 1, 1000,
      HAMLET_HP_START },
    { "str_start", offsetof(hamlet_tuning, str_start), 0, 1000,
      HAMLET_STR_START },
    { "grow_every", offsetof(hamlet_tuning, grow_every), 1, 1000000,
      HAMLET_GROW_EVERY },
    { "spawn_mod", offsetof(hamlet_tuning, spawn_mod), 1, 1000000,
      HAMLET_SPAWN_MOD },
    { "village_cap", offsetof(hamlet_tuning, village_cap), 0,
      HAMLET_MAX_ACTORS, HAMLET_VILLAGE_CAP },
    { "agg_fight", offsetof(hamlet_tuning, agg_fight), 0, 101,
      HAMLET_AGG_FIGHT },
    { "cycle_ticks", offsetof(hamlet_tuning, cycle_ticks), 1,
      HAMLET_TICKS_MAX, HAMLET_CYCLE_TICKS }
};
/* The table has a row for every field and the struct is nothing but
 * those fields; a field added to one and not the other stops here. */
typedef char tune_table_is_whole[
    (sizeof TUNE / sizeof TUNE[0] == HAMLET_NTUNE &&
     sizeof(hamlet_tuning) == HAMLET_NTUNE * sizeof(int)) ? 1 : -1];

static const char *prog = "hamlet";
static long long g_refused;       /* refusals so far, in this process */
static int g_kind_folk = -1;
static char g_glyph_brush;

/* --------------------------------------------------------------------------- */

static void refuse(const char *msg)
{
    fprintf(stderr, "%s: %s\n", prog, msg);
    g_refused++;
}

static void refuse_val(const char *why, const char *val)
{
    fprintf(stderr, "%s: %s: %s\n", prog, why, val);
    g_refused++;
}

/* Complain about a number. A bad command operand (cmd != 0) is a
 * refusal; a bad flag value is the CLI's to end the run over. */
static int bad_number(const char *why, const char *s, int cmd)
{
    fprintf(stderr, "%s: %s: %s\n", prog, why, s);
    if (cmd)
        g_refused++;
    return 0;
}

/* Parse a non-negative integer in 0..max. Returns 1 on success, and
 * 0 after a complaint on stderr. */
static int parse_u(const char *s, long long max, long long *out, int cmd)
{
    long long v;
    char *end;

    if (s[0] == '\0' || s[0] == '+' || isspace((unsigned char)s[0]))
        return bad_number("not a number", s, cmd);
    errno = 0;
    v = strtoll(s, &end, 10);
    if (end == s || *end != '\0')
        return bad_number("not a number", s, cmd);
    if (errno == ERANGE || v < 0 || v > max)
        return bad_number("out of range", s, cmd);
    *out = v;
    return 1;
}

static int eq(const char *a, const char *b)
{
    return strcmp(a, b) == 0;
}

/* Every tile of the plate has a key of its own (hamlet_roll.h). */
typedef char plate_fits_the_tile_key[(W * H <= HAMLET_ROLL_TILES) ? 1 : -1];

/* The word each verb's raw line starts with, and the fields that
 * follow it. */
enum {
    RAW_SUBJ = 0,               /* verb subj */
    RAW_PAIR,                   /* verb subj obj */
    RAW_SPAWN,                  /* verb subj faction x y */
    RAW_SCENE                   /* verb sx sy */
};

static const struct {
    const char *name;
    int shape;
} VERBS[HAMLET_NVERB] = {
    [HAMLET_VERB_SPAWN] = { "spawn", RAW_SPAWN },
    [HAMLET_VERB_CREATE] = { "create", RAW_SUBJ },
    [HAMLET_VERB_FIGHT] = { "fight", RAW_PAIR },
    [HAMLET_VERB_DIE] = { "die", RAW_SUBJ },
    [HAMLET_VERB_GROW] = { "grow", RAW_SUBJ },
    [HAMLET_VERB_EVICT] = { "evict", RAW_SCENE },
    [HAMLET_VERB_EAT] = { "eat", RAW_SUBJ },
    [HAMLET_VERB_SLEEP] = { "sleep", RAW_SUBJ },
    [HAMLET_VERB_FLEE] = { "flee", RAW_SUBJ }
};

/* A line over the cap keeps its head and ends in LOG_CUT, so the event
 * still shows and the world goes on. No event comes near the cap of a
 * ring slot. */
#define LOG_CUT "..."

/* The raw line of an event: the words and numbers the string log
 * printed, made from the record. cap must hold LOG_CUT. */
static void render_raw(char *buf, size_t cap, const hamlet_log_event *e)
{
    const char *name = VERBS[e->verb].name;
    int n;

    switch (VERBS[e->verb].shape) {
    case RAW_SPAWN:
        n = snprintf(buf, cap, "%s %d %d %d %d",
                     name, e->subj, e->subj_faction, e->x, e->y);
        break;
    case RAW_PAIR:
        n = snprintf(buf, cap, "%s %d %d", name, e->subj, e->obj);
        break;
    case RAW_SCENE:
        n = snprintf(buf, cap, "%s %d %d", name, e->sx, e->sy);
        break;
    default:
        n = snprintf(buf, cap, "%s %d", name, e->subj);
        break;
    }
    if (n < 0)
        memcpy(buf, LOG_CUT, sizeof LOG_CUT);
    else if ((size_t)n >= cap)
        memcpy(buf + cap - sizeof LOG_CUT, LOG_CUT, sizeof LOG_CUT);
}

/* The next ring slot, counted in. It is zeroed first, so nothing of
 * the event it held before is left, then stamped with the verb, the
 * tick and the seq; every other field is marked as having nothing to
 * say. */
static hamlet_log_event *next_log(world *w, int verb)
{
    hamlet_log_event *e = &w->logv[w->log_head];

    memset(e, 0, sizeof *e);
    e->tick = w->tick;
    e->seq = w->nlog_all;
    e->verb = verb;
    e->subj_faction = -1;
    e->obj_faction = -1;
    e->subj_kind = -1;
    e->obj_kind = -1;
    e->x = -1;
    e->y = -1;
    w->log_head = (w->log_head + 1) % MAX_LOG;
    if (w->nlog < MAX_LOG)
        w->nlog++;
    w->nlog_all++;
    return e;
}

/* Log what an actor did, as it stands now: who it is and where. obj
 * is the actor it did it to, or NULL. */
static void add_log(world *w, int verb, const actor *subj, const actor *obj)
{
    hamlet_log_event *e = next_log(w, verb);

    e->subj = subj->id;
    e->subj_faction = subj->faction;
    e->subj_kind = subj->kind;
    e->sx = subj->sx;
    e->sy = subj->sy;
    e->x = subj->x;
    e->y = subj->y;
    if (obj != NULL) {
        e->obj = obj->id;
        e->obj_faction = obj->faction;
        e->obj_kind = obj->kind;
    }
    render_raw(e->raw, sizeof e->raw, e);
}

/* Log what happened to a scene: no subject and no tile. */
static void add_log_scene(world *w, int verb, int sx, int sy)
{
    hamlet_log_event *e = next_log(w, verb);

    e->sx = sx;
    e->sy = sy;
    render_raw(e->raw, sizeof e->raw, e);
}

/* Ring entry i, oldest first; NULL outside 0..nlog-1. */
static const hamlet_log_event *log_at(const world *w, int i)
{
    if (i < 0 || i >= w->nlog)
        return NULL;
    return &w->logv[(w->log_head - w->nlog + i + MAX_LOG) % MAX_LOG];
}

/* --------------------------------------------------------------------------- */

static int in_bounds(int x, int y)
{
    return x >= 0 && x < W && y >= 0 && y < H;
}

static int is_door(int x, int y)
{
    return (x == CX && y == 0) || (x == CX && y == H - 1) ||
           (x == 0 && y == CY) || (x == W - 1 && y == CY);
}

static int is_corridor(int x, int y)
{
    return x == CX || y == CY;
}

static int walkable(const scene *s, int x, int y)
{
    const hamlet_tile *t;

    if (!in_bounds(x, y))
        return 0;
    t = hamlet_defs_tile_by_glyph(s->tile[y][x]);
    if (t != NULL)
        return t->walkable;
    return s->tile[y][x] == '.';
}

static int is_food_glyph(char ch)
{
    const hamlet_tile *t = hamlet_defs_tile_by_glyph(ch);

    if (t == NULL || !t->walkable)
        return 0;
    /* Forage: a walkable plant-material tile (flags.txt / N74). */
    return hamlet_defs_material_plant(t->material) == 1;
}

static int clamp_need(int v)
{
    if (v < 0)
        return 0;
    if (v > 100)
        return 100;
    return v;
}

/* Hunger and rest clamp at 100. A need stuck at the cap does
 * not deal damage; starvation is not simulated yet (N107). */

static char actor_glyph(const actor *a)
{
    const hamlet_kind *k = hamlet_defs_kind(a->kind);

    if (k != NULL && k->glyph != '\0')
        return k->glyph;
    return '?';
}

static const scene *find_scene(const world *w, int sx, int sy)
{
    int i;

    for (i = 0; i < MAX_SCENES; i++) {
        if (w->scenes[i].used &&
            w->scenes[i].sx == sx && w->scenes[i].sy == sy)
            return &w->scenes[i];
    }
    return NULL;
}

static scene *find_scene_mut(world *w, int sx, int sy)
{
    return (scene *)find_scene(w, sx, sy);
}

/* A broken invariant stops the world instead of ending the process
 * (N109). The first one is kept: later ones would only describe the
 * damage it did. */
static void set_error(world *w, int code)
{
    if (w->err == 0)
        w->err = code;
}

/* Every draw the world makes comes through here: a whole number from
 * 0 to n - 1 by hamlet_roll, named by the world's seed, the tick
 * given (0 for terrain, the tick being played for the rest), who and
 * why. There is no drawing from nothing: n of 0 stops the world. */
static uint32_t roll(world *w, long long tick, uint32_t who, uint32_t why,
                     uint32_t n)
{
    if (n == 0) {
        set_error(w, HAMLET_ERR_ROLL);
        return 0;
    }
    return hamlet_roll((uint32_t)w->seed, (int64_t)tick, who, why, n);
}

/* The stored error, or one that only a reader can find and a reader
 * cannot store: a view scene that is not loaded, or no scene at all
 * (a world that init left zeroed). */
static int error_code(const world *w)
{
    int i;

    if (w->err != 0)
        return w->err;
    if (find_scene(w, w->view_sx, w->view_sy) != NULL)
        return HAMLET_ERR_NONE;
    for (i = 0; i < MAX_SCENES; i++) {
        if (w->scenes[i].used)
            return HAMLET_ERR_VIEW;
    }
    return HAMLET_ERR_INIT;
}

static const char *error_text(int code)
{
    switch (code) {
    case HAMLET_ERR_NONE:
        return NULL;
    case HAMLET_ERR_ACTORS:
        return "out of actors";
    case HAMLET_ERR_SCENE_SLOT:
        return "no scene slot";
    case HAMLET_ERR_EVICT:
        return "no scene to evict";
    case HAMLET_ERR_KIND:
        return "unknown kind id";
    case HAMLET_ERR_VIEW:
        return "view scene missing";
    case HAMLET_ERR_INIT:
        return "world not initialised";
    case HAMLET_ERR_ROLL:
        return "a roll with no outcomes";
    default:
        return "unknown error";
    }
}

static int is_village(int sx, int sy)
{
    return sx == 0 && sy == 0;
}

static int transient_count(const world *w)
{
    int i, n = 0;

    for (i = 0; i < MAX_SCENES; i++) {
        if (w->scenes[i].used &&
            !is_village(w->scenes[i].sx, w->scenes[i].sy))
            n++;
    }
    return n;
}

static actor *find_actor(world *w, int id)
{
    int i;

    for (i = 0; i < MAX_ACTORS; i++) {
        if (w->actors[i].alive && w->actors[i].id == id)
            return &w->actors[i];
    }
    return NULL;
}

static const actor *find_actor_c(const world *w, int id)
{
    int i;

    for (i = 0; i < MAX_ACTORS; i++) {
        if (w->actors[i].alive && w->actors[i].id == id)
            return &w->actors[i];
    }
    return NULL;
}

static actor *actor_at(world *w, int sx, int sy, int x, int y)
{
    int i;

    for (i = 0; i < MAX_ACTORS; i++) {
        actor *a = &w->actors[i];
        if (a->alive && a->sx == sx && a->sy == sy && a->x == x && a->y == y)
            return a;
    }
    return NULL;
}

static const actor *actor_at_c(const world *w, int sx, int sy, int x, int y)
{
    int i;

    for (i = 0; i < MAX_ACTORS; i++) {
        const actor *a = &w->actors[i];
        if (a->alive && a->sx == sx && a->sy == sy && a->x == x && a->y == y)
            return a;
    }
    return NULL;
}

static actor *alloc_actor(world *w)
{
    int i;

    for (i = 0; i < MAX_ACTORS; i++) {
        if (!w->actors[i].alive) {
            memset(&w->actors[i], 0, sizeof w->actors[i]);
            w->actors[i].alive = 1;
            w->actors[i].id = w->next_id++;
            return &w->actors[i];
        }
    }
    return NULL;
}

/* 0 on success. A kind id the tables do not have leaves the actor
 * dead and stops the world: -1. */
static int apply_kind(world *w, actor *a, int kind, unsigned extra)
{
    const hamlet_kind *k;
    int i;
    int present[HAMLET_NNEED], rate[HAMLET_NNEED];

    k = hamlet_defs_kind(kind);
    if (k == NULL) {
        a->alive = 0;
        set_error(w, HAMLET_ERR_KIND);
        return -1;
    }
    a->kind = kind;
    a->traits = k->flags | extra;
    for (i = 0; i < HAMLET_NATTR; i++)
        a->attr[i] = k->attr[i];
    a->actions = k->actions;
    a->need_mask = 0;
    for (i = 0; i < HAMLET_NNEED; i++) {
        a->need[i] = 0;
        present[i] = k->need[i].present;
        rate[i] = k->need[i].rate;
    }
    hamlet_defs_apply_flag_adds(a->traits, present, rate, &a->actions);
    for (i = 0; i < HAMLET_NNEED; i++) {
        a->need_rate[i] = rate[i];
        if (present[i])
            a->need_mask |= 1u << i;
    }
    return 0;
}

/* 0 on success, -1 if the actor could not take its kind (apply_kind). */
static int place_actor(world *w, actor *a, int faction,
                       int sx, int sy, int x, int y)
{
    a->faction = faction;
    a->age = 0;
    a->str = w->tune.str_start;
    a->hp = w->tune.hp_start;
    a->sx = sx;
    a->sy = sy;
    a->x = x;
    a->y = y;
    /* Founders, spawns, and create are folk (grown). Combat still
     * uses the existing str/hp constants so the gold dump is unchanged. */
    return apply_kind(w, a, g_kind_folk, 0);
}

static void sort_ints(int *v, int n)
{
    int i, j, t;

    for (i = 1; i < n; i++) {
        t = v[i];
        j = i;
        while (j > 0 && v[j - 1] > t) {
            v[j] = v[j - 1];
            j--;
        }
        v[j] = t;
    }
}

static void sort_xy(int *xs, int *ys, int n)
{
    int i, j, tx, ty;

    for (i = 1; i < n; i++) {
        tx = xs[i];
        ty = ys[i];
        j = i;
        while (j > 0 && (xs[j - 1] > tx ||
                         (xs[j - 1] == tx && ys[j - 1] > ty))) {
            xs[j] = xs[j - 1];
            ys[j] = ys[j - 1];
            j--;
        }
        xs[j] = tx;
        ys[j] = ty;
    }
}

static void gather_ids(const world *w, int sx, int sy, int *ids, int *n)
{
    int i;

    *n = 0;
    for (i = 0; i < MAX_ACTORS; i++) {
        const actor *a = &w->actors[i];
        if (a->alive && a->sx == sx && a->sy == sy)
            ids[(*n)++] = a->id;
    }
    sort_ints(ids, *n);
}

/* --------------------------------------------------------------------------- */

/* A scene's terrain is a function of the seed and the scene's place
 * alone: each tile's draws are named by the tile's key at tick 0,
 * whenever the scene is made and however often. */
static void gen_terrain(world *w, scene *s)
{
    int x, y;

    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            if (x == 0 || y == 0 || x == W - 1 || y == H - 1)
                s->tile[y][x] = is_door(x, y) ? '.' : '#';
            else if (is_corridor(x, y))
                s->tile[y][x] = '.';
            else
                s->tile[y][x] =
                    (roll(w, 0, hamlet_roll_tile_key(s->sx, s->sy, y * W + x),
                          HAMLET_WHY_TERRAIN_WALL, 7u) == 0) ? '#' : '.';
        }
    }
}

/* One village founder. With no free actor slot the founder is left
 * out and the world stops. */
static void add_founder(world *w, int faction, int x, int y)
{
    actor *a = alloc_actor(w);

    if (a == NULL) {
        set_error(w, HAMLET_ERR_ACTORS);
        return;
    }
    (void)place_actor(w, a, faction, 0, 0, x, y);
}

static void gen_scene(world *w, scene *s, int sx, int sy)
{
    memset(s, 0, sizeof *s);
    s->used = 1;
    s->sx = sx;
    s->sy = sy;
    gen_terrain(w, s);

    /* Walkable fiber (brush) is food. */
    if (g_glyph_brush != '\0') {
        int x, y;
        for (y = 0; y < H; y++) {
            for (x = 0; x < W; x++) {
                if (s->tile[y][x] != '.')
                    continue;
                if (is_corridor(x, y) || is_door(x, y))
                    continue;
                if (roll(w, 0, hamlet_roll_tile_key(sx, sy, y * W + x),
                         HAMLET_WHY_TERRAIN_BRUSH, 5u) == 0)
                    s->tile[y][x] = g_glyph_brush;
            }
        }
    }

    if (sx == 0 && sy == 0) {
        s->tile[3][2] = '.';
        s->tile[3][4] = '.';
        add_founder(w, 0, 2, 3);
        add_founder(w, 1, 4, 3);
    }
}

static void evict_actors(world *w, int sx, int sy)
{
    int i;

    for (i = 0; i < MAX_ACTORS; i++) {
        actor *a = &w->actors[i];
        if (a->alive && a->sx == sx && a->sy == sy) {
            if (w->player == a->id)
                w->player = 0;
            a->alive = 0;
        }
    }
}

static void evict_lru(world *w)
{
    int i, best = -1;

    for (i = 0; i < MAX_SCENES; i++) {
        scene *s = &w->scenes[i];
        scene *b;
        if (!s->used || is_village(s->sx, s->sy))
            continue;
        if (best < 0) {
            best = i;
            continue;
        }
        b = &w->scenes[best];
        if (s->last_visit < b->last_visit ||
            (s->last_visit == b->last_visit &&
             (s->sx < b->sx || (s->sx == b->sx && s->sy < b->sy))))
            best = i;
    }
    if (best < 0) {
        set_error(w, HAMLET_ERR_EVICT);
        return;
    }
    add_log_scene(w, HAMLET_VERB_EVICT,
                  w->scenes[best].sx, w->scenes[best].sy);
    evict_actors(w, w->scenes[best].sx, w->scenes[best].sy);
    w->scenes[best].used = 0;
}

/* The scene at (sx, sy), generated if it is not loaded. NULL when
 * that broke an invariant: the world has stopped, and the caller
 * treats the scene as one that cannot be entered. */
static scene *ensure_scene(world *w, int sx, int sy)
{
    scene *s;
    int i;

    s = find_scene_mut(w, sx, sy);
    if (s != NULL) {
        w->visit_seq++;
        s->last_visit = w->visit_seq;
        return s;
    }
    if (!is_village(sx, sy) && transient_count(w) >= MAX_LIVE)
        evict_lru(w);
    s = NULL;
    for (i = 0; i < MAX_SCENES; i++) {
        if (!w->scenes[i].used) {
            s = &w->scenes[i];
            break;
        }
    }
    if (s == NULL) {
        set_error(w, HAMLET_ERR_SCENE_SLOT);
        return NULL;
    }
    gen_scene(w, s, sx, sy);
    if (w->err != 0)
        return NULL;
    w->visit_seq++;
    s->last_visit = w->visit_seq;
    return s;
}

static int *tune_slot(hamlet_tuning *t, int i)
{
    return (int *)(void *)((char *)t + TUNE[i].at);
}

static int tune_get(const hamlet_tuning *t, int i)
{
    return *(const int *)(const void *)((const char *)t + TUNE[i].at);
}

static void tuning_default(hamlet_tuning *t)
{
    int i;

    for (i = 0; i < HAMLET_NTUNE; i++)
        *tune_slot(t, i) = TUNE[i].def;
}

static int tuning_check(const hamlet_tuning *t)
{
    int i;

    for (i = 0; i < HAMLET_NTUNE; i++) {
        if (tune_get(t, i) < TUNE[i].lo || tune_get(t, i) > TUNE[i].hi)
            return i;
    }
    return -1;
}

/* given is NULL for the defaults. A tuning with a value out of range
 * is refused before anything is made: a spawn_mod of 0 would divide
 * by it. */
static int world_init_tuned(world *w, int seed, const hamlet_tuning *given)
{
    hamlet_tuning tune;

    if (given != NULL)
        tune = *given;          /* it may be w's own */
    else
        tuning_default(&tune);
    memset(w, 0, sizeof *w);
    if (tuning_check(&tune) >= 0)
        return -1;
    if (hamlet_defs_load(NULL) != 0)
        return -1;
    g_kind_folk = hamlet_defs_kind_id("folk");
    if (g_kind_folk < 0)
        return -1;
    {
        int brush = hamlet_defs_tile_id("brush");
        const hamlet_tile *t = hamlet_defs_tile(brush);
        g_glyph_brush = (t != NULL) ? t->glyph : '\0';
    }
    w->seed = seed;
    w->next_id = 1;
    w->tune = tune;
    ensure_scene(w, 0, 0);
    return 0;
}

static int world_init(world *w, int seed)
{
    return world_init_tuned(w, seed, NULL);
}

/* --------------------------------------------------------------------------- */

static int dir_delta(int dir, int *dx, int *dy)
{
    static const int ddx[4] = {0, 0, 1, -1};
    static const int ddy[4] = {-1, 1, 0, 0};

    if (dir < 0 || dir > 3)
        return 0;
    *dx = ddx[dir];
    *dy = ddy[dir];
    return 1;
}

/* A step of a's was refused: keep what refused the first one of its
 * turn, for a reader (last_block). No rule reads this. (A step of
 * the player's is kept too, until the tick its move runs wipes it:
 * ai_move.) Returns 0, try_step's "did not move". */
static int blocked(actor *a, int by)
{
    if (a->last_block == HAMLET_BLOCK_NONE)
        a->last_block = by;
    return 0;
}

/* Try to move actor a by (dx, dy). can_cross lets the player walk through
 * a door into an adjacent scene. Returns 1 if the actor moved. */
static int try_step(world *w, actor *a, int dx, int dy, int can_cross)
{
    scene *s;
    const scene *dst;
    int nx, ny, nsx, nsy, ex, ey;

    s = find_scene_mut(w, a->sx, a->sy);
    if (s == NULL)
        return 0;
    nx = a->x + dx;
    ny = a->y + dy;
    if (in_bounds(nx, ny)) {
        if (!walkable(s, nx, ny))
            return blocked(a, HAMLET_BLOCK_WALL);
        /* NPCs stay off the door cross so travel lanes stay open. */
        if (!can_cross && is_corridor(nx, ny))
            return blocked(a, HAMLET_BLOCK_CORRIDOR);
        if (actor_at(w, a->sx, a->sy, nx, ny) != NULL)
            return blocked(a, HAMLET_BLOCK_CREATURE);
        a->x = nx;
        a->y = ny;
        return 1;
    }
    if (!can_cross || !is_door(a->x, a->y))
        return blocked(a, HAMLET_BLOCK_EDGE);
    nsx = a->sx + dx;
    nsy = a->sy + dy;
    ex = a->x;
    ey = a->y;
    if (dx == 1)
        ex = 0;
    else if (dx == -1)
        ex = W - 1;
    else if (dy == 1)
        ey = 0;
    else if (dy == -1)
        ey = H - 1;
    dst = find_scene(w, nsx, nsy);
    if (dst != NULL && actor_at(w, nsx, nsy, ex, ey) != NULL)
        return 0;
    if (ensure_scene(w, nsx, nsy) == NULL)
        return 0;
    if (actor_at(w, nsx, nsy, ex, ey) != NULL)
        return 0;
    a->sx = nsx;
    a->sy = nsy;
    a->x = ex;
    a->y = ey;
    if (w->player == a->id) {
        w->view_sx = nsx;
        w->view_sy = nsy;
    }
    return 1;
}

static int manhattan(int x0, int y0, int x1, int y1)
{
    int dx = x1 - x0;
    int dy = y1 - y0;

    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;
    return dx + dy;
}

static int adjacent(const actor *a, const actor *b)
{
    return a->sx == b->sx && a->sy == b->sy &&
           manhattan(a->x, a->y, b->x, b->y) == 1;
}

static int hostile(const actor *a, const actor *b)
{
    return a->faction != b->faction;
}

static actor *nearest_enemy(world *w, const actor *a)
{
    int i, best_d = -1;
    actor *best = NULL;

    for (i = 0; i < MAX_ACTORS; i++) {
        actor *b = &w->actors[i];
        int d;
        if (!b->alive || b == a || b->sx != a->sx || b->sy != a->sy)
            continue;
        if (!hostile(a, b))
            continue;
        d = manhattan(a->x, a->y, b->x, b->y);
        if (best == NULL || d < best_d || (d == best_d && b->id < best->id)) {
            best = b;
            best_d = d;
        }
    }
    return best;
}

static int toward(int from, int to)
{
    if (to > from)
        return 1;
    if (to < from)
        return -1;
    return 0;
}

enum {
    ACT_FLEE = 0,
    ACT_EAT,
    ACT_SLEEP,
    ACT_FIGHT,
    ACT_WANDER,
    ACT_N
};
/* last_act is kept as HAMLET_CHOSE_FLEE + the choice, so the public
 * numbers must run in this order. */
typedef char chose_follows_act[
    (HAMLET_CHOSE_WANDER - HAMLET_CHOSE_FLEE == ACT_WANDER - ACT_FLEE &&
     HAMLET_NCHOSE == ACT_N + 1) ? 1 : -1];

static int nearest_food(const world *w, const actor *a, int *fx, int *fy)
{
    const scene *s;
    int x, y, d, best = -1;

    s = find_scene(w, a->sx, a->sy);
    if (s == NULL)
        return 0;
    if (is_food_glyph(s->tile[a->y][a->x])) {
        *fx = a->x;
        *fy = a->y;
        return 1;
    }
    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            if (!is_food_glyph(s->tile[y][x]))
                continue;
            d = manhattan(a->x, a->y, x, y);
            if (best < 0 || d < best ||
                (d == best && (y < *fy || (y == *fy && x < *fx)))) {
                best = d;
                *fx = x;
                *fy = y;
            }
        }
    }
    return best >= 0;
}

static void step_toward(world *w, actor *a, int tx, int ty)
{
    int dx = 0, dy = 0, ux, uy;

    ux = tx - a->x;
    uy = ty - a->y;
    if (ux < 0)
        ux = -ux;
    if (uy < 0)
        uy = -uy;
    if (ux >= uy)
        dx = toward(a->x, tx);
    else
        dy = toward(a->y, ty);
    if (try_step(w, a, dx, dy, 0))
        return;
    if (dx != 0)
        (void)try_step(w, a, 0, toward(a->y, ty), 0);
    else
        (void)try_step(w, a, toward(a->x, tx), 0, 0);
}

static void step_away(world *w, actor *a, const actor *e)
{
    int dx, dy, ux, uy, dir;

    dx = toward(e->x, a->x);
    dy = toward(e->y, a->y);
    ux = a->x - e->x;
    uy = a->y - e->y;
    if (ux < 0)
        ux = -ux;
    if (uy < 0)
        uy = -uy;
    if (ux >= uy) {
        if (dx != 0 && try_step(w, a, dx, 0, 0))
            return;
        if (dy != 0 && try_step(w, a, 0, dy, 0))
            return;
    } else {
        if (dy != 0 && try_step(w, a, 0, dy, 0))
            return;
        if (dx != 0 && try_step(w, a, dx, 0, 0))
            return;
    }
    for (dir = 0; dir < 4; dir++) {
        if (dir_delta(dir, &dx, &dy) && try_step(w, a, dx, dy, 0))
            return;
    }
}

static void tick_needs(world *w, actor *a)
{
    actor *e;
    int adj;

    e = nearest_enemy(w, a);
    adj = (e != NULL && adjacent(a, e));
    if (a->need_mask & (1u << HAMLET_NEED_HUNGER)) {
        int r = a->need_rate[HAMLET_NEED_HUNGER];
        if (r < 1)
            r = 1;
        a->need[HAMLET_NEED_HUNGER] =
            clamp_need(a->need[HAMLET_NEED_HUNGER] + r);
    }
    if (a->need_mask & (1u << HAMLET_NEED_REST)) {
        int r = a->need_rate[HAMLET_NEED_REST];
        if (r < 1)
            r = 1;
        if (a->age % 2 == 0)
            a->need[HAMLET_NEED_REST] =
                clamp_need(a->need[HAMLET_NEED_REST] + r);
    }
    if ((a->traits & HAMLET_TRAIT_LIVING) &&
        a->hp < w->tune.hp_start && !adj && a->age % 20 == 0)
        a->hp++;
    if (e != NULL) {
        if (a->hp <= 3 || adj)
            a->need[HAMLET_NEED_SAFETY] =
                clamp_need(a->need[HAMLET_NEED_SAFETY] + 20);
        else
            a->need[HAMLET_NEED_SAFETY] =
                clamp_need(a->need[HAMLET_NEED_SAFETY] + 4);
        a->need[HAMLET_NEED_AGGRESSION] =
            clamp_need(a->need[HAMLET_NEED_AGGRESSION] + 1);
    } else {
        a->need[HAMLET_NEED_SAFETY] =
            clamp_need(a->need[HAMLET_NEED_SAFETY] - 5);
        a->need[HAMLET_NEED_AGGRESSION] =
            clamp_need(a->need[HAMLET_NEED_AGGRESSION] - 1);
    }
}

static void needs_scene(world *w, int sx, int sy)
{
    int ids[MAX_ACTORS], n, i;

    gather_ids(w, sx, sy, ids, &n);
    for (i = 0; i < n; i++) {
        actor *a = find_actor(w, ids[i]);
        if (a != NULL)
            tick_needs(w, a);
    }
}

static void ai_move(world *w, actor *a)
{
    scene *s;
    actor *e;
    int sc[ACT_N], act, best, i, adj, fx = 0, fy = 0, dx, dy, dir;
    const scene *view;

    if (w->player == a->id) {
        /* For a reader only: the player's turn is not this mind's. */
        a->last_act = HAMLET_CHOSE_NONE;
        a->last_block = HAMLET_BLOCK_NONE;
        return;
    }
    s = find_scene_mut(w, a->sx, a->sy);
    if (s == NULL)
        return;
    e = nearest_enemy(w, a);
    adj = (e != NULL && adjacent(a, e));
    view = s;

    sc[ACT_FLEE] = 0;
    if ((a->actions & HAMLET_ACT_FLEE) && e != NULL && a->hp <= 3)
        sc[ACT_FLEE] = 90 + (w->tune.hp_start - a->hp) * 10;
    else if ((a->actions & HAMLET_ACT_FLEE) && e != NULL &&
             a->need[HAMLET_NEED_SAFETY] >= 50 &&
             a->hp < w->tune.hp_start)
        sc[ACT_FLEE] = a->need[HAMLET_NEED_SAFETY];

    sc[ACT_EAT] = 0;
    if ((a->actions & HAMLET_ACT_EAT) &&
        (a->need_mask & (1u << HAMLET_NEED_HUNGER)) &&
        a->need[HAMLET_NEED_HUNGER] >= 25 &&
        nearest_food(w, a, &fx, &fy))
        sc[ACT_EAT] = a->need[HAMLET_NEED_HUNGER] + 5;

    sc[ACT_SLEEP] = 0;
    if ((a->actions & HAMLET_ACT_SLEEP) &&
        (a->need_mask & (1u << HAMLET_NEED_REST)) &&
        a->need[HAMLET_NEED_REST] >= 40 && !adj)
        sc[ACT_SLEEP] = a->need[HAMLET_NEED_REST];

    sc[ACT_FIGHT] = 0;
    if (e != NULL && a->hp > 3 &&
        (a->actions & HAMLET_ACT_FIGHT) &&
        a->need[HAMLET_NEED_AGGRESSION] >= w->tune.agg_fight)
        sc[ACT_FIGHT] = a->need[HAMLET_NEED_AGGRESSION] + (adj ? 15 : 0);

    sc[ACT_WANDER] = 20;

    act = ACT_FLEE;
    best = sc[ACT_FLEE];
    for (i = 1; i < ACT_N; i++) {
        if (sc[i] > best) {
            best = sc[i];
            act = i;
        }
    }
    /* For a reader only: the choice, and nothing in its way yet. */
    a->last_act = HAMLET_CHOSE_FLEE + act;
    a->last_block = HAMLET_BLOCK_NONE;

    if (act == ACT_FLEE && e != NULL) {
        step_away(w, a, e);
        add_log(w, HAMLET_VERB_FLEE, a, NULL);
        return;
    }
    if (act == ACT_EAT) {
        if (view->tile[a->y][a->x] == view->tile[fy][fx] &&
            a->x == fx && a->y == fy) {
            a->need[HAMLET_NEED_HUNGER] =
                clamp_need(a->need[HAMLET_NEED_HUNGER] - 40);
            add_log(w, HAMLET_VERB_EAT, a, NULL);
            return;
        }
        step_toward(w, a, fx, fy);
        if (is_food_glyph(s->tile[a->y][a->x])) {
            a->need[HAMLET_NEED_HUNGER] =
                clamp_need(a->need[HAMLET_NEED_HUNGER] - 40);
            add_log(w, HAMLET_VERB_EAT, a, NULL);
        }
        return;
    }
    if (act == ACT_SLEEP) {
        a->need[HAMLET_NEED_REST] =
            clamp_need(a->need[HAMLET_NEED_REST] - 30);
        add_log(w, HAMLET_VERB_SLEEP, a, NULL);
        return;
    }
    if (act == ACT_FIGHT && e != NULL) {
        if (!adj)
            step_toward(w, a, e->x, e->y);
        return;
    }
    if (e != NULL && adj) {
        step_away(w, a, e);
        return;
    }
#ifdef HAMLET_ROLL_TEST_EXTRA
    /* The sheet's independence law builds the world with this
     * defined: one more draw in the wander path, thrown away. No
     * other build defines it. */
    (void)roll(w, w->tick, (uint32_t)a->id, HAMLET_WHY_TEST, 4u);
#endif
    dir = (int)roll(w, w->tick, (uint32_t)a->id, HAMLET_WHY_WANDER_DIR, 4u);
    if (dir_delta(dir, &dx, &dy))
        (void)try_step(w, a, dx, dy, 0);
}

static int will_fight(const world *w, const actor *a, const actor *b)
{
    if (a->need[HAMLET_NEED_AGGRESSION] >= w->tune.agg_fight ||
        b->need[HAMLET_NEED_AGGRESSION] >= w->tune.agg_fight)
        return 1;
    if (a->hp < w->tune.hp_start || b->hp < w->tune.hp_start)
        return 1;
    return 0;
}

static void grow_scene(world *w, int sx, int sy)
{
    int ids[MAX_ACTORS], n, i;

    gather_ids(w, sx, sy, ids, &n);
    for (i = 0; i < n; i++) {
        actor *a = find_actor(w, ids[i]);
        int new_str;
        if (a == NULL)
            continue;
        a->age++;
        new_str = w->tune.str_start + a->age / w->tune.grow_every;
        if (new_str != a->str) {
            a->str = new_str;
            add_log(w, HAMLET_VERB_GROW, a, NULL);
        }
    }
}

static void fight_scene(world *w, int sx, int sy)
{
    int ids[MAX_ACTORS], dmg[MAX_ACTORS], n, i, j;

    gather_ids(w, sx, sy, ids, &n);
    for (i = 0; i < n; i++)
        dmg[i] = 0;
    for (i = 0; i < n; i++) {
        actor *a = find_actor(w, ids[i]);
        for (j = i + 1; j < n; j++) {
            actor *b = find_actor(w, ids[j]);
            if (a == NULL || b == NULL)
                continue;
            if (!adjacent(a, b) || !hostile(a, b))
                continue;
            if (!will_fight(w, a, b))
                continue;
            dmg[i] += b->str;
            dmg[j] += a->str;
            add_log(w, HAMLET_VERB_FIGHT, a, b);
        }
    }
    for (i = 0; i < n; i++) {
        actor *a = find_actor(w, ids[i]);
        if (a == NULL)
            continue;
        a->hp -= dmg[i];
        if (a->hp <= 0) {
            add_log(w, HAMLET_VERB_DIE, a, NULL);
            if (w->player == a->id)
                w->player = 0;
            a->alive = 0;
        }
    }
}

static int scene_actor_count(const world *w, int sx, int sy)
{
    int i, n = 0;

    for (i = 0; i < MAX_ACTORS; i++) {
        const actor *a = &w->actors[i];
        if (a->alive && a->sx == sx && a->sy == sy)
            n++;
    }
    return n;
}

static void spawn_scene(world *w, scene *s)
{
    int x, y, nempty, pick, faction;
    uint32_t who = hamlet_roll_scene_key(s->sx, s->sy);
    actor *a;

    if (s->sx != 0 || s->sy != 0)
        return;
    if (roll(w, w->tick, who, HAMLET_WHY_SPAWN_GATE,
             (uint32_t)w->tune.spawn_mod) != 0)
        return;
    if (scene_actor_count(w, s->sx, s->sy) >= w->tune.village_cap)
        return;
    nempty = 0;
    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            if (!walkable(s, x, y) || is_corridor(x, y))
                continue;
            if (actor_at(w, s->sx, s->sy, x, y) != NULL)
                continue;
            nempty++;
        }
    }
    if (nempty == 0)
        return;
    pick = (int)roll(w, w->tick, who, HAMLET_WHY_SPAWN_PICK, (uint32_t)nempty);
    faction = (int)roll(w, w->tick, who, HAMLET_WHY_SPAWN_FACTION, 2u);
    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            if (!walkable(s, x, y) || is_corridor(x, y))
                continue;
            if (actor_at(w, s->sx, s->sy, x, y) != NULL)
                continue;
            if (pick-- > 0)
                continue;
            a = alloc_actor(w);
            if (a == NULL)
                return;
            if (place_actor(w, a, faction, s->sx, s->sy, x, y) != 0)
                return;
            add_log(w, HAMLET_VERB_SPAWN, a, NULL);
            return;
        }
    }
}

/* One tick. A stopped world does not tick, and a tick that stops the
 * world leaves the scenes it has not reached yet alone. */
static void world_tick(world *w)
{
    int i, k, n = 0;
    int sx[MAX_SCENES], sy[MAX_SCENES];

    if (error_code(w) != 0)
        return;
    w->tick++;
    for (i = 0; i < MAX_SCENES; i++) {
        if (w->scenes[i].used) {
            sx[n] = w->scenes[i].sx;
            sy[n] = w->scenes[i].sy;
            n++;
        }
    }
    sort_xy(sx, sy, n);
    for (i = 0; i < n; i++) {
        scene *s = find_scene_mut(w, sx[i], sy[i]);
        int ids[MAX_ACTORS], na;
        if (s == NULL)
            continue;
        grow_scene(w, sx[i], sy[i]);
        needs_scene(w, sx[i], sy[i]);
        gather_ids(w, sx[i], sy[i], ids, &na);
        for (k = 0; k < na; k++) {
            actor *a = find_actor(w, ids[k]);
            if (a != NULL)
                ai_move(w, a);
        }
        fight_scene(w, sx[i], sy[i]);
        spawn_scene(w, s);
        if (w->err != 0)
            return;
    }
}

/* --------------------------------------------------------------------------- */

static void cmd_create(world *w)
{
    scene *s;
    actor *a;
    int x, y, px, py, found;

    s = find_scene_mut(w, w->view_sx, w->view_sy);
    if (s == NULL) {
        refuse("no current scene");
        return;
    }
    a = alloc_actor(w);
    if (a == NULL) {
        refuse("out of actors");
        return;
    }
    found = 0;
    px = CX;
    py = CY;
    if (walkable(s, CX, CY) && actor_at(w, s->sx, s->sy, CX, CY) == NULL) {
        found = 1;
    } else {
        for (y = 0; y < H && !found; y++) {
            for (x = 0; x < W; x++) {
                if (walkable(s, x, y) &&
                    actor_at(w, s->sx, s->sy, x, y) == NULL) {
                    px = x;
                    py = y;
                    found = 1;
                    break;
                }
            }
        }
    }
    if (!found) {
        a->alive = 0;
        refuse("no space to create");
        return;
    }
    if (place_actor(w, a, 0, s->sx, s->sy, px, py) != 0)
        return;
    a->traits |= HAMLET_TRAIT_AWAKE;
    w->player = a->id;
    add_log(w, HAMLET_VERB_CREATE, a, NULL);
}

static void cmd_possess(world *w, int id)
{
    actor *a;
    scene *s;
    char buf[32];
    int n;

    a = find_actor(w, id);
    if (a == NULL) {
        n = snprintf(buf, sizeof buf, "%d", id);
        if (n < 0 || (size_t)n >= sizeof buf) {
            refuse("no such character");
            return;
        }
        refuse_val("no such character", buf);
        return;
    }
    w->player = a->id;
    a->traits |= HAMLET_TRAIT_POSSESSED;
    w->view_sx = a->sx;
    w->view_sy = a->sy;
    s = find_scene_mut(w, a->sx, a->sy);
    if (s != NULL) {
        w->visit_seq++;
        s->last_visit = w->visit_seq;
    }
}

static void cmd_move(world *w, int dir)
{
    actor *a;
    int dx, dy;

    if (w->player == 0) {
        refuse("not possessing");
        return;
    }
    a = find_actor(w, w->player);
    if (a == NULL) {
        refuse("not possessing");
        return;
    }
    if (!dir_delta(dir, &dx, &dy)) {
        refuse("bad direction");
        return;
    }
    (void)try_step(w, a, dx, dy, 1);
    w->view_sx = a->sx;
    w->view_sy = a->sy;
    world_tick(w);
}

/* --------------------------------------------------------------------------- */

static void dump_world(const world *w, FILE *out)
{
    const scene *s;
    const actor *a;
    int i, n, x, y;
    int ids[MAX_ACTORS];
    int xs[MAX_SCENES], ys[MAX_SCENES];
    int code;
    char row[W + 1];

    fprintf(out, "seed %d\n", w->seed);
    fprintf(out, "tick %lld\n", w->tick);
    fprintf(out, "view %d %d\n", w->view_sx, w->view_sy);
    fprintf(out, "player %d\n", w->player);

    n = 0;
    for (i = 0; i < MAX_SCENES; i++) {
        if (w->scenes[i].used) {
            xs[n] = w->scenes[i].sx;
            ys[n] = w->scenes[i].sy;
            n++;
        }
    }
    sort_xy(xs, ys, n);
    fprintf(out, "live %d", n);
    for (i = 0; i < n; i++)
        fprintf(out, " %d,%d", xs[i], ys[i]);
    fprintf(out, "\n");

    /* A stopped world still dumps what it holds, and says why it
     * stopped. A view scene that is not loaded has no map rows. */
    code = error_code(w);
    if (code != 0)
        fprintf(out, "error %s\n", error_text(code));

    fprintf(out, "map\n");
    s = find_scene(w, w->view_sx, w->view_sy);
    for (y = 0; s != NULL && y < H; y++) {
        for (x = 0; x < W; x++) {
            a = actor_at_c(w, s->sx, s->sy, x, y);
            if (a != NULL && a->id == w->player)
                row[x] = '@';
            else if (a != NULL) {
                row[x] = actor_glyph(a);
            } else {
                row[x] = s->tile[y][x];
            }
        }
        row[W] = '\0';
        fprintf(out, "%s\n", row);
    }

    fprintf(out, "chars\n");
    n = 0;
    for (i = 0; i < MAX_ACTORS; i++) {
        if (w->actors[i].alive)
            ids[n++] = w->actors[i].id;
    }
    sort_ints(ids, n);
    for (i = 0; i < n; i++) {
        a = find_actor_c(w, ids[i]);
        if (a == NULL)
            continue;
        fprintf(out, "%d %d %lld %d %d %d %d %d %d\n",
                a->id, a->faction, a->age, a->str, a->hp,
                a->x, a->y, a->sx, a->sy);
    }

    fprintf(out, "log\n");
    if (w->nlog_all > (long long)w->nlog)
        fprintf(out, "log truncated %lld\n",
                w->nlog_all - (long long)w->nlog);
    for (i = 0; i < w->nlog; i++)
        fprintf(out, "%s\n", log_at(w, i)->raw);
}

/* Padding and command separators are space and tab only. CR is a
 * line ending and is stripped by read_line. */
static int is_pad(unsigned char c)
{
    return c == ' ' || c == '\t';
}

static char *trim(char *s)
{
    char *e;

    while (*s != '\0' && is_pad((unsigned char)*s))
        s++;
    if (*s == '\0')
        return s;
    e = s + strlen(s);
    e--;
    while (e > s && is_pad((unsigned char)*e))
        *e-- = '\0';
    return s;
}

static void split_cmd(char *s, char **word, char **rest)
{
    *word = s;
    while (*s != '\0' && !is_pad((unsigned char)*s))
        s++;
    if (*s == '\0') {
        *rest = s;
        return;
    }
    *s++ = '\0';
    while (*s != '\0' && is_pad((unsigned char)*s))
        s++;
    *rest = s;
}

static int parse_dir(const char *wrd)
{
    if (eq(wrd, "n") || eq(wrd, "north"))
        return 0;
    if (eq(wrd, "s") || eq(wrd, "south"))
        return 1;
    if (eq(wrd, "e") || eq(wrd, "east"))
        return 2;
    if (eq(wrd, "w") || eq(wrd, "west"))
        return 3;
    return -1;
}

/* Returns 1 to keep looping, 0 to stop (quit). A stopped world still
 * reads and checks commands, but only look and quit do anything
 * (tick is left to world_tick, which does not run). frame != 0 is a
 * command of the input queue: look and quit are refused there, and a
 * tick may ask for FRAME_TICKS_MAX at most. */
static int do_command(world *w, char *line, int frame)
{
    char *word, *rest, *tok, *extra;
    int d, i, stopped;

    line = trim(line);
    if (line[0] == '\0')
        return 1;
    stopped = error_code(w) != 0;
    split_cmd(line, &word, &rest);
    d = parse_dir(word);
    if (d >= 0) {
        if (rest[0] != '\0') {
            refuse_val("unexpected operand", rest);
            return 1;
        }
        if (!stopped)
            cmd_move(w, d);
        return 1;
    }
    if (eq(word, "look")) {
        if (rest[0] != '\0') {
            refuse_val("unexpected operand", rest);
            return 1;
        }
        if (frame) {
            refuse("look ignored in a frame");
            return 1;
        }
        dump_world(w, stdout);
        return 1;
    }
    if (eq(word, "quit")) {
        if (rest[0] != '\0') {
            refuse_val("unexpected operand", rest);
            return 1;
        }
        if (frame) {
            refuse("quit ignored in a frame");
            return 1;
        }
        return 0;
    }
    if (eq(word, "create")) {
        if (rest[0] != '\0') {
            refuse_val("unexpected operand", rest);
            return 1;
        }
        if (!stopped)
            cmd_create(w);
        return 1;
    }
    if (eq(word, "possess")) {
        long long id;

        if (rest[0] == '\0') {
            refuse("missing character id");
            return 1;
        }
        split_cmd(rest, &tok, &extra);
        if (extra[0] != '\0') {
            refuse_val("unexpected operand", extra);
            return 1;
        }
        if (!parse_u(tok, (long long)INT_MAX, &id, 1))
            return 1;
        if (!stopped)
            cmd_possess(w, (int)id);
        return 1;
    }
    if (eq(word, "tick")) {
        long long nt;

        if (rest[0] == '\0')
            nt = 1;
        else {
            split_cmd(rest, &tok, &extra);
            if (extra[0] != '\0') {
                refuse_val("unexpected operand", extra);
                return 1;
            }
            if (!parse_u(tok, (long long)(frame ? FRAME_TICKS_MAX : TICKS_MAX),
                         &nt, 1))
                return 1;
        }
        for (i = 0; i < nt; i++)
            world_tick(w);
        return 1;
    }
    refuse_val("unknown command", word);
    return 1;
}

/* --------------------------------------------------------------------------- */
/* The input queue.                                                             */
/* --------------------------------------------------------------------------- */

/* The command in the n bytes at s: what is left when the spaces and
 * tabs around it are dropped. Returns its length and sets *text, or
 * returns 0 for one the queue does not take: empty, the idle mark
 * ".", too long for a line, or holding the frame separator or a byte
 * that a one-line text record could not carry. */
static size_t cmd_span(const char *s, size_t n, const char **text)
{
    size_t i;

    while (n > 0 && is_pad((unsigned char)s[0])) {
        s++;
        n--;
    }
    while (n > 0 && is_pad((unsigned char)s[n - 1]))
        n--;
    if (n == 0 || n > LINE_CAP - 1 || (n == 1 && s[0] == '.'))
        return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];

        if (c < 0x20 || c > 0x7e || c == ';')
            return 0;
    }
    *text = s;
    return n;
}

/* Put a checked command in the next slot. A slot that is not waiting
 * is all zeros, so the copy is already terminated. */
static void queue_push(world *w, const char *text, size_t n)
{
    memcpy(w->in_q[w->in_n], text, n);
    w->in_n++;
}

/* Empty the queue and zero the slots that were waiting. */
static void queue_clear(world *w)
{
    memset(w->in_q, 0, (size_t)w->in_n * sizeof w->in_q[0]);
    w->in_n = 0;
}

/* Write the frame's text from the queue: the commands joined by ';',
 * or "." for none. INPUT_QMAX commands of LINE_CAP - 1 bytes and
 * their separators come to FRAME_CAP - 1 bytes, so it always fits.
 * The old text is zeroed first; the bytes after it already are. */
static void frame_record(world *w)
{
    char *out = w->in_frame;
    size_t n;
    int i;

    memset(out, 0, strlen(out));
    if (w->in_n == 0) {
        out[0] = '.';
        return;
    }
    for (i = 0; i < w->in_n; i++) {
        if (i > 0)
            *out++ = ';';
        n = strlen(w->in_q[i]);
        memcpy(out, w->in_q[i], n);
        out += n;
    }
}

/* 1 if a frame's text names no command: nothing but padding, or the
 * idle mark with padding around it. */
static int frame_is_idle(const char *s)
{
    while (is_pad((unsigned char)*s))
        s++;
    if (*s == '.')
        s++;
    while (is_pad((unsigned char)*s))
        s++;
    return *s == '\0';
}

static int input_queue(world *w, const char *cmd)
{
    const char *text;
    size_t n;

    if (w == NULL || cmd == NULL)
        return -1;
    n = cmd_span(cmd, strlen(cmd), &text);
    if (n == 0)
        return -1;
    if (w->in_n >= INPUT_QMAX) {
        w->in_dropped++;
        return -1;
    }
    queue_push(w, text, n);
    return 0;
}

/* One frame: record it, apply it, and see that the clock moved. A
 * stopped world applies nothing, so its commands are dropped unread,
 * as is the rest of a frame once one of its commands stops the world;
 * world_tick does nothing then, and the frame comes to 0 ticks. */
static int input_tick(world *w)
{
    char line[LINE_CAP];
    long long t0, refused;
    int i, n;

    if (w == NULL)
        return -1;
    frame_record(w);
    n = w->in_n;
    w->in_refused = 0;
    t0 = w->tick;
    for (i = 0; i < n && error_code(w) == 0; i++) {
        memcpy(line, w->in_q[i], sizeof line);
        refused = g_refused;
        (void)do_command(w, line, 1);
        if (g_refused != refused)
            w->in_refused++;
    }
    queue_clear(w);
    if (w->tick == t0)
        world_tick(w);
    return (int)(w->tick - t0);
}

/* One frame from its text. The line is taken a command at a time; if
 * one cannot be queued, what was queued before it is taken back, and
 * since the queue was empty to begin with the world is as it was. */
static int input_replay_frame(world *w, const char *line)
{
    const char *seg, *end, *text;
    size_t n;

    if (w == NULL || line == NULL || w->in_n != 0)
        return -1;
    if (strlen(line) > FRAME_CAP - 1)
        return -1;
    if (frame_is_idle(line))
        return input_tick(w);
    for (seg = line; seg != NULL; seg = end != NULL ? end + 1 : NULL) {
        end = strchr(seg, ';');
        n = cmd_span(seg, end != NULL ? (size_t)(end - seg) : strlen(seg),
                     &text);
        if (n == 0 || w->in_n >= INPUT_QMAX) {
            queue_clear(w);
            return -1;
        }
        queue_push(w, text, n);
    }
    return input_tick(w);
}


/* --------------------------------------------------------------------------- */
/* Public wrappers (display and the batch CLI).                                 */
/* --------------------------------------------------------------------------- */

int hamlet_eq(const char *a, const char *b)
{
    return eq(a, b);
}

int hamlet_parse_u(const char *s, long long max, long long *out, int cmd)
{
    return parse_u(s, max, out, cmd);
}

int hamlet_refused(void)
{
    return g_refused != 0;
}

int hamlet_world_init(hamlet_world *w, int seed)
{
    return world_init(w, seed);
}

int hamlet_world_init_tuned(hamlet_world *w, int seed, const hamlet_tuning *t)
{
    return world_init_tuned(w, seed, t);
}

void hamlet_tuning_default(hamlet_tuning *t)
{
    tuning_default(t);
}

const char *hamlet_tuning_name(int i)
{
    if (i < 0 || i >= HAMLET_NTUNE)
        return NULL;
    return TUNE[i].name;
}

int hamlet_tuning_find(const char *name)
{
    int i;

    for (i = 0; i < HAMLET_NTUNE; i++) {
        if (name != NULL && strcmp(name, TUNE[i].name) == 0)
            return i;
    }
    return -1;
}

int hamlet_tuning_get(const hamlet_tuning *t, int i)
{
    if (t == NULL || i < 0 || i >= HAMLET_NTUNE)
        return 0;
    return tune_get(t, i);
}

int hamlet_tuning_range(int i, int *lo, int *hi)
{
    if (i < 0 || i >= HAMLET_NTUNE)
        return -1;
    if (lo != NULL)
        *lo = TUNE[i].lo;
    if (hi != NULL)
        *hi = TUNE[i].hi;
    return 0;
}

int hamlet_tuning_set(hamlet_tuning *t, int i, long long value)
{
    if (t == NULL || i < 0 || i >= HAMLET_NTUNE ||
        value < TUNE[i].lo || value > TUNE[i].hi)
        return -1;
    *tune_slot(t, i) = (int)value;
    return 0;
}

int hamlet_tuning_check(const hamlet_tuning *t)
{
    return tuning_check(t);
}

const char *hamlet_choice_name(int chose)
{
    static const char *const names[HAMLET_NCHOSE] = {
        "none", "flee", "eat", "sleep", "fight", "wander"
    };

    if (chose < 0 || chose >= HAMLET_NCHOSE)
        return "?";
    return names[chose];
}

const char *hamlet_block_name(int block)
{
    static const char *const names[HAMLET_NBLOCK] = {
        "none", "wall", "corridor", "creature", "edge"
    };

    if (block < 0 || block >= HAMLET_NBLOCK)
        return "?";
    return names[block];
}

void hamlet_world_tick(hamlet_world *w)
{
    world_tick(w);
}

void hamlet_world_dump(const hamlet_world *w, FILE *out)
{
    dump_world(w, out);
}

int hamlet_world_command(hamlet_world *w, char *line)
{
    return do_command(w, line, 0);
}

int hamlet_input(hamlet_world *w, const char *cmd)
{
    return input_queue(w, cmd);
}

int hamlet_input_queued(const hamlet_world *w)
{
    return w != NULL ? w->in_n : 0;
}

long long hamlet_input_dropped(const hamlet_world *w)
{
    return w != NULL ? w->in_dropped : 0;
}

void hamlet_input_clear(hamlet_world *w)
{
    if (w != NULL)
        queue_clear(w);
}

int hamlet_input_tick(hamlet_world *w)
{
    return input_tick(w);
}

int hamlet_input_refused(const hamlet_world *w)
{
    return w != NULL ? w->in_refused : 0;
}

const char *hamlet_input_last_frame(const hamlet_world *w)
{
    return w != NULL ? w->in_frame : "";
}

int hamlet_input_replay_frame(hamlet_world *w, const char *line)
{
    return input_replay_frame(w, line);
}

int hamlet_world_error(const hamlet_world *w, const char **why)
{
    int code = error_code(w);

    if (why != NULL)
        *why = error_text(code);
    return code;
}

int hamlet_village_alive(const hamlet_world *w)
{
    int i;

    for (i = 0; i < MAX_ACTORS; i++) {
        const actor *a = &w->actors[i];
        if (a->alive && a->sx == 0 && a->sy == 0)
            return 1;
    }
    return 0;
}

const hamlet_scene *hamlet_find_scene(const hamlet_world *w, int sx, int sy)
{
    return find_scene(w, sx, sy);
}

const hamlet_actor *hamlet_actor_at(const hamlet_world *w,
                                   int sx, int sy, int x, int y)
{
    return actor_at_c(w, sx, sy, x, y);
}

int hamlet_log_len(const hamlet_world *w)
{
    return w->nlog;
}

const char *hamlet_log_entry(const hamlet_world *w, int i)
{
    const hamlet_log_event *e = log_at(w, i);

    return e != NULL ? e->raw : NULL;
}

int hamlet_log_event_at(const hamlet_world *w, int i, hamlet_log_event *out)
{
    const hamlet_log_event *e = log_at(w, i);

    if (e == NULL || out == NULL)
        return -1;
    *out = *e;
    return 0;
}

long long hamlet_log_seq_first(const hamlet_world *w)
{
    return w->nlog_all - (long long)w->nlog;
}

const char *hamlet_log_verb_name(int verb)
{
    if (verb < 0 || verb >= HAMLET_NVERB)
        return "?";
    return VERBS[verb].name;
}

void hamlet_world_space_village(hamlet_world *w)
{
    const scene *s = find_scene(w, 0, 0);
    actor *a = NULL, *b = NULL;
    int i, x0, y0, x1, y1, d, best = -1;
    int ax = 0, ay = 0, bx = 0, by = 0;

    if (s == NULL)
        return;
    for (i = 0; i < MAX_ACTORS; i++) {
        actor *p = &w->actors[i];
        if (!p->alive || p->sx != 0 || p->sy != 0)
            continue;
        if (a == NULL || p->id < a->id) {
            b = a;
            a = p;
        } else if (b == NULL || p->id < b->id) {
            b = p;
        }
    }
    if (a == NULL || b == NULL)
        return;
    for (y0 = 0; y0 < H; y0++) {
        for (x0 = 0; x0 < W; x0++) {
            if (!walkable(s, x0, y0))
                continue;
            for (y1 = 0; y1 < H; y1++) {
                for (x1 = 0; x1 < W; x1++) {
                    if ((x1 == x0 && y1 == y0) || !walkable(s, x1, y1))
                        continue;
                    d = (x0 > x1 ? x0 - x1 : x1 - x0) +
                        (y0 > y1 ? y0 - y1 : y1 - y0);
                    if (d > best) {
                        best = d;
                        ax = x0;
                        ay = y0;
                        bx = x1;
                        by = y1;
                    }
                }
            }
        }
    }
    if (best > 0) {
        a->x = ax;
        a->y = ay;
        b->x = bx;
        b->y = by;
    }
}
