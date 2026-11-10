/* test.c -- headless composite: backdrop, one panel, z, damage, input. */

#include "comp.h"
#include "comp_backend.h"
#include "comp_slice1.h"
#include "comp_slice2.h"
#include "prims.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;

static void expect(int cond, const char *msg)
{
    if (!cond) {
        fprintf(stderr, "FAIL %s\n", msg);
        ++fails;
    }
}

static uint32_t at(const uint32_t *px, int stride, int x, int y)
{
    return px[(size_t)y * (size_t)stride + (size_t)x];
}

static void test_slice1(void)
{
    uint32_t dst[COMP_SLICE1_W * COMP_SLICE1_H];
    uint32_t shown[COMP_SLICE1_W * COMP_SLICE1_H];
    comp_backend be;
    memset(dst, 0, sizeof dst);
    memset(shown, 0, sizeof shown);
    expect(comp_slice1_render(dst, COMP_SLICE1_W) == 0, "slice1 render");
    expect(at(dst, COMP_SLICE1_W, 0, 0) == 0xFFFAFAFAu, "paper at the origin");
    expect(at(dst, COMP_SLICE1_W, 2, 2) == 0xFFC8102Eu, "backdrop mark copied");
    expect(at(dst, COMP_SLICE1_W, 6, 2) == 0xFFFAFAFAu, "mark ends");
    expect(at(dst, COMP_SLICE1_W, COMP_SLICE1_PX, COMP_SLICE1_PY) == 0xFF3838D6u, "panel origin");
    expect(at(dst, COMP_SLICE1_W, COMP_SLICE1_PX + COMP_SLICE1_PW - 1,
               COMP_SLICE1_PY + COMP_SLICE1_PH - 1) == 0xFF3838D6u,
           "panel far corner");
    expect(at(dst, COMP_SLICE1_W, COMP_SLICE1_PX - 1, COMP_SLICE1_PY) == 0xFFFAFAFAu,
           "pixel left of the panel is paper");
    expect(at(dst, COMP_SLICE1_W, COMP_SLICE1_PX, COMP_SLICE1_PY + COMP_SLICE1_PH) == 0xFFFAFAFAu,
           "pixel under the panel is paper");
    expect(comp_backend_headless_open(&be, shown, COMP_SLICE1_W, COMP_SLICE1_H, COMP_SLICE1_W) == 0,
           "headless open");
    expect(be.present(&be, dst, COMP_SLICE1_W, COMP_SLICE1_H, COMP_SLICE1_W) == 0, "present");
    expect(memcmp(dst, shown, sizeof dst) == 0, "present copied the frame");
    be.close(&be);
    expect(prims_write_png("/tmp/comp-slice1.png", dst, COMP_SLICE1_W, COMP_SLICE1_H) == 0,
           "png write");
}

static void test_z_and_buffer(void)
{
    enum { W = 32, H = 32 };
    uint32_t bg[W * H];
    uint32_t client[4 * 4];
    uint32_t dst[W * H];
    comp_scene s;
    int y, id_far, id_near;
    for (y = 0; y < H; ++y) prims_span_fill_opaque(bg + y * W, 0, W, 0xFFFAFAFAu);
    for (y = 0; y < 4; ++y) prims_span_fill_opaque(client + y * 4, 0, 4, 0xFF18FF18u);
    memset(dst, 0, sizeof dst);
    expect(comp_scene_init(&s, W, H, bg, W) == 0, "init");
    id_far = comp_panel_add(&s, 4, 4, 16, 16, 1, 1, 0xFFFF3030u, 0);
    id_near = comp_panel_add(&s, 8, 8, 4, 4, 2, 0, 0, client);
    expect(id_far > 0 && id_near > id_far, "ids");
    comp_damage_full(&s);
    expect(comp_composite(&s, dst, W) == 0, "composite z");
    expect(at(dst, W, 4, 4) == 0xFFFF3030u, "far panel");
    expect(at(dst, W, 8, 8) == 0xFF18FF18u, "near buffer covers it");
    expect(at(dst, W, 11, 11) == 0xFF18FF18u, "buffer far pixel");
    expect(at(dst, W, 12, 8) == 0xFFFF3030u, "far panel resumes");
    comp_scene_close(&s);
}

