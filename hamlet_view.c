/*
 * hamlet_view.c -- Graphite village frame and cycle reroll (working name).
 * Provides: a deterministic clocked view and a 1920x1080 PPM writer.
 * Assumptions: ISO C99 and libc; colours are Graphite roles;
 * chrome stays out of the 960x520 write-panel box at (480, 280).
 * The seed file is opened with POSIX open(O_NONBLOCK) so a FIFO
 * cannot freeze the display; only a regular file is read.
 */

/* Standard Headers */
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

/* Local Headers */
#include "hamlet_view.h"

static const unsigned char FONT8[95][8] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },  /* space */
    { 0x60, 0x60, 0x60, 0x60, 0x00, 0x60, 0x60, 0x00 },  /* ! */
    { 0x50, 0x50, 0x50, 0x00, 0x00, 0x00, 0x00, 0x00 },  /* quote */
    { 0x50, 0x7c, 0x50, 0x7c, 0x50, 0x00, 0x00, 0x00 },  /* # */
    { 0x38, 0x50, 0x38, 0x14, 0x70, 0x00, 0x00, 0x00 },  /* $ */
    { 0x48, 0x50, 0x10, 0x20, 0x50, 0x48, 0x00, 0x00 },  /* % */
    { 0x30, 0x50, 0x30, 0x54, 0x48, 0x34, 0x00, 0x00 },  /* & */
    { 0x60, 0x60, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00 },  /* ' */
    { 0x30, 0x40, 0x40, 0x40, 0x40, 0x40, 0x30, 0x00 },  /* ( */
    { 0x60, 0x10, 0x10, 0x10, 0x10, 0x10, 0x60, 0x00 },  /* ) */
    { 0x50, 0x20, 0x7c, 0x20, 0x50, 0x00, 0x00, 0x00 },  /* * */
    { 0x10, 0x10, 0x7c, 0x10, 0x10, 0x00, 0x00, 0x00 },  /* + */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x60, 0x60, 0x20 },  /* , */
    { 0x00, 0x00, 0x00, 0x7c, 0x00, 0x00, 0x00, 0x00 },  /* - */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x60, 0x60, 0x00 },  /* . */
    { 0x04, 0x08, 0x10, 0x20, 0x40, 0x00, 0x00, 0x00 },  /* / */
    { 0x38, 0x44, 0x44, 0x44, 0x44, 0x44, 0x38, 0x00 },  /* 0 */
    { 0x10, 0x30, 0x10, 0x10, 0x10, 0x10, 0x38, 0x00 },  /* 1 */
    { 0x38, 0x44, 0x04, 0x38, 0x40, 0x40, 0x7c, 0x00 },  /* 2 */
    { 0x38, 0x44, 0x04, 0x38, 0x04, 0x44, 0x38, 0x00 },  /* 3 */
    { 0x48, 0x48, 0x48, 0x7c, 0x08, 0x08, 0x08, 0x00 },  /* 4 */
    { 0x7c, 0x40, 0x78, 0x04, 0x04, 0x44, 0x38, 0x00 },  /* 5 */
    { 0x38, 0x44, 0x40, 0x78, 0x44, 0x44, 0x38, 0x00 },  /* 6 */
    { 0x7c, 0x04, 0x08, 0x10, 0x20, 0x20, 0x20, 0x00 },  /* 7 */
    { 0x38, 0x44, 0x44, 0x38, 0x44, 0x44, 0x38, 0x00 },  /* 8 */
    { 0x38, 0x44, 0x44, 0x3c, 0x04, 0x44, 0x38, 0x00 },  /* 9 */
    { 0x00, 0x60, 0x60, 0x00, 0x00, 0x60, 0x60, 0x00 },  /* : */
    { 0x00, 0x60, 0x60, 0x00, 0x00, 0x60, 0x60, 0x20 },  /* ; */
    { 0x08, 0x10, 0x20, 0x40, 0x20, 0x10, 0x08, 0x00 },  /* < */
    { 0x00, 0x7c, 0x00, 0x7c, 0x00, 0x00, 0x00, 0x00 },  /* = */
    { 0x40, 0x20, 0x10, 0x08, 0x10, 0x20, 0x40, 0x00 },  /* > */
    { 0x38, 0x44, 0x04, 0x18, 0x10, 0x00, 0x10, 0x00 },  /* ? */
    { 0x38, 0x44, 0x5c, 0x54, 0x5c, 0x40, 0x38, 0x00 },  /* @ */
    { 0x38, 0x44, 0x44, 0x7c, 0x44, 0x44, 0x44, 0x00 },  /* A */
    { 0x78, 0x44, 0x44, 0x78, 0x44, 0x44, 0x78, 0x00 },  /* B */
    { 0x38, 0x44, 0x40, 0x40, 0x40, 0x44, 0x38, 0x00 },  /* C */
    { 0x78, 0x44, 0x44, 0x44, 0x44, 0x44, 0x78, 0x00 },  /* D */
    { 0x7c, 0x40, 0x40, 0x78, 0x40, 0x40, 0x7c, 0x00 },  /* E */
    { 0x7c, 0x40, 0x40, 0x78, 0x40, 0x40, 0x40, 0x00 },  /* F */
    { 0x38, 0x44, 0x40, 0x4c, 0x44, 0x44, 0x38, 0x00 },  /* G */
    { 0x44, 0x44, 0x44, 0x7c, 0x44, 0x44, 0x44, 0x00 },  /* H */
    { 0x38, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38, 0x00 },  /* I */
    { 0x1c, 0x04, 0x04, 0x04, 0x04, 0x44, 0x38, 0x00 },  /* J */
    { 0x44, 0x48, 0x50, 0x60, 0x50, 0x48, 0x44, 0x00 },  /* K */
    { 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x7c, 0x00 },  /* L */
    { 0x44, 0x6c, 0x54, 0x54, 0x44, 0x44, 0x44, 0x00 },  /* M */
    { 0x44, 0x64, 0x54, 0x4c, 0x44, 0x44, 0x44, 0x00 },  /* N */
    { 0x38, 0x44, 0x44, 0x44, 0x44, 0x44, 0x38, 0x00 },  /* O */
    { 0x78, 0x44, 0x44, 0x78, 0x40, 0x40, 0x40, 0x00 },  /* P */
    { 0x38, 0x44, 0x44, 0x44, 0x54, 0x48, 0x34, 0x00 },  /* Q */
    { 0x78, 0x44, 0x44, 0x78, 0x50, 0x48, 0x44, 0x00 },  /* R */
    { 0x38, 0x44, 0x40, 0x38, 0x04, 0x44, 0x38, 0x00 },  /* S */
    { 0x7c, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00 },  /* T */
    { 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x38, 0x00 },  /* U */
    { 0x44, 0x44, 0x44, 0x44, 0x44, 0x28, 0x10, 0x00 },  /* V */
    { 0x44, 0x44, 0x44, 0x54, 0x54, 0x6c, 0x44, 0x00 },  /* W */
    { 0x44, 0x44, 0x28, 0x10, 0x28, 0x44, 0x44, 0x00 },  /* X */
    { 0x44, 0x44, 0x28, 0x10, 0x10, 0x10, 0x10, 0x00 },  /* Y */
    { 0x7c, 0x04, 0x08, 0x10, 0x20, 0x40, 0x7c, 0x00 },  /* Z */
    { 0x70, 0x40, 0x40, 0x40, 0x40, 0x40, 0x70, 0x00 },  /* [ */
    { 0x40, 0x20, 0x10, 0x08, 0x04, 0x00, 0x00, 0x00 },  /* backslash */
    { 0x70, 0x10, 0x10, 0x10, 0x10, 0x10, 0x70, 0x00 },  /* ] */
    { 0x10, 0x28, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00 },  /* ^ */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7c, 0x00 },  /* _ */
    { 0x40, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },  /* ` */
    { 0x00, 0x00, 0x38, 0x04, 0x3c, 0x44, 0x3c, 0x00 },  /* a */
    { 0x40, 0x40, 0x78, 0x44, 0x44, 0x44, 0x78, 0x00 },  /* b */
    { 0x00, 0x00, 0x38, 0x44, 0x40, 0x44, 0x38, 0x00 },  /* c */
    { 0x04, 0x04, 0x3c, 0x44, 0x44, 0x44, 0x3c, 0x00 },  /* d */
    { 0x00, 0x00, 0x38, 0x44, 0x7c, 0x40, 0x38, 0x00 },  /* e */
    { 0x18, 0x20, 0x78, 0x20, 0x20, 0x20, 0x20, 0x00 },  /* f */
    { 0x00, 0x00, 0x3c, 0x44, 0x44, 0x3c, 0x04, 0x38 },  /* g */
    { 0x40, 0x40, 0x78, 0x44, 0x44, 0x44, 0x44, 0x00 },  /* h */
    { 0x10, 0x00, 0x30, 0x10, 0x10, 0x10, 0x38, 0x00 },  /* i */
    { 0x08, 0x00, 0x18, 0x08, 0x08, 0x08, 0x48, 0x30 },  /* j */
    { 0x40, 0x40, 0x48, 0x50, 0x60, 0x50, 0x48, 0x00 },  /* k */
    { 0x30, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38, 0x00 },  /* l */
    { 0x00, 0x00, 0x68, 0x54, 0x54, 0x54, 0x54, 0x00 },  /* m */
    { 0x00, 0x00, 0x78, 0x44, 0x44, 0x44, 0x44, 0x00 },  /* n */
    { 0x00, 0x00, 0x38, 0x44, 0x44, 0x44, 0x38, 0x00 },  /* o */
    { 0x00, 0x00, 0x78, 0x44, 0x44, 0x78, 0x40, 0x40 },  /* p */
    { 0x00, 0x00, 0x3c, 0x44, 0x44, 0x3c, 0x04, 0x04 },  /* q */
    { 0x00, 0x00, 0x58, 0x64, 0x40, 0x40, 0x40, 0x00 },  /* r */
    { 0x00, 0x00, 0x38, 0x40, 0x38, 0x04, 0x78, 0x00 },  /* s */
    { 0x20, 0x20, 0x78, 0x20, 0x20, 0x20, 0x18, 0x00 },  /* t */
    { 0x00, 0x00, 0x44, 0x44, 0x44, 0x44, 0x3c, 0x00 },  /* u */
    { 0x00, 0x00, 0x44, 0x44, 0x44, 0x28, 0x10, 0x00 },  /* v */
    { 0x00, 0x00, 0x44, 0x54, 0x54, 0x54, 0x28, 0x00 },  /* w */
    { 0x00, 0x00, 0x44, 0x28, 0x10, 0x28, 0x44, 0x00 },  /* x */
    { 0x00, 0x00, 0x44, 0x44, 0x44, 0x3c, 0x04, 0x38 },  /* y */
    { 0x00, 0x00, 0x7c, 0x08, 0x10, 0x20, 0x7c, 0x00 },  /* z */
    { 0x18, 0x20, 0x20, 0x40, 0x20, 0x20, 0x18, 0x00 },  /* { */
    { 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x00 },  /* | */
    { 0x60, 0x20, 0x20, 0x10, 0x20, 0x20, 0x60, 0x00 },  /* } */
    { 0x00, 0x34, 0x4c, 0x00, 0x00, 0x00, 0x00, 0x00 }  /* ~ */
};

