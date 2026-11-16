/*
 * test/roll_world.c -- request 06: the world's draws, seen from
 * outside. Compiled by test.sh; not part of the hamlet binary.
 *
 * The world is linked here against a hamlet_roll that writes every
 * draw down and then asks the real one, which is taken in below under
 * another name. Nothing in the library knows: the laws see each draw
 * the world makes, with its name, its n and its answer.
 *
 * Modes, one law each:
 *   recompute  criterion 4. For seeds 1..20 over 2,000 ticks, a tick
 *              at a time, every spawn the log holds is worked out
 *              again from the roll alone: the gate, the faction, and
 *              the tile by the pick among the free tiles; and where
 *              the gate opened and nothing spawned, the village was
 *              full. In the same runs every creature that drew a
 *              wander step took the step the roll names, or was
 *              refused it. Then each step of a lone wanderer on a
 *              board made by hand.
 *   terrain    every tile of the village and of the scenes around it,
 *              north and west too, worked out again from the two
 *              terrain whys; neighbours differ; a scene the world let
 *              go and made again is the scene it was.
 *   names      a draw's name is (seed, tick, who, why), and no name
 *              is drawn twice, but by a scene made again. Every draw
 *              is one of the six kinds, with the n its rule has
 *              always had; every tick draws its gate; a full plate
 *              ticks with no pick and no error.
 */

/* The real roll, under another name. */
#define hamlet_roll hamlet_roll_real
#include "hamlet_roll.c"
#undef hamlet_roll

/* Local Headers */
#include "cage.h"
#include "hamlet_defs.h"
#include "hamlet_world.h"

/* Standard Headers */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W   HAMLET_W
#define H   HAMLET_H
#define CX  HAMLET_CX
#define CY  HAMLET_CY

enum {
    SETUP_FAILED = 90,
    BAD_MODE = 91,
    SEEDS = 20,
    TICKS = 2000,
    DRAWS_MAX = 100000,
    INTERIOR = (W - 3) * (H - 3)    /* tiles off the edge and the cross */
};

typedef struct {
    uint32_t seed;
    int64_t tick;
    uint32_t who;
    uint32_t why;
    uint32_t n;
    uint32_t got;
} draw;

static draw g_draws[DRAWS_MAX];
static size_t g_ndraws;
static int g_overflow;

/* The roll the world is linked to. */
uint32_t hamlet_roll(uint32_t seed, int64_t tick, uint32_t who,
                     uint32_t why, uint32_t n);

uint32_t hamlet_roll(uint32_t seed, int64_t tick, uint32_t who,
                     uint32_t why, uint32_t n)
{
    uint32_t got = hamlet_roll_real(seed, tick, who, why, n);

    if (g_ndraws < DRAWS_MAX) {
        draw *d = &g_draws[g_ndraws++];

        d->seed = seed;
        d->tick = tick;
        d->who = who;
        d->why = why;
        d->n = n;
        d->got = got;
    } else {
        g_overflow = 1;
    }
    return got;
}

static int fail(int code, const char *what)
{
    fprintf(stderr, "roll_world: %s\n", what);
    return code;
}

/* --------------------------------------------------------------------------- */

static const hamlet_scene *scene_of(const hamlet_world *w, int sx, int sy)
{
    int i;

    for (i = 0; i < HAMLET_MAX_SCENES; i++) {
        if (w->scenes[i].used && w->scenes[i].sx == sx &&
            w->scenes[i].sy == sy)
            return &w->scenes[i];
    }
    return NULL;
}

/* The same scene, to be changed. */
static hamlet_scene *scene_at(hamlet_world *w, int sx, int sy)
{
    int i;

    for (i = 0; i < HAMLET_MAX_SCENES; i++) {
        if (w->scenes[i].used && w->scenes[i].sx == sx &&
            w->scenes[i].sy == sy)
            return &w->scenes[i];
    }
    return NULL;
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

static int walkable(const hamlet_scene *s, int x, int y)
{
    const hamlet_tile *t = hamlet_defs_tile_by_glyph(s->tile[y][x]);

    return t != NULL && t->walkable;
}

static const hamlet_actor *actor_on(const hamlet_world *w, int sx, int sy,
                                    int x, int y)
{
    int i;

    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        const hamlet_actor *a = &w->actors[i];

        if (a->alive && a->sx == sx && a->sy == sy && a->x == x && a->y == y)
            return a;
    }
    return NULL;
}