static void test_damage_and_clip(void)
{
    enum { W = 40, H = 20 };
    uint32_t bg[W * H];
    uint32_t dst[W * H];
    comp_scene s;
    int y;
    for (y = 0; y < H; ++y) prims_span_fill_opaque(bg + y * W, 0, W, 0xFFFAFAFAu);
    for (y = 0; y < H; ++y) prims_span_fill_opaque(dst + y * W, 0, W, 0xFF000001u);
    expect(comp_scene_init(&s, W, H, bg, W) == 0, "damage init");
    expect(comp_panel_add(&s, -4, -4, 10, 10, 1, 1, 0xFF3838D6u, 0) > 0, "clipped panel");
    comp_damage(&s, 2, 2, 6, 4);
    expect(comp_composite(&s, dst, W) == 0, "damage composite");
    expect(at(dst, W, 0, 0) == 0xFF000001u, "origin is outside the damage rect");
    expect(at(dst, W, 2, 2) == 0xFF3838D6u, "clipped panel inside the damage");
    expect(at(dst, W, 6, 2) == 0xFFFAFAFAu, "inside damage, past the panel");
    expect(at(dst, W, 9, 2) == 0xFF000001u, "outside damage is untouched");
    expect(at(dst, W, 2, 6) == 0xFF000001u, "below the damage rect");
    expect(comp_panel_add(&s, 0, 0, 1, 1, 1, 0, 0, 0) < 0, "a buffer panel needs pixels");
    comp_scene_close(&s);
}

static void test_input(void)
{
    enum { W = 64, H = 64 };
    uint32_t bg[W * H];
    comp_scene s;
    int far, near, target;
    int y;
    for (y = 0; y < H; ++y) prims_span_fill_opaque(bg + y * W, 0, W, 0xFFFAFAFAu);
    expect(comp_scene_init(&s, W, H, bg, W) == 0, "input init");
    far = comp_panel_add(&s, 0, 0, 40, 40, 1, 1, 0xFFFF3030u, 0);
    near = comp_panel_add(&s, 10, 10, 10, 10, 3, 1, 0xFF3838D6u, 0);
    target = -1;
    expect(comp_input(&s, COMP_INPUT_MOTION, 12, 12, 0, &target) == 0, "motion");
    expect(target == near, "motion hits the nearer panel");
    expect(s.focus == COMP_ID_BACKDROP, "motion does not focus");
    expect(comp_input(&s, COMP_INPUT_BUTTON, 12, 12, 1, &target) == 0, "press");
    expect(target == near && s.focus == near, "press focuses the hit");
    expect(comp_input(&s, COMP_INPUT_KEY, 0, 0, 65, &target) == 0, "key");
    expect(target == near, "key follows focus, not the pointer");
    expect(comp_input(&s, COMP_INPUT_BUTTON, 50, 50, 1, &target) == 0, "backdrop press");
    expect(target == COMP_ID_BACKDROP && s.focus == COMP_ID_BACKDROP, "backdrop takes focus");
    expect(comp_input(&s, COMP_INPUT_BUTTON, 4, 4, 1, &target) == 0, "far press");
    expect(target == far && s.focus == far, "lower panel when it is the top hit");
    expect(strcmp(comp_input_name(COMP_INPUT_KEY), "KEY") == 0, "input name");
    expect(comp_input(&s, 99, 0, 0, 0, &target) < 0 && errno == EINVAL, "unknown kind");
    errno = 0;
    expect(comp_backend_wayland_open(0) < 0 && errno == ENOTSUP, "wayland stub does not connect");
    comp_scene_close(&s);
}

static void png_force_opaque(const char *path, const uint32_t *px, int w, int h)
{
    uint32_t *tmp = (uint32_t *)malloc((size_t)w * (size_t)h * sizeof(uint32_t));
    int i, n;
    if (!tmp) {
        expect(0, "png buffer");
        return;
    }
    n = w * h;
    for (i = 0; i < n; ++i) tmp[i] = px[i] | 0xFF000000u;
    expect(prims_write_png(path, tmp, w, h) == 0, path);
    free(tmp);
}