static uint32_t splitmix32(uint32_t *s)
{
    uint32_t z;

    z = (*s += 0x9e3779b9u);
    z = (z ^ (z >> 16)) * 0x85ebca6bu;
    z = (z ^ (z >> 13)) * 0xc2b2ae35u;
    return z ^ (z >> 16);
}

int hamlet_cycle_seed(int base, int cycle)
{
    uint32_t s;

    if (cycle <= 1)
        return base;
    s = (uint32_t)base + 0xC0FFEE00u;
    s ^= (uint32_t)cycle * 0x9e3779b9u;
    return (int)(splitmix32(&s) & 0x7fffffffu);
}

/* 0 on a usable seed written to *out, -1 to keep the fallback.
 * open(O_NONBLOCK) and S_ISREG so a FIFO or directory cannot block. */
static int read_seed_file(const char *path, int *out)
{
    int fd, saved;
    struct stat st;
    char buf[128], *end, *cut;
    long long v;
    ssize_t n;

    if (!path || !out)
        return -1;
    fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return -1;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }
    n = read(fd, buf, (size_t)(sizeof buf - 1));
    saved = errno;
    close(fd);
    if (n <= 0) {
        errno = saved;
        return -1;
    }
    buf[n] = '\0';
    cut = strpbrk(buf, "\r\n");
    if (cut)
        *cut = '\0';
    if (buf[0] == '\0' || buf[0] == '+' || buf[0] == ' ' || buf[0] == '\t')
        return -1;
    errno = 0;
    v = strtoll(buf, &end, 10);
    if (end == buf || *end != '\0' || errno == ERANGE || v < 0 ||
        v > (long long)INT_MAX)
        return -1;
    *out = (int)v;
    return 0;
}

