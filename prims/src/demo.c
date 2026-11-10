#include "prims.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Graphite fg_dim, the house gray for axes and rules (VISUAL.md section 3,
 * palette constant FG_DIM). Backdrop names the paper from that palette as
 * GRAPHITE_BG (0xFAFAFA) and does not repeat fg_dim. */
#define PRIMS_HOUSE_GRAY 0xFF5F6368u
#define PRIMS_PURE_WHITE 0xFFFFFFFFu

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

static int white_grids(void)
{
    if (write_white_grid("/tmp/prims-grid-white-1080.png", 1920, 1080, 120, 240) != 0)
        return 1;
    if (write_white_grid("/tmp/prims-grid-white-1440.png", 2560, 1440, 160, 320) != 0)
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

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--white") == 0) return white_grids();
    return dark_demo();
}