static void test_slice2(void)
{
    comp_slice2 g;
    uint32_t *f0, *f3;
    double us[COMP_SLICE2_FRAMES];
    int i, stride, pixels;
    const uint32_t *live;
    expect(comp_slice2_open(&g) == 0, "slice2 open");
    expect(g.scene.backdrop == g.canvas->pixels, "backdrop is the live canvas");
    expect(comp_house_spacing(960, 540) == 30, "960 spacing is 30");
    expect(comp_house_spacing(COMP_SLICE2_W, COMP_SLICE2_H) == 15, "preview spacing is 15");
    expect(comp_house_spacing(1920, 1080) == 60, "1080 spacing is 60");
    {
        uint32_t paper = 0x00FAFAFAu, large = paper, medium = paper, small = paper;
        int stride0 = (int)(g.canvas->stride / sizeof(uint32_t));
        prims_span_fill_blend(&large, 0, 1, 0xFF969698u, 66);
        prims_span_fill_blend(&medium, 0, 1, 0xFF969698u, 56);
        prims_span_fill_blend(&small, 0, 1, 0xFF969698u, 41);
        expect(at(g.canvas->pixels, stride0, 0, 0) == large, "default large blend");
        expect(at(g.canvas->pixels, stride0, 6, 0) == large, "large arm is 6");
        expect(at(g.canvas->pixels, stride0, 7, 0) == paper, "large arm stops at 6");
        expect(at(g.canvas->pixels, stride0, 0, 6) == large &&
               at(g.canvas->pixels, stride0, 0, 7) == paper, "large stem is 6");
        expect(at(g.canvas->pixels, stride0, 1, 1) == paper, "stroke is one pixel");
        expect(at(g.canvas->pixels, stride0, 15, 0) == small, "small cross on the 15 step");
        expect(at(g.canvas->pixels, stride0, 18, 0) == small &&
               at(g.canvas->pixels, stride0, 19, 0) == paper, "small arm is 3");
        expect(at(g.canvas->pixels, stride0, 30, 0) == medium &&
               at(g.canvas->pixels, stride0, 35, 0) == medium &&
               at(g.canvas->pixels, stride0, 36, 0) == paper, "medium arm is 5");
    }
    stride = (int)(g.canvas->stride / sizeof(uint32_t));
    expect(g.scene.backdrop_stride == stride && stride >= COMP_SLICE2_W, "canvas stride borrowed");
    f0 = (uint32_t *)malloc((size_t)COMP_SLICE2_W * (size_t)COMP_SLICE2_H * sizeof(uint32_t));
    f3 = (uint32_t *)malloc((size_t)COMP_SLICE2_W * (size_t)COMP_SLICE2_H * sizeof(uint32_t));
    expect(f0 && f3, "frame copies");
    for (i = 0; i < COMP_SLICE2_FRAMES; ++i) {
        expect(comp_slice2_step(&g) == 0, "slice2 step");
        us[i] = g.us;
        printf("comp slice2 frame %d: %.1f us, painted %d\n", i, g.us, g.scene.painted);
        if (i == 0 && f0) memcpy(f0, g.present, (size_t)COMP_SLICE2_W * COMP_SLICE2_H * sizeof(uint32_t));
        if (i == COMP_SLICE2_FRAMES - 1 && f3)
            memcpy(f3, g.present, (size_t)COMP_SLICE2_W * COMP_SLICE2_H * sizeof(uint32_t));
    }
    expect(g.scene.painted == 2 * COMP_SLICE2_PW * COMP_SLICE2_PH, "later frame damages only the panel");
    expect(f0 && f3 && at(f0, COMP_SLICE2_W, 0, 0) == at(f3, COMP_SLICE2_W, 0, 0),
           "undamaged origin matches across frames");
    expect(f0 && at(f0, COMP_SLICE2_W, COMP_SLICE2_PX + 4, COMP_SLICE2_PY + 8) == 0x003838D6u,
           "frame 0 mark");
    expect(f3 && at(f3, COMP_SLICE2_W, COMP_SLICE2_PX + 4, COMP_SLICE2_PY + 8) == 0x00E9ECEFu,
           "mark has left that pixel");
    expect(f3 && at(f3, COMP_SLICE2_W, COMP_SLICE2_PX + 4 + 3 * 14, COMP_SLICE2_PY + 8) == 0x003838D6u,
           "frame 3 mark");
    live = g.canvas->pixels;
    expect(live == g.scene.backdrop, "still the same allocation");
    if (f0) png_force_opaque("/tmp/comp-slice2-f0.png", f0, COMP_SLICE2_W, COMP_SLICE2_H);
    if (f3) png_force_opaque("/tmp/comp-slice2-f3.png", f3, COMP_SLICE2_W, COMP_SLICE2_H);
    pixels = g.scene.painted;
    (void)pixels;
    (void)us;
    free(f0);
    free(f3);
    comp_slice2_close(&g);
    expect(comp_slice2_open_grid(&g, -1) == 0, "overlay still opens");
    expect(at(g.canvas->pixels, g.scene.backdrop_stride, 0, 0) == 0xFF5F6368u,
           "overlay keeps the opaque major");
    comp_slice2_close(&g);
}

