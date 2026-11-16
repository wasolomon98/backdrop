/*
 * test/frame_dump.c -- request 04: the frame dump.
 * Compiled by test.sh; not part of the hamlet binary.
 *
 * The CLI's own runs are in the sheet. This holds what a command line
 * cannot reach, through the public header: hamlet_dump_run on views
 * that no flag can make. It also prints two things the sheet compares
 * the CLI with. (The hash has its own harness, test/sha256.c.)
 * Modes:
 *   state SEED TICK    hamlet_world_dump of a display view's world at
 *                      that display tick, on stdout
 *   cycle-seed B C     hamlet_cycle_seed(B, C), on stdout
 *   geometry           vigil's drift at known times, and the contact
 *                      sheet's size for known numbers of frames
 *   api DIR            hamlet_dump_run over an open view: one that has
 *                      been walked and changed first, one whose clock
 *                      is past the first time, bad options, a view
 *                      with no tables, a stopped world, and what a
 *                      refused dump leaves behind (nothing)
 */

/* Standard Headers */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* Local Headers */
#include "hamlet_dump.h"
#include "hamlet_view.h"
#include "hamlet_world.h"

enum {
    SETUP_FAILED = 90,          /* the test could not get started */
    BAD_MODE = 91
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "frame_dump: %s\n", what);
    return code;
}

/* --------------------------------------------------------------------------- */
/* What the sheet compares the CLI's index with.                                */
/* --------------------------------------------------------------------------- */

static int mode_state(const char *seed_arg, const char *tick_arg)
{
    static hamlet_view v;
    long long seed, tick;

    if (seed_arg == NULL || tick_arg == NULL ||
        !hamlet_parse_u(seed_arg, 1000000, &seed, 0) ||
        !hamlet_parse_u(tick_arg, 1000000, &tick, 0))
        return fail(BAD_MODE, "usage: frame_dump state SEED TICK");
    hamlet_view_open(&v, (int)seed);
    hamlet_view_seek(&v, tick);
    if (!v.ready)
        return fail(SETUP_FAILED, "the view did not open");
    hamlet_world_dump(&v.w, stdout);
    return 0;
}

static int mode_cycle_seed(const char *base_arg, const char *cycle_arg)
{
    long long base, cycle;

    if (base_arg == NULL || cycle_arg == NULL ||
        !hamlet_parse_u(base_arg, 2147483647, &base, 0) ||
        !hamlet_parse_u(cycle_arg, 1000000, &cycle, 0))
        return fail(BAD_MODE, "usage: frame_dump cycle-seed BASE CYCLE");
    printf("%d\n", hamlet_cycle_seed((int)base, (int)cycle));
    return 0;
}

/* --------------------------------------------------------------------------- */
/* geometry: the drift and the sheet, by known answers.                         */
/* --------------------------------------------------------------------------- */

