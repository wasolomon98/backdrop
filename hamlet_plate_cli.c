/*
 * hamlet_plate_cli.c -- the command's fifth form (request E1-01,
 * design H.5 and H.7).
 * Provides: hamlet_plate_cli. A plate is made from a seed and run for
 * a span; the dump is printed, then the state hash, the map about the
 * founding spot and the table of events, each if asked for. With
 * --watch the map is drawn in place as the plate runs, at the pace of
 * bodies or a multiple of it (TIME-15, TIME-16): that reads the wall
 * clock, and the plate does not.
 * Assumptions: ISO C99, and nanosleep of POSIX for --watch. The CLI's
 * own: the same seed and flags give the same bytes on stdout, --watch
 * aside.
 */

/* Local Headers */
#include "hamlet_plate_cli.h"
#include "hamlet_plate.h"

/* Standard Headers */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    WATCH_W = 79,               /* the map of --watch with no --map */
    WATCH_H = 23,
    EVENTS_MAX = 4000000        /* events kept for the table */
};

/* The events of a run, kept for the table. */
typedef struct {
    hamlet_pevent *list;
    long n, cap;
    int full;                   /* 1: out of memory, or over the cap */
} keeper;

static void keep(const hamlet_pevent *e, void *arg)
{
    keeper *k = arg;

    if (k->full)
        return;
    if (k->n == k->cap) {
        long cap = k->cap ? 2 * k->cap : 1024;
        hamlet_pevent *list = cap > EVENTS_MAX ? NULL :
            realloc(k->list, (size_t)cap * sizeof *list);

        if (list == NULL) {
            k->full = 1;
            return;
        }
        k->list = list;
        k->cap = cap;
    }
    k->list[k->n++] = *e;
}

/* The map in place, and a line under it: the tick and its date, the
 * things in the stockpile and those lying outside it, and how many
 * creatures are waiting with nothing to do. */
static void draw(const hamlet_plate *p, int w, int h, int first)
{
    char stamp[40];
    long in = 0, out = 0;
    int i, waiting = 0;

    for (i = 0; i < p->nthing; i++) {
        const hamlet_thing *t = &p->thing[i];

        if (t->id == 0 || t->holder != 0)
            continue;
        if (t->owner != 0)
            in += t->count;
        else
            out += t->count;
    }
    for (i = 0; i < p->ncreature; i++)
        waiting += p->creature[i].act == HAMLET_ACT_WAITING;
    hamlet_cal_stamp(p->tick, stamp, sizeof stamp);
    fputs(first ? "\033[2J\033[H" : "\033[H", stdout);
    hamlet_plate_map(p, p->found_x, p->found_y, w, h, stdout);
    printf("tick %lld  %s  stockpiled %ld  lying %ld  waiting %d of %d"
           "\033[K\n", p->tick, stamp, in, out, waiting, p->ncreature);
    fflush(stdout);
}

static void pause_for(long ms)
{
    struct timespec ts;

    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

int hamlet_plate_cli(const hamlet_plate_opts *o)
{
    const hamlet_tab_time *tm;
    hamlet_plate p;
    keeper kept;
    long long ticks, i;
    int why, rc = 0, w = o->map_w, h = o->map_h;
    char hex[65];
    long j;

    if (hamlet_tables_load() != 0) {
        fprintf(stderr, "%s: failed to load defs\n", o->prog);
        return 1;
    }
    tm = hamlet_tab_time_get();
    if (o->edition != NULL && hamlet_tab_edition_id(o->edition) < 0) {
        fprintf(stderr, "%s: no such edition: %s\n", o->prog, o->edition);
        return 1;
    }
    if (o->days >= 0 && o->days > HAMLET_PLATE_TICKS_MAX / tm->ticks_per_day) {
        fprintf(stderr, "%s: bad days: over %ld\n", o->prog,
                (long)(HAMLET_PLATE_TICKS_MAX / tm->ticks_per_day));
        return 1;
    }
    ticks = o->days >= 0 ? o->days * tm->ticks_per_day : o->ticks;
    if (hamlet_plate_open(&p, o->seed, o->edition, &why) != 0) {
        fprintf(stderr, "%s: no plate for seed %lu: %s\n", o->prog,
                (unsigned long)o->seed, hamlet_plate_error_text(why));
        return 1;
    }
    memset(&kept, 0, sizeof kept);
    if (o->events)
        hamlet_plate_watching(&p, keep, &kept);
    if (o->watch) {
        if (w == 0) {
            w = WATCH_W;
            h = WATCH_H;
        }
        draw(&p, w, h, 1);
    }
    for (i = 0; i < ticks; i++) {
        if (hamlet_plate_tick(&p) != 0) {
            fprintf(stderr, "%s: the plate stopped at tick %lld: %s\n",
                    o->prog, p.tick,
                    hamlet_plate_error_text(hamlet_plate_error(&p, NULL)));
            rc = 1;
            break;
        }
        if (o->watch) {
            draw(&p, w, h, 0);
            pause_for(tm->tick_ms / o->speed);
        }
    }
    /* The dump is printed whatever the exit code is to be: for a
     * plate that stopped it shows where. */
    hamlet_plate_dump(&p, stdout);
    if (o->hash) {
        hamlet_plate_hash(&p, hex);
        printf("hash %s\n", hex);
    }
    if (o->map_w > 0) {
        printf("map %d %d\n", o->map_w, o->map_h);
        hamlet_plate_map(&p, p.found_x, p.found_y, o->map_w, o->map_h, stdout);
    }
    if (o->events) {
        hamlet_plate_event_header(stdout);
        for (j = 0; j < kept.n; j++)
            hamlet_plate_event_row(&kept.list[j], stdout);
        if (kept.full) {
            fprintf(stderr, "%s: the table of events was cut short at %ld\n",
                    o->prog, kept.n);
            rc = 1;
        }
    }
    free(kept.list);
    hamlet_plate_close(&p);
    if (fflush(stdout) != 0 || ferror(stdout)) {
        fprintf(stderr, "%s: cannot write the dump\n", o->prog);
        rc = 1;
    }
    return rc;
}
