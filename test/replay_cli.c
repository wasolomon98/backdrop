/*
 * test/replay_cli.c -- --replay on a world no replay log can make.
 * Compiled by test.sh; not part of the hamlet binary.
 *
 * No frame log can stop a world, so the sheet's own --replay runs
 * never show what the CLI does with one that has stopped. Here a
 * world's public fields are edited first, and the log on stdin goes
 * through the CLI's own replay tail: hamlet.c is included with main
 * renamed, so the dump, the table, the stderr line and the exit code
 * are the real ones. Mode:
 *   stopped  the view scene of a world is unloaded after a create;
 *            the frames on stdin then apply nothing
 */

/* Standard Headers */
#include <stdio.h>
#include <string.h>

/* Local Headers */
#include "hamlet_world.h"

/* The CLI, with its entry point out of the way. */
#define main hamlet_cli_main
#include "hamlet.c"
#undef main

enum {
    SETUP_FAILED = 90,
    BAD_MODE = 91
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "replay_cli: %s\n", what);
    return code;
}

static int mode_stopped(void)
{
    static hamlet_world w;

    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    if (hamlet_input(&w, "create") != 0 || hamlet_input_tick(&w) != 1)
        return fail(SETUP_FAILED, "the create frame did not run");

    /* The view scene is not loaded: a stop that any reader finds. */
    w.view_sx = 9;
    w.view_sy = 9;
    if (hamlet_world_error(&w, NULL) != HAMLET_ERR_VIEW)
        return fail(SETUP_FAILED, "the world did not stop");
    return replay_output(&w, -1, stdin, 1);
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "stopped") == 0)
        return mode_stopped();
    return fail(BAD_MODE, "usage: replay_cli stopped");
}
