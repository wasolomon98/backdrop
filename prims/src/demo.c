#include "prims.h"

#include <stdio.h>
#include <stdlib.h>

int main(void)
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