static void begin_cycle(hamlet_view *v)
{
    int file_seed;

    if (v->seed_from_file &&
        read_seed_file(HAMLET_SEED_FILE, &file_seed) == 0)
        v->base_seed = file_seed;
    v->cycle_start = v->total_ticks;
    if (hamlet_world_init_tuned(&v->w,
                                hamlet_cycle_seed(v->base_seed, v->cycle),
                                &v->tune) != 0) {
        v->ready = 0;
        return;
    }
    v->ready = 1;
    hamlet_world_space_village(&v->w);
}

void hamlet_view_open(hamlet_view *v, int seed)
{
    memset(v, 0, sizeof *v);
    hamlet_tuning_default(&v->tune);
    v->base_seed = seed;
    v->cycle = 1;
    v->total_ticks = 0;
    v->ready = 1;
    v->seed_from_file = 0;
    begin_cycle(v);
}

void hamlet_view_open_default(hamlet_view *v)
{
    int seed = 1;

    memset(v, 0, sizeof *v);
    hamlet_tuning_default(&v->tune);
    (void)read_seed_file(HAMLET_SEED_FILE, &seed);
    v->base_seed = seed;
    v->cycle = 1;
    v->total_ticks = 0;
    v->ready = 1;
    v->seed_from_file = 1;
    begin_cycle(v);
}

