#include "prims.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define N 1000000

typedef struct bench_cmd {
    unsigned char kind;
    unsigned char x;
} bench_cmd;

extern volatile uint64_t bench_sink;
#define PRIMS_KIND_X(name)                                              \
    void bench_full_##name(const bench_cmd *c, uint32_t *buf);          \
    void bench_empty_##name(const bench_cmd *c, uint32_t *buf);
PRIMS_KINDS(PRIMS_KIND_X)
#undef PRIMS_KIND_X

typedef void (*bench_fn)(const bench_cmd *, uint32_t *);

static bench_cmd cmds[N];
static bench_cmd ordered[N];
static uint32_t pix[256];

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void fill_cmds(void)
{
    size_t i;
    for (i = 0; i < N; ++i) {
        cmds[i].kind = (unsigned char)((i * 17u) % (unsigned)PRIMS_KIND_COUNT);
        cmds[i].x = (unsigned char)(i & 63u);
    }
}

static uint32_t checksum(void)
{
    uint32_t s = 0;
    int i;
    for (i = 0; i < 80; ++i) s += pix[i];
    return s ^ (uint32_t)bench_sink;
}

static void one_switch(const bench_cmd *c, uint32_t *buf, int full)
{
    if (full) {
        switch (c->kind) {
        case PRIMS_LINE: bench_full_LINE(c, buf); break;
        case PRIMS_RECT: bench_full_RECT(c, buf); break;
        case PRIMS_ELLIPSE: bench_full_ELLIPSE(c, buf); break;
        case PRIMS_POLYGON: bench_full_POLYGON(c, buf); break;
        case PRIMS_CUBE: bench_full_CUBE(c, buf); break;
        case PRIMS_OCTAHEDRON: bench_full_OCTAHEDRON(c, buf); break;
        case PRIMS_BRUSH: bench_full_BRUSH(c, buf); break;
        default: break;
        }
    } else {
        switch (c->kind) {
        case PRIMS_LINE: bench_empty_LINE(c, buf); break;
        case PRIMS_RECT: bench_empty_RECT(c, buf); break;
        case PRIMS_ELLIPSE: bench_empty_ELLIPSE(c, buf); break;
        case PRIMS_POLYGON: bench_empty_POLYGON(c, buf); break;
        case PRIMS_CUBE: bench_empty_CUBE(c, buf); break;
        case PRIMS_OCTAHEDRON: bench_empty_OCTAHEDRON(c, buf); break;
        case PRIMS_BRUSH: bench_empty_BRUSH(c, buf); break;
        default: break;
        }
    }
}

static void one_xmacro(const bench_cmd *c, uint32_t *buf, int full)
{
    if (full) {
        switch (c->kind) {
#define PRIMS_KIND_X(name) case PRIMS_##name: bench_full_##name(c, buf); break;
            PRIMS_KINDS(PRIMS_KIND_X)
#undef PRIMS_KIND_X
        default: break;
        }
    } else {
        switch (c->kind) {
#define PRIMS_KIND_X(name) case PRIMS_##name: bench_empty_##name(c, buf); break;
            PRIMS_KINDS(PRIMS_KIND_X)
#undef PRIMS_KIND_X
        default: break;
        }
    }
}

static bench_fn table_full[PRIMS_KIND_COUNT];
static bench_fn table_empty[PRIMS_KIND_COUNT];