static int living_in(const hamlet_world *w, int sx, int sy)
{
    int i, n = 0;

    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        const hamlet_actor *a = &w->actors[i];

        n += a->alive && a->sx == sx && a->sy == sy;
    }
    return n;
}

static char brush_glyph(void)
{
    const hamlet_tile *t = hamlet_defs_tile(hamlet_defs_tile_id("brush"));

    return t != NULL ? t->glyph : '\0';
}

/* What the rules make of one tile, from the roll alone: a wall on the
 * edge but for the four doors; floor on the cross; elsewhere a wall
 * one time in seven, and brush on one floor tile in five. The two
 * founders' tiles of the village are cleared for them. */
static char tile_by_roll(uint32_t seed, int sx, int sy, int x, int y,
                         char brush)
{
    uint32_t key = hamlet_roll_tile_key(sx, sy, y * W + x);
    char t;

    if (x == 0 || y == 0 || x == W - 1 || y == H - 1)
        return is_door(x, y) ? '.' : '#';
    if (is_corridor(x, y))
        return '.';
    if (sx == 0 && sy == 0 && y == 3 && (x == 2 || x == 4))
        return '.';
    t = hamlet_roll_real(seed, 0, key, HAMLET_WHY_TERRAIN_WALL, 7) == 0 ?
        '#' : '.';
    if (t == '.' && brush != '\0' &&
        hamlet_roll_real(seed, 0, key, HAMLET_WHY_TERRAIN_BRUSH, 5) == 0)
        t = brush;
    return t;
}

static int scene_by_roll(const hamlet_world *w, int sx, int sy)
{
    const hamlet_scene *s = scene_of(w, sx, sy);
    char brush = brush_glyph();
    int x, y;

    if (s == NULL || brush == '\0')
        return 0;
    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            if (s->tile[y][x] !=
                tile_by_roll((uint32_t)w->seed, sx, sy, x, y, brush))
                return 0;
        }
    }
    return 1;
}

/* --------------------------------------------------------------------------- */

/* The spawns of one tick, from the log: the number of them, and the
 * last. next_seq is the reader's place. */
static int spawns_of_tick(const hamlet_world *w, long long *next_seq,
                          hamlet_log_event *out)
{
    hamlet_log_event e;
    long long first = hamlet_log_seq_first(w);
    int len = hamlet_log_len(w), i, n = 0;

    if (first > *next_seq)
        return -1;                      /* the ring let some go unread */
    for (i = (int)(*next_seq - first); i < len; i++) {
        if (hamlet_log_event_at(w, i, &e) != 0)
            return -1;
        if (e.verb == HAMLET_VERB_SPAWN) {
            *out = e;
            n++;
        }
    }
    *next_seq = first + len;
    return n;
}

/* The tiles a newborn could have been put on, in row order, as they
 * stood when the pick was made: the free ones now, and its own. */
static int candidates(const hamlet_world *w, const hamlet_log_event *born,
                      int xs[], int ys[])
{
    const hamlet_scene *s = scene_of(w, 0, 0);
    int x, y, n = 0;

    if (s == NULL)
        return 0;
    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            const hamlet_actor *a;

            if (!walkable(s, x, y) || is_corridor(x, y))
                continue;
            a = actor_on(w, 0, 0, x, y);
            if (a != NULL && (born == NULL || a->id != born->subj))
                continue;
            xs[n] = x;
            ys[n] = y;
            n++;
        }
    }
    return n;
}

/* The steps of a wanderer: north, south, east, west. */
static const int WDX[4] = { 0, 0, 1, -1 };
static const int WDY[4] = { -1, 1, 0, 0 };

/* Every wander step drawn in the tick just played (the draws from
 * `at` on), against where its creature stood before (was) and stands
 * now: it took the step the roll names and nothing refused it, or it
 * stands where it stood and something did. A creature that died in
 * the tick's fights is passed over. */