static void test_slice2c(void)
{
    comp_slice2 g;
    uint32_t paper = 0x00FAFAFAu;
    uint32_t large;
    expect(comp_slice2_open_grid(&g, 2) == 0, "house grid open");
    prims_span_fill_blend(&paper, 0, 1, 0xFF969698u, 66);
    large = paper;
    expect(at(g.canvas->pixels, g.scene.backdrop_stride, 0, 0) == large,
           "origin is the faint construction blend");
    expect(at(g.canvas->pixels, g.scene.backdrop_stride, 0, 0) != 0xFF5F6368u, "not fg_dim");
    expect(comp_slice2_step(&g) == 0, "house frame");
    printf("comp slice2c frame 0: %.1f us, painted %d\n", g.us, g.scene.painted);
    png_force_opaque("/tmp/comp-slice2c-f0.png", g.present, COMP_SLICE2_W, COMP_SLICE2_H);
    comp_slice2_close(&g);
}

static void test_slice2b(void)
{
    comp_slice2 g, plain;
    uint32_t *f0, *f3;
    int i;
    expect(comp_slice2_open_grid(&g, 0) == 0, "ruler open");
    expect(g.scene.backdrop == g.canvas->pixels, "ruler backdrop is the canvas");
    expect(at(g.canvas->pixels, g.scene.backdrop_stride, 0, 0) == 0xFF5F6368u, "large at the origin");
    expect(at(g.canvas->pixels, g.scene.backdrop_stride, 15, 15) == 0xFF8F9195u, "small dot");
    expect(at(g.canvas->pixels, g.scene.backdrop_stride, 14, 15) != 0xFF8F9195u, "dot is one pixel");
    f0 = (uint32_t *)malloc((size_t)COMP_SLICE2_W * (size_t)COMP_SLICE2_H * sizeof(uint32_t));
    f3 = (uint32_t *)malloc((size_t)COMP_SLICE2_W * (size_t)COMP_SLICE2_H * sizeof(uint32_t));
    expect(f0 && f3, "ruler copies");
    for (i = 0; i < COMP_SLICE2_FRAMES; ++i) {
        expect(comp_slice2_step(&g) == 0, "ruler step");
        printf("comp slice2b frame %d: %.1f us, painted %d\n", i, g.us, g.scene.painted);
        if (i == 0 && f0) memcpy(f0, g.present, (size_t)COMP_SLICE2_W * COMP_SLICE2_H * sizeof(uint32_t));
        if (i == COMP_SLICE2_FRAMES - 1 && f3)
            memcpy(f3, g.present, (size_t)COMP_SLICE2_W * COMP_SLICE2_H * sizeof(uint32_t));
    }
    if (f0) png_force_opaque("/tmp/comp-slice2b-f0.png", f0, COMP_SLICE2_W, COMP_SLICE2_H);
    if (f3) png_force_opaque("/tmp/comp-slice2b-f3.png", f3, COMP_SLICE2_W, COMP_SLICE2_H);
    comp_slice2_close(&g);
    expect(comp_slice2_open_grid(&plain, 1) == 0, "nosmall open");
    expect(at(plain.canvas->pixels, plain.scene.backdrop_stride, 15, 15) != 0xFF8F9195u,
           "smalls dropped");
    expect(at(plain.canvas->pixels, plain.scene.backdrop_stride, 0, 0) == 0xFF5F6368u,
           "large remains without smalls");
    expect(comp_slice2_step(&plain) == 0, "nosmall frame");
    png_force_opaque("/tmp/comp-slice2b-nosmall-f0.png", plain.present, COMP_SLICE2_W, COMP_SLICE2_H);
    comp_slice2_close(&plain);
    free(f0);
    free(f3);
}

int main(void)
{
    test_slice1();
    test_z_and_buffer();
    test_damage_and_clip();
    test_input();
    test_slice2();
    test_slice2b();
    test_slice2c();
    if (fails) {
        fprintf(stderr, "comp: %d failed\n", fails);
        return 1;
    }
    printf("comp: all ok\n");
    return 0;
}