static void init_tables(void)
{
#define PRIMS_KIND_X(name)                          \
    table_full[PRIMS_##name] = bench_full_##name;   \
    table_empty[PRIMS_##name] = bench_empty_##name;
    PRIMS_KINDS(PRIMS_KIND_X)
#undef PRIMS_KIND_X
}

static uint32_t run_switch(int full)
{
    size_t i;
    memset(pix, 0, sizeof pix);
    bench_sink = 0;
    for (i = 0; i < N; ++i) one_switch(&cmds[i], pix, full);
    return checksum();
}

static uint32_t run_xmacro(int full)
{
    size_t i;
    memset(pix, 0, sizeof pix);
    bench_sink = 0;
    for (i = 0; i < N; ++i) one_xmacro(&cmds[i], pix, full);
    return checksum();
}

static uint32_t run_fn(int full)
{
    size_t i;
    bench_fn *table = full ? table_full : table_empty;
    memset(pix, 0, sizeof pix);
    bench_sink = 0;
    for (i = 0; i < N; ++i) table[cmds[i].kind](&cmds[i], pix);
    return checksum();
}

static uint32_t run_batch(int full)
{
    size_t count[PRIMS_KIND_COUNT];
    size_t start[PRIMS_KIND_COUNT];
    size_t i, n;
    int k;
    memset(count, 0, sizeof count);
    for (i = 0; i < N; ++i) count[cmds[i].kind]++;
    n = 0;
    for (k = 0; k < PRIMS_KIND_COUNT; ++k) {
        start[k] = n;
        n += count[k];
    }
    for (i = 0; i < N; ++i) ordered[start[cmds[i].kind]++] = cmds[i];
    n = 0;
    for (k = 0; k < PRIMS_KIND_COUNT; ++k) {
        start[k] = n;
        n += count[k];
    }
    memset(pix, 0, sizeof pix);
    bench_sink = 0;
    for (k = 0; k < PRIMS_KIND_COUNT; ++k) {
        size_t a = start[k], b = a + count[k];
        if (full) {
            switch (k) {
#define PRIMS_KIND_X(name)                                      \
            case PRIMS_##name:                                  \
                for (i = a; i < b; ++i) bench_full_##name(&ordered[i], pix); \
                break;
                PRIMS_KINDS(PRIMS_KIND_X)
#undef PRIMS_KIND_X
            default:
                break;
            }
        } else {
            switch (k) {
#define PRIMS_KIND_X(name)                                      \
            case PRIMS_##name:                                  \
                for (i = a; i < b; ++i) bench_empty_##name(&ordered[i], pix); \
                break;
                PRIMS_KINDS(PRIMS_KIND_X)
#undef PRIMS_KIND_X
            default:
                break;
            }
        }
    }
    return checksum();
}

static double median(double *v, int n)
{
    int i, j;
    for (i = 1; i < n; ++i) {
        double x = v[i];
        j = i;
        while (j > 0 && v[j - 1] > x) {
            v[j] = v[j - 1];
            --j;
        }
        v[j] = x;
    }
    return v[n / 2];
}

static double time_of(uint32_t (*fn)(int), int full, uint32_t *sum)
{
    enum { REPS = 5 };
    double t[REPS];
    int r;
    *sum = fn(full);
    for (r = 0; r < REPS; ++r) {
        double a = now_s();
        *sum = fn(full);
        t[r] = now_s() - a;
    }
    return median(t, REPS);
}

static void span_throughput(void)
{
    enum { PIX = 1 << 20, REPS = 40 };
    uint32_t *buf = (uint32_t *)malloc((size_t)PIX * sizeof(uint32_t));
    double a, opq, blend;
    int r;
    uint32_t guard = 0;
    if (!buf) return;
    memset(buf, 0, (size_t)PIX * sizeof(uint32_t));
    a = now_s();
    for (r = 0; r < REPS; ++r) prims_span_fill_opaque(buf, 0, PIX, 0xFF336699u);
    opq = now_s() - a;
    guard = buf[0] + buf[PIX - 1];
    a = now_s();
    for (r = 0; r < REPS; ++r) prims_span_fill_blend(buf, 0, PIX, 0x80FF00FFu, 128);
    blend = now_s() - a;
    guard += buf[PIX / 2];
    printf("span opaque  %.1f Mpix/s\n", (double)PIX * REPS / opq / 1e6);
    printf("span blend   %.1f Mpix/s\n", (double)PIX * REPS / blend / 1e6);
    printf("span guard   %u\n", guard);
    free(buf);
}

static void grid_rungs(void)
{
    static const int wh[][2] = {{1920, 1080}, {2560, 1440}, {3840, 2160}};
    int s;
    printf("grid rungs (one overlay, microseconds)\n");
    for (s = 0; s < 3; ++s) {
        int w = wh[s][0], h = wh[s][1], i;
        prims_ladder L;
        uint32_t *buf = (uint32_t *)malloc((size_t)w * (size_t)h * sizeof(uint32_t));
        if (!buf || prims_ladder_init(&L, w, h) != 0) {
            free(buf);
            printf("%dx%d alloc failed\n", w, h);
            continue;
        }
        printf("%dx%d ladder:", w, h);
        for (i = 0; i < L.n; ++i) printf(" %d", L.rungs[i]);
        printf("\n");
        for (i = 0; i < L.n; ++i) {
            double a, dt;
            int cell = L.rungs[i];
            int major_i = i + 2;
            int major = L.rungs[major_i < L.n ? major_i : L.n - 1];
            memset(buf, 0, (size_t)w * (size_t)h * sizeof(uint32_t));
            a = now_s();
            prims_grid_overlay(buf, w, w, h, 0, 0, w, h, cell, major, 0xFFFFFFFFu, 0xFF00FF00u);
            dt = now_s() - a;
            printf("  rung %d cell %d major %d  %.1f us  sample %u\n", i, cell, major,
                   dt * 1e6, buf[0] ^ buf[(size_t)w * (size_t)h / 2]);
        }
        prims_ladder_free(&L);
        free(buf);
    }
}

int main(int argc, char **argv)
{
    struct {
        const char *name;
        uint32_t (*fn)(int);
    } rows[] = {
        {"switch", run_switch},
        {"xmacro", run_xmacro},
        {"fnptr", run_fn},
        {"batch", run_batch},
    };
    int i;
    fill_cmds();
    init_tables();
    printf("dispatch 1e6 mixed primitives, median of 5, seconds\n");
    printf("%-8s %12s %12s %12s %12s\n", "pattern", "empty_s", "empty_sum", "full_s", "full_sum");
    for (i = 0; i < 4; ++i) {
        uint32_t es = 0, fs = 0;
        double et = time_of(rows[i].fn, 0, &es);
        double ft = time_of(rows[i].fn, 1, &fs);
        printf("%-8s %12.6f %12u %12.6f %12u\n", rows[i].name, et, es, ft, fs);
    }
    span_throughput();
    if (argc < 2 || strcmp(argv[1], "--no-grid") != 0) grid_rungs();
    return 0;
}
