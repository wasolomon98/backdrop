#include "prims.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Graphite fg_dim, the house gray for axes and rules (VISUAL.md section 3,
 * palette constant FG_DIM). Backdrop names the paper from that palette as
 * GRAPHITE_BG (0xFAFAFA) and does not repeat fg_dim. */
#define PRIMS_HOUSE_GRAY 0xFF5F6368u
#define PRIMS_PURE_WHITE 0xFFFFFFFFu
/* 30% of the way from fg_dim toward white, integer mix, still opaque. */
#define PRIMS_HOUSE_GRAY_LITE 0xFF8F9195u
/* Pentagon ink in the pfp palette (colour[SHAPE_PENTAGON]). */
#define PRIMS_HOUSE_RED 0xFFFF3030u

/* Minor cell is the top rung of gcd(w, h): 120 and 160. The next coarser
 * step is twice that. It still clips an edge it lands on. The bottom is not
 * a multiple of the major cell, so the bottom corners stay minor quarters. */
static int write_white_grid(const char *path, int w, int h, int minor, int major)
{
    uint32_t *px = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    prims_frame f;
    int rc;
    if (!px || prims_frame_init(&f, px, w, h) != 0) {
        free(px);
        return 1;
    }
    prims_clear(&f, PRIMS_PURE_WHITE);
    f.grid_on = 1;
    f.grid_cell = minor;
    f.grid_major = major;
    f.grid_argb = PRIMS_HOUSE_GRAY;
    f.grid_major_argb = PRIMS_HOUSE_GRAY;
    prims_frame_draw(&f);
    rc = prims_write_png(path, px, w, h);
    if (rc != 0) fprintf(stderr, "prims-demo: png write failed: %s\n", path);
    else printf("prims-demo: %s %dx%d minor %d major %d gray #%06X\n",
                path, w, h, minor, major, (unsigned)(PRIMS_HOUSE_GRAY & 0xFFFFFFu));
    prims_frame_free(&f);
    free(px);
    return rc != 0;
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static int plus_arm(int minor)
{
    int arm = minor / 4;
    if (arm < 7) arm = 7;
    return arm;
}

static void span_clipped(uint32_t *px, int stride, int w, int h, int y, int x0, int x1,
                         uint32_t argb)
{
    if (y < 0 || y >= h) return;
    if (x0 < 0) x0 = 0;
    if (x1 > w) x1 = w;
    if (x0 >= x1) return;
    prims_span_fill_opaque(px + (size_t)y * (size_t)stride, x0, x1, argb);
}

/* 2 px stroke through lattice indices 1 and n-1, centred on those lines.
 * Four rectangles, each a run of opaque spans, painted over the grid. */
static void crop_band(uint32_t *px, int stride, int w, int h, int cell)
{
    int nx, ny, x0, y0, x1, y1, row;
    const int t = 2;
    if (cell < 1) return;
    nx = w / cell;
    ny = h / cell;
    if (nx < 2 || ny < 2) return;
    x0 = cell;
    y0 = cell;
    x1 = (nx - 1) * cell;
    y1 = (ny - 1) * cell;
    for (row = 0; row < t; ++row) {
        span_clipped(px, stride, w, h, y0 - (t / 2) + row, x0 - (t / 2), x1 - (t / 2) + t, PRIMS_HOUSE_RED);
        span_clipped(px, stride, w, h, y1 - (t / 2) + row, x0 - (t / 2), x1 - (t / 2) + t, PRIMS_HOUSE_RED);
    }
    for (row = y0 - (t / 2); row < y1 - (t / 2) + t; ++row) {
        span_clipped(px, stride, w, h, row, x0 - (t / 2), x0 - (t / 2) + t, PRIMS_HOUSE_RED);
        span_clipped(px, stride, w, h, row, x1 - (t / 2), x1 - (t / 2) + t, PRIMS_HOUSE_RED);
    }
}

static void paint_preview(uint32_t *px, int w, int h, int minor, int major, int arm)
{
    prims_frame f;
    memset(px, 0, (size_t)w * (size_t)h * sizeof(uint32_t));
    prims_frame_init(&f, px, w, h);
    prims_clear(&f, PRIMS_PURE_WHITE);
    prims_grid_overlay_ex(px, w, w, h, 0, 0, w, h, minor, major,
                          PRIMS_HOUSE_GRAY_LITE, PRIMS_HOUSE_GRAY,
                          arm, arm, 2, 2);
    crop_band(px, w, w, h, minor);
    prims_frame_free(&f);
}

static int write_preview(const char *path, int w, int h, int minor, int major, int time_it)
{
    uint32_t *px = (uint32_t *)malloc((size_t)w * (size_t)h * sizeof(uint32_t));
    int arm = plus_arm(minor);
    int nx, ny, rc;
    double us = 0;
    if (!px) return 1;
    if (time_it) {
        double samples[5];
        int i, a, b;
        for (i = 0; i < 5; ++i) {
            double t0 = now_s();
            paint_preview(px, w, h, minor, major, arm);
            samples[i] = (now_s() - t0) * 1e6;
        }
        for (a = 0; a < 5; ++a)
            for (b = a + 1; b < 5; ++b)
                if (samples[b] < samples[a]) {
                    double s = samples[a];
                    samples[a] = samples[b];
                    samples[b] = s;
                }
        us = samples[2];
    } else paint_preview(px, w, h, minor, major, arm);
    rc = prims_write_png(path, px, w, h);
    nx = w / minor;
    ny = h / minor;
    if (rc != 0) fprintf(stderr, "prims-demo: png write failed: %s\n", path);
    else {
        printf("prims-demo: %s %dx%d minor %d major %d arm %d thick 2/2\n",
               path, w, h, minor, major, arm);
        printf("  band (%d,%d)-(%d,%d) stroke 2 #%06X\n",
               minor, minor, (nx - 1) * minor, (ny - 1) * minor,
               (unsigned)(PRIMS_HOUSE_RED & 0xFFFFFFu));
        if (time_it) printf("  draw median of 5: %.1f us\n", us);
    }
    free(px);
    return rc != 0;
}

static int white_grids(void)
{
    if (write_white_grid("/tmp/prims-grid-white-1080.png", 1920, 1080, 120, 240) != 0)
        return 1;
    if (write_white_grid("/tmp/prims-grid-white-1440.png", 2560, 1440, 160, 320) != 0)
        return 1;
    if (write_preview("/tmp/prims-grid-white-1080-half-band.png", 1920, 1080, 60, 120, 1) != 0)
        return 1;
    if (write_preview("/tmp/prims-grid-white-1440-band.png", 2560, 1440, 160, 320, 0) != 0)
        return 1;
    /* Banner frames. gcd(1360, 480) is 80, so minor 40 and major 80 are rungs:
     * 34 by 12 cells. 680x240 is that layout at half scale. plus_arm clamps
     * 20/4 up to 7. Major 40 still divides both sides. */
    if (write_preview("/tmp/prims-grid-white-banner-1360x480.png", 1360, 480, 40, 80, 0) != 0)
        return 1;
    if (write_preview("/tmp/prims-grid-white-banner-680x240.png", 680, 240, 20, 40, 0) != 0)
        return 1;
    return 0;
}

static int dark_demo(void)
{
    const int w = 480, h = 270;
    uint32_t *px = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    prims_frame f;
    prims_pt tri[3];
    prims_ladder L;
    if (!px || prims_frame_init(&f, px, w, h) != 0) return 1;
    prims_clear(&f, 0xFF101418u);
    prims_rect(&f, 24, 24, 80, 48, 0xFFE24B4Bu, 1);
    prims_ellipse(&f, 220, 80, 50, 28, 0xFF3DDC97u, 1);
    tri[0].x = 300;
    tri[0].y = 30;
    tri[1].x = 420;
    tri[1].y = 40;
    tri[2].x = 360;
    tri[2].y = 120;
    prims_polygon(&f, tri, 3, 0xFF4C6EF5u, 2);
    prims_line(&f, 16, 150, 200, 200, 0xFFF8F9FAu, 1);
    prims_cube(&f, 120, 180, 36.f, 0.6f, 0.4f, 0xFFFFD43Bu, 3);
    prims_octahedron(&f, 250, 190, 34.f, 0.3f, 0.8f, 0xFF748FFCu, 3);
    prims_brush(&f, PRIMS_ELLIPSE, 300, 180, 450, 230, 10, 3, 0xFFFF922Bu, 2);
    if (prims_ladder_init(&L, w, h) == 0) {
        L.major_rungs = 2;
        f.grid_on = 1;
        f.grid_cell = prims_ladder_seek(&L, prims_cell_target(32, 96));
        f.grid_major = prims_ladder_major(&L);
        f.grid_argb = 0xFF868E96u;
        f.grid_major_argb = 0xFFF8F9FAu;
        prims_ladder_free(&L);
    }
    prims_frame_draw(&f);
    if (prims_write_png("/tmp/prims-demo.png", px, w, h) != 0) {
        fprintf(stderr, "prims-demo: png write failed\n");
        prims_frame_free(&f);
        free(px);
        return 1;
    }
    printf("prims-demo: /tmp/prims-demo.png cell %d major %d\n", f.grid_cell, f.grid_major);
    prims_frame_free(&f);
    free(px);
    return 0;
}

static int write_ruler(void)
{
    const int w = 1920, h = 1080, cell = 60;
    uint32_t *px = (uint32_t *)malloc((size_t)w * (size_t)h * sizeof(uint32_t));
    double samples[5];
    int i, a, b, rc;
    if (!px) return 1;
    for (i = 0; i < 5; ++i) {
        double t0 = now_s();
        int y;
        for (y = 0; y < h; ++y)
            prims_span_fill_opaque(px + (size_t)y * (size_t)w, 0, w, PRIMS_PURE_WHITE);
        prims_grid_ruler(px, w, w, h, 0, 0, w, h, cell, 0, PRIMS_HOUSE_GRAY, PRIMS_HOUSE_GRAY_LITE);
        samples[i] = (now_s() - t0) * 1e6;
    }
    for (a = 0; a < 5; ++a)
        for (b = a + 1; b < 5; ++b)
            if (samples[b] < samples[a]) {
                double s = samples[a];
                samples[a] = samples[b];
                samples[b] = s;
            }
    rc = prims_write_png("/tmp/prims-grid-ruler-1080.png", px, w, h);
    if (rc != 0) fprintf(stderr, "prims-demo: png write failed\n");
    else printf("prims-demo: /tmp/prims-grid-ruler-1080.png cell %d stroke %d "
                "arms %d/%d/%d median %.1f us\n",
                cell, prims_ruler_stroke(cell),
                prims_ruler_arm(cell, PRIMS_RULER_LARGE),
                prims_ruler_arm(cell, PRIMS_RULER_MEDIUM),
                prims_ruler_arm(cell, PRIMS_RULER_SMALL), samples[2]);
    free(px);
    return rc != 0;
}

static void fill_paper(uint32_t *px, int w, int h)
{
    int y;
    for (y = 0; y < h; ++y)
        prims_span_fill_opaque(px + (size_t)y * (size_t)w, 0, w, 0xFFFAFAFAu);
}

static int write_house(void)
{
    const int w = 1920, h = 1080, cell = 40;
    const int sw = 640, sh = 360, scell = 40;
    uint32_t *px = (uint32_t *)malloc((size_t)w * (size_t)h * sizeof(uint32_t));
    uint32_t *strip;
    double samples[5];
    int i, a, b, rc, panel;
    static const int cov[3] = {41, 56, 66};
    if (!px) return 1;
    for (i = 0; i < 5; ++i) {
        double t0 = now_s();
        fill_paper(px, w, h);
        prims_grid_ruler_cov(px, w, w, h, 0, 0, w, h, cell, 0, 0xFF969698u, 66, 56, 41);
        samples[i] = (now_s() - t0) * 1e6;
    }
    for (a = 0; a < 5; ++a)
        for (b = a + 1; b < 5; ++b)
            if (samples[b] < samples[a]) {
                double s = samples[a];
                samples[a] = samples[b];
                samples[b] = s;
            }
    rc = prims_write_png("/tmp/prims-grid-house-1080.png", px, w, h);
    free(px);
    if (rc != 0) {
        fprintf(stderr, "prims-demo: png write failed\n");
        return 1;
    }
    printf("prims-demo: /tmp/prims-grid-house-1080.png cell %d paper #FAFAFA "
           "ink #969698 cov %d/%d/%d median %.1f us\n",
           cell, 66, 56, 41, samples[2]);
    strip = (uint32_t *)malloc((size_t)sw * 3u * (size_t)sh * sizeof(uint32_t));
    if (!strip) return 1;
    for (panel = 0; panel < 3; ++panel) {
        int x;
        for (x = 0; x < sw * sh; ++x) {
            int row = x / sw;
            int col = x % sw;
            strip[(size_t)row * (size_t)(sw * 3) + (size_t)(panel * sw + col)] = 0xFFFAFAFAu;
        }
        prims_grid_ruler_cov(strip, sw * 3, sw * 3, sh, panel * sw, 0, sw, sh, scell, 0,
                             0xFF969698u, cov[panel], cov[panel], cov[panel]);
    }
    rc = prims_write_png("/tmp/prims-grid-house-strip.png", strip, sw * 3, sh);
    free(strip);
    if (rc != 0) fprintf(stderr, "prims-demo: strip write failed\n");
    else printf("prims-demo: /tmp/prims-grid-house-strip.png alphas 0.16 | 0.22 | 0.26\n");
    return rc != 0;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--white") == 0) return white_grids();
    if (argc > 1 && strcmp(argv[1], "--ruler") == 0) return write_ruler();
    if (argc > 1 && strcmp(argv[1], "--house") == 0) return write_house();
    return dark_demo();
}