int hamlet_view_tune(hamlet_view *v, const hamlet_tuning *t)
{
    hamlet_tuning tune;

    if (t != NULL)
        tune = *t;
    else
        hamlet_tuning_default(&tune);
    if (hamlet_tuning_check(&tune) >= 0)
        return -1;
    v->tune = tune;
    v->cycle = 1;
    v->total_ticks = 0;
    begin_cycle(v);
    return 0;
}

/* A stopped world no longer counts its own ticks, so its cycle is
 * timed on the display clock and runs its full length (N109). */
static int cycle_done(const hamlet_view *v)
{
    if (hamlet_world_error(&v->w, NULL) != 0)
        return v->total_ticks - v->cycle_start >=
               (long long)v->tune.cycle_ticks;
    return v->w.tick >= (long long)v->tune.cycle_ticks ||
           !hamlet_village_alive(&v->w);
}

/* With no world (the tables did not load), the clock still counts and
 * the load is retried once at the first cycle boundary at or before the
 * target, never once per seek: the loader logs each failure, and vigil
 * seeks every frame (R01-1). A rewind with no world restarts the clock
 * at cycle 1 and waits a full cycle before the next retry. */
static void seek_unready(hamlet_view *v, long long total_ticks)
{
    long long k;

    k = (total_ticks - v->cycle_start) / (long long)v->tune.cycle_ticks;
    if (k <= 0) {
        v->total_ticks = total_ticks;
        return;
    }
    v->cycle += (int)k;
    v->total_ticks = v->cycle_start + k * (long long)v->tune.cycle_ticks;
    begin_cycle(v);
}

