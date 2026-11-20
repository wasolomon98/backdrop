/*
 * tools/plate_view.c -- hamlet-view: the plate in the round, drawn
 * through sigl onto whatever sigl can reach (request E1-01a).
 *
 * A plate is made from a seed and run; frames of it go to a surface
 * or a target that sigl names (include/sigl.h): a PPM, sigl's shared
 * canvas, which spellbook's frame presents on the Wayland display,
 * or a GIF. The drawing is tools/plate_draw.c's. This file is flags,
 * the loop and the pace; with the shared canvas it reads the wall
 * clock to keep the pace, and the plate does not.
 *
 * The shared canvas is written as backdrop writes it, which is the
 * house's way: the canvas that is there is taken at its own size;
 * a frame is drawn off to the side and copied in in one go, since a
 * presenter may read the canvas at any moment; and if frame replaces
 * the canvas file (a new size), the next frame sees the new inode
 * and reopens, so the two may start in either order. SIGINT and
 * SIGTERM finish the frame in hand and leave.
 *
 * Not part of `make` or of what vigil links: `make view` builds it
 * where sigl is. ISO C99 and POSIX (nanosleep, clock_gettime, isatty,
 * signal, stat, strdup).
 */

/* Local Headers */
#include "plate_draw.h"

/* Standard Headers */
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define PROG "hamlet-view"

enum {
    OUT_PPM_STREAM = 0,         /* ppm:-    every frame, back to back */
    OUT_PPM_FILE,               /* ppm:PATH the last frame */
    OUT_SHM,                    /* shm:...  every frame, at a pace */
    OUT_GIF                     /* gif:PATH every frame */
};

typedef struct {
    uint32_t seed;
    long long ticks, days;      /* -1: not given */
    long every;                 /* ticks between two frames */
    long speed;                 /* times the pace of bodies */
    int tile;
    int have_at, at_x, at_y;
    int w, h;
    const char *out;
    const char *edition;
} options;

static volatile sig_atomic_t stop;      /* asked to leave */

static void on_stop(int sig)
{
    (void)sig;
    stop = 1;
}

/* The inode behind the canvas file; 0 for no file, or no path. frame
 * replaces the canvas by rename, so another inode means the picture
 * on the screen is another file than the one mapped here. */
static ino_t canvas_inode(const char *path)
{
    struct stat st;

    return path != NULL && stat(path, &st) == 0 ? st.st_ino : 0;
}

/* Copies a finished picture into a surface's canvas, row by row. */
static void copy_in(sigl_canvas *to, const sigl_canvas *from)
{
    int y;

    for (y = 0; y < to->h && y < from->h; y++)
        memcpy(sigl_px(to, 0, y), sigl_px(from, 0, y),
               (size_t)(to->w < from->w ? to->w : from->w) * 4);
}

static void usage(FILE *out)
{
    fputs("usage: hamlet-view [--seed N] (--ticks N | --days N) [--every N]"
          " [--speed N]\n"
          "                   [--tile N] [--at X,Y] [-s WxH] [-o HINT]"
          " [--edition NAME]\n"
          "       hamlet-view -h | --help\n", out);
}

static void help(void)
{
    usage(stdout);
    fputs("Makes the plate of a seed, runs it for N ticks or N days of the\n"
          "calendar, and draws it in the round through sigl: a frame as it\n"
          "is made and one after every --every ticks (4).\n"
          "  -o HINT     where the frames go, as sigl names it:\n"
          "                ppm:-      every frame on stdout, back to back\n"
          "                           (the default)\n"
          "                ppm:PATH   the last frame, in a file\n"
          "                shm:       sigl's shared canvas, which frame\n"
          "                shm:PATH   presents; drawn at the canvas's own\n"
          "                           size, at --speed times the pace of\n"
          "                           bodies (40; 1 to 1000)\n"
          "                gif:PATH   every frame, as a looping GIF at\n"
          "                           that pace\n"
          "  -s WxH      the picture, in pixels (1280x720), where the\n"
          "              surface has no size of its own\n"
          "  --tile N    pixels across a tile: 8 to 128, a multiple of 8\n"
          "              (16)\n"
          "  --at X,Y    the tile at the middle (the founding spot)\n"
          "The view is from the south-west and above. Reads no stdin.\n",
          stdout);
}

