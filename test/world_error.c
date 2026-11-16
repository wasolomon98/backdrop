/*
 * test/world_error.c -- N109: a broken world invariant is a sticky
 * error, never an exit. Compiled by test.sh; not part of the hamlet
 * binary.
 *
 * No command script can break an invariant by itself, so each mode
 * builds a world through the public API, edits public fields to set
 * a trap, and then springs it. The batch modes hand stdin to the
 * CLI's own batch tail: hamlet.c is included with main renamed to
 * reach its static functions, so the dump, the stderr line and the
 * exit code the sheet checks are the real ones. The view modes check
 * the display path in process, and "show" ends in the CLI's display
 * tail.
 */

/* Standard Headers */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Local Headers */
#include "hamlet_view.h"
#include "hamlet_world.h"

/* The CLI, with its entry point out of the way. */
#define main hamlet_cli_main
#include "hamlet.c"
#undef main

enum {
    SETUP_FAILED = 90,          /* the trap could not be set */
    BAD_MODE = 91,
    FAKE_ID = 1000              /* ids of the filler actors start here */
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "world_error: %s\n", what);
    return code;
}

/* Commands are parsed in place, so each one needs its own buffer. */
static void cmd(hamlet_world *w, const char *text)
{
    char line[HAMLET_LINE_CAP];

    snprintf(line, sizeof line, "%s", text);
    (void)hamlet_world_command(w, line);
}

/* A created character walks the corridor row east out of the village;
 * the sixth step lands on the west door of scene (1,0). Villagers
 * cannot stand on the corridor, but they can strike from beside it,
 * so the walker is given the hp to arrive whatever the tick. */
static int walk_east(hamlet_world *w)
{
    int i;

    cmd(w, "create");
    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        if (w->actors[i].alive && w->actors[i].id == w->player)
            w->actors[i].hp = 1000000;
    }
    for (i = 0; i < 6; i++)
        cmd(w, "e");
    if (w->player == 0 || w->view_sx != 1 || w->view_sy != 0)
        return -1;
    return 0;
}

static hamlet_scene *scene_at(hamlet_world *w, int sx, int sy)
{
    int i;

    for (i = 0; i < HAMLET_MAX_SCENES; i++) {
        if (w->scenes[i].used &&
            w->scenes[i].sx == sx && w->scenes[i].sy == sy)
            return &w->scenes[i];
    }
    return NULL;
}

/* Trap: forget the village and fill every actor slot. Stepping back
 * west regenerates (0,0) with no room for its two founders. The
 * fillers stand in a scene that is not loaded, so they never act. */
static void trap_actors(hamlet_world *w)
{
    hamlet_scene *s = scene_at(w, 0, 0);
    int i;

    if (s != NULL)
        s->used = 0;
    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        hamlet_actor *a = &w->actors[i];
        if (a->alive)
            continue;
        memset(a, 0, sizeof *a);
        a->alive = 1;
        a->id = FAKE_ID + i;
        a->sx = 99;
        a->sy = 99;
    }
}

/* Trap: every scene slot holds a transient. The village is renamed
 * and the free slots get stand-ins; stepping west into (0,0) finds no
 * slot, and the village is never evicted for. */
static void trap_slot(hamlet_world *w)
{
    hamlet_scene *s = scene_at(w, 0, 0);
    int i, n = 6;

    if (s != NULL) {
        s->sx = 5;
        s->sy = 5;
    }
    for (i = 0; i < HAMLET_MAX_SCENES; i++) {
        if (w->scenes[i].used)
            continue;
        memset(&w->scenes[i], 0, sizeof w->scenes[i]);
        w->scenes[i].used = 1;
        w->scenes[i].sx = n;
        w->scenes[i].sy = n;
        n++;
    }
}

/* The slot trap, plus one filler in the last actor slot for the
 * script to try to possess after the world has stopped. */
static void trap_sticky(hamlet_world *w)
{
    hamlet_actor *a = &w->actors[HAMLET_MAX_ACTORS - 1];

    trap_slot(w);
    if (a->alive)
        return;
    memset(a, 0, sizeof *a);
    a->alive = 1;
    a->id = FAKE_ID + HAMLET_MAX_ACTORS - 1;
    a->sx = 99;
    a->sy = 99;
}