static int wanders_by_roll(const hamlet_world *w, const hamlet_world *was,
                           size_t at, long *nwander)
{
    size_t i;
    int k;

    for (i = at; i < g_ndraws; i++) {
        const draw *d = &g_draws[i];
        const hamlet_actor *a = NULL, *b = NULL;

        if (d->why != HAMLET_WHY_WANDER_DIR)
            continue;
        for (k = 0; k < HAMLET_MAX_ACTORS; k++) {
            if (was->actors[k].alive && (uint32_t)was->actors[k].id == d->who)
                b = &was->actors[k];
            if (w->actors[k].alive && (uint32_t)w->actors[k].id == d->who)
                a = &w->actors[k];
        }
        if (b == NULL || d->n != 4 || d->got > 3 ||
            d->got != hamlet_roll_real((uint32_t)w->seed, w->tick, d->who,
                                       HAMLET_WHY_WANDER_DIR, 4))
            return fail(10, "a wander step was drawn for nobody, or is not "
                        "the roll's");
        if (a == NULL)
            continue;
        if (a->last_act != HAMLET_CHOSE_WANDER)
            return fail(10, "a creature drew a wander step and did not "
                        "choose to wander");
        if (a->last_block == HAMLET_BLOCK_NONE ?
            (a->x != b->x + WDX[d->got] || a->y != b->y + WDY[d->got]) :
            (a->x != b->x || a->y != b->y))
            return fail(11, "a creature that drew a wander step neither "
                        "took it nor was refused it");
        (*nwander)++;
    }
    return 0;
}

static int spawns_by_roll(int seed, long *nspawn, long *nfull, long *nwander)
{
    static hamlet_world w, was;
    static int xs[W * H], ys[W * H];
    const uint32_t key = hamlet_roll_scene_key(0, 0);
    hamlet_log_event born;
    long long next_seq = 0;
    size_t at;
    int t, n, k, gate, rc;
    uint32_t pick;

    if (hamlet_world_init(&w, seed) != 0)
        return fail(SETUP_FAILED, "a world did not begin");
    for (t = 1; t <= TICKS; t++) {
        was = w;
        g_ndraws = 0;
        at = g_ndraws;
        hamlet_world_tick(&w);
        if (w.tick != t || hamlet_world_error(&w, NULL) != 0)
            return fail(SETUP_FAILED, "the world did not tick");
        if ((rc = wanders_by_roll(&w, &was, at, nwander)) != 0)
            return rc;
        n = spawns_of_tick(&w, &next_seq, &born);
        if (n < 0 || n > 1)
            return fail(1, "a tick's spawns could not be read, or were two");
        gate = hamlet_roll_real((uint32_t)seed, t, key, HAMLET_WHY_SPAWN_GATE,
                                (uint32_t)w.tune.spawn_mod) == 0;
        if (n == 0) {
            /* The gate opened and nothing was born: the village was at
             * its cap, or had no tile free. */
            if (gate) {
                if (living_in(&w, 0, 0) < w.tune.village_cap &&
                    candidates(&w, NULL, xs, ys) > 0)
                    return fail(2, "the gate opened on a village with room, "
                                "and nothing spawned");
                (*nfull)++;
            }
            continue;
        }
        if (!gate || born.tick != t || born.sx != 0 || born.sy != 0)
            return fail(3, "a spawn came at a tick whose gate was shut");
        if ((int)hamlet_roll_real((uint32_t)seed, t, key,
                                  HAMLET_WHY_SPAWN_FACTION, 2) !=
            born.subj_faction)
            return fail(4, "a newborn's faction is not the roll's");
        k = candidates(&w, &born, xs, ys);
        if (k < 1)
            return fail(5, "a newborn has no tile it could have had");
        pick = hamlet_roll_real((uint32_t)seed, t, key, HAMLET_WHY_SPAWN_PICK,
                                (uint32_t)k);
        if (xs[pick] != born.x || ys[pick] != born.y)
            return fail(5, "a newborn's tile is not the roll's pick among "
                        "the free tiles");
        (*nspawn)++;
    }
    return 0;
}