static int refuse(const char *what, const char *arg)
{
    if (arg != NULL)
        fprintf(stderr, PROG ": %s: %s\n", what, arg);
    else
        fprintf(stderr, PROG ": %s\n", what);
    return 1;
}

/* A whole number from lo to hi, written plainly. */
static int number(const char *s, long long lo, long long hi, long long *out)
{
    char *end;
    long long v;

    if (s == NULL || s[0] == '\0' || s[0] == '+' || s[0] == ' ')
        return -1;
    errno = 0;
    v = strtoll(s, &end, 10);
    if (*end != '\0' || errno == ERANGE || v < lo || v > hi)
        return -1;
    *out = v;
    return 0;
}

/* Two whole numbers with a mark between them: "1280x720", "-3,12". */
static int pair(const char *s, char mark, long long lo, long long hi,
                long long *a, long long *b)
{
    const char *m = s == NULL ? NULL : strchr(s + (s[0] == '-'), mark);
    char left[32];

    if (m == NULL || m == s || (size_t)(m - s) >= sizeof left)
        return -1;
    memcpy(left, s, (size_t)(m - s));
    left[m - s] = '\0';
    return number(left, lo, hi, a) != 0 || number(m + 1, lo, hi, b) != 0
               ? -1 : 0;
}

static int out_kind(const char *hint)
{
    if (strcmp(hint, "ppm:-") == 0)
        return OUT_PPM_STREAM;
    if (strncmp(hint, "ppm:", 4) == 0 && hint[4] != '\0')
        return OUT_PPM_FILE;
    if (strncmp(hint, "shm:", 4) == 0)
        return OUT_SHM;
    if (strncmp(hint, "gif:", 4) == 0 && hint[4] != '\0')
        return OUT_GIF;
    return -1;
}

/* Sleeps until a moment of the monotonic clock, and moves the moment
 * on by ms for the next frame. */
static void pace(struct timespec *next, long ms)
{
    struct timespec now;

    next->tv_nsec += (ms % 1000) * 1000000L;
    next->tv_sec += ms / 1000 + next->tv_nsec / 1000000000L;
    next->tv_nsec %= 1000000000L;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return;
    if (now.tv_sec > next->tv_sec ||
        (now.tv_sec == next->tv_sec && now.tv_nsec >= next->tv_nsec)) {
        *next = now;            /* behind: do not try to catch up */
        return;
    }
    now.tv_sec = next->tv_sec - now.tv_sec;
    now.tv_nsec = next->tv_nsec - now.tv_nsec;
    if (now.tv_nsec < 0) {
        now.tv_sec--;
        now.tv_nsec += 1000000000L;
    }
    nanosleep(&now, NULL);
}

