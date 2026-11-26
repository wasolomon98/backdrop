/*
 * tools/plate_view.c -- hamlet-view: the plate in the round, drawn
 * through sigl onto whatever sigl can reach (request E1-01a).
 *
 * A plate is made from a seed and run; frames of it go to a surface
 * or a target that sigl names (include/sigl.h): a PPM, sigl's shared
 * canvas, which spellbook's frame presents on the Wayland display,
 * or a GIF. The drawing is tools/plate_draw.c's. This file is flags,
 * the loop and the pace; with the shared canvas it reads the wall
 * clock to keep the pace, and the plate does not. --delay sets a
 * frame's time in milliseconds; --frames-per-tick draws that many
 * poses through each stretch of --every ticks, interpolating the
 * millimetre points in integers, and does not change the tick;
 * --loop restarts the seed when the
 * plate is halted, after a short settle, and says so on stderr.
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
    long long from;             /* the first tick drawn (0) */
    long speed;                 /* times the pace of bodies */
    long delay;                 /* ms a frame is shown; -1: from every/speed */
    int loop;                   /* 1: restart the seed when the plate halts */
    long frames_per_tick;       /* poses through each --every stretch */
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
          "                   [--delay N] [--loop] [--frames-per-tick N]"
          " [--tile N]\n"
          "                   [--at X,Y] [-s WxH] [-o HINT] [--edition NAME]\n"
          "                   [--from N]\n"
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
          "                           that pace, or at --delay\n"
          "  --delay N   milliseconds a frame is held (20 to 60000).\n"
          "              The default is --every times a tick, over\n"
          "              --speed. 240 is a calm watch of the demo.\n"
          "  --from N    the plate runs from the seed, but frames are\n"
          "              drawn only from tick N on (0), then every\n"
          "              --every ticks after it: to watch one thing\n"
          "              without the long wait before it\n"
          "  --loop      when the stockpile is full and every creature\n"
          "              has halted, restart from the seed after a\n"
          "              short settle, and say so on stderr\n"
          "  --frames-per-tick N\n"
          "              poses drawn through each stretch of --every\n"
          "              ticks (1 to 32; 1). Bodies are drawn at their\n"
          "              millimetre points; N > 1 interpolates from the\n"
          "              last frame's point to the current one, in\n"
          "              integers, and does not change the tick. 4 at\n"
          "              --delay 240 is a smooth watch of a walk.\n"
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

enum {
    DELAY_MIN_MS = 20,
    DELAY_MAX_MS = 60000,
    FRAMES_PER_TICK_MAX = 32
};

/* A frame lasts as long as its ticks do, at the pace asked for, or
 * --delay milliseconds when that flag is given. */
static long view_frame_ms(const options *o, const hamlet_tab_time *tm)
{
    long frame_ms;

    if (o->delay >= 0)
        return o->delay;
    frame_ms = o->every * tm->tick_ms / o->speed;
    if (frame_ms < 1)
        frame_ms = 1;
    return frame_ms;
}

static unsigned gif_cs(long frame_ms)
{
    long cs = frame_ms / 10;

    return (unsigned)(cs < 2 ? 2 : cs);
}

static void aim_view(const options *o, const hamlet_plate *p, plate_view *v)
{
    if (o->have_at)
        plate_view_at(p, o->tile, o->at_x, o->at_y, v);
    else
        plate_view_home(p, o->tile, v);
}

/* Four waits: long enough that a brief all-idle tick is not a reset,
 * and taken from the plate (the wait verb), not from the clock of
 * the run. */
static long settle_ticks(void)
{
    const hamlet_verb *v = hamlet_tab_verb(HAMLET_DO_WAIT);
    long t = (v != NULL && v->time_ticks > 0) ? v->time_ticks : 4;

    return t * 4;
}

/* 0: no reset. 1: the seed was opened again. -1: the reopen failed. */
static int demo_reset(const options *o, hamlet_plate *p, plate_view *v,
                      long *settled, int *loops)
{
    int why;

    if (!o->loop)
        return 0;
    if (!hamlet_plate_halted(p)) {
        *settled = 0;
        return 0;
    }
    (*settled)++;
    if (*settled < settle_ticks())
        return 0;
    fprintf(stderr, PROG ": reset at tick %lld, loop %d\n",
            p->tick, *loops + 1);
    hamlet_plate_close(p);
    if (hamlet_plate_open(p, o->seed, o->edition, &why) != 0) {
        refuse("no plate for that seed", hamlet_plate_error_text(why));
        return -1;
    }
    aim_view(o, p, v);
    *settled = 0;
    (*loops)++;
    return 1;
}