void hamlet_view_seek(hamlet_view *v, long long total_ticks)
{
    if (total_ticks < 0)
        total_ticks = 0;
    if (total_ticks < v->total_ticks) {
        v->cycle = 1;
        v->total_ticks = 0;
        if (v->ready)
            begin_cycle(v);
        else
            v->cycle_start = 0;
    }
    while (v->total_ticks < total_ticks) {
        if (!v->ready) {
            seek_unready(v, total_ticks);
            continue;
        }
        hamlet_world_tick(&v->w);
        v->total_ticks++;
        if (cycle_done(v)) {
            v->cycle++;
            begin_cycle(v);
        }
    }
}

int hamlet_view_cycle_stats(int seed, long long ticks,
                            int *cycles, int *short10, int *full)
{
    hamlet_view v;
    int n = 0, n10 = 0, nfull = 0, life = 0, last;

    if (ticks < 0)
        ticks = 0;
    hamlet_view_open(&v, seed);
    last = v.cycle;
    while (v.total_ticks < ticks) {
        hamlet_view_seek(&v, v.total_ticks + 1);
        if (!v.ready)
            return -1;          /* no world, so no clock to count on */
        life++;
        if (v.cycle != last) {
            n++;
            if (life <= 10)
                n10++;
            if (life >= v.tune.cycle_ticks)
                nfull++;
            last = v.cycle;
            life = 0;
        }
    }
    if (life > 0) {
        n++;
        if (life <= 10)
            n10++;
        if (life >= v.tune.cycle_ticks)
            nfull++;
    }
    if (cycles)
        *cycles = n;
    if (short10)
        *short10 = n10;
    if (full)
        *full = nfull;
    return 0;
}

void hamlet_view_seek_time(hamlet_view *v, double t_sec)
{
    long long ticks;

    if (t_sec < 0.0)
        t_sec = 0.0;
    ticks = (long long)(t_sec * (double)HAMLET_TICK_HZ);
    hamlet_view_seek(v, ticks);
}

static int iround(double x)
{
    return (int)(x >= 0.0 ? x + 0.5 : x - 0.5);
}

static uint32_t *row_px(uint32_t *px, int stride_bytes, int y)
{
    return (uint32_t *)((uint8_t *)px + (size_t)y * (size_t)stride_bytes);
}

static void fill_rect(uint32_t *px, int tw, int th, int stride,
                      int x, int y, int w, int h, uint32_t c)
{
    int ix, iy, x0, y0, x1, y1;

    x0 = x < 0 ? 0 : x;
    y0 = y < 0 ? 0 : y;
    x1 = x + w;
    y1 = y + h;
    if (x1 > tw) x1 = tw;
    if (y1 > th) y1 = th;
    for (iy = y0; iy < y1; iy++) {
        uint32_t *row = row_px(px, stride, iy);
        for (ix = x0; ix < x1; ix++)
            row[ix] = c;
    }
}

static void blit_glyph(uint32_t *px, int tw, int th, int stride,
                       int x, int y, int scale, int ch, uint32_t c)
{
    const unsigned char *g;
    int sx, sy, b;

    if (ch < 32 || ch > 126)
        ch = '?';
    g = FONT8[ch - 32];
    for (sy = 0; sy < 8; sy++) {
        b = g[sy];
        for (sx = 0; sx < 8; sx++) {
            if ((b & (0x80 >> sx)) == 0)
                continue;
            fill_rect(px, tw, th, stride,
                      x + sx * scale, y + sy * scale, scale, scale, c);
        }
    }
}

static void blit_text(uint32_t *px, int tw, int th, int stride,
                      int x, int y, int scale, const char *s, uint32_t c)
{
    int adv = 8 * scale;

    if (!s)
        return;
    for (; *s; s++) {
        blit_glyph(px, tw, th, stride, x, y, scale, (unsigned char)*s, c);
        x += adv;
    }
}

static int text_width(int scale, const char *s)
{
    int n = 0;

    if (!s)
        return 0;
    while (s[n] != '\0')
        n++;
    return n * 8 * scale;
}


