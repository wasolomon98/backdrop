/*
 * hamlet_dump.c -- a dump of display frames (working name).
 * Provides: hamlet_dump_run, the frame, index and contact-sheet
 * writer over an open view; vigil's drift; the sheet's geometry.
 * Assumptions: ISO C99, libm, and POSIX for open_memstream (the
 * world's dump as bytes), open with O_EXCL (an index or a frame is
 * made, never replaced), mkdir, and stat (is the sheet the index?).
 * A frame is 1920x1080 and its PPM is built in memory, hashed, and
 * written with one call. No floats reach the frames but vigil's
 * drift, which is rounded to whole pixels first.
 */

/* Local Headers */
#include "hamlet_dump.h"
#include "hamlet_sha256.h"

/* Standard Headers */
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FW HAMLET_FRAME_W
#define FH HAMLET_FRAME_H
#define TW HAMLET_DUMP_TILE_W
#define TH HAMLET_DUMP_TILE_H
#define GUT HAMLET_DUMP_GUTTER
#define COLS HAMLET_DUMP_SHEET_COLS
#define TILES HAMLET_DUMP_SHEET_TILES
#define PPM_HEAD 17             /* "P6\n1920 1080\n255\n" */
#define PATH_CAP 4096           /* a path the dump builds, with its NUL */

/* Everything one run holds, so that one function can let go of it. */
typedef struct {
    uint32_t *px;               /* the frame as the view draws it */
    unsigned char *ppm;         /* the frame as a PPM file */
    size_t ppm_len;
    unsigned char *sheet;       /* the sheet's pixels, RGB */
    int sheet_h;
    FILE *sheet_fp;             /* opened first, written last */
    FILE *index;                /* where the rows go */
    int index_ours;             /* 1 if run opened it */
    int made_dir;               /* 1 if run made the directory */
    unsigned char dim[256];     /* a channel, dimmed */
} dump;

/* The reason into why, if there is a why: "what", or "what: which".
 * One that does not fit is cut and ends in "...". Returns -1. */
static int fail(char *why, size_t cap, const char *what, const char *which)
{
    int n;

    if (why == NULL || cap == 0)
        return -1;
    if (which != NULL)
        n = snprintf(why, cap, "%s: %s", what, which);
    else
        n = snprintf(why, cap, "%s", what);
    if ((n < 0 || (size_t)n >= cap) && cap >= 4)
        memcpy(why + cap - 4, "...", 4);
    return -1;
}

static int ceil_div(int a, int b)
{
    return (a + b - 1) / b;
}

int hamlet_dump_sheet_every(int n)
{
    return n > 0 ? ceil_div(n, TILES) : 1;
}

int hamlet_dump_sheet_height(int n)
{
    int tiles = n > 0 ? ceil_div(n, hamlet_dump_sheet_every(n)) : 0;

    return GUT + ceil_div(tiles, COLS) * (TH + GUT);
}

void hamlet_dump_vigil_drift(long long t_ms, int *dx, int *dy)
{
    double theta = ((double)t_ms / 1000.0 / 60.0) / 8.0;

    *dx = (int)lround(8.0 * cos(theta));
    *dy = (int)lround(8.0 * sin(theta));
}

/* The frame in d->px as PPM bytes in d->ppm, dimmed. The layout is
 * hamlet_view_write_ppm's, so that an undimmed frame is its file. */
static void frame_to_ppm(dump *d)
{
    unsigned char *out = d->ppm + PPM_HEAD;
    size_t i, n = (size_t)FW * (size_t)FH;

    for (i = 0; i < n; i++) {
        uint32_t c = d->px[i];

        *out++ = d->dim[(c >> 16) & 255];
        *out++ = d->dim[(c >> 8) & 255];
        *out++ = d->dim[c & 255];
    }
}

/* A quarter-size copy of the frame in d->ppm into tile `tile` of the
 * sheet. Each pixel is the mean of a 4x4 block, rounded to nearest:
 * (sum + 8) >> 4. */
