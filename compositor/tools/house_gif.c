/* house_gif.c -- slice 2 mode 2, one raw RGB sequence.
 * Each frame is scene_draw_frame of the live canvas, then the house grid
 * blended on those pixels, then the test panel composited on top.
 * The period is the frame count, so the next frame would repeat frame 0.
 * 150 frames is every 8th pose of SCENE_PERIOD (1200).
 *
 *   house_gif <w> <h> <spacing> <frames> <raw-out> [geom]
 *
 * geom, when given, fixes arms, stroke, and the dot rule. The lattice step
 * is spacing. Omitting geom uses spacing for both, which is the old ruler.
 *
 * w and h are a whole multiple of 480x270. The panel scales with that
 * multiple. The blue square travels to the far edge and back, and sits
 * where it started on the frame that closes the loop.
 */

#include "comp.h"
#include "prims.h"
#include "scene.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void paint_panel(uint32_t *px, int w, int h, int frame, int frames, int scale)
{
    int y, margin, sw, sh, y0, travel, half, t, along, x0;
    margin = 4 * scale;
    sw = 16 * scale;
    sh = 20 * scale;
    y0 = 8 * scale;
    for (y = 0; y < h; ++y)
        prims_span_fill_opaque(px + (size_t)y * (size_t)w, 0, w, 0x00E9ECEFu);
    travel = w - margin - sw;
    if (travel < 0) travel = 0;
    half = frames / 2;
    if (half < 1) half = 1;
    t = frame % frames;
    if (t < 0) t = 0;
    along = t <= half ? t : frames - t;
    x0 = margin + (int)((long)along * travel / half);
    if (x0 < 0) x0 = 0;
    if (x0 > w - sw) x0 = w - sw;
    for (y = y0; y < y0 + sh && y < h; ++y)
        prims_span_fill_opaque(px + (size_t)y * (size_t)w, x0, x0 + sw, 0x003838D6u);
}

static int write_rgb(FILE *out, const uint32_t *src, int stride, int w, int h)
{
    unsigned char *rgb = (unsigned char *)malloc((size_t)w * 3u);
    int y, x;
    if (!rgb) return -1;
    for (y = 0; y < h; ++y) {
        const uint32_t *row = src + (size_t)y * (size_t)stride;
        for (x = 0; x < w; ++x) {
            uint32_t p = row[x];
            rgb[3 * x] = (unsigned char)((p >> 16) & 255u);
            rgb[3 * x + 1] = (unsigned char)((p >> 8) & 255u);
            rgb[3 * x + 2] = (unsigned char)(p & 255u);
        }
        if (fwrite(rgb, 3, (size_t)w, out) != (size_t)w) {
            free(rgb);
            return -1;
        }
    }
    free(rgb);
    return 0;
}

static int render_frame(sigl_canvas *canvas, int stride, comp_scene *scene,
                        uint32_t *panel, uint32_t *present, int w, int h,
                        int spacing, int geom, int frame, int frames, int scale)
{
    int pw = 80 * scale, ph = 48 * scale;
    scene_draw_frame(canvas, 0, frame, frames);
    prims_grid_ruler_spaced(canvas->pixels, stride, w, h, 0, 0, w, h, spacing, geom, 0,
                            0xFF969698u, 66, 56, 41);
    paint_panel(panel, pw, ph, frame, frames, scale);
    comp_damage_full(scene);
    return comp_composite(scene, present, w);
}

int main(int argc, char **argv)
{
    int w, h, spacing, geom, frames, scale, stride, rc;
    sigl_canvas *canvas;
    uint32_t *panel, *present, *seam;
    comp_scene scene;
    FILE *out;
    double t0;
    int frame;
    size_t nbytes;
    if (argc != 6 && argc != 7) {
        fprintf(stderr, "usage: house_gif <w> <h> <spacing> <frames> <raw-out> [geom]\n");
        return 2;
    }
    w = atoi(argv[1]);
    h = atoi(argv[2]);
    spacing = atoi(argv[3]);
    frames = atoi(argv[4]);
    geom = argc == 7 ? atoi(argv[6]) : spacing;
    if (w < 480 || h < 270 || w % 480 != 0 || h % 270 != 0 || w / 480 != h / 270) {
        fprintf(stderr, "house_gif: size must be a whole multiple of 480x270\n");
        return 2;
    }
    scale = w / 480;
    if (spacing < 1 || geom < 1 || frames < 2 || (frames % 2) != 0) {
        fprintf(stderr, "house_gif: spacing and geom >= 1, even frame count >= 2\n");
        return 2;
    }
    if (!prims_ruler_gap_ok_spaced(spacing, geom)) {
        fprintf(stderr, "house_gif: spacing %d geom %d fails the open-gap rule\n", spacing, geom);
        return 2;
    }
    canvas = sigl_canvas_alloc(w, h);
    if (!canvas) {
        perror("house_gif");
        return 1;
    }
    stride = (int)(canvas->stride / sizeof(uint32_t));
    panel = (uint32_t *)calloc((size_t)(80 * scale) * (size_t)(48 * scale), sizeof(uint32_t));
    present = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    seam = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    if (!panel || !present || !seam) {
        fprintf(stderr, "house_gif: out of memory\n");
        return 1;
    }
    if (comp_scene_init(&scene, w, h, canvas->pixels, stride) != 0) return 1;
    if (comp_panel_add(&scene, 200 * scale, 108 * scale, 80 * scale, 48 * scale, 1, 0, 0, panel) < 0)
        return 1;
    out = fopen(argv[5], "wb");
    if (!out) {
        perror(argv[5]);
        return 1;
    }
    if (fprintf(out, "house-raw %d %d %d\n", w, h, frames) < 0) return 1;
    t0 = now_s();
    for (frame = 0; frame < frames; ++frame) {
        if (render_frame(canvas, stride, &scene, panel, present, w, h, spacing, geom, frame, frames, scale) != 0)
            return 1;
        if (write_rgb(out, present, w, w, h) != 0) return 1;
        if (frame == 0) memcpy(seam, present, (size_t)w * (size_t)h * sizeof(uint32_t));
        if (frame % 30 == 0) fprintf(stderr, "house_gif: frame %d/%d\n", frame, frames);
    }
    if (render_frame(canvas, stride, &scene, panel, present, w, h, spacing, geom, frames, frames, scale) != 0)
        return 1;
    rc = memcmp(seam, present, (size_t)w * (size_t)h * sizeof(uint32_t));
    fprintf(stderr, "house_gif: seam %s, %.1f s, spacing %d geom %d stroke %d arms %d/%d/%d smalls %s\n",
            rc == 0 ? "matches frame 0" : "MISMATCH", now_s() - t0, spacing, geom,
            prims_ruler_stroke(geom),
            prims_ruler_arm(geom, PRIMS_RULER_LARGE),
            prims_ruler_arm(geom, PRIMS_RULER_MEDIUM),
            prims_ruler_arm(geom, PRIMS_RULER_SMALL),
            prims_ruler_dot(geom, PRIMS_RULER_SMALL) ? "dots" : "crosses");
    nbytes = (size_t)w * (size_t)h * 3u * (size_t)frames;
    fprintf(stderr, "house_gif: wrote %s (%zu bytes of RGB)\n", argv[5], nbytes);
    fclose(out);
    comp_scene_close(&scene);
    free(panel);
    free(present);
    free(seam);
    sigl_canvas_free(canvas);
    return rc == 0 ? 0 : 1;
}