/* A creature alone in a room of three tiles by three, with nothing to
 * eat and nobody born: whenever its mind chose to wander, it took the
 * step the roll names, or stood where a wall refused it. */
static int wander_by_roll(int seed)
{
    static hamlet_world w;
    hamlet_tuning tune;
    hamlet_scene *s;
    hamlet_actor *a;
    long wandered = 0, stood = 0;
    int went[4] = { 0, 0, 0, 0 };
    int t, x, y, dir, nx, ny;

    hamlet_tuning_default(&tune);
    tune.village_cap = 1;
    if (hamlet_world_init_tuned(&w, seed, &tune) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "the room was not made");
    s = scene_at(&w, 0, 0);
    cage_actor(&w, 2)->alive = 0;
    a = cage_actor(&w, 1);
    for (y = 1; y <= 3; y++) {
        for (x = 1; x <= 3; x++)
            s->tile[y][x] = '.';
    }
    for (t = 1; t <= 600; t++) {
        x = a->x;
        y = a->y;
        hamlet_world_tick(&w);
        if (!a->alive || a->id != 1)
            return fail(SETUP_FAILED, "the wanderer did not live");
        if (a->last_act != HAMLET_CHOSE_WANDER) {
            if (a->x != x || a->y != y)
                return fail(6, "a creature that did not wander moved");
            continue;
        }
        dir = (int)hamlet_roll_real((uint32_t)seed, t, (uint32_t)a->id,
                                    HAMLET_WHY_WANDER_DIR, 4);
        nx = x + WDX[dir];
        ny = y + WDY[dir];
        if (!walkable(s, nx, ny)) {
            nx = x;
            ny = y;
            stood++;
        } else {
            went[dir]++;
        }
        if (a->x != nx || a->y != ny)
            return fail(7, "a wanderer's step is not the roll's");
        wandered++;
    }
    /* Not an empty law: it wandered most of the time, each way, and
     * into walls. */
    if (wandered < 300 || stood < 20 || went[0] < 10 || went[1] < 10 ||
        went[2] < 10 || went[3] < 10)
        return fail(8, "the wanderer did not wander enough to say");
    return 0;
}

static int mode_recompute(void)
{
    long nspawn = 0, nfull = 0, nwander = 0;
    int seed, rc;

    if (hamlet_defs_load(NULL) != 0)
        return fail(SETUP_FAILED, "the tables did not load");
    for (seed = 1; seed <= SEEDS; seed++) {
        if ((rc = spawns_by_roll(seed, &nspawn, &nfull, &nwander)) != 0)
            return rc;
    }
    /* Not an empty law: hundreds of spawns were worked out again, the
     * gate opened on a full village often, and thousands of wander
     * steps were followed. */
    if (nspawn < 400 || nfull < 400 || nwander < 5000 || g_overflow)
        return fail(9, "too few spawns, open gates on a full village or "
                    "wander steps to say");
    for (seed = 1; seed <= 3; seed++) {
        if ((rc = wander_by_roll(seed)) != 0)
            return rc;
    }
    return 0;
}

/* --------------------------------------------------------------------------- */

/* The player's creature, or NULL. */
static const hamlet_actor *player_of(const hamlet_world *w)
{
    int i;

    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        if (w->actors[i].alive && w->actors[i].id == w->player)
            return &w->actors[i];
    }
    return NULL;
}

/* Step the player n times one way; 0 if it ends in scene sx, sy on
 * tile x, y. */
static int go(hamlet_world *w, const char *dir, int n, int sx, int sy,
              int x, int y)
{
    const hamlet_actor *p;
    char line[8];

    while (n-- > 0) {
        snprintf(line, sizeof line, "%s", dir);
        (void)hamlet_world_command(w, line);
    }
    p = player_of(w);
    if (p == NULL || p->sx != sx || p->sy != sy || p->x != x || p->y != y ||
        hamlet_world_error(w, NULL) != 0)
        return -1;
    return 0;
}

typedef struct {
    char tile[H][W];
} plate;

static int keep(const hamlet_world *w, int sx, int sy, plate *out)
{
    const hamlet_scene *s = scene_of(w, sx, sy);

    if (s == NULL)
        return -1;
    memcpy(out->tile, s->tile, sizeof out->tile);
    return 0;
}

