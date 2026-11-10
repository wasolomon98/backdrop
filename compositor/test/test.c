/* test.c -- headless composite: backdrop, one panel, z, damage, input. */

#include "comp.h"
#include "comp_backend.h"
#include "comp_slice1.h"
#include "prims.h"

#include <errno.h>
#include <stdio.h>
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
    expect(comp_scene_init(&s, W, H, bg) == 0, "init");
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
    expect(comp_scene_init(&s, W, H, bg) == 0, "damage init");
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
    expect(comp_scene_init(&s, W, H, bg) == 0, "input init");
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

int main(void)
{
    test_slice1();
    test_z_and_buffer();
    test_damage_and_clip();
    test_input();
    if (fails) {
        fprintf(stderr, "comp: %d failed\n", fails);
        return 1;
    }
    printf("comp: all ok\n");
    return 0;
}
