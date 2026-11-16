/*
 * hamlet_dump.h -- a dump of display frames (working name).
 *
 * Provides: one call that walks an open hamlet_view over a list of
 * display times and, for each, makes the frame the view hands to the
 * compositor, an index row with a hash of the world and of the frame,
 * and a tile of a contact sheet. Not one of the files vigil links: it
 * needs libm (vigil's drift is a cosine and a sine) and POSIX
 * (open_memstream, open, mkdir, stat). Nothing here ends the process.
 */
#ifndef HAMLET_DUMP_H
#define HAMLET_DUMP_H

/* Local Headers */
#include "hamlet_view.h"

/* Standard Headers */
#include <stddef.h>
#include <stdio.h>

/* Constants */
enum {
    HAMLET_DUMP_MAX_FRAMES = 99999,     /* frame-NNNNN.ppm has five digits */
    HAMLET_DUMP_DEFAULT_FRAMES = 2400,  /* the CLI's limit: four full cycles */
    HAMLET_DUMP_DRIFT_MAX = 64,         /* a constant drift, in pixels */
    HAMLET_DUMP_DIM_FULL = 1000,        /* brightness is in thousandths */
    HAMLET_DUMP_TILE_W = HAMLET_FRAME_W / 4,
    HAMLET_DUMP_TILE_H = HAMLET_FRAME_H / 4,
    HAMLET_DUMP_SHEET_COLS = 4,
    HAMLET_DUMP_SHEET_TILES = 16,
    HAMLET_DUMP_GUTTER = 8,             /* around and between the tiles */
    HAMLET_DUMP_SHEET_W = HAMLET_DUMP_GUTTER + HAMLET_DUMP_SHEET_COLS *
                          (HAMLET_DUMP_TILE_W + HAMLET_DUMP_GUTTER)
};

/* The latest display time a dump may name, in milliseconds: the tick
 * count the batch CLI allows, at the display's rate. */
#define HAMLET_DUMP_MS_MAX \
    ((long long)HAMLET_TICKS_MAX / HAMLET_TICK_HZ * 1000)

/* What to dump. Times are display milliseconds; the frame at t is the
 * frame of display tick t * HAMLET_TICK_HZ / 1000, rounded down, which
 * is the tick `hamlet --time` draws for the same decimal. A struct
 * that is all zeros but for the times and a place for the index is a
 * plain dump: no drift, no dim, no frame files and no sheet. */
typedef struct {
    const long long *at_ms;     /* the sample times, strictly ascending */
    int n;                      /* how many: 1..HAMLET_DUMP_MAX_FRAMES */
    const char *dir;            /* frames and index.tsv go here, or NULL */
    const char *sheet;          /* the contact sheet's path, or NULL */
    FILE *index;                /* with no dir the index goes here: it is
                                 * flushed and left open. Not read if
                                 * dir is set. */
    int drift_vigil;            /* not 0: vigil's own drift at each time,
                                 * and drift_x and drift_y are not read */
    int drift_x;                /* else this drift in whole pixels, +x to */
    int drift_y;                /* the right and +y down, each within
                                 * HAMLET_DUMP_DRIFT_MAX either way */
    int dim_milli;              /* brightness, 1..HAMLET_DUMP_DIM_FULL;
                                 * 0 is FULL too: as drawn */
} hamlet_dump_opts;

/* Dumping */

/* Walk v forward over o's times. For each: seek, draw the frame with
 * hamlet_view_draw (so with no drift and no dim it is hamlet --ppm's
 * frame, byte for byte), and write one index row.
 *
 * The index goes to dir/index.tsv, or with no o->dir to o->index; one
 * of the two must be there. Frames are written only with o->dir, as
 * dir/frame-NNNNN.ppm, numbered from 0. The directory is made if it
 * is not there (its parent must be). A dump makes its files and
 * replaces none: a directory that already holds an index.tsv is
 * refused, and a frame that is already there stops the dump. With
 * o->sheet up to 16 of the frames are tiled at a quarter of their
 * size into one PPM: frame i is tile i / K when K divides i, K the
 * least for which 16 tiles are enough, and the tiles run left to
 * right and then down, four to a row. The sheet's file is replaced
 * if it is there; it may be in o->dir, under a name the dump does not
 * use.
 *
 * The index is a header line and one line per frame, tab-separated:
 *   n t_sec cycle seed tick state_hash frame_sha256 drift dim tile
 * n counts from 0. t_sec is the time with three decimals ("25.000").
 * cycle, seed and tick are the view's cycle (from 1), that cycle's
 * world seed, and the world's own tick, which starts again at 0 with
 * each cycle (the display tick is t_sec * HAMLET_TICK_HZ, rounded
 * down). state_hash is the sha256 of the bytes hamlet_world_dump
 * writes for the world the frame shows, frame_sha256 that of the
 * frame's PPM bytes, drift the pixels the frame was moved by ("8,0",
 * "-3,12"), dim the brightness ("1.000"), and tile the frame's tile
 * on the sheet, from 0, or "-". Each row is flushed once its frame
 * is written, so the index of a dump that is still running, or that
 * failed, names the frames that are there.
 *
 * Drift moves the whole drawing and bares a strip of the background.
 * Dim multiplies each channel by dim_milli / 1000 and rounds to
 * nearest, halves up; the sheet is made from the dimmed frames, and
 * its gutters are dimmed with them.
 *
 * v is the caller's, open and ready (v->ready, as hamlet_view_open
 * leaves it when the tables load), and is left at the last time. It
 * is never sought backwards: a first time whose display tick is
 * before v's clock is refused. Its world may be one the caller has
 * changed. The dump only reads it, and steps it only by seeking, so
 * the change lasts until the view starts its next cycle. To keep v
 * where it is, dump a copy: a hamlet_view is plain data. Reaching a
 * time costs the ticks from v's clock to it, which for the latest
 * time from 0 is over a minute. A run holds about 21 MB, and like
 * the world it is not for two threads at once.
 *
 * Returns 0, and why is not written. Returns 1 if a sampled world had
 * stopped (hamlet_world_error): its frames are the title alone, they
 * are dumped like any others, and why says "world stopped: <reason>".
 * Returns -1 with the reason in why if o is not as described, the
 * tables did not load ("failed to load defs", which a view that is
 * not ready gets too), or something could not be written. why may be
 * NULL; a reason that does not fit in cap is cut and ends in "...".
 * A dump that is refused before its first frame leaves nothing
 * behind and has not moved v: no directory, no index, and the sheet's
 * old file as it was. One that fails later leaves v at the failing
 * time and what it had written: the whole frames and their rows so
 * far (so its directory refuses another dump) and a sheet that is
 * empty or cut short. */
int hamlet_dump_run(hamlet_view *v, const hamlet_dump_opts *o,
                    char *why, size_t cap);

/* Vigil's drift at display time t_ms, as whole pixels: the compositor
 * moves every scene on a circle of radius 8 px, at
 * theta = (t_ms / 1000 / 60) / 8 radians, and rounds each offset,
 * 8 cos theta and 8 sin theta, to the nearest pixel with lround. */
void hamlet_dump_vigil_drift(long long t_ms, int *dx, int *dy);

/* The height of a contact sheet of n frames (its width is
 * HAMLET_DUMP_SHEET_W), and every how many frames it takes a tile,
 * for n from 1 to HAMLET_DUMP_MAX_FRAMES. */
int hamlet_dump_sheet_height(int n);
int hamlet_dump_sheet_every(int n);

#endif