/* The glyph of a kind, or '?' if the tables have no such kind or no
 * glyph for it. */
static char kind_glyph(int kind)
{
    const hamlet_kind *k = hamlet_defs_kind(kind);

    if (k != NULL && k->glyph != '\0')
        return k->glyph;
    return '?';
}

/* Readable on-screen wording for one event; the batch dump keeps the
 * raw line. Each actor has the glyph of the kind recorded with the
 * event, so the line reads the same once the actor is gone and its
 * slot is someone else's. A verb with no wording of its own (evict)
 * is shown as its raw line. */
static void format_log_line(const hamlet_log_event *e, char *out, int cap)
{
    const char *word;

    switch (e->verb) {
    case HAMLET_VERB_FIGHT:
        snprintf(out, (size_t)cap, "%c%d fights %c%d",
                 kind_glyph(e->subj_kind), e->subj,
                 kind_glyph(e->obj_kind), e->obj);
        return;
    case HAMLET_VERB_DIE:
        word = "dies";
        break;
    case HAMLET_VERB_GROW:
        word = "grows";
        break;
    case HAMLET_VERB_SPAWN:
        word = "arrives";
        break;
    case HAMLET_VERB_CREATE:
        word = "created";
        break;
    case HAMLET_VERB_EAT:
        word = "eats";
        break;
    case HAMLET_VERB_SLEEP:
        word = "sleeps";
        break;
    case HAMLET_VERB_FLEE:
        word = "flees";
        break;
    default:
        snprintf(out, (size_t)cap, "%s", e->raw);
        return;
    }
    snprintf(out, (size_t)cap, "%c%d %s",
             kind_glyph(e->subj_kind), e->subj, word);
}

static char cell_glyph(const hamlet_view *v, int x, int y, uint32_t *col)
{
    const hamlet_scene *s;
    const hamlet_actor *a;
    int f;
    char ch;

    s = hamlet_find_scene(&v->w, 0, 0);
    if (s == NULL) {
        *col = HAMLET_COL_FG_DIM;
        return '?';
    }
    a = hamlet_actor_at(&v->w, 0, 0, x, y);
    if (a != NULL) {
        if (a->id == v->w.player) {
            *col = HAMLET_COL_FG;
            return '@';
        }
        f = a->faction;
        if (f == 0)
            *col = HAMLET_COL_INFO;
        else if (f == 1)
            *col = HAMLET_COL_OK;
        else
            *col = HAMLET_COL_FG;
        {
            const hamlet_kind *k = hamlet_defs_kind(a->kind);
            if (k != NULL && k->glyph != '\0')
                return k->glyph;
            return '?';
        }
    }
    ch = s->tile[y][x];
    if (ch == '#')
        *col = HAMLET_COL_FG_DIM;
    else
        *col = HAMLET_COL_FG_DIM;
    return ch;
}