/* Walk to (1,0), set the trap, and let the script on stdin spring it
 * through the CLI's batch tail. */
static int mode_batch(void (*trap)(hamlet_world *))
{
    hamlet_world w;

    if (hamlet_world_init(&w, 1) != 0 || walk_east(&w) != 0)
        return fail(SETUP_FAILED, "the walk east did not reach (1,0)");
    trap(&w);
    return batch(&w, -1, stdin);
}

/* A world that init left zeroed: no scene at all. */
static int mode_blank(void)
{
    hamlet_world w;

    memset(&w, 0, sizeof w);
    return batch(&w, -1, stdin);
}

/* The view points at a scene that was never loaded. */
static int mode_view_scene(void)
{
    hamlet_world w;

    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    w.view_sx = 9;
    w.view_sy = 9;
    return batch(&w, -1, stdin);
}

/* --------------------------------------------------------------------------- */

/* One display frame of v (NULL draws the title-only frame). The
 * caller frees the result. */
static uint32_t *frame(const hamlet_view *v)
{
    uint32_t *px;

    px = calloc((size_t)HAMLET_FRAME_W * (size_t)HAMLET_FRAME_H,
                sizeof *px);
    if (px != NULL)
        hamlet_view_draw(v, px, HAMLET_FRAME_W, HAMLET_FRAME_H,
                         HAMLET_FRAME_W * 4, 0.0, 0.0);
    return px;
}

static size_t frame_bytes(void)
{
    return (size_t)HAMLET_FRAME_W * (size_t)HAMLET_FRAME_H * sizeof(uint32_t);
}

/* Distinct colours in a frame, counted up to 9. */
static int colours(const uint32_t *px)
{
    uint32_t seen[9];
    size_t i, total = (size_t)HAMLET_FRAME_W * (size_t)HAMLET_FRAME_H;
    int n = 0, k;

    for (i = 0; i < total && n < 9; i++) {
        for (k = 0; k < n; k++) {
            if (seen[k] == px[i])
                break;
        }
        if (k == n)
            seen[n++] = px[i];
    }
    return n;
}

/* The actors trap, set and sprung inside the view's own world. */
static int spring(hamlet_view *v)
{
    if (walk_east(&v->w) != 0)
        return -1;
    trap_actors(&v->w);
    cmd(&v->w, "w");
    if (hamlet_world_error(&v->w, NULL) != HAMLET_ERR_ACTORS)
        return -1;
    return 0;
}

/* A pinned view whose world stops at display tick 100 of cycle 1. */
static int stop_view(hamlet_view *v)
{
    hamlet_view_open(v, 1);
    hamlet_view_seek(v, 100);
    if (!v->ready || v->cycle != 1 || v->total_ticks != 100)
        return -1;
    return spring(v);
}

/* 0 if `got` is the title alone: accent ink exactly where the frame of
 * a sound world has its title, and background everywhere else. The
 * sound frame comes from the normal drawing path, which the 25 s gold
 * pins, so this does not lean on the title-only code it is checking. */
static int title_alone(const uint32_t *got, const uint32_t *sound)
{
    size_t i, total = (size_t)HAMLET_FRAME_W * (size_t)HAMLET_FRAME_H;
    size_t ink = 0;

    for (i = 0; i < total; i++) {
        if (sound[i] == HAMLET_COL_ACCENT) {
            if (got[i] != HAMLET_COL_ACCENT)
                return -1;
            ink++;
        } else if (got[i] != HAMLET_COL_BG) {
            return -1;
        }
    }
    return ink > 100 ? 0 : -1;
}

/* A stopped world is drawn as the title-only frame, the display clock
 * keeps counting, and the cycle is not rerolled early. */
static int mode_title(void)
{
    hamlet_view v, sound;
    uint32_t *got, *none, *ref;
    int rc = 0;

    if (stop_view(&v) != 0)
        return fail(SETUP_FAILED, "the view's world did not stop");
    hamlet_view_seek(&v, 150);
    if (v.total_ticks != 150)
        return fail(2, "the display clock stopped with the world");
    if (v.cycle != 1 || hamlet_world_error(&v.w, NULL) == 0)
        return fail(3, "the stopped cycle was rerolled before its boundary");
    hamlet_view_open(&sound, 1);
    hamlet_view_seek(&sound, 150);
    got = frame(&v);
    none = frame(NULL);
    ref = frame(&sound);
    if (got == NULL || none == NULL || ref == NULL || colours(ref) <= 2)
        rc = fail(SETUP_FAILED, "no sound frame to compare with");
    else if (title_alone(got, ref) != 0)
        rc = fail(4, "a stopped world is not drawn as the title alone");
    else if (memcmp(got, none, frame_bytes()) != 0)
        rc = fail(5, "a stopped world and no world draw differently");
    free(got);
    free(none);
    free(ref);
    return rc;
}