static void tile_from_ppm(dump *d, int tile)
{
    const unsigned char *src = d->ppm + PPM_HEAD;
    int ox = GUT + (tile % COLS) * (TW + GUT);
    int oy = GUT + (tile / COLS) * (TH + GUT);
    int x, y, i, j, c;

    for (y = 0; y < TH; y++) {
        unsigned char *out = d->sheet +
            ((size_t)(oy + y) * HAMLET_DUMP_SHEET_W + (size_t)ox) * 3;

        for (x = 0; x < TW; x++) {
            unsigned sum[3] = { 0, 0, 0 };

            for (j = 0; j < 4; j++) {
                const unsigned char *p = src +
                    ((size_t)(4 * y + j) * FW + (size_t)(4 * x)) * 3;

                for (i = 0; i < 4; i++) {
                    for (c = 0; c < 3; c++)
                        sum[c] += p[3 * i + c];
                }
            }
            for (c = 0; c < 3; c++)
                *out++ = (unsigned char)((sum[c] + 8) >> 4);
        }
    }
}

/* The world's dump text, hashed. 0, or -1 if the text could not be
 * gathered. */
static int state_hash(const hamlet_world *w, char hex[HAMLET_SHA256_HEX])
{
    char *text = NULL;
    size_t len = 0;
    FILE *mem = open_memstream(&text, &len);

    if (mem == NULL)
        return -1;
    hamlet_world_dump(w, mem);
    if (fclose(mem) != 0) {
        free(text);
        return -1;
    }
    hamlet_sha256_of(text, len, hex);
    free(text);
    return 0;
}

/* Write len bytes to a file that must not exist yet. 0; -1 if it could
 * not be written whole, and then it is not left behind; -2 if it is
 * already there, and it is left alone. */
static int write_new_file(const char *path, const unsigned char *bytes,
                          size_t len)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    FILE *fp;
    int bad;

    if (fd < 0)
        return errno == EEXIST ? -2 : -1;
    fp = fdopen(fd, "wb");
    if (fp == NULL) {
        close(fd);
        unlink(path);
        return -1;
    }
    bad = fwrite(bytes, 1, len, fp) != len;
    if (fclose(fp) != 0)
        bad = 1;
    if (bad)
        unlink(path);
    return bad ? -1 : 0;
}

/* The sheet as a PPM into its file, which is closed. 0 or -1. */
static int write_sheet(dump *d)
{
    FILE *fp = d->sheet_fp;
    size_t len = (size_t)HAMLET_DUMP_SHEET_W * (size_t)d->sheet_h * 3;
    int bad;

    d->sheet_fp = NULL;
    bad = fprintf(fp, "P6\n%d %d\n255\n", HAMLET_DUMP_SHEET_W, d->sheet_h) < 0;
    if (fwrite(d->sheet, 1, len, fp) != len)
        bad = 1;
    if (fclose(fp) != 0)
        bad = 1;
    return bad ? -1 : 0;
}

/* Make dir if it is not there and open dir/index.tsv, which must not
 * exist yet. *made says whether the directory is new. NULL with the
 * reason in why, and then nothing is left behind. (The path fits:
 * check() tried a longer one.) */
static FILE *open_index(const char *dir, int *made, char *why, size_t cap)
{
    char path[PATH_CAP];
    struct stat st;
    FILE *fp;
    int fd, exists;

    *made = 0;
    snprintf(path, sizeof path, "%s/index.tsv", dir);
    if (mkdir(dir, 0777) == 0) {
        *made = 1;
    } else if (errno != EEXIST) {
        fail(why, cap, "cannot make directory", dir);
        return NULL;
    } else if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
        fail(why, cap, "not a directory", dir);
        return NULL;
    }
    fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        exists = errno == EEXIST;
        if (*made)
            rmdir(dir);
        fail(why, cap, exists ? "already holds a dump" : "cannot write",
             exists ? dir : path);
        return NULL;
    }
    fp = fdopen(fd, "w");
    if (fp == NULL) {
        close(fd);
        unlink(path);
        if (*made)
            rmdir(dir);
        fail(why, cap, "cannot write", path);
    }
    return fp;
}

/* Take back what open_index made: the index, still empty, and the
 * directory if it was new. */
static void drop_index(dump *d, const char *dir)
{
    char path[PATH_CAP];

    fclose(d->index);
    d->index = NULL;
    snprintf(path, sizeof path, "%s/index.tsv", dir);
    unlink(path);
    if (d->made_dir)
        rmdir(dir);
}

