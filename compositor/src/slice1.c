/* slice1.c -- backdrop plus one solid panel, through the span composite. */

#include "comp_slice1.h"

#include "comp.h"
#include "prims.h"

#include <stdlib.h>

int comp_slice1_render(uint32_t *dst, int stride)
{
    uint32_t *bg;
    comp_scene scene;
    int y, rc;
    if (!dst || stride < COMP_SLICE1_W) return -1;
    bg = (uint32_t *)calloc((size_t)COMP_SLICE1_W * (size_t)COMP_SLICE1_H, sizeof *bg);
    if (!bg) return -1;
    for (y = 0; y < COMP_SLICE1_H; ++y)
        prims_span_fill_opaque(bg + (size_t)y * (size_t)COMP_SLICE1_W, 0, COMP_SLICE1_W, 0xFFFAFAFAu);
    prims_span_fill_opaque(bg + 2u * (size_t)COMP_SLICE1_W, 2, 6, 0xFFC8102Eu);
    if (comp_scene_init(&scene, COMP_SLICE1_W, COMP_SLICE1_H, bg, COMP_SLICE1_W) != 0) {
        free(bg);
        return -1;
    }
    if (comp_panel_add(&scene, COMP_SLICE1_PX, COMP_SLICE1_PY, COMP_SLICE1_PW, COMP_SLICE1_PH,
                       1, 1, 0xFF3838D6u, 0) < 0) {
        comp_scene_close(&scene);
        free(bg);
        return -1;
    }
    comp_damage_full(&scene);
    rc = comp_composite(&scene, dst, stride);
    comp_scene_close(&scene);
    free(bg);
    return rc;
}