/* The stopped cycle lasts its full length on the display clock and
 * the next one starts clean. */
static int mode_reroll(void)
{
    hamlet_view v;
    uint32_t *got, *none;
    int rc = 0;

    if (stop_view(&v) != 0)
        return fail(SETUP_FAILED, "the view's world did not stop");
    hamlet_view_seek(&v, HAMLET_CYCLE_TICKS - 1);
    if (v.cycle != 1 || hamlet_world_error(&v.w, NULL) == 0)
        return fail(2, "rerolled before the cycle boundary");
    hamlet_view_seek(&v, HAMLET_CYCLE_TICKS);
    if (v.cycle != 2 || !v.ready)
        return fail(3, "no reroll at the cycle boundary");
    if (hamlet_world_error(&v.w, NULL) != 0)
        return fail(4, "the new cycle kept the old error");
    if (v.w.seed != hamlet_cycle_seed(1, 2) || v.w.tick != 0)
        return fail(5, "the new cycle is not cycle 2 at tick 0");
    hamlet_view_seek(&v, HAMLET_CYCLE_TICKS + 100);
    if (v.cycle != 2 || v.w.tick != 100)
        return fail(6, "the new cycle does not run");
    got = frame(&v);
    if (got == NULL)
        rc = fail(SETUP_FAILED, "no frame");
    else if (colours(got) <= 2)
        rc = fail(7, "the new cycle is not drawn");
    free(got);
    if (rc != 0)
        return rc;

    /* A cycle that did not begin at zero is timed from its own start. */
    if (spring(&v) != 0)
        return fail(SETUP_FAILED, "cycle 2 did not stop");
    hamlet_view_seek(&v, 2 * HAMLET_CYCLE_TICKS - 1);
    if (v.cycle != 2 || hamlet_world_error(&v.w, NULL) == 0)
        return fail(8, "cycle 2 was rerolled before its own boundary");
    hamlet_view_seek(&v, 2 * HAMLET_CYCLE_TICKS);
    if (v.cycle != 3 || hamlet_world_error(&v.w, NULL) != 0)
        return fail(9, "no clean reroll at cycle 2's boundary");

    /* A stop that is found, not stored (the view scene is gone),
     * is a stop all the same: title alone, then a reroll on time. */
    hamlet_view_seek(&v, 2 * HAMLET_CYCLE_TICKS + 100);
    v.w.view_sx = 9;
    if (hamlet_world_error(&v.w, NULL) != HAMLET_ERR_VIEW || v.w.err != 0)
        return fail(SETUP_FAILED, "cycle 3 did not lose its view scene");
    hamlet_view_seek(&v, 3 * HAMLET_CYCLE_TICKS - 1);
    if (v.cycle != 3 || v.w.tick != 100)
        return fail(10, "a world with no view scene kept running");
    got = frame(&v);
    none = frame(NULL);
    if (got == NULL || none == NULL)
        rc = fail(SETUP_FAILED, "no frame");
    else if (memcmp(got, none, frame_bytes()) != 0)
        rc = fail(11, "a world with no view scene was drawn");
    free(got);
    free(none);
    if (rc != 0)
        return rc;
    hamlet_view_seek(&v, 3 * HAMLET_CYCLE_TICKS);
    if (v.cycle != 4 || hamlet_world_error(&v.w, NULL) != 0)
        return fail(12, "no clean reroll at cycle 3's boundary");
    return 0;
}

/* The CLI's display tail on a stopped view: the PPM if a path is
 * given, the frame meta, then the reason on stderr and exit 1. 37.5 s
 * is display tick 150. */
static int mode_show(const char *ppm_path)
{
    hamlet_view v;

    if (stop_view(&v) != 0)
        return fail(SETUP_FAILED, "the view's world did not stop");
    return display(&v, 37.5, ppm_path);
}