static void pose_hold(int *id, int *mx, int *my, int *mz, int *n,
                      const hamlet_plate *p)
{
    int i, cap = HAMLET_PLATE_CREATURES;

    *n = p->ncreature < cap ? p->ncreature : cap;
    for (i = 0; i < *n; i++) {
        id[i] = p->creature[i].id;
        mx[i] = p->creature[i].mx;
        my[i] = p->creature[i].my;
        mz[i] = p->creature[i].mz;
    }
}

static void pose_bind(plate_view *v, const int *id, const int *mx,
                      const int *my, const int *mz, int n, int phase,
                      int phases, long every)
{
    v->prev_id = id;
    v->prev_mx = mx;
    v->prev_my = my;
    v->prev_mz = mz;
    v->nprev = n;
    v->phase = phase;
    v->phases = phases;
    v->every = (int)every;
}

static void pose_clear(plate_view *v)
{
    v->prev_id = v->prev_mx = v->prev_my = v->prev_mz = NULL;
    v->nprev = 0;
    v->phase = v->phases = 0;
    v->every = 0;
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


#ifdef HAMLET_TRI_GRAD
/* A stored-deflate PNG (no libz), used when a dithered frame will not
 * fit a 256-colour GIF palette. */
static uint32_t crc32_feed(uint32_t crc, const unsigned char *s, size_t n)
{
    size_t i;
    int b;

    for (i = 0; i < n; i++) {
        crc ^= s[i];
        for (b = 0; b < 8; b++)
            crc = (crc & 1u) ? (crc >> 1) ^ 0xEDB88320u : (crc >> 1);
    }
    return crc;
}

static int write_be32(FILE *fp, uint32_t v)
{
    unsigned char b[4];

    b[0] = (unsigned char)(v >> 24);
    b[1] = (unsigned char)(v >> 16);
    b[2] = (unsigned char)(v >> 8);
    b[3] = (unsigned char)v;
    return fwrite(b, 1, 4, fp) == 4 ? 0 : -1;
}

static int write_chunk(FILE *fp, const char type[4],
                       const unsigned char *data, uint32_t n)
{
    unsigned char typ[4];
    uint32_t crc;

    typ[0] = (unsigned char)type[0];
    typ[1] = (unsigned char)type[1];
    typ[2] = (unsigned char)type[2];
    typ[3] = (unsigned char)type[3];
    if (write_be32(fp, n) != 0 || fwrite(typ, 1, 4, fp) != 4)
        return -1;
    if (n > 0 && fwrite(data, 1, n, fp) != n)
        return -1;
    crc = crc32_feed(0xFFFFFFFFu, typ, 4);
    if (n > 0)
        crc = crc32_feed(crc, data, n);
    return write_be32(fp, ~crc);
}

static int write_png(const char *path, const sigl_canvas *f)
{
    FILE *fp;
    unsigned char ihdr[13], zhead[2], blk[5];
    unsigned char *raw;
    size_t rowb, rawn, off, len, rem;
    uint32_t a = 1, b = 0;
    size_t i;
    int x, y, last;

    if (path == NULL || f == NULL || f->w <= 0 || f->h <= 0)
        return -1;
    rowb = 1u + (size_t)f->w * 3u;
    rawn = rowb * (size_t)f->h;
    raw = malloc(rawn);
    if (raw == NULL)
        return -1;
    for (y = 0; y < f->h; y++) {
        unsigned char *row = raw + (size_t)y * rowb;

        row[0] = 0;
        for (x = 0; x < f->w; x++) {
            uint32_t c = *sigl_px(f, x, y) & 0xFFFFFFu;

            row[1 + 3 * x] = (unsigned char)((c >> 16) & 255);
            row[2 + 3 * x] = (unsigned char)((c >> 8) & 255);
            row[3 + 3 * x] = (unsigned char)(c & 255);
        }
    }
    for (i = 0; i < rawn; i++) {
        a += raw[i];
        b += a;
        if ((i & 0xFFF) == 0xFFF) {
            a %= 65521u;
            b %= 65521u;
        }
    }
    a %= 65521u;
    b %= 65521u;
    fp = fopen(path, "wb");
    if (fp == NULL) {
        free(raw);
        return -1;
    }
    if (fwrite("\x89PNG\r\n\x1a\n", 1, 8, fp) != 8) {
        fclose(fp);
        free(raw);
        return -1;
    }
    ihdr[0] = (unsigned char)((unsigned)f->w >> 24);
    ihdr[1] = (unsigned char)((unsigned)f->w >> 16);
    ihdr[2] = (unsigned char)((unsigned)f->w >> 8);
    ihdr[3] = (unsigned char)f->w;
    ihdr[4] = (unsigned char)((unsigned)f->h >> 24);
    ihdr[5] = (unsigned char)((unsigned)f->h >> 16);
    ihdr[6] = (unsigned char)((unsigned)f->h >> 8);
    ihdr[7] = (unsigned char)f->h;
    ihdr[8] = 8;
    ihdr[9] = 2;
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;
    if (write_chunk(fp, "IHDR", ihdr, 13) != 0) {
        fclose(fp);
        free(raw);
        return -1;
    }
    /* zlib stored stream, one IDAT. */
    {
        size_t nblk = (rawn + 65535u) / 65535u, zlen;
        unsigned char *z;
        size_t zp = 0;

        if (nblk == 0)
            nblk = 1;
        zlen = 2 + nblk * 5 + rawn + 4;
        z = malloc(zlen);
        if (z == NULL) {
            fclose(fp);
            free(raw);
            return -1;
        }
        z[zp++] = 0x78;
        z[zp++] = 0x01;
        off = 0;
        rem = rawn;
        while (off < rawn || rem == 0) {
            len = rem > 65535u ? 65535u : rem;
            last = (off + len >= rawn);
            z[zp++] = (unsigned char)(last ? 0x01 : 0x00);
            z[zp++] = (unsigned char)(len & 255);
            z[zp++] = (unsigned char)((len >> 8) & 255);
            z[zp++] = (unsigned char)((~len) & 255);
            z[zp++] = (unsigned char)(((~len) >> 8) & 255);
            if (len > 0) {
                memcpy(z + zp, raw + off, len);
                zp += len;
            }
            off += len;
            rem -= len;
            if (last)
                break;
        }
        z[zp++] = (unsigned char)((b >> 8) & 255);
        z[zp++] = (unsigned char)(b & 255);
        z[zp++] = (unsigned char)((a >> 8) & 255);
        z[zp++] = (unsigned char)(a & 255);
        if (write_chunk(fp, "IDAT", z, (uint32_t)zp) != 0) {
            free(z);
            fclose(fp);
            free(raw);
            return -1;
        }
        free(z);
    }
    (void)zhead;
    (void)blk;
    if (write_chunk(fp, "IEND", NULL, 0) != 0) {
        fclose(fp);
        free(raw);
        return -1;
    }
    fclose(fp);
    free(raw);
    return 0;
}

static int pal_add_canvas(sigl_palette *pal, const sigl_canvas *f)
{
    int x, y;

    for (y = 0; y < f->h; y++) {
        for (x = 0; x < f->w; x++) {
            if (sigl_palette_add(pal, *sigl_px(f, x, y) & 0xFFFFFFu) < 0)
                return -1;
        }
    }
    return 0;
}

static int png_frame_path(char *dst, size_t cap, const char *hint, int frame)
{
    const char *p;
    size_t n;

    if (hint == NULL || strncmp(hint, "gif:", 4) != 0)
        return -1;
    p = hint + 4;
    if (p[0] == '\0' || strcmp(p, "-") == 0)
        return -1;
    n = strlen(p);
    if (n >= 4 && strcmp(p + n - 4, ".gif") == 0)
        n -= 4;
    if (n + 16 >= cap)
        return -1;
    memcpy(dst, p, n);
    if (sprintf(dst + n, "-%04d.png", frame) < 0)
        return -1;
    return 0;
}

#ifdef HAMLET_TRI_GRAD
static int gif_push(sigl_canvas *own, const hamlet_plate *p, plate_view *v,
                    sigl_canvas ***frame, int *nframe, int *cap,
                    sigl_palette *pal, int *overflow)
{
    sigl_canvas *snap;
    int y;

    if (plate_draw(p, v, own) != 0)
        return refuse("cannot draw", strerror(errno));
    if (!*overflow && pal_add_canvas(pal, own) != 0)
        *overflow = 1;
    if (*nframe == *cap) {
        int ncap = *cap ? *cap * 2 : 16;
        sigl_canvas **list = realloc(*frame, (size_t)ncap * sizeof *list);

        if (list == NULL)
            return refuse("cannot draw", "out of memory");
        *frame = list;
        *cap = ncap;
    }
    snap = sigl_canvas_alloc(own->w, own->h);
    if (snap == NULL)
        return refuse("cannot draw", "out of memory");
    for (y = 0; y < own->h; y++)
        memcpy(sigl_px(snap, 0, y), sigl_px(own, 0, y),
               (size_t)own->w * 4);
    (*frame)[(*nframe)++] = snap;
    return 0;
}

static int gif_push_glide(const options *o, sigl_canvas *own, hamlet_plate *p,
                          plate_view *v, sigl_canvas ***frame, int *nframe,
                          int *cap, sigl_palette *pal, int *overflow,
                          int have_prev, const int *prev_id, const int *prev_mx,
                          const int *prev_my, const int *prev_mz, int nprev)
{
    int k, phases = (int)o->frames_per_tick, rc;

    if (!have_prev || phases < 2) {
        pose_clear(v);
        return gif_push(own, p, v, frame, nframe, cap, pal, overflow);
    }
    for (k = 1; k <= phases; k++) {
        pose_bind(v, prev_id, prev_mx, prev_my, prev_mz, nprev, k, phases,
                  o->every);
        rc = gif_push(own, p, v, frame, nframe, cap, pal, overflow);
        if (rc != 0) {
            pose_clear(v);
            return rc;
        }
    }
    pose_clear(v);
    return 0;
}
#endif

static int run_gif_grad(const options *o)
{
    const hamlet_tab_time *tm;
    hamlet_plate p;
    plate_view v;
    sigl_canvas *own = NULL, **frame = NULL;
    sigl_palette pal;
    sigl_target *target = NULL;
    long long ticks, i;
    long frame_ms, settled = 0;
    unsigned cs;
    int why, rc = 0, overflow = 0, nframe = 0, cap = 0, k, loops = 0;
    int prev_id[HAMLET_PLATE_CREATURES], prev_mx[HAMLET_PLATE_CREATURES];
    int prev_my[HAMLET_PLATE_CREATURES], prev_mz[HAMLET_PLATE_CREATURES];
    int nprev = 0, have_prev = 0;
    char pngpath[4096];

    if (plate_draw_load() != 0)
        return refuse("failed to load defs", NULL);
    tm = hamlet_tab_time_get();
    if (o->edition != NULL && hamlet_tab_edition_id(o->edition) < 0)
        return refuse("no such edition", o->edition);
    if (o->days >= 0 && o->days > HAMLET_PLATE_TICKS_MAX / tm->ticks_per_day)
        return refuse("bad days", "too many");
    ticks = o->days >= 0 ? o->days * tm->ticks_per_day : o->ticks;
    if (o->from > ticks)
        return refuse("bad from", "past the last tick");
    frame_ms = view_frame_ms(o, tm);
    cs = gif_cs(frame_ms);
    own = sigl_canvas_alloc(o->w, o->h);
    if (own == NULL)
        return refuse("cannot open the target", o->out);
    if (hamlet_plate_open(&p, o->seed, o->edition, &why) != 0) {
        sigl_canvas_free(own);
        return refuse("no plate for that seed", hamlet_plate_error_text(why));
    }
    aim_view(o, &p, &v);
    v.dither_bits = 4;
    sigl_palette_init(&pal);
    for (i = 0; rc == 0 && i <= ticks; i++) {
        if (i > 0 && hamlet_plate_tick(&p) != 0) {
            fprintf(stderr, PROG ": the plate stopped at tick %lld: %s\n",
                    p.tick,
                    hamlet_plate_error_text(hamlet_plate_error(&p, NULL)));
            rc = 1;
            break;
        }
        if (i >= o->from && (i - o->from) % o->every == 0) {
            rc = gif_push_glide(o, own, &p, &v, &frame, &nframe, &cap, &pal,
                                &overflow, have_prev, prev_id, prev_mx,
                                prev_my, prev_mz, nprev);
            if (rc != 0)
                break;
            pose_hold(prev_id, prev_mx, prev_my, prev_mz, &nprev, &p);
            have_prev = 1;
        }
        k = demo_reset(o, &p, &v, &settled, &loops);
        if (k < 0) {
            rc = 1;
            break;
        }
        if (k == 1)
            v.dither_bits = 4;
        /* A reset mid-stride still writes the fresh plate, so the
         * GIF shows the restart. */
        if (k == 1) {
            pose_clear(&v);
            rc = gif_push(own, &p, &v, &frame, &nframe, &cap, &pal,
                          &overflow);
            if (rc != 0)
                break;
            pose_hold(prev_id, prev_mx, prev_my, prev_mz, &nprev, &p);
            have_prev = 1;
        }
    }
    hamlet_plate_close(&p);
    if (rc == 0 && overflow) {
        fprintf(stderr, PROG ": a frame has more than 256 colours; "
                "writing PNG frames\n");
        for (k = 0; k < nframe && rc == 0; k++) {
            if (png_frame_path(pngpath, sizeof pngpath, o->out, k) != 0 ||
                write_png(pngpath, frame[k]) != 0)
                rc = refuse("cannot write a PNG frame", pngpath);
        }
    } else if (rc == 0) {
        target = sigl_target_open(o->out, 0, &pal);
        if (target == NULL)
            rc = refuse("cannot open the target", o->out);
        for (k = 0; rc == 0 && k < nframe; k++) {
            if (sigl_target_write(target, frame[k], (unsigned)cs) != 0)
                rc = refuse("cannot write a frame", o->out);
        }
        if (target != NULL && sigl_target_close(target) != 0 && rc == 0)
            rc = refuse("cannot finish the target", o->out);
    }
    for (k = 0; k < nframe; k++)
        sigl_canvas_free(frame[k]);
    free(frame);
    sigl_canvas_free(own);
    return rc;
}

#endif

/* One frame to the surface or the GIF target. 0, or 1 after a refusal. */
static int run_emit(const options *o, int kind, hamlet_plate *p, plate_view *v,
                    sigl_surface **surface, sigl_target *target,
                    sigl_canvas **own, char *path, ino_t *ino, long frame_ms,
                    struct timespec *next)
{
    sigl_canvas *f;

    if (kind == OUT_SHM && canvas_inode(path) != *ino) {
        /* frame made a new canvas: follow it. */
        *ino = canvas_inode(path);
        sigl_close(*surface);
        *surface = sigl_open(o->w, o->h, o->out);
        if (*surface == NULL)
            return refuse("cannot reopen the surface", o->out);
    }
    f = kind == OUT_GIF ? *own : sigl_surface_canvas(*surface);
    if (kind == OUT_SHM) {
        if (*own == NULL || (*own)->w != f->w || (*own)->h != f->h) {
            sigl_canvas_free(*own);
            *own = sigl_canvas_alloc(f->w, f->h);
        }
        if (*own == NULL)
            return refuse("cannot draw", "out of memory");
        if (plate_draw(p, v, *own) == 0)
            copy_in(f, *own);
        else
            return refuse("cannot draw", strerror(errno));
        if (sigl_present(*surface) != 0)
            return refuse("cannot present a frame", strerror(errno));
        pace(next, frame_ms);
        return 0;
    }
    if (plate_draw(p, v, f) != 0)
        return refuse("cannot draw", strerror(errno));
    if (kind == OUT_GIF) {
        if (sigl_target_write(target, f, gif_cs(frame_ms)) != 0)
            return refuse("cannot write a frame", o->out);
        return 0;
    }
    if (sigl_present(*surface) != 0)
        return refuse("cannot present a frame", strerror(errno));
    return 0;
}

static int run_emit_glide(const options *o, int kind, hamlet_plate *p,
                          plate_view *v, sigl_surface **surface,
                          sigl_target *target, sigl_canvas **own, char *path,
                          ino_t *ino, long frame_ms, struct timespec *next,
                          int have_prev, const int *prev_id, const int *prev_mx,
                          const int *prev_my, const int *prev_mz, int nprev)
{
    int k, phases = (int)o->frames_per_tick, rc;

    if (!have_prev || phases < 2) {
        pose_clear(v);
        return run_emit(o, kind, p, v, surface, target, own, path, ino,
                        frame_ms, next);
    }
    for (k = 1; k <= phases; k++) {
        pose_bind(v, prev_id, prev_mx, prev_my, prev_mz, nprev, k, phases,
                  o->every);
        rc = run_emit(o, kind, p, v, surface, target, own, path, ino,
                      frame_ms, next);
        if (rc != 0) {
            pose_clear(v);
            return rc;
        }
    }
    pose_clear(v);
    return 0;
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
    long frame_ms, settled = 0;
    int kind = out_kind(o->out), why, rc = 0, loops = 0;
    int prev_id[HAMLET_PLATE_CREATURES], prev_mx[HAMLET_PLATE_CREATURES];
    int prev_my[HAMLET_PLATE_CREATURES], prev_mz[HAMLET_PLATE_CREATURES];
    int nprev = 0, have_prev = 0;

    if (plate_draw_load() != 0)
        return refuse("failed to load defs", NULL);
    tm = hamlet_tab_time_get();
    if (o->edition != NULL && hamlet_tab_edition_id(o->edition) < 0)
        return refuse("no such edition", o->edition);
    if (o->days >= 0 && o->days > HAMLET_PLATE_TICKS_MAX / tm->ticks_per_day)
        return refuse("bad days", "too many");
    ticks = o->days >= 0 ? o->days * tm->ticks_per_day : o->ticks;
    if (o->from > ticks)
        return refuse("bad from", "past the last tick");
    if (hamlet_plate_open(&p, o->seed, o->edition, &why) != 0)
        return refuse("no plate for that seed", hamlet_plate_error_text(why));
    aim_view(o, &p, &v);
    /* A frame lasts as long as its ticks do, at the pace asked for,
     * or --delay milliseconds when that flag is given. */
    frame_ms = view_frame_ms(o, tm);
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
        if (i > 0 && hamlet_plate_tick(&p) != 0) {
            fprintf(stderr, PROG ": the plate stopped at tick %lld: %s\n",
                    p.tick,
                    hamlet_plate_error_text(hamlet_plate_error(&p, NULL)));
            rc = 1;
            break;
        }
        /* A file holds its latest frame: the last is the one drawn. */
        if (kind == OUT_PPM_FILE ? i == ticks
                                 : i >= o->from && (i - o->from) % o->every == 0) {
            rc = run_emit_glide(o, kind, &p, &v, &surface, target, &own,
                                path, &ino, frame_ms, &next, have_prev,
                                prev_id, prev_mx, prev_my, prev_mz, nprev);
            if (rc != 0)
                break;
            pose_hold(prev_id, prev_mx, prev_my, prev_mz, &nprev, &p);
            have_prev = 1;
        }
        {
            int r = demo_reset(o, &p, &v, &settled, &loops);

            if (r < 0) {
                rc = 1;
                break;
            }
            /* A reset mid-stride still writes the fresh plate, so a
             * watch or a GIF shows the restart. */
            if (r == 1) {
                pose_clear(&v);
                rc = run_emit(o, kind, &p, &v, &surface, target, &own,
                              path, &ino, frame_ms, &next);
                if (rc != 0)
                    break;
                pose_hold(prev_id, prev_mx, prev_my, prev_mz, &nprev, &p);
                have_prev = 1;
            }
        }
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
    o.delay = -1;
    o.frames_per_tick = 1;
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
        if (strcmp(f, "--loop") == 0) {
            o.loop = 1;
            continue;
        }
        if (strcmp(f, "--seed") != 0 && strcmp(f, "--ticks") != 0 &&
            strcmp(f, "--days") != 0 && strcmp(f, "--every") != 0 &&
            strcmp(f, "--from") != 0 &&
            strcmp(f, "--speed") != 0 && strcmp(f, "--delay") != 0 &&
            strcmp(f, "--frames-per-tick") != 0 && strcmp(f, "--tile") != 0 &&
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
        } else if (strcmp(f, "--from") == 0) {
            if (number(val, 0, HAMLET_PLATE_TICKS_MAX, &o.from) != 0)
                return refuse("bad from", val);
        } else if (strcmp(f, "--every") == 0) {
            if (number(val, 1, 1000000, &a) != 0)
                return refuse("bad every, want 1 to 1000000 ticks", val);
            o.every = (long)a;
        } else if (strcmp(f, "--speed") == 0) {
            if (number(val, 1, 1000, &a) != 0)
                return refuse("bad speed, want 1 to 1000", val);
            o.speed = (long)a;
        } else if (strcmp(f, "--delay") == 0) {
            if (number(val, DELAY_MIN_MS, DELAY_MAX_MS, &a) != 0)
                return refuse("bad delay, want 20 to 60000 ms", val);
            o.delay = (long)a;
        } else if (strcmp(f, "--frames-per-tick") == 0) {
            if (number(val, 1, FRAMES_PER_TICK_MAX, &a) != 0)
                return refuse("bad frames-per-tick, want 1 to 32", val);
            o.frames_per_tick = (long)a;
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
    #ifdef HAMLET_TRI_GRAD
    if (out_kind(o.out) == OUT_GIF)
        return run_gif_grad(&o);
#endif
    return run(&o);
}