/* 1 if path names the file that fp has open. */
static int is_open_file(const char *path, FILE *fp)
{
    struct stat a, b;

    return stat(path, &a) == 0 && fstat(fileno(fp), &b) == 0 &&
           a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

/* 0 if o can be run on v, else -1 with the reason. */
static int check(const hamlet_view *v, const hamlet_dump_opts *o,
                 char *why, size_t cap)
{
    char longest[PATH_CAP];
    int i, n;

    if (v == NULL || o == NULL || o->at_ms == NULL)
        return fail(why, cap, "nothing to dump", NULL);
    if (o->n < 1 || o->n > HAMLET_DUMP_MAX_FRAMES)
        return fail(why, cap, "bad frame count", NULL);
    if (o->dir == NULL && o->index == NULL)
        return fail(why, cap, "nowhere to write the index", NULL);
    if (o->dir != NULL) {
        /* The longest path the dump will build. If this one fits, so
         * do the index's and every frame's. */
        n = snprintf(longest, sizeof longest, "%s/frame-%05d.ppm", o->dir,
                     HAMLET_DUMP_MAX_FRAMES);
        if (n < 0 || (size_t)n >= sizeof longest)
            return fail(why, cap, "directory name too long", NULL);
    }
    for (i = 0; i < o->n; i++) {
        if (o->at_ms[i] < 0 || o->at_ms[i] > HAMLET_DUMP_MS_MAX)
            return fail(why, cap, "time out of range", NULL);
        if (i > 0 && o->at_ms[i] <= o->at_ms[i - 1])
            return fail(why, cap, "times must ascend", NULL);
    }
    if (o->dim_milli < 0 || o->dim_milli > HAMLET_DUMP_DIM_FULL)
        return fail(why, cap, "bad dim", NULL);
    if (!o->drift_vigil &&
        (o->drift_x < -HAMLET_DUMP_DRIFT_MAX ||
         o->drift_x > HAMLET_DUMP_DRIFT_MAX ||
         o->drift_y < -HAMLET_DUMP_DRIFT_MAX ||
         o->drift_y > HAMLET_DUMP_DRIFT_MAX))
        return fail(why, cap, "bad drift", NULL);
    if (!v->ready)
        return fail(why, cap, "failed to load defs", NULL);
    if (o->at_ms[0] * HAMLET_TICK_HZ / 1000 < v->total_ticks)
        return fail(why, cap, "time is before the view's clock", NULL);
    return 0;
}

static void release(dump *d)
{
    free(d->px);
    free(d->ppm);
    free(d->sheet);
    if (d->sheet_fp != NULL)
        fclose(d->sheet_fp);
    if (d->index != NULL && d->index_ours)
        fclose(d->index);
}

int hamlet_dump_run(hamlet_view *v, const hamlet_dump_opts *o,
                    char *why, size_t cap)
{
    dump d;
    char path[PATH_CAP], state[HAMLET_SHA256_HEX], frame[HAMLET_SHA256_HEX];
    const char *reason, *stopped = NULL;
    size_t sheet_len;
    int i, every, dim, dx, dy, tile, wrote;

    if (check(v, o, why, cap) != 0)
        return -1;
    memset(&d, 0, sizeof d);
    every = hamlet_dump_sheet_every(o->n);
    d.sheet_h = hamlet_dump_sheet_height(o->n);
    d.ppm_len = PPM_HEAD + (size_t)FW * (size_t)FH * 3;
    d.px = calloc((size_t)FW * (size_t)FH, sizeof *d.px);
    d.ppm = malloc(d.ppm_len);
    sheet_len = (size_t)HAMLET_DUMP_SHEET_W * (size_t)d.sheet_h * 3;
    if (o->sheet != NULL)
        d.sheet = malloc(sheet_len);
    if (d.px == NULL || d.ppm == NULL ||
        (o->sheet != NULL && d.sheet == NULL)) {
        release(&d);
        return fail(why, cap, "out of memory", NULL);
    }
    memcpy(d.ppm, "P6\n1920 1080\n255\n", PPM_HEAD);
    dim = o->dim_milli != 0 ? o->dim_milli : HAMLET_DUMP_DIM_FULL;
    for (i = 0; i < 256; i++)
        d.dim[i] = (unsigned char)((i * dim + 500) / 1000);
    if (d.sheet != NULL) {
        /* bg_alt, dimmed like the frames it will frame. */
        for (i = 0; (size_t)i < sheet_len; i += 3) {
            d.sheet[i] = d.dim[(HAMLET_COL_BG_ALT >> 16) & 255];
            d.sheet[i + 1] = d.dim[(HAMLET_COL_BG_ALT >> 8) & 255];
            d.sheet[i + 2] = d.dim[HAMLET_COL_BG_ALT & 255];
        }
    }
    /* Both outputs are opened before anything is written, so that a
     * place that cannot be written to is refused with nothing done:
     * the index first, since the sheet may go into the new directory,
     * and it is taken back if the sheet cannot be opened. */
    if (o->dir != NULL) {
        d.index = open_index(o->dir, &d.made_dir, why, cap);
        d.index_ours = 1;
        if (d.index == NULL) {
            release(&d);
            return -1;
        }
    } else {
        d.index = o->index;
    }
    if (o->sheet != NULL) {
        if (o->dir != NULL && is_open_file(o->sheet, d.index)) {
            drop_index(&d, o->dir);
            release(&d);
            return fail(why, cap, "the sheet is the index", o->sheet);
        }
        d.sheet_fp = fopen(o->sheet, "wb");
        if (d.sheet_fp == NULL) {
            if (o->dir != NULL)
                drop_index(&d, o->dir);
            release(&d);
            return fail(why, cap, "cannot write sheet", o->sheet);
        }
    }
    fprintf(d.index, "n\tt_sec\tcycle\tseed\ttick\tstate_hash\t"
            "frame_sha256\tdrift\tdim\ttile\n");

    for (i = 0; i < o->n; i++) {
        long long ms = o->at_ms[i];

        hamlet_view_seek(v, ms * HAMLET_TICK_HZ / 1000);
        if (!v->ready) {
            release(&d);
            return fail(why, cap, "failed to load defs", NULL);
        }
        if (stopped == NULL && hamlet_world_error(&v->w, &reason) != 0)
            stopped = reason;
        dx = o->drift_x;
        dy = o->drift_y;
        if (o->drift_vigil)
            hamlet_dump_vigil_drift(ms, &dx, &dy);
        hamlet_view_draw(v, d.px, FW, FH, FW * 4, (double)dx, (double)dy);
        frame_to_ppm(&d);
        hamlet_sha256_of(d.ppm, d.ppm_len, frame);
        if (state_hash(&v->w, state) != 0) {
            release(&d);
            return fail(why, cap, "out of memory", NULL);
        }
        if (o->dir != NULL) {
            /* It fits: check() tried the longest. */
            snprintf(path, sizeof path, "%s/frame-%05d.ppm", o->dir, i);
            wrote = write_new_file(path, d.ppm, d.ppm_len);
            if (wrote != 0) {
                release(&d);
                return fail(why, cap, wrote == -2 ? "already there" :
                            "cannot write frame", path);
            }
        }
        tile = -1;
        if (d.sheet != NULL && i % every == 0) {
            tile = i / every;
            tile_from_ppm(&d, tile);
        }
        fprintf(d.index, "%d\t%lld.%03lld\t%d\t%d\t%lld\t%s\t%s\t%d,%d\t"
                "%d.%03d\t", i, ms / 1000, ms % 1000, v->cycle, v->w.seed,
                v->w.tick, state, frame, dx, dy, dim / 1000, dim % 1000);
        if (tile >= 0)
            fprintf(d.index, "%d\n", tile);
        else
            fprintf(d.index, "-\n");
        /* A row is out as soon as its frame is: the index of a dump
         * that stops here names what is there, and a stream that
         * cannot be written stops the dump at once. */
        if (fflush(d.index) != 0 || ferror(d.index)) {
            release(&d);
            return fail(why, cap, "cannot write the index", NULL);
        }
    }

    if (d.sheet != NULL && write_sheet(&d) != 0) {
        release(&d);
        return fail(why, cap, "cannot write sheet", o->sheet);
    }
    if (d.index_ours) {
        d.index_ours = 0;
        if (fclose(d.index) != 0) {
            release(&d);
            return fail(why, cap, "cannot write the index", NULL);
        }
    }
    release(&d);
    if (stopped != NULL) {
        fail(why, cap, "world stopped", stopped);
        return 1;
    }
    return 0;
}
