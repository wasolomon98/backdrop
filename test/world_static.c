/*
 * test/world_static.c -- N109: the former exit sites that no sequence
 * of public calls can reach. Compiled by test.sh; not part of the
 * hamlet binary.
 *
 * evict_lru runs only when a transient scene exists, and the folk
 * kind id comes from the loaded tables. hamlet_world.c is included so
 * those statics can be called directly, under the sanitizers when the
 * sheet runs that way. The third such site, a log line over its cap,
 * is in test/log_cut.c.
 */

/* Standard Headers */
#include <stdio.h>
#include <string.h>

/* The module under test, statics and all. */
#include "hamlet_world.c"

enum {
    SETUP_FAILED = 90,
    BAD_MODE = 91,
    NO_SUCH_KIND = 9999
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "world_static: %s\n", what);
    return code;
}

static int living(const world *w)
{
    int i, n = 0;

    for (i = 0; i < MAX_ACTORS; i++) {
        if (w->actors[i].alive)
            n++;
    }
    return n;
}

static int count_spawns(const world *w)
{
    int i, n = 0;

    for (i = 0; i < hamlet_log_len(w); i++) {
        if (strncmp(hamlet_log_entry(w, i), "spawn ", 6) == 0)
            n++;
    }
    return n;
}

/* Evicting with only the village loaded: an error, nothing evicted,
 * nothing logged. A later failure does not replace the first reason. */
static int mode_evict(void)
{
    world w;
    actor *a;
    const char *why = NULL;
    int n;

    if (world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    why = "stale";
    if (hamlet_world_error(&w, &why) != 0 || why != NULL)
        return fail(11, "a sound world reports an error or a reason");
    n = hamlet_log_len(&w);
    evict_lru(&w);
    if (hamlet_world_error(&w, &why) != HAMLET_ERR_EVICT)
        return fail(1, "an empty eviction is not an error");
    if (why == NULL || strcmp(why, "no scene to evict") != 0)
        return fail(2, "wrong reason for an empty eviction");
    if (hamlet_find_scene(&w, 0, 0) == NULL)
        return fail(3, "the village was evicted");
    if (hamlet_log_len(&w) != n)
        return fail(4, "an eviction that did not happen was logged");

    a = alloc_actor(&w);
    if (a == NULL)
        return fail(SETUP_FAILED, "no actor slot");
    (void)apply_kind(&w, a, NO_SUCH_KIND, 0);
    if (hamlet_world_error(&w, &why) != HAMLET_ERR_EVICT ||
        why == NULL || strcmp(why, "no scene to evict") != 0)
        return fail(5, "a later error replaced the first");
    return 0;
}

/* An unknown kind id: the actor is left dead and the world stops,
 * whether it came from a direct call, from create, or from a spawn. */
static int mode_kind(void)
{
    world w;
    actor *a;
    const char *why = NULL;
    char create[] = "create";
    long long t, age;
    int n, alive, spawns, i;

    if (world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    a = alloc_actor(&w);
    if (a == NULL)
        return fail(SETUP_FAILED, "no actor slot");
    if (apply_kind(&w, a, NO_SUCH_KIND, 0) != -1)
        return fail(1, "an unknown kind id was applied");
    if (a->alive)
        return fail(2, "an actor with no kind was left alive");
    if (hamlet_world_error(&w, &why) != HAMLET_ERR_KIND ||
        why == NULL || strcmp(why, "unknown kind id") != 0)
        return fail(3, "wrong error for an unknown kind id");

    /* world_init looks the folk id up again, so break it afterwards. */
    if (world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    g_kind_folk = NO_SUCH_KIND;
    n = hamlet_log_len(&w);
    alive = living(&w);
    (void)hamlet_world_command(&w, create);
    if (hamlet_world_error(&w, NULL) != HAMLET_ERR_KIND)
        return fail(4, "create with no folk kind is not an error");
    if (w.player != 0 || living(&w) != alive)
        return fail(5, "create with no folk kind left a character");
    if (hamlet_log_len(&w) != n)
        return fail(6, "a create that did not happen was logged");

    /* A walker waits in scene (1,0), which a tick reaches after the
     * village: the tick whose spawn stops the world must not age it. */
    if (world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    (void)hamlet_world_command(&w, create);
    a = find_actor(&w, w.player);
    if (a == NULL)
        return fail(SETUP_FAILED, "no walker");
    a->hp = 1000000;
    for (i = 0; i < 6; i++) {
        char east[] = "e";
        (void)hamlet_world_command(&w, east);
    }
    if (a->sx != 1 || a->sy != 0 || w.nlog_all >= MAX_LOG)
        return fail(SETUP_FAILED, "the walker did not reach (1,0)");
    g_kind_folk = NO_SUCH_KIND;
    alive = living(&w);
    spawns = count_spawns(&w);
    age = a->age;
    for (i = 0; i < 400 && hamlet_world_error(&w, NULL) == 0; i++) {
        age = a->age;
        world_tick(&w);
    }
    if (hamlet_world_error(&w, NULL) != HAMLET_ERR_KIND)
        return fail(7, "a spawn with no folk kind is not an error");
    if (living(&w) > alive)
        return fail(8, "a spawn with no folk kind left a character");
    if (w.nlog_all >= MAX_LOG || count_spawns(&w) != spawns)
        return fail(9, "a spawn that did not happen was logged");
    if (a->age != age)
        return fail(12, "the stopping tick went on to a later scene");
    t = w.tick;
    world_tick(&w);
    if (w.tick != t)
        return fail(10, "the world ticked after the error");
    return 0;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "evict") == 0)
        return mode_evict();
    if (strcmp(mode, "kind") == 0)
        return mode_kind();
    return fail(BAD_MODE, "usage: world_static evict|kind");
}