/* A walk from the village's middle: east and back, north, east of
 * that and back, home, west, and then east again to the first scene,
 * which the world has let go by then (it keeps the village and three
 * more) and makes again. Nobody fights on the way: the walker must
 * live. Fills the five plates seen: east, north, north-east, west,
 * and east once more. */
static int walk(hamlet_world *w, int seed, plate p[5])
{
    hamlet_tuning tune;
    char create[8] = "create";

    hamlet_tuning_default(&tune);
    tune.agg_fight = 101;
    if (hamlet_world_init_tuned(w, seed, &tune) != 0)
        return fail(SETUP_FAILED, "a world did not begin");
    if (!scene_by_roll(w, 0, 0))
        return fail(1, "the village's terrain is not the roll's");
    (void)hamlet_world_command(w, create);
    if (go(w, "e", 0, 0, 0, CX, CY) != 0)
        return fail(SETUP_FAILED, "no walker in the village's middle");
    if (go(w, "e", 6, 1, 0, 0, CY) != 0 || keep(w, 1, 0, &p[0]) != 0 ||
        !scene_by_roll(w, 1, 0))
        return fail(2, "the scene to the east is not the roll's");
    if (go(w, "w", 6, 0, 0, CX, CY) != 0 ||
        go(w, "n", 6, 0, -1, CX, H - 1) != 0 || keep(w, 0, -1, &p[1]) != 0 ||
        !scene_by_roll(w, 0, -1))
        return fail(3, "the scene to the north is not the roll's");
    if (go(w, "n", 5, 0, -1, CX, CY) != 0 ||
        go(w, "e", 6, 1, -1, 0, CY) != 0 || keep(w, 1, -1, &p[2]) != 0 ||
        !scene_by_roll(w, 1, -1))
        return fail(4, "the scene to the north-east is not the roll's");
    if (go(w, "w", 6, 0, -1, CX, CY) != 0 ||
        go(w, "s", 11, 0, 0, CX, CY) != 0 ||
        go(w, "w", 6, -1, 0, W - 1, CY) != 0 || keep(w, -1, 0, &p[3]) != 0 ||
        !scene_by_roll(w, -1, 0))
        return fail(5, "the scene to the west is not the roll's");
    /* Four scenes besides the village have been made, and three are
     * kept: the first is gone. */
    if (scene_of(w, 1, 0) != NULL)
        return fail(SETUP_FAILED, "the first scene was not let go");
    if (go(w, "e", 12, 1, 0, 0, CY) != 0 || keep(w, 1, 0, &p[4]) != 0 ||
        !scene_by_roll(w, 1, 0))
        return fail(6, "the scene made again is not the roll's");
    return 0;
}

static int mode_terrain(void)
{
    static hamlet_world w;
    plate p[5];
    int seed, rc, i, j;

    if (hamlet_defs_load(NULL) != 0)
        return fail(SETUP_FAILED, "the tables did not load");
    for (seed = 1; seed <= SEEDS; seed++) {
        if ((rc = walk(&w, seed, p)) != 0)
            return rc;
        /* Four scenes, four terrains; and the one made twice is one. */
        for (i = 0; i < 4; i++) {
            for (j = i + 1; j < 4; j++) {
                if (memcmp(&p[i], &p[j], sizeof p[i]) == 0)
                    return fail(7, "two scenes have one terrain");
            }
        }
        if (memcmp(&p[0], &p[4], sizeof p[0]) != 0)
            return fail(8, "a scene made again is not the scene it was");
    }
    return 0;
}

/* --------------------------------------------------------------------------- */

static int cmp_draw(const void *va, const void *vb)
{
    const draw *a = va, *b = vb;

    if (a->tick != b->tick)
        return a->tick < b->tick ? -1 : 1;
    if (a->who != b->who)
        return a->who < b->who ? -1 : 1;
    if (a->why != b->why)
        return a->why < b->why ? -1 : 1;
    return 0;
}

/* 1 if who is the key of a tile of scene sx, sy that the terrain
 * rolls for: off the edge and off the cross. */