static int run(const options *o)
{
    const hamlet_tab_time *tm;
    hamlet_plate p;
    plate_view v;
    sigl_surface *surface = NULL;
    sigl_target *target = NULL;
    sigl_canvas *own = NULL;
    sigl_palette pal;
    struct timespec next;
    char *path = NULL;          /* the shared canvas's file, to watch */
    ino_t ino = 0;
    long long ticks, i;
    long frame_ms;
    int kind = out_kind(o->out), why, rc = 0;

    if (plate_draw_load() != 0)
        return refuse("failed to load defs", NULL);
    tm = hamlet_tab_time_get();
    if (o->edition != NULL && hamlet_tab_edition_id(o->edition) < 0)
        return refuse("no such edition", o->edition);
    if (o->days >= 0 && o->days > HAMLET_PLATE_TICKS_MAX / tm->ticks_per_day)
        return refuse("bad days", "too many");
    ticks = o->days >= 0 ? o->days * tm->ticks_per_day : o->ticks;
    if (hamlet_plate_open(&p, o->seed, o->edition, &why) != 0)
        return refuse("no plate for that seed", hamlet_plate_error_text(why));
    if (o->have_at)
        plate_view_at(&p, o->tile, o->at_x, o->at_y, &v);
    else
        plate_view_home(&p, o->tile, &v);
    /* A frame lasts as long as its ticks do, at the pace asked for. */
    frame_ms = o->every * tm->tick_ms / o->speed;
    if (frame_ms < 1)
        frame_ms = 1;
    if (kind == OUT_GIF) {
        own = sigl_canvas_alloc(o->w, o->h);
        if (own == NULL || plate_draw_palette(&pal) != 0 ||
            (target = sigl_target_open(o->out, 0, &pal)) == NULL)
            rc = refuse("cannot open the target", o->out);
    } else {
        if (kind == OUT_SHM && sigl_shm_path(o->out + 4) != NULL)
            path = strdup(sigl_shm_path(o->out + 4));
        /* The inode before the open: a canvas replaced between the
         * two is then caught at the first frame, and never missed. */
        ino = canvas_inode(path);
        surface = sigl_open(o->w, o->h, o->out);
        if (surface == NULL)
            rc = refuse("cannot open the surface", o->out);
    }
    if (kind == OUT_SHM) {
        signal(SIGINT, on_stop);
        signal(SIGTERM, on_stop);
    }
    clock_gettime(CLOCK_MONOTONIC, &next);
    for (i = 0; rc == 0 && !stop && i <= ticks; i++) {
        sigl_canvas *f;

        if (i > 0 && hamlet_plate_tick(&p) != 0) {
            fprintf(stderr, PROG ": the plate stopped at tick %lld: %s\n",
                    p.tick,
                    hamlet_plate_error_text(hamlet_plate_error(&p, NULL)));
            rc = 1;
            break;
        }
        /* A file holds its latest frame: the last is the one drawn. */
        if (kind == OUT_PPM_FILE ? i != ticks : i % o->every != 0)
            continue;
        if (kind == OUT_SHM && canvas_inode(path) != ino) {
            /* frame made a new canvas: follow it. */
            ino = canvas_inode(path);
            sigl_close(surface);
            surface = sigl_open(o->w, o->h, o->out);
            if (surface == NULL) {
                rc = refuse("cannot reopen the surface", o->out);
                break;
            }
        }
        /* The surface's canvas is asked for afresh: a shared one has
         * its own size, and another page after each present. */
        f = kind == OUT_GIF ? own : sigl_surface_canvas(surface);
        if (kind == OUT_SHM) {
            /* Off to the side, then in at once. */
            if (own == NULL || own->w != f->w || own->h != f->h) {
                sigl_canvas_free(own);
                own = sigl_canvas_alloc(f->w, f->h);
            }
            if (own == NULL) {
                rc = refuse("cannot draw", "out of memory");
                break;
            }
            if (plate_draw(&p, &v, own) == 0)
                copy_in(f, own);
            else
                rc = refuse("cannot draw", strerror(errno));
            if (rc == 0 && sigl_present(surface) != 0)
                rc = refuse("cannot present a frame", strerror(errno));
        } else if (plate_draw(&p, &v, f) != 0) {
            rc = refuse("cannot draw", strerror(errno));
        } else if (kind == OUT_GIF) {
            long cs = frame_ms / 10;

            if (sigl_target_write(target, f, (unsigned)(cs < 2 ? 2 : cs)) != 0)
                rc = refuse("cannot write a frame", o->out);
        } else if (sigl_present(surface) != 0) {
            rc = refuse("cannot present a frame", strerror(errno));
        }
        if (kind == OUT_SHM && rc == 0)
            pace(&next, frame_ms);
    }
    if (target != NULL && sigl_target_close(target) != 0 && rc == 0)
        rc = refuse("cannot finish the target", o->out);
    sigl_close(surface);
    sigl_canvas_free(own);
    free(path);
    hamlet_plate_close(&p);
    return rc;
}