static int mode_geometry(void)
{
    /* Vigil's drift, GREY GOO's formula worked by hand: an 8 px
     * circle, one radian every 480 s. None of these is near a half. */
    static const struct {
        long long ms;
        int dx, dy;
    } drift[] = {
        { 0, 8, 0 },            /* theta 0 */
        { 25000, 8, 0 },        /* 7.99, 0.42: vigil's own t = 25 dump */
        { 240000, 7, 4 },       /* theta 0.5: 7.02, 3.84 */
        { 754000, 0, 8 },       /* a quarter turn */
        { 1508000, -8, 0 },     /* half a turn */
        { 2262000, 0, -8 },     /* three quarters */
        { 1000000, -4, 7 }      /* theta 2.083: -3.92, 6.97 */
    };
    /* Frames, every how many get a tile, and the sheet's height. */
    static const int sheet[][3] = {
        { 1, 1, 286 }, { 4, 1, 286 }, { 5, 1, 564 }, { 9, 1, 842 },
        { 16, 1, 1120 }, { 17, 2, 842 }, { 32, 2, 1120 }, { 33, 3, 842 },
        { 121, 8, 1120 }, { 2400, 150, 1120 }, { 99999, 6250, 1120 }
    };
    size_t i;
    int dx, dy;

    for (i = 0; i < sizeof drift / sizeof drift[0]; i++) {
        dx = dy = 99;
        hamlet_dump_vigil_drift(drift[i].ms, &dx, &dy);
        if (dx != drift[i].dx || dy != drift[i].dy) {
            fprintf(stderr, "frame_dump: vigil's drift at %lld ms is %d,%d, "
                    "want %d,%d\n", drift[i].ms, dx, dy, drift[i].dx,
                    drift[i].dy);
            return 1;
        }
    }
    if (HAMLET_DUMP_SHEET_W != 1960 || HAMLET_DUMP_TILE_W != 480 ||
        HAMLET_DUMP_TILE_H != 270 || HAMLET_DUMP_GUTTER != 8)
        return fail(2, "the sheet's sizes changed");
    for (i = 0; i < sizeof sheet / sizeof sheet[0]; i++) {
        if (hamlet_dump_sheet_every(sheet[i][0]) != sheet[i][1] ||
            hamlet_dump_sheet_height(sheet[i][0]) != sheet[i][2]) {
            fprintf(stderr, "frame_dump: a sheet of %d frames takes every "
                    "%d and is %d high, want %d and %d\n", sheet[i][0],
                    hamlet_dump_sheet_every(sheet[i][0]),
                    hamlet_dump_sheet_height(sheet[i][0]), sheet[i][1],
                    sheet[i][2]);
            return 3;
        }
    }
    if (HAMLET_DUMP_MS_MAX != 2500000000LL)
        return fail(4, "the latest time changed");
    if (HAMLET_DUMP_MAX_FRAMES != 99999 || HAMLET_DUMP_DEFAULT_FRAMES != 2400 ||
        HAMLET_DUMP_DRIFT_MAX != 64 || HAMLET_DUMP_DIM_FULL != 1000 ||
        HAMLET_DUMP_SHEET_COLS != 4 || HAMLET_DUMP_SHEET_TILES != 16)
        return fail(5, "a limit of the dump changed");
    return 0;
}

/* --------------------------------------------------------------------------- */
/* api: hamlet_dump_run over views no flag can make.                            */
/* --------------------------------------------------------------------------- */

/* 1 if the two files hold the same bytes, and some. */
static int same_file(const char *a, const char *b)
{
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    int ca = 0, cb = 0, same = 0;
    long n = 0;

    if (fa != NULL && fb != NULL) {
        do {
            ca = getc(fa);
            cb = getc(fb);
            n++;
        } while (ca == cb && ca != EOF);
        same = ca == cb && n > 1;
    }
    if (fa != NULL)
        fclose(fa);
    if (fb != NULL)
        fclose(fb);
    return same;
}

/* Line `want` (0 is the header) of a text file into out. 0, or -1. */
static int line_of(const char *path, int want, char *out, size_t cap)
{
    FILE *fp = fopen(path, "r");
    int i, got = -1;

    if (fp == NULL)
        return -1;
    for (i = 0; fgets(out, (int)cap, fp) != NULL; i++) {
        if (i == want) {
            out[strcspn(out, "\n")] = '\0';
            got = 0;
            break;
        }
    }
    fclose(fp);
    return got;
}

static int exists(const char *path)
{
    struct stat st;

    return stat(path, &st) == 0;
}

/* A file that holds the four letters "keep". 0, or -1. */
static int put_keep(const char *path)
{
    FILE *fp = fopen(path, "wb");
    int bad;

    if (fp == NULL)
        return -1;
    bad = fputs("keep", fp) == EOF;
    return fclose(fp) != 0 || bad ? -1 : 0;
}