static int interior_key(uint32_t who, int sx, int sy)
{
    int x, y;

    for (y = 1; y < H - 1; y++) {
        for (x = 1; x < W - 1; x++) {
            if (!is_corridor(x, y) &&
                who == hamlet_roll_tile_key(sx, sy, y * W + x))
                return 1;
        }
    }
    return 0;
}

/* The draws of one plain run, each looked at: its kind, its who and
 * its n are its rule's, the name is the world's seed and tick, and no
 * name comes twice. */
static int names_of_run(int seed)
{
    static hamlet_world w;
    const uint32_t key = hamlet_roll_scene_key(0, 0);
    long ngate = 0, nwall = 0, nbrush = 0, nfloor = 0;
    long npick = 0, nfaction = 0, nwander = 0, picks, factions;
    size_t i, k, at;
    int t, opened, born;

    g_ndraws = 0;
    if (hamlet_world_init(&w, seed) != 0)
        return fail(SETUP_FAILED, "a world did not begin");
    /* Making the village: a wall roll for each tile it has to decide,
     * a brush roll for those left as floor, all at tick 0. */
    for (i = 0; i < g_ndraws; i++) {
        const draw *d = &g_draws[i];

        if (d->seed != (uint32_t)seed || d->tick != 0 ||
            !interior_key(d->who, 0, 0))
            return fail(1, "a terrain draw is not named by its tile at "
                        "tick 0");
        if (d->why == HAMLET_WHY_TERRAIN_WALL && d->n == 7) {
            nwall++;
            nfloor += d->got != 0;
        } else if (d->why == HAMLET_WHY_TERRAIN_BRUSH && d->n == 5) {
            /* Brush is asked of a tile only once its wall roll has
             * left it floor. */
            for (k = 0; k < i; k++) {
                if (g_draws[k].why == HAMLET_WHY_TERRAIN_WALL &&
                    g_draws[k].who == d->who && g_draws[k].got != 0)
                    break;
            }
            if (k == i)
                return fail(2, "a brush roll for a tile that is no floor");
            nbrush++;
        } else {
            return fail(2, "making the village drew something else");
        }
    }
    /* A wall roll for each tile to decide, a brush roll for each left
     * as floor, and not one more. */
    if (nwall != INTERIOR || nbrush != nfloor)
        return fail(3, "the village was not made with a wall roll a tile "
                    "and a brush roll a floor tile");
    at = g_ndraws;
    for (t = 1; t <= TICKS; t++) {
        born = w.next_id;
        hamlet_world_tick(&w);
        born = w.next_id - born;
        opened = -1;
        picks = npick;
        factions = nfaction;
        for (i = at; i < g_ndraws; i++) {
            const draw *d = &g_draws[i];

            if (d->seed != (uint32_t)seed || d->tick != t)
                return fail(4, "a draw is not named by the world's seed "
                            "and tick");
            switch (d->why) {
            case HAMLET_WHY_SPAWN_GATE:
                if (d->who != key || d->n != (uint32_t)w.tune.spawn_mod ||
                    opened != -1)
                    return fail(5, "a tick's gate is not one roll of "
                                "spawn_mod for the village");
                opened = d->got == 0;
                ngate++;
                break;
            case HAMLET_WHY_SPAWN_PICK:
                if (d->who != key || opened != 1 || d->n < 1 ||
                    d->n > INTERIOR)
                    return fail(6, "a pick is not among the free tiles of "
                                "an open gate");
                npick++;
                break;
            case HAMLET_WHY_SPAWN_FACTION:
                if (d->who != key || opened != 1 || d->n != 2)
                    return fail(6, "a faction is not a roll of 2 at an "
                                "open gate");
                nfaction++;
                break;
            case HAMLET_WHY_WANDER_DIR:
                if (d->n != 4 || d->who < 1 || d->who >= (uint32_t)w.next_id)
                    return fail(7, "a wander is not a roll of 4 for a "
                                "creature");
                nwander++;
                break;
            default:
                return fail(8, "a tick drew for a purpose the rules do "
                            "not have");
            }
        }
        if (opened == -1)
            return fail(9, "a tick went by with no gate drawn");
        /* A pick and a faction for each creature born, and no other. */
        if (born < 0 || born > 1 || npick - picks != born ||
            nfaction - factions != born)
            return fail(9, "a pick or a faction was drawn with nobody "
                        "born, or the reverse");
        at = g_ndraws;
    }
    if (g_overflow || ngate != TICKS || npick != nfaction || npick < 10 ||
        nwander < 200)
        return fail(10, "the draws of a run are not a gate a tick, a pick "
                    "with each faction, and wanders");
    qsort(g_draws, g_ndraws, sizeof g_draws[0], cmp_draw);
    for (i = 1; i < g_ndraws; i++) {
        if (cmp_draw(&g_draws[i - 1], &g_draws[i]) == 0)
            return fail(11, "one name was drawn twice");
    }
    return 0;
}