int main(int argc, char **argv)
{
    options o;
    long long a, b;
    int i;

    memset(&o, 0, sizeof o);
    o.seed = 1;
    o.ticks = o.days = -1;
    o.every = 4;
    o.speed = 40;
    o.tile = 16;
    o.w = 1280;
    o.h = 720;
    o.out = "ppm:-";
    for (i = 1; i < argc; i++) {
        const char *f = argv[i], *val = i + 1 < argc ? argv[i + 1] : NULL;

        if (strcmp(f, "-h") == 0 || strcmp(f, "--help") == 0) {
            help();
            return 0;
        }
        if (strcmp(f, "--seed") != 0 && strcmp(f, "--ticks") != 0 &&
            strcmp(f, "--days") != 0 && strcmp(f, "--every") != 0 &&
            strcmp(f, "--speed") != 0 && strcmp(f, "--tile") != 0 &&
            strcmp(f, "--at") != 0 && strcmp(f, "-s") != 0 &&
            strcmp(f, "-o") != 0 && strcmp(f, "--edition") != 0) {
            refuse(f[0] == '-' ? "unknown flag" : "unexpected operand", f);
            usage(stderr);
            return 1;
        }
        if (val == NULL)
            return refuse("missing value for", f);
        i++;
        if (strcmp(f, "--seed") == 0) {
            if (number(val, 0, 4294967295LL, &a) != 0)
                return refuse("bad seed", val);
            o.seed = (uint32_t)a;
        } else if (strcmp(f, "--ticks") == 0) {
            if (number(val, 0, HAMLET_PLATE_TICKS_MAX, &o.ticks) != 0)
                return refuse("bad ticks", val);
        } else if (strcmp(f, "--days") == 0) {
            if (number(val, 0, INT_MAX, &o.days) != 0)
                return refuse("bad days", val);
        } else if (strcmp(f, "--every") == 0) {
            if (number(val, 1, 1000000, &a) != 0)
                return refuse("bad every, want 1 to 1000000 ticks", val);
            o.every = (long)a;
        } else if (strcmp(f, "--speed") == 0) {
            if (number(val, 1, 1000, &a) != 0)
                return refuse("bad speed, want 1 to 1000", val);
            o.speed = (long)a;
        } else if (strcmp(f, "--tile") == 0) {
            if (number(val, PLATE_DRAW_TILE_MIN, PLATE_DRAW_TILE_MAX, &a) != 0 ||
                a % 8 != 0)
                return refuse("bad tile, want 8 to 128 in eights", val);
            o.tile = (int)a;
        } else if (strcmp(f, "--at") == 0) {
            if (pair(val, ',', -100000, 100000, &a, &b) != 0)
                return refuse("bad place, want X,Y", val);
            o.have_at = 1;
            o.at_x = (int)a;
            o.at_y = (int)b;
        } else if (strcmp(f, "-s") == 0) {
            if (pair(val, 'x', 1, SIGL_SIDE_MAX, &a, &b) != 0)
                return refuse("bad size, want WxH", val);
            o.w = (int)a;
            o.h = (int)b;
        } else if (strcmp(f, "-o") == 0) {
            if (out_kind(val) < 0)
                return refuse("bad hint, want ppm:-, ppm:PATH, shm:, "
                              "shm:PATH or gif:PATH", val);
            o.out = val;
        } else {
            o.edition = val;
        }
    }
    if ((o.ticks >= 0) == (o.days >= 0)) {
        refuse("takes one of --ticks N and --days N", NULL);
        usage(stderr);
        return 1;
    }
    if (out_kind(o.out) == OUT_PPM_STREAM && isatty(STDOUT_FILENO))
        return refuse("stdout is a terminal: name a surface with -o, or "
                      "pipe the frames", NULL);
    return run(&o);
}
