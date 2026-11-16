/*
 * test/dump_cli.c -- the frame dump's CLI tail on a view no flag can
 * make. Compiled by test.sh; not part of the hamlet binary.
 *
 * No flag can stop a world, so the sheet's own dumps never show what
 * the CLI does with one that has stopped. Here a view's world is
 * stopped through its public fields and the view is handed to the
 * CLI's own code: hamlet.c is included with main renamed, so the
 * stderr line and the exit code are the real ones. Mode:
 *   stopped DIR   two frames of a stopped world, into DIR
 */

/* Standard Headers */
#include <stdio.h>
#include <string.h>

/* Local Headers */
#include "hamlet_dump.h"
#include "hamlet_view.h"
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
    fprintf(stderr, "dump_cli: %s\n", what);
    return code;
}

static int mode_stopped(const char *dir)
{
    static hamlet_view v;
    static const long long times[] = { 5000, 6000 };
    hamlet_dump_opts o;

    if (dir == NULL)
        return fail(BAD_MODE, "usage: dump_cli stopped DIR");
    hamlet_view_open(&v, 1);
    hamlet_view_seek(&v, 12);
    if (!v.ready)
        return fail(SETUP_FAILED, "the view did not open");
    v.w.err = HAMLET_ERR_EVICT;
    if (hamlet_world_error(&v.w, NULL) != HAMLET_ERR_EVICT)
        return fail(SETUP_FAILED, "the world did not stop");
    memset(&o, 0, sizeof o);
    o.at_ms = times;
    o.n = 2;
    o.dir = dir;
    o.dim_milli = HAMLET_DUMP_DIM_FULL;
    return dump_view(&v, &o);
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "stopped") == 0)
        return mode_stopped(argc > 2 ? argv[2] : NULL);
    return fail(BAD_MODE, "usage: dump_cli stopped DIR");
}