/* On the walk a scene is made twice. Its terrain's names come again,
 * with the same n and so the same answers, and no other name does. */
static int names_of_walk(int seed)
{
    static hamlet_world w;
    plate p[5];
    size_t i;
    long again = 0;
    int rc;

    g_ndraws = 0;
    if ((rc = walk(&w, seed, p)) != 0)
        return rc;
    if (g_overflow)
        return fail(SETUP_FAILED, "too many draws to keep");
    qsort(g_draws, g_ndraws, sizeof g_draws[0], cmp_draw);
    for (i = 1; i < g_ndraws; i++) {
        const draw *a = &g_draws[i - 1], *b = &g_draws[i];

        if (cmp_draw(a, b) != 0)
            continue;
        if (a->tick != 0 || !interior_key(a->who, 1, 0) || a->n != b->n ||
            a->got != b->got ||
            (i + 1 < g_ndraws && cmp_draw(b, &g_draws[i + 1]) == 0))
            return fail(12, "a name came twice that is not the terrain of "
                        "the scene made again");
        again++;
    }
    if (again < INTERIOR)
        return fail(13, "the scene made again did not draw its terrain "
                    "again");
    return 0;
}

/* A village with no tile free and its gate open on every tick: the
 * gate is drawn, nothing is picked, nobody is born and the world goes
 * on. (cage_set leaves two tiles, and two creatures on them.) */
static int names_of_full_plate(void)
{
    static hamlet_world w;
    hamlet_tuning tune;
    size_t i;
    int t;

    hamlet_tuning_default(&tune);
    tune.spawn_mod = 1;
    tune.agg_fight = 101;
    if (hamlet_world_init_tuned(&w, 1, &tune) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "the cage was not made");
    g_ndraws = 0;
    for (t = 0; t < 50; t++)
        hamlet_world_tick(&w);
    if (g_ndraws != 50 || hamlet_world_error(&w, NULL) != 0 ||
        w.tick != 50 || w.next_id != 3)
        return fail(14, "a full plate did not tick with a gate and no "
                    "more");
    for (i = 0; i < g_ndraws; i++) {
        if (g_draws[i].why != HAMLET_WHY_SPAWN_GATE || g_draws[i].n != 1 ||
            g_draws[i].got != 0)
            return fail(14, "a full plate drew more than its gate");
    }
    return 0;
}

static int mode_names(void)
{
    int seed, rc;

    if (hamlet_defs_load(NULL) != 0)
        return fail(SETUP_FAILED, "the tables did not load");
    for (seed = 1; seed <= SEEDS; seed++) {
        if ((rc = names_of_run(seed)) != 0)
            return rc;
    }
    for (seed = 1; seed <= 3; seed++) {
        if ((rc = names_of_walk(seed)) != 0)
            return rc;
    }
    return names_of_full_plate();
}

/* --------------------------------------------------------------------------- */

int main(int argc, char **argv)
{
    const char *mode = argc == 2 ? argv[1] : "";

    if (strcmp(mode, "recompute") == 0)
        return mode_recompute();
    if (strcmp(mode, "terrain") == 0)
        return mode_terrain();
    if (strcmp(mode, "names") == 0)
        return mode_names();
    fprintf(stderr, "usage: roll_world recompute|terrain|names\n");
    return BAD_MODE;
}