void hamlet_view_draw(const hamlet_view *v, uint32_t *px, int w, int h,
                     int stride_bytes, double drift_x, double drift_y)
{
    int dx, dy, x, y, gx, gy, i, n, nshow, start;
    int title_w, meta_x;
    char meta[80];
    char ch;
    uint32_t col;
    const char *title = "THE GARDEN";

    if (!px || w <= 0 || h <= 0 || stride_bytes <= 0)
        return;
    dx = iround(drift_x);
    dy = iround(drift_y);

    fill_rect(px, w, h, stride_bytes, 0, 0, w, h, HAMLET_COL_BG);
    /* No world, or one that stopped on an error: the title alone. */
    if (!v || !v->ready || hamlet_world_error(&v->w, NULL) != 0) {
        blit_text(px, w, h, stride_bytes,
                  HAMLET_HEADER_X + dx, HAMLET_HEADER_Y + 8 + dy,
                  3, "THE GARDEN", HAMLET_COL_ACCENT);
        return;
    }

    /* Header chrome in the top band (y < 280). Accent only on the title. */
    blit_text(px, w, h, stride_bytes,
              HAMLET_HEADER_X + dx, HAMLET_HEADER_Y + 8 + dy,
              3, title, HAMLET_COL_ACCENT);
    title_w = text_width(3, title);
    snprintf(meta, sizeof meta, "cycle %d    seed %d    tick %lld",
             v->cycle, v->w.seed, v->w.tick);
    meta_x = HAMLET_HEADER_X + title_w + 32;
    blit_text(px, w, h, stride_bytes,
              meta_x + dx, HAMLET_HEADER_Y + 16 + dy,
              2, meta, HAMLET_COL_FG);
    /* 4 px rule under the header, on the 4-grid, full width minus margins. */
    fill_rect(px, w, h, stride_bytes,
              32 + dx, HAMLET_HEADER_Y + HAMLET_HEADER_H + dy,
              w - 64, 4, HAMLET_COL_BORDER);

    /* Village grid. May sit under the write-panel; not essential chrome. */
    for (y = 0; y < HAMLET_H; y++) {
        for (x = 0; x < HAMLET_W; x++) {
            gx = HAMLET_GRID_X + x * HAMLET_CELL + dx;
            gy = HAMLET_GRID_Y + y * HAMLET_CELL + dy;
            ch = cell_glyph(v, x, y, &col);
            if (ch == '#') {
                fill_rect(px, w, h, stride_bytes,
                          gx, gy, HAMLET_CELL, HAMLET_CELL,
                          HAMLET_COL_BORDER);
            } else {
                fill_rect(px, w, h, stride_bytes,
                          gx + 1, gy + 1, HAMLET_CELL - 2, HAMLET_CELL - 2,
                          HAMLET_COL_BG_ALT);
                /* 32 px glyph, 8 px inset, 4-grid. */
                if (ch != '.')
                    blit_glyph(px, w, h, stride_bytes,
                               gx + 8, gy + 8, 4, (unsigned char)ch, col);
            }
        }
    }

    /* Event log in the bottom band (y >= 800). */
    n = hamlet_log_len(&v->w);
    nshow = n < HAMLET_LOG_MAX ? n : HAMLET_LOG_MAX;
    start = n - nshow;
    blit_text(px, w, h, stride_bytes,
              HAMLET_LOG_X + dx, HAMLET_LOG_Y + dy,
              2, "log", HAMLET_COL_FG_DIM);
    for (i = 0; i < nshow; i++) {
        hamlet_log_event ev;
        char shown[128];
        int ly = HAMLET_LOG_Y + HAMLET_LOG_LH + i * HAMLET_LOG_LH;
        if (hamlet_log_event_at(&v->w, start + i, &ev) != 0)
            break;
        format_log_line(&ev, shown, (int)sizeof shown);
        blit_text(px, w, h, stride_bytes,
                  HAMLET_LOG_X + dx, ly + dy, 2, shown, HAMLET_COL_FG);
    }
}

int hamlet_view_write_ppm(const hamlet_view *v, const char *path,
                          double drift_x, double drift_y)
{
    const int w = HAMLET_FRAME_W, h = HAMLET_FRAME_H;
    const int stride = w * 4;
    uint32_t *px;
    FILE *fp;
    int x, y;

    if (!path)
        return -1;
    px = calloc((size_t)w * (size_t)h, sizeof *px);
    if (!px)
        return -1;
    hamlet_view_draw(v, px, w, h, stride, drift_x, drift_y);
    fp = fopen(path, "wb");
    if (!fp) {
        free(px);
        return -1;
    }
    fprintf(fp, "P6\n%d %d\n255\n", w, h);
    for (y = 0; y < h; y++) {
        const uint32_t *row = px + (size_t)y * (size_t)w;
        for (x = 0; x < w; x++) {
            unsigned char rgb[3];
            rgb[0] = (unsigned char)((row[x] >> 16) & 255);
            rgb[1] = (unsigned char)((row[x] >> 8) & 255);
            rgb[2] = (unsigned char)(row[x] & 255);
            if (fwrite(rgb, 1, 3, fp) != 3) {
                fclose(fp);
                free(px);
                return -1;
            }
        }
    }
    free(px);
    if (fclose(fp) != 0)
        return -1;
    return 0;
}