/* 1 if the file still holds "keep" and nothing else. */
static int kept(const char *path)
{
    char buf[8];
    FILE *fp = fopen(path, "rb");
    size_t n;

    if (fp == NULL)
        return 0;
    n = fread(buf, 1, sizeof buf, fp);
    fclose(fp);
    return n == 4 && memcmp(buf, "keep", 4) == 0;
}

static int mode_api(const char *dir)
{
    static hamlet_view v, stale;
    static const long long times[] = { 10000, 10250, 12000 };
    static const long long back[] = { 12000, 10000 };
    static const long long twice[] = { 10000, 10000 };
    static const long long late[] = { HAMLET_DUMP_MS_MAX + 1 };
    static const long long early[] = { -1 };
    static const long long cycle1[] = { 13000 };
    static const long long at25[] = { 25000 };
    static char longdir[4200];
    char path[1024], other[1024], row[1200], want[1200], why[1200];
    char create[] = "create";
    char tiny[16];
    hamlet_dump_opts o;
    FILE *out;
    int rc, k;

    if (dir == NULL || strlen(dir) > 900)
        return fail(BAD_MODE, "usage: frame_dump api DIR");

    /* A view that was walked to tick 40 and then changed by hand: a
     * character is created in its world, which no flag can do. The
     * dump is of that view as it stands, not of a fresh one. */
    hamlet_view_open(&v, 1);
    hamlet_view_seek(&v, 40);
    if (!v.ready || v.w.tick != 40)
        return fail(SETUP_FAILED, "the view did not reach tick 40");
    (void)hamlet_world_command(&v.w, create);
    if (v.w.player == 0)
        return fail(SETUP_FAILED, "the create did not happen");
    snprintf(other, sizeof other, "%s/api-direct.ppm", dir);
    if (hamlet_view_write_ppm(&v, other, 0.0, 0.0) != 0)
        return fail(SETUP_FAILED, "the view's own frame was not written");
    /* Options that are all zeros but for the times and the place: no
     * drift, and a dim of 0, which is no dim. */
    memset(&o, 0, sizeof o);
    snprintf(path, sizeof path, "%s/api-a", dir);
    o.dir = path;
    o.at_ms = times;
    o.n = 3;
    snprintf(why, sizeof why, "untouched");
    rc = hamlet_dump_run(&v, &o, why, sizeof why);
    if (rc != 0 || strcmp(why, "untouched") != 0)
        return fail(1, "a dump of a sound view did not return 0 in silence");
    if (v.total_ticks != 48 || v.w.tick != 48 || v.cycle != 1)
        return fail(2, "the view was not left at the last time");
    snprintf(path, sizeof path, "%s/api-a/frame-00000.ppm", dir);
    if (!same_file(path, other))
        return fail(3, "the first frame is not the view's own frame");
    snprintf(path, sizeof path, "%s/api-a/index.tsv", dir);
    if (line_of(path, 1, row, sizeof row) != 0 ||
        strncmp(row, "0\t10.000\t1\t1\t40\t", 16) != 0 ||
        strstr(row, "\t0,0\t1.000\t-") == NULL ||
        line_of(path, 3, row, sizeof row) != 0 ||
        strncmp(row, "2\t12.000\t1\t1\t48\t", 16) != 0 ||
        line_of(path, 4, row, sizeof row) == 0)
        return fail(4, "the index is not the three rows of that view");

    /* The same times again: the view's clock is past the first, and a
     * dump never walks a view backwards. Nothing is made. */
    snprintf(path, sizeof path, "%s/api-b", dir);
    o.dir = path;
    rc = hamlet_dump_run(&v, &o, why, sizeof why);
    if (rc != -1 || strcmp(why, "time is before the view's clock") != 0)
        return fail(5, "a time before the view's clock was not refused");
    snprintf(other, sizeof other, "%s/api-b/index.tsv", dir);
    if (exists(other) || v.total_ticks != 48)
        return fail(6, "a refused dump wrote something or moved the view");

    /* Options that are not as the header describes them. */
    hamlet_view_open(&v, 1);
    o.at_ms = back;
    o.n = 2;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "times must ascend") != 0)
        return fail(7, "times that go back were not refused");
    o.at_ms = twice;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "times must ascend") != 0)
        return fail(7, "the same time twice was not refused");
    o.n = 1;
    o.at_ms = late;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "time out of range") != 0)
        return fail(7, "a time past the latest was not refused");
    o.at_ms = early;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "time out of range") != 0)
        return fail(7, "a time before 0 was not refused");
    o.at_ms = times;
    o.n = 0;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "bad frame count") != 0)
        return fail(8, "a dump of no frames was not refused");
    o.n = HAMLET_DUMP_MAX_FRAMES + 1;
    snprintf(why, sizeof why, "untouched");
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "bad frame count") != 0)
        return fail(9, "a dump of 100,000 frames was not refused");
    o.n = 3;
    o.dim_milli = -1;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "bad dim") != 0)
        return fail(10, "a dim under 0 was not refused");
    o.dim_milli = HAMLET_DUMP_DIM_FULL + 1;
    if (hamlet_dump_run(&v, &o, NULL, sizeof why) != -1)
        return fail(11, "a dim over 1 was not refused, or NULL was written");
    o.dim_milli = 0;
    o.at_ms = NULL;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "nothing to dump") != 0)
        return fail(11, "a dump with no times was not refused");
    o.at_ms = times;
    o.dim_milli = HAMLET_DUMP_DIM_FULL;
    o.drift_x = HAMLET_DUMP_DRIFT_MAX + 1;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "bad drift") != 0)
        return fail(12, "a drift of 65 pixels was not refused");
    o.drift_x = 0;
    o.drift_y = -HAMLET_DUMP_DRIFT_MAX - 1;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1)
        return fail(13, "a drift of -65 pixels was not refused");
    o.drift_y = 0;
    o.dir = NULL;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "nowhere to write the index") != 0)
        return fail(14, "a dump with no place for its index was not refused");
    snprintf(other, sizeof other, "%s/api-sheet.ppm", dir);
    o.sheet = other;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "nowhere to write the index") != 0)
        return fail(15, "a sheet with no index stream was not refused");
    if (hamlet_dump_run(NULL, &o, why, sizeof why) != -1 ||
        hamlet_dump_run(&v, NULL, why, sizeof why) != -1)
        return fail(16, "a NULL view or NULL options were not refused");
    /* A reason that does not fit where it is to go is cut, and says
     * so: "nothing to dump" in eight bytes. */
    memset(tiny, 'x', sizeof tiny);
    if (hamlet_dump_run(NULL, &o, tiny, 8) != -1 ||
        strcmp(tiny, "noth...") != 0 || tiny[8] != 'x')
        return fail(16, "a reason that did not fit was not cut with dots");
    if (hamlet_dump_run(NULL, &o, tiny, 16) != -1 ||
        strcmp(tiny, "nothing to dump") != 0)
        return fail(16, "a reason that just fits was cut");
    if (v.total_ticks != 0 || exists(other))
        return fail(17, "a refused dump moved the view or wrote a sheet");

    /* A sheet alone: no frame is written and the index goes to the
     * stream it was given. The wide drift is allowed and is named. */
    snprintf(path, sizeof path, "%s/api-index.tsv", dir);
    out = fopen(path, "w");
    if (out == NULL)
        return fail(SETUP_FAILED, "the index stream could not be opened");
    o.index = out;
    o.drift_x = -HAMLET_DUMP_DRIFT_MAX;
    o.drift_y = HAMLET_DUMP_DRIFT_MAX;
    rc = hamlet_dump_run(&v, &o, why, sizeof why);
    if (fclose(out) != 0 || rc != 0 || !exists(other))
        return fail(18, "a dump to a sheet and a stream failed");
    if (line_of(path, 1, row, sizeof row) != 0 ||
        strstr(row, "\t-64,64\t1.000\t0") == NULL ||
        strncmp(row, "0\t10.000\t1\t1\t40\t", 16) != 0)
        return fail(19, "the stream's index is not as the options say");

    /* The index alone, to a stream. Then a stream that cannot be
     * written: the dump stops at its first row, not at its last. */
    hamlet_view_open(&v, 1);
    o.sheet = NULL;
    o.drift_x = o.drift_y = 0;
    out = fopen(path, "w");
    if (out == NULL)
        return fail(SETUP_FAILED, "the index stream could not be opened");
    o.index = out;
    rc = hamlet_dump_run(&v, &o, why, sizeof why);
    if (fclose(out) != 0 || rc != 0 || v.total_ticks != 48)
        return fail(19, "a dump of the index alone failed");
    if (line_of(path, 3, row, sizeof row) != 0 ||
        strncmp(row, "2\t12.000\t1\t1\t48\t", 16) != 0 ||
        strstr(row, "\t0,0\t1.000\t-") == NULL)
        return fail(19, "the index alone is not the three rows");
    hamlet_view_open(&v, 1);
    out = fopen(path, "r");
    if (out == NULL)
        return fail(SETUP_FAILED, "the index could not be reopened");
    o.index = out;
    rc = hamlet_dump_run(&v, &o, why, sizeof why);
    fclose(out);
    o.index = NULL;
    if (rc != -1 || strcmp(why, "cannot write the index") != 0 ||
        v.total_ticks != 40)
        return fail(19, "a stream that cannot be written did not stop the dump");

    /* A view whose tables did not load has no world to dump. */
    hamlet_view_open(&stale, 1);
    stale.ready = 0;
    snprintf(path, sizeof path, "%s/api-stale", dir);
    o.dir = path;
    if (hamlet_dump_run(&stale, &o, why, sizeof why) != -1 ||
        strcmp(why, "failed to load defs") != 0 || exists(path))
        return fail(20, "a view with no tables was not refused");

    /* A stopped world is dumped as the monitor shows it, the title
     * alone, and the run says that it had stopped: 1, with the
     * reason. The frame is the view's own frame of that world. */
    hamlet_view_open(&v, 1);
    hamlet_view_seek(&v, 30);
    v.w.err = HAMLET_ERR_EVICT;
    snprintf(other, sizeof other, "%s/api-stopped.ppm", dir);
    if (hamlet_view_write_ppm(&v, other, 0.0, 0.0) != 0)
        return fail(SETUP_FAILED, "the stopped view's frame was not written");
    snprintf(path, sizeof path, "%s/api-c", dir);
    o.dir = path;
    o.sheet = NULL;
    o.index = NULL;
    rc = hamlet_dump_run(&v, &o, why, sizeof why);
    if (rc != 1 || strcmp(why, "world stopped: no scene to evict") != 0)
        return fail(21, "a stopped world's dump did not return 1 and say why");
    snprintf(path, sizeof path, "%s/api-c/frame-00002.ppm", dir);
    if (!same_file(path, other))
        return fail(22, "a stopped world's frame is not the title-only frame");
    snprintf(path, sizeof path, "%s/api-c/index.tsv", dir);
    snprintf(want, sizeof want, "2\t12.000\t1\t1\t30\t");
    if (line_of(path, 3, row, sizeof row) != 0 ||
        strncmp(row, want, strlen(want)) != 0)
        return fail(23, "a stopped world's rows do not show its frozen tick");

    /* A stopped world into a sheet and a stream is 1 as well, and
     * with no place for the reason it is still 1. */
    hamlet_view_open(&v, 1);
    hamlet_view_seek(&v, 30);
    v.w.err = HAMLET_ERR_EVICT;
    snprintf(path, sizeof path, "%s/api-stopped.tsv", dir);
    snprintf(other, sizeof other, "%s/api-stopped-sheet.ppm", dir);
    out = fopen(path, "w");
    if (out == NULL)
        return fail(SETUP_FAILED, "the index stream could not be opened");
    o.dir = NULL;
    o.sheet = other;
    o.index = out;
    rc = hamlet_dump_run(&v, &o, why, sizeof why);
    if (rc != 1 || strcmp(why, "world stopped: no scene to evict") != 0)
        return fail(23, "a stopped world's sheet did not return 1 and say why");
    hamlet_view_open(&v, 1);
    hamlet_view_seek(&v, 30);
    v.w.err = HAMLET_ERR_EVICT;
    o.sheet = NULL;
    rc = hamlet_dump_run(&v, &o, NULL, sizeof why);
    if (fclose(out) != 0 || rc != 1)
        return fail(23, "a stopped world with no place for the reason is not 1");
    o.index = NULL;
    snprintf(path, sizeof path, "%s/api-c", dir);
    o.dir = path;

    /* The directory of a dump is never written to twice, and a dump
     * that is refused leaves the sheet that was there as it was. */
    snprintf(other, sizeof other, "%s/api-old-sheet.ppm", dir);
    if (put_keep(other) != 0)
        return fail(SETUP_FAILED, "the old sheet could not be written");
    o.sheet = other;
    v.w.err = 0;
    hamlet_view_open(&v, 1);
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strncmp(why, "already holds a dump: ", 22) != 0)
        return fail(24, "a directory that holds a dump was written to again");
    if (!kept(other) || v.total_ticks != 0)
        return fail(25, "a refused dump emptied a sheet or moved the view");

    /* The sheet may go into the directory the dump makes. */
    snprintf(path, sizeof path, "%s/api-d", dir);
    snprintf(other, sizeof other, "%s/api-d/sheet.ppm", dir);
    o.n = 1;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != 0 || !exists(other))
        return fail(26, "a sheet in the dump's new directory was not written");
    snprintf(other, sizeof other, "%s/api-d/frame-00000.ppm", dir);
    if (!exists(other))
        return fail(26, "the frame beside that sheet was not written");

    /* A sheet that cannot be opened: the index and the directory that
     * were made for it are taken back. A directory that was there
     * before stays, empty. */
    hamlet_view_open(&v, 1);
    snprintf(path, sizeof path, "%s/api-e", dir);
    snprintf(other, sizeof other, "%s/api-none/sheet.ppm", dir);
    snprintf(want, sizeof want, "cannot write sheet: %s", other);
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, want) != 0)
        return fail(27, "a sheet with no place to go was not refused by name");
    if (exists(path))
        return fail(28, "a refused dump left its new directory behind");
    snprintf(path, sizeof path, "%s/api-f", dir);
    if (mkdir(path, 0777) != 0)
        return fail(SETUP_FAILED, "a directory could not be made");
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 || !exists(path))
        return fail(29, "a refused dump removed a directory it did not make");
    snprintf(row, sizeof row, "%s/api-f/index.tsv", dir);
    if (exists(row))
        return fail(30, "a refused dump left an index behind");

    /* The sheet cannot be the index. */
    snprintf(path, sizeof path, "%s/api-g", dir);
    snprintf(other, sizeof other, "%s/api-g/index.tsv", dir);
    snprintf(want, sizeof want, "the sheet is the index: %s", other);
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, want) != 0 || exists(path))
        return fail(31, "a sheet that is the index was not refused");

    /* A frame that is already there is left alone: the dump stops at
     * it, by name, and what it wrote before that stays. */
    snprintf(path, sizeof path, "%s/api-h", dir);
    snprintf(other, sizeof other, "%s/api-h/frame-00001.ppm", dir);
    if (mkdir(path, 0777) != 0 || put_keep(other) != 0)
        return fail(SETUP_FAILED, "a stale frame could not be made");
    o.sheet = NULL;
    o.n = 3;
    snprintf(want, sizeof want, "already there: %s", other);
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, want) != 0 || !kept(other))
        return fail(32, "a frame that was there was replaced, or not named");
    snprintf(other, sizeof other, "%s/api-h/frame-00000.ppm", dir);
    snprintf(row, sizeof row, "%s/api-h/index.tsv", dir);
    if (!exists(other) || !exists(row) || v.total_ticks != 41)
        return fail(33, "what a failed dump had written did not stay");

    /* A view in its second cycle, at display tick 650, and a time at
     * tick 52: before its clock, though past its world's own tick. */
    hamlet_view_open(&v, 1);
    hamlet_view_seek(&v, 650);
    if (v.cycle != 2 || v.w.tick != 50)
        return fail(SETUP_FAILED, "the view is not 50 ticks into cycle 2");
    snprintf(path, sizeof path, "%s/api-back", dir);
    o.dir = path;
    o.at_ms = cycle1;
    o.n = 1;
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "time is before the view's clock") != 0 ||
        v.total_ticks != 650 || v.cycle != 2 || exists(path))
        return fail(36, "a view in cycle 2 was walked back into cycle 1");

    /* A drifted frame is the view's own frame with that drift: down
     * and to the left, to the right alone, and up alone. */
    for (k = 0; k < 3; k++) {
        static const int drift[3][2] = { { -3, 5 }, { 9, 0 }, { 0, -7 } };

        hamlet_view_open(&v, 1);
        hamlet_view_seek(&v, 100);
        snprintf(other, sizeof other, "%s/api-drift%d.ppm", dir, k);
        if (hamlet_view_write_ppm(&v, other, (double)drift[k][0],
                                  (double)drift[k][1]) != 0)
            return fail(SETUP_FAILED, "a drifted frame was not written");
        snprintf(path, sizeof path, "%s/api-drift%d", dir, k);
        o.at_ms = at25;
        o.drift_x = drift[k][0];
        o.drift_y = drift[k][1];
        if (hamlet_dump_run(&v, &o, why, sizeof why) != 0)
            return fail(37, "a drifted dump failed");
        snprintf(path, sizeof path, "%s/api-drift%d/frame-00000.ppm", dir, k);
        if (!same_file(path, other))
            return fail(37, "a drifted frame is not the view's with that drift");
        snprintf(path, sizeof path, "%s/api-drift%d/index.tsv", dir, k);
        snprintf(want, sizeof want, "\t%d,%d\t1.000\t-", drift[k][0],
                 drift[k][1]);
        if (line_of(path, 1, row, sizeof row) != 0 ||
            strstr(row, want) == NULL)
            return fail(37, "a drifted row does not name its drift");
    }
    o.drift_x = o.drift_y = 0;
    o.at_ms = times;
    o.n = 3;

    /* A directory name with no room left for a frame's name. */
    memset(longdir, 'd', sizeof longdir - 1);
    memcpy(longdir, dir, strlen(dir));
    longdir[strlen(dir)] = '/';
    longdir[4080] = '\0';
    o.dir = longdir;
    hamlet_view_open(&v, 1);
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strcmp(why, "directory name too long") != 0)
        return fail(34, "a directory name of 4,080 bytes was not refused");
    longdir[4079] = '\0';
    if (hamlet_dump_run(&v, &o, why, sizeof why) != -1 ||
        strncmp(why, "cannot make directory: ", 23) != 0)
        return fail(35, "a name of 4,079 bytes was not left to the system");
    return 0;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";
    const char *a = argc > 2 ? argv[2] : NULL, *b = argc > 3 ? argv[3] : NULL;

    if (strcmp(mode, "state") == 0)
        return mode_state(a, b);
    if (strcmp(mode, "cycle-seed") == 0)
        return mode_cycle_seed(a, b);
    if (strcmp(mode, "geometry") == 0)
        return mode_geometry();
    if (strcmp(mode, "api") == 0)
        return mode_api(a);
    return fail(BAD_MODE, "usage: frame_dump state SEED TICK|"
                "cycle-seed BASE CYCLE|geometry|api DIR");
}