/* R01-1: with no tables the view retries the load at most once per
 * cycle boundary, never once per seek. $HAMLET_DEFS names an empty
 * directory; the sheet counts the loader's complaints on stderr (one
 * "categories.txt" line per failed attempt) and expects 3. `good` is a real
 * defs directory: once it is in place, the next boundary loads. */
static int mode_nodefs(const char *good)
{
    hamlet_view v;
    long long t;

    hamlet_view_open(&v, 1);                            /* attempt 1 */
    if (v.ready)
        return fail(SETUP_FAILED, "the tables loaded from an empty dir");
    for (t = 1; t < HAMLET_CYCLE_TICKS; t++) {
        hamlet_view_seek(&v, t);
        if (v.ready || v.cycle != 1 || v.total_ticks != t)
            return fail(2, "the clock did not count without a world");
    }
    hamlet_view_seek(&v, HAMLET_CYCLE_TICKS);           /* attempt 2 */
    for (t = HAMLET_CYCLE_TICKS + 1; t < 2 * HAMLET_CYCLE_TICKS; t++)
        hamlet_view_seek(&v, t);
    if (v.ready || v.cycle != 2 ||
        v.total_ticks != 2 * HAMLET_CYCLE_TICKS - 1)
        return fail(3, "cycle 2 is not timed from its own boundary");
    /* Nine boundaries in one jump: one attempt, not nine. */
    hamlet_view_seek(&v, 10 * HAMLET_CYCLE_TICKS + 5);  /* attempt 3 */
    if (v.ready || v.cycle != 11 ||
        v.total_ticks != 10 * HAMLET_CYCLE_TICKS + 5)
        return fail(4, "a long jump did not land on cycle 11");
    /* A rewind restarts the clock and waits a whole cycle. */
    hamlet_view_seek(&v, 10);
    hamlet_view_seek(&v, HAMLET_CYCLE_TICKS - 1);
    if (v.ready || v.cycle != 1 || v.total_ticks != HAMLET_CYCLE_TICKS - 1)
        return fail(5, "a rewind did not restart the clock");
    if (good == NULL || setenv("HAMLET_DEFS", good, 1) != 0)
        return fail(SETUP_FAILED, "no defs directory to recover with");
    hamlet_view_seek(&v, HAMLET_CYCLE_TICKS);           /* attempt 4 loads */
    if (!v.ready || v.cycle != 2 || v.w.tick != 0 ||
        v.w.seed != hamlet_cycle_seed(1, 2) ||
        hamlet_world_error(&v.w, NULL) != 0)
        return fail(6, "the tables did not load at the next boundary");
    hamlet_view_seek(&v, HAMLET_CYCLE_TICKS + 50);
    if (v.w.tick != 50)
        return fail(7, "the recovered cycle does not run");
    return 0;
}

/* The title-only frame of no view at all, as a PPM. */
static int mode_notitle(const char *ppm_path)
{
    if (ppm_path == NULL ||
        hamlet_view_write_ppm(NULL, ppm_path, 0.0, 0.0) != 0)
        return fail(SETUP_FAILED, "could not write the title-only PPM");
    return 0;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "actors") == 0)
        return mode_batch(trap_actors);
    if (strcmp(mode, "slot") == 0)
        return mode_batch(trap_slot);
    if (strcmp(mode, "sticky") == 0)
        return mode_batch(trap_sticky);
    if (strcmp(mode, "view") == 0)
        return mode_view_scene();
    if (strcmp(mode, "blank") == 0)
        return mode_blank();
    if (strcmp(mode, "title") == 0)
        return mode_title();
    if (strcmp(mode, "reroll") == 0)
        return mode_reroll();
    if (strcmp(mode, "show") == 0)
        return mode_show(argc > 2 ? argv[2] : NULL);
    if (strcmp(mode, "nodefs") == 0)
        return mode_nodefs(argc > 2 ? argv[2] : NULL);
    if (strcmp(mode, "titleppm") == 0)
        return mode_notitle(argc > 2 ? argv[2] : NULL);
    return fail(BAD_MODE, "usage: world_error actors|slot|sticky|view|"
                "blank|title|reroll|show [PPM]|nodefs DEFS|titleppm PPM");
}
