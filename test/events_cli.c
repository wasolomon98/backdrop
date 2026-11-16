/*
 * test/events_cli.c -- the --events table for worlds no command script
 * can make. Compiled by test.sh; not part of the hamlet binary.
 *
 * Every actor a script can make is folk, and no script can stop a
 * world, so the sheet's own runs print one kind name and never a
 * stopped world's table. Here the world's public fields are edited
 * first. hamlet.c is included with main renamed to reach the CLI's
 * own code, so what is on stdout is the real thing. Modes:
 *   names    a caged pair is given other kinds, one the tables have
 *            (kind 0, tabula_rasa) and one they do not; a last line
 *            shows how a name that needs escaping is printed
 *            (CONTRACT 14), since no kind in the tables has one
 *   stopped  the batch tail on a stopped world: the dump, then the
 *            table all the same, then exit 1
 */

/* Standard Headers */
#include <stdio.h>
#include <string.h>

/* Local Headers */
#include "cage.h"
#include "hamlet_world.h"

/* The CLI, with its entry point out of the way. */
#define main hamlet_cli_main
#include "hamlet.c"
#undef main

enum {
    SETUP_FAILED = 90,
    BAD_MODE = 91,
    NO_SUCH_KIND = 9999
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "events_cli: %s\n", what);
    return code;
}

static int mode_names(void)
{
    static hamlet_world w;
    hamlet_actor *a, *b;
    int i;

    if (hamlet_world_init(&w, 1) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "the cage could not be set");
    if (hamlet_defs_kind_id("tabula_rasa") != 0)
        return fail(SETUP_FAILED, "kind 0 is not tabula_rasa");
    a = cage_actor(&w, 1);
    b = cage_actor(&w, 2);
    a->kind = 0;
    b->kind = NO_SUCH_KIND;

    /* Ten quiet ticks: both grow at age 10 and nothing else happens.
     * Then both are made willing, and the next tick is one clash. */
    for (i = 0; i < 10; i++)
        hamlet_world_tick(&w);
    a->need[HAMLET_NEED_AGGRESSION] = 100;
    b->need[HAMLET_NEED_AGGRESSION] = 100;
    hamlet_world_tick(&w);

    print_events(&w, stdout);

    /* What is escaped and what is not: tab, backslash, DEL and the
     * control bytes 0x01 and 0x1f are; space, '~' and the bytes from
     * 0x80 up are printed as they are. */
    put_escaped(stdout, "a\tb\\c\177d\001e f\037g~h\200i\377");
    putc('\n', stdout);
    return 0;
}

static int mode_stopped(void)
{
    static hamlet_world w;
    char create[] = "create";

    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    (void)hamlet_world_command(&w, create);

    /* The view scene is not loaded: a stop that any reader finds. */
    w.view_sx = 9;
    w.view_sy = 9;
    if (hamlet_world_error(&w, NULL) != HAMLET_ERR_VIEW)
        return fail(SETUP_FAILED, "the world did not stop");
    return batch_output(&w, -1, stdin, 1);
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "names") == 0)
        return mode_names();
    if (strcmp(mode, "stopped") == 0)
        return mode_stopped();
    return fail(BAD_MODE, "usage: events_cli names|stopped");
}
