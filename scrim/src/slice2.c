/* slice2.c -- scene frame plus a '+' grid, held by reference.
 * comp_slice2_open draws the chosen house grid. The older styles stay
 * available through comp_slice2_open_grid. A panel buffer is repainted
 * each step. Frame 0 damages the whole output. Later steps damage only
 * the panel. */

#include "comp_slice2.h"

#include "prims.h"
#include "scene.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { SLICE2_MINOR = 15, SLICE2_MAJOR = 30 };

static int plus_arm(int minor)
{
    int arm = minor / 4;
    if (arm < 7) arm = 7;
    return arm;
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void paint_panel(uint32_t *px, int w, int h, int frame)
{
    int y, x0;
    for (y = 0; y < h; ++y)
        prims_span_fill_opaque(px + (size_t)y * (size_t)w, 0, w, 0x00E9ECEFu);
    x0 = 4 + frame * 14;
    if (x0 < 0) x0 = 0;
    if (x0 > w - 16) x0 = w - 16;
    for (y = 8; y < 28 && y < h; ++y)
        prims_span_fill_opaque(px + (size_t)y * (size_t)w, x0, x0 + 16, 0x003838D6u);
}

int comp_house_spacing(int w, int h)
{
    prims_ladder ladder;
    int tw, th, target, spacing, guard, i, best, best_dist;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    tw = COMP_HOUSE_REF_SPACING * w / COMP_HOUSE_REF_W;
    th = COMP_HOUSE_REF_SPACING * h / COMP_HOUSE_REF_H;
    target = tw < th ? tw : th;
    if (target < 1) target = 1;
    if (prims_ladder_init(&ladder, w, h) != 0) return target;
    best = ladder.rungs[0];
    best_dist = target > best ? target - best : best - target;
    for (i = 1; i < ladder.n; ++i) {
        int d = ladder.rungs[i];
        int dist = d > target ? d - target : target - d;
        if (dist < best_dist || (dist == best_dist && d > best)) {
            best = d;
            best_dist = dist;
        }
    }
    prims_ladder_seek(&ladder, best);
    spacing = best;
    guard = prims_ruler_arm(COMP_HOUSE_GEOM, PRIMS_RULER_LARGE)
          + prims_ruler_arm(COMP_HOUSE_GEOM, PRIMS_RULER_SMALL);
    while (spacing <= guard) {
        int next = prims_ladder_step(&ladder, 1);
        if (next == spacing) break;
        spacing = next;
    }
    prims_ladder_free(&ladder);
    return spacing;
}

int comp_slice2_open(comp_slice2 *g)
{
    return comp_slice2_open_grid(g, 3);
}

int comp_slice2_open_grid(comp_slice2 *g, int grid)
{
    sigl_canvas *canvas;
    int stride, arm, y;
    if (!g) {
        errno = EINVAL;
        return -1;
    }
    memset(g, 0, sizeof *g);
    g->frame = -1;
    canvas = sigl_canvas_alloc(COMP_SLICE2_W, COMP_SLICE2_H);
    if (!canvas) return -1;
    scene_draw_frame(canvas, 0, 0, 120);
    stride = (int)(canvas->stride / sizeof(uint32_t));
    if (grid < 0) {
        arm = plus_arm(SLICE2_MINOR);
        prims_grid_overlay_ex(canvas->pixels, stride, canvas->w, canvas->h, 0, 0, canvas->w,
                              canvas->h, SLICE2_MINOR, SLICE2_MAJOR, 0xFF8F9195u, 0xFF5F6368u,
                              arm, arm, 2, 2);
    } else if (grid == 2) {
        /* One rung finer than 15. Ink and coverages are the construction
         * lines: #969698 at 0.26 / 0.22 / 0.16. */
        prims_grid_ruler_cov(canvas->pixels, stride, canvas->w, canvas->h, 0, 0, canvas->w,
                             canvas->h, 10, 0, 0xFF969698u, 66, 56, 41);
    } else if (grid == 3) {
        int spacing = comp_house_spacing(canvas->w, canvas->h);
        prims_grid_ruler_spaced(canvas->pixels, stride, canvas->w, canvas->h, 0, 0, canvas->w,
                                canvas->h, spacing, COMP_HOUSE_GEOM, 0, 0xFF969698u, 66, 56, 41);
    } else {
        prims_grid_ruler(canvas->pixels, stride, canvas->w, canvas->h, 0, 0, canvas->w, canvas->h,
                         SLICE2_MINOR, grid ? 1 : 0, 0xFF5F6368u, 0xFF8F9195u);
    }
    g->panel = (uint32_t *)calloc((size_t)COMP_SLICE2_PW * (size_t)COMP_SLICE2_PH, sizeof(uint32_t));
    g->present = (uint32_t *)calloc((size_t)COMP_SLICE2_W * (size_t)COMP_SLICE2_H, sizeof(uint32_t));
    if (!g->panel || !g->present) {
        free(g->panel);
        free(g->present);
        sigl_canvas_free(canvas);
        errno = ENOMEM;
        return -1;
    }
    for (y = 0; y < COMP_SLICE2_H; ++y)
        prims_span_fill_opaque(g->present + (size_t)y * (size_t)COMP_SLICE2_W, 0, COMP_SLICE2_W, 0);
    if (comp_scene_init(&g->scene, canvas->w, canvas->h, canvas->pixels, stride) != 0) {
        free(g->panel);
        free(g->present);
        sigl_canvas_free(canvas);
        return -1;
    }
    g->panel_id = comp_panel_add(&g->scene, COMP_SLICE2_PX, COMP_SLICE2_PY, COMP_SLICE2_PW,
                                 COMP_SLICE2_PH, 1, 0, 0, g->panel);
    if (g->panel_id < 0) {
        comp_scene_close(&g->scene);
        free(g->panel);
        free(g->present);
        sigl_canvas_free(canvas);
        return -1;
    }
    g->canvas = canvas;
    return 0;
}

int comp_slice2_step(comp_slice2 *g)
{
    double t0;
    int frame;
    if (!g || !g->canvas) {
        errno = EINVAL;
        return -1;
    }
    frame = g->frame + 1;
    paint_panel(g->panel, COMP_SLICE2_PW, COMP_SLICE2_PH, frame);
    if (frame == 0) comp_damage_full(&g->scene);
    else comp_damage(&g->scene, COMP_SLICE2_PX, COMP_SLICE2_PY, COMP_SLICE2_PW, COMP_SLICE2_PH);
    t0 = now_s();
    if (comp_composite(&g->scene, g->present, COMP_SLICE2_W) != 0) return -1;
    g->us = (now_s() - t0) * 1e6;
    g->frame = frame;
    return 0;
}

void comp_slice2_close(comp_slice2 *g)
{
    if (!g) return;
    comp_scene_close(&g->scene);
    free(g->panel);
    free(g->present);
    sigl_canvas_free(g->canvas);
    memset(g, 0, sizeof *g);
    g->frame = -1;
}
