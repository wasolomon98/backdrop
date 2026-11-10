#include "prims.h"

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

static uint32_t at(const prims_frame *f, int x, int y)
{
    return f->px[(size_t)y * (size_t)f->stride + (size_t)x];
}

static void test_spans(void)
{
    uint32_t row[8];
    int i;
    for (i = 0; i < 8; ++i) row[i] = 0xFF000000u;
    prims_span_fill_opaque(row, 2, 5, 0xFF112233u);
    expect(row[1] == 0xFF000000u && row[2] == 0xFF112233u && row[4] == 0xFF112233u &&
               row[5] == 0xFF000000u,
           "opaque span");
    expect(prims_span_match(0xFF112233u, 0xFF110000u, 0xFFFF0000u), "match masked key");
    expect(!prims_span_match(0xFF112233u, 0xFF220000u, 0xFFFF0000u), "match rejects");
    expect(prims_span_set(0xFF112233u, 0x000000ABu, 0x000000FFu) == 0xFF1122ABu, "set channel");
    expect(prims_span_xor(0xFF00FF00u, 0x00FF0000u) == 0xFFFFFF00u, "xor channel");
    prims_span_fill_blend(row, 2, 3, 0xFF000000u, 128);
    expect(row[2] != 0xFF112233u && row[3] == 0xFF112233u, "blend touches only the edge run");
    expect(prims_span_count_match(row, 0, 8, 0xFF112233u, 0xFFFFFFFFu) == 2, "two opaque pixels left");
}

static void test_draw(void)
{
    uint32_t px[64 * 64];
    prims_frame f;
    prims_pt tri[3];
    memset(px, 0, sizeof px);
    expect(prims_frame_init(&f, px, 64, 64) == 0, "init");
    prims_clear(&f, 0xFF000000u);
    expect(prims_rect(&f, 4, 4, 6, 3, 0xFFFF0000u, 1) == 0, "rect cmd");
    expect(prims_line(&f, 0, 20, 10, 20, 0xFF00FF00u, 0) == 0, "line cmd");
    tri[0].x = 30;
    tri[0].y = 10;
    tri[1].x = 50;
    tri[1].y = 10;
    tri[2].x = 40;
    tri[2].y = 28;
    expect(prims_polygon(&f, tri, 3, 0xFF0000FFu, 2) == 0, "poly cmd");
    expect(prims_circle(&f, 16, 40, 4, 0xFFFFFFFFU, 1) == 0, "circle cmd");
    expect(prims_cube(&f, 20, 20, 8.f, 0.4f, 0.3f, 0xFFFFFF00u, 3) == 0, "cube cmd");
    expect(prims_octahedron(&f, 40, 40, 8.f, 0.2f, 0.5f, 0xFF00FFFFu, 3) == 0, "oct cmd");
    expect(prims_brush(&f, PRIMS_RECT, 2, 50, 20, 50, 4, 2, 0xFF808080u, 1) == 0, "brush cmd");
    expect(f.n == 7, "seven commands, grid not enqueued");
    prims_frame_draw(&f);
    expect(at(&f, 5, 5) == 0xFFFF0000u, "rect pixel");
    expect(at(&f, 3, 3) == 0xFF000000u, "outside rect");
    expect(at(&f, 0, 20) == 0xFF00FF00u && at(&f, 10, 20) == 0xFF00FF00u, "hline");
    expect(at(&f, 40, 16) == 0xFF0000FFu, "triangle interior");
    expect(at(&f, 16, 40) == 0xFFFFFFFFu, "circle centre");
    expect(f.n == 7, "draw did not enqueue marks");
    prims_frame_free(&f);
}

static void test_z(void)
{
    uint32_t px[16 * 16];
    prims_frame f;
    memset(px, 0, sizeof px);
    prims_frame_init(&f, px, 16, 16);
    prims_clear(&f, 0xFF000000u);
    prims_rect(&f, 2, 2, 4, 4, 0xFF0000FFu, 5);
    prims_rect(&f, 2, 2, 4, 4, 0xFFFF0000u, 1);
    prims_frame_draw(&f);
    expect(at(&f, 3, 3) == 0xFF0000FFu, "higher z paints later");
    prims_frame_free(&f);
}

static int same_list(const prims_ladder *L, const int *want, int n)
{
    int i;
    if (L->n != n) return 0;
    for (i = 0; i < n; ++i)
        if (L->rungs[i] != want[i]) return 0;
    return 1;
}

static void test_ladder(void)
{
    static const int hd[] = {1, 2, 3, 4, 5, 6, 8, 10, 12, 15, 20, 24, 30, 40, 60, 120};
    static const int qhd[] = {1, 2, 4, 5, 8, 10, 16, 20, 32, 40, 80, 160};
    static const int uhd[] = {1, 2, 3, 4, 5, 6, 8, 10, 12, 15, 16, 20, 24, 30, 40, 48, 60, 80, 120, 240};
    prims_ladder L;
    expect(prims_ladder_init(&L, 1920, 1080) == 0, "ladder 1080");
    expect(same_list(&L, hd, 16), "1920x1080 rungs");
    expect(prims_ladder_seek(&L, 32) == 24, "1080 starts at 24");
    L.major_rungs = 2;
    expect(prims_ladder_major(&L) == 40, "two rungs above 24 is 40");
    expect(prims_ladder_step(&L, 1) == 30, "step up");
    expect(prims_ladder_step(&L, 100) == 120, "clamp top");
    expect(prims_ladder_step(&L, -100) == 1, "clamp bottom");
    prims_ladder_free(&L);
    expect(prims_ladder_init(&L, 2560, 1440) == 0, "ladder 1440");
    expect(same_list(&L, qhd, 12), "2560x1440 rungs");
    expect(prims_ladder_seek(&L, prims_cell_target(16, 192)) == 32, "1440 starts at 32");
    prims_ladder_free(&L);
    expect(prims_ladder_init(&L, 3840, 2160) == 0, "ladder 2160");
    expect(same_list(&L, uhd, 20), "3840x2160 rungs");
    expect(prims_ladder_seek(&L, 32) == 16, "2160 starts at 16");
    prims_ladder_free(&L);
    expect(prims_cell_size(1920, 1080, 32) == 24, "helper matches seek");
}

static void test_grid(void)
{
    uint32_t px[32 * 32];
    prims_frame f;
    prims_node kids[2], root;
    int before;
    memset(px, 0, sizeof px);
    prims_frame_init(&f, px, 32, 32);
    prims_clear(&f, 0xFF000000u);
    prims_rect(&f, 1, 1, 2, 2, 0xFF0000FFu, 0);
    before = (int)f.n;
    f.grid_on = 0;
    prims_frame_draw(&f);
    expect((int)f.n == before, "grid off adds no commands");
    expect(at(&f, 0, 0) == 0xFF000000u, "no plus while off");
    f.grid_on = 1;
    f.grid_cell = 8;
    f.grid_major = 16;
    f.grid_argb = 0xFFFFFFFFU;
    f.grid_major_argb = 0xFF00FF00u;
    prims_frame_draw(&f);
    expect((int)f.n == before, "grid on still adds no commands");
    expect(at(&f, 0, 0) == 0xFF00FF00u, "major plus covers the origin");
    expect(at(&f, 4, 0) == 0xFF00FF00u, "major horizontal arm");
    expect(at(&f, 0, 2) == 0xFF00FF00u, "major vertical arm");
    expect(at(&f, 8, 0) == 0xFFFFFFFFu, "minor lattice column");
    expect(at(&f, 8, 1) == 0xFFFFFFFFu, "minor vertical arm");
    expect(at(&f, 0, 16) == 0xFF00FF00u, "next major rung");
    expect(at(&f, 31, 0) == 0xFF00FF00u, "top-right corner");
    expect(at(&f, 0, 31) == 0xFF00FF00u, "bottom-left corner");
    expect(at(&f, 31, 31) == 0xFF00FF00u, "bottom-right corner");
    expect(at(&f, 31, 8) == 0xFFFFFFFFu, "right-edge minor");
    expect(at(&f, 8, 31) == 0xFFFFFFFFu, "bottom-edge minor");
    memset(&kids, 0, sizeof kids);
    memset(&root, 0, sizeof root);
    root.kind = PRIMS_VBOX;
    root.x = 0;
    root.y = 0;
    root.w = 10;
    root.h = 10;
    root.kids = kids;
    root.nkids = 2;
    prims_layout(&root);
    expect(kids[0].h == 5 && kids[1].y == 5 && kids[1].h == 5, "vbox split");
    root.kind = PRIMS_HBOX;
    prims_layout(&root);
    expect(kids[0].w == 5 && kids[1].x == 5 && kids[1].w == 5, "hbox split");
    prims_frame_free(&f);
}

/* grid.c draws the minor lattice with arm 2 and the major lattice with arm 5. */
static uint32_t look(const uint32_t *px, int stride, int x, int y)
{
    return px[(size_t)y * (size_t)stride + (size_t)x];
}

static void wash(uint32_t *px, int n)
{
    int i;
    for (i = 0; i < n; ++i) px[i] = 0xFF000000u;
}

static void test_grid_edges(void)
{
    uint32_t px[40 * 40];
    const uint32_t bg = 0xFF000000u;
    const uint32_t mi = 0xFFFFFFFFu;
    const uint32_t ma = 0xFF00FF00u;

    /* 32x32 is a multiple of both 8 and 16, so i = n sits on the boundary
     * and clips to pixel 31. Minor arm 2, drawn alone. */
    wash(px, 32 * 32);
    prims_grid_overlay(px, 32, 32, 32, 0, 0, 32, 32, 8, 0, mi, ma);
    expect(look(px, 32, 0, 0) == mi && look(px, 32, 2, 0) == mi && look(px, 32, 0, 2) == mi &&
               look(px, 32, 3, 0) == bg && look(px, 32, 0, 3) == bg,
           "minor top-left quarter");
    expect(look(px, 32, 31, 8) == mi && look(px, 32, 29, 8) == mi && look(px, 32, 28, 8) == bg &&
               look(px, 32, 31, 6) == mi && look(px, 32, 31, 10) == mi &&
               look(px, 32, 31, 5) == bg && look(px, 32, 31, 11) == bg,
           "minor right-edge half");
    expect(look(px, 32, 8, 31) == mi && look(px, 32, 6, 31) == mi && look(px, 32, 10, 31) == mi &&
               look(px, 32, 5, 31) == bg && look(px, 32, 11, 31) == bg &&
               look(px, 32, 8, 29) == mi && look(px, 32, 8, 28) == bg,
           "minor bottom-edge half");
    expect(look(px, 32, 31, 31) == mi && look(px, 32, 29, 31) == mi && look(px, 32, 28, 31) == bg &&
               look(px, 32, 31, 29) == mi && look(px, 32, 31, 28) == bg,
           "minor bottom-right quarter");
    expect(look(px, 32, 31, 0) == mi && look(px, 32, 29, 0) == mi && look(px, 32, 31, 2) == mi &&
               look(px, 32, 28, 0) == bg && look(px, 32, 31, 3) == bg,
           "minor top-right quarter");
    expect(look(px, 32, 0, 31) == mi && look(px, 32, 2, 31) == mi && look(px, 32, 0, 29) == mi &&
               look(px, 32, 3, 31) == bg && look(px, 32, 0, 28) == bg,
           "minor bottom-left quarter");

    /* Major arm 5. The minor pass is painted in the background colour so it
     * does not hide the major mark; arm 5 is the second lattice only. */
    wash(px, 32 * 32);
    prims_grid_overlay(px, 32, 32, 32, 0, 0, 32, 32, 8, 16, bg, ma);
    expect(look(px, 32, 0, 0) == ma && look(px, 32, 5, 0) == ma && look(px, 32, 0, 5) == ma &&
               look(px, 32, 6, 0) == bg && look(px, 32, 0, 6) == bg,
           "major top-left quarter");
    expect(look(px, 32, 31, 16) == ma && look(px, 32, 26, 16) == ma && look(px, 32, 25, 16) == bg &&
               look(px, 32, 31, 11) == ma && look(px, 32, 31, 21) == ma &&
               look(px, 32, 31, 10) == bg && look(px, 32, 31, 22) == bg,
           "major right-edge half");
    expect(look(px, 32, 16, 31) == ma && look(px, 32, 11, 31) == ma && look(px, 32, 21, 31) == ma &&
               look(px, 32, 10, 31) == bg && look(px, 32, 22, 31) == bg &&
               look(px, 32, 16, 26) == ma && look(px, 32, 16, 25) == bg,
           "major bottom-edge half");
    expect(look(px, 32, 31, 31) == ma && look(px, 32, 26, 31) == ma && look(px, 32, 25, 31) == bg &&
               look(px, 32, 31, 26) == ma && look(px, 32, 31, 25) == bg,
           "major bottom-right quarter");
    expect(look(px, 32, 0, 16) == ma && look(px, 32, 5, 16) == ma && look(px, 32, 6, 16) == bg &&
               look(px, 32, 0, 11) == ma && look(px, 32, 0, 21) == ma,
           "major left-edge half mirrors the right");

    /* Both lattices. Major paints over the shared boundary; minor keeps the
     * columns and rows the major arm does not reach. */
    wash(px, 32 * 32);
    prims_grid_overlay(px, 32, 32, 32, 0, 0, 32, 32, 8, 16, mi, ma);
    expect(look(px, 32, 31, 8) == mi && look(px, 32, 29, 8) == mi && look(px, 32, 31, 9) == mi,
           "combined right-edge stays minor");
    expect(look(px, 32, 8, 31) == mi && look(px, 32, 8, 30) == mi && look(px, 32, 10, 31) == mi &&
               look(px, 32, 6, 31) == mi,
           "combined bottom-edge stays minor");
    expect(look(px, 32, 31, 31) == ma && look(px, 32, 27, 31) == ma && look(px, 32, 31, 27) == ma &&
               look(px, 32, 0, 31) == ma && look(px, 32, 31, 0) == ma && look(px, 32, 0, 0) == ma,
           "combined corners are the major quarter");
    expect(look(px, 32, 4, 31) == ma && look(px, 32, 16, 26) == ma && look(px, 32, 16, 25) == mi,
           "major bottom arm wins, minor fills the gap under it");

    /* 20 is not a multiple of 8. i = n lands at 16, inside, and the frame
     * edge itself is not a half-plus. */
    wash(px, 20 * 20);
    prims_grid_overlay(px, 20, 20, 20, 0, 0, 20, 20, 8, 0, mi, ma);
    expect(look(px, 20, 16, 0) == mi && look(px, 20, 18, 0) == mi && look(px, 20, 14, 0) == mi &&
               look(px, 20, 16, 2) == mi && look(px, 20, 19, 0) == bg && look(px, 20, 19, 1) == bg,
           "non-multiple keeps a full plus at i = n");
    expect(look(px, 20, 0, 16) == mi && look(px, 20, 0, 18) == mi && look(px, 20, 0, 19) == bg &&
               look(px, 20, 19, 19) == bg,
           "non-multiple has no bottom or corner mark");

    /* 18 is not a multiple either, and the arm of the last interior point
     * is clipped by the frame without moving that point onto the edge. */
    wash(px, 18 * 18);
    prims_grid_overlay(px, 18, 18, 18, 0, 0, 18, 18, 8, 0, mi, ma);
    expect(look(px, 18, 16, 0) == mi && look(px, 18, 17, 0) == mi && look(px, 18, 16, 1) == mi &&
               look(px, 18, 17, 1) == bg && look(px, 18, 14, 0) == mi,
           "clipped arm keeps its centre inside the frame");

    /* One axis divides, the other does not. */
    wash(px, 24 * 20);
    prims_grid_overlay(px, 24, 24, 20, 0, 0, 24, 20, 8, 0, mi, ma);
    expect(look(px, 24, 23, 0) == mi && look(px, 24, 21, 0) == mi && look(px, 24, 20, 0) == bg &&
               look(px, 24, 23, 1) == mi && look(px, 24, 0, 19) == bg && look(px, 24, 23, 19) == bg,
           "right edge half when only the width divides");

    /* Box inset in the canvas: outward pixels stay background. */
    wash(px, 40 * 40);
    prims_grid_overlay(px, 40, 40, 40, 1, 2, 16, 16, 8, 0, mi, ma);
    expect(look(px, 40, 1, 2) == mi && look(px, 40, 0, 2) == bg && look(px, 40, 1, 1) == bg &&
               look(px, 40, 3, 2) == mi && look(px, 40, 1, 4) == mi,
           "box origin is a quarter, clipped to the box");
    expect(look(px, 40, 16, 10) == mi && look(px, 40, 14, 10) == mi && look(px, 40, 13, 10) == bg &&
               look(px, 40, 17, 10) == bg && look(px, 40, 16, 12) == mi && look(px, 40, 16, 13) == bg,
           "box right edge is a half-plus inside the box");
    expect(look(px, 40, 16, 17) == mi && look(px, 40, 14, 17) == mi && look(px, 40, 16, 15) == mi &&
               look(px, 40, 17, 17) == bg && look(px, 40, 16, 18) == bg,
           "box corner is a quarter-plus, outside the box stays clear");
}

static void test_grid_style(void)
{
    uint32_t a[64 * 64], b[64 * 64];
    int i;
    for (i = 0; i < 64 * 64; ++i) a[i] = b[i] = 0xFF000000u;
    prims_grid_overlay(a, 64, 64, 64, 0, 0, 64, 64, 16, 32, 0xFFFFFFFFu, 0xFF00FF00u);
    prims_grid_overlay_ex(b, 64, 64, 64, 0, 0, 64, 64, 16, 32, 0xFFFFFFFFu, 0xFF00FF00u, 2, 5, 1, 1);
    expect(memcmp(a, b, sizeof a) == 0, "thick 1 matches the default stroke");
    for (i = 0; i < 64 * 64; ++i) a[i] = 0;
    prims_grid_overlay_ex(a, 64, 64, 64, 0, 0, 64, 64, 32, 0, 0xFF112233u, 0, 8, 8, 2, 2);
    expect(a[32 * 64 + 24] == 0xFF112233u && a[32 * 64 + 23] == 0, "arm reaches a quarter and stops");
    expect(a[31 * 64 + 32] == 0xFF112233u, "2 px bar includes the row above the centre");
    expect(a[30 * 64 + 32] == 0xFF112233u && a[30 * 64 + 31] == 0xFF112233u && a[30 * 64 + 30] == 0,
           "stem is 2 px wide");
    expect(a[63] == 0xFF112233u && a[55] == 0xFF112233u && a[54] == 0, "right-edge arm");
    expect(a[64 + 63] == 0xFF112233u && a[62] == 0xFF112233u, "right edge keeps both stroke pixels");
    expect(a[63 * 64 + 63] == 0xFF112233u && a[62 * 64 + 63] == 0xFF112233u, "bottom-right quarter");
    expect(a[55 * 64 + 63] == 0xFF112233u && a[54 * 64 + 63] == 0, "bottom tip of the boundary mark");
}

static void test_ruler(void)
{
    uint32_t px[60 * 60];
    int i, cells[8] = {8, 10, 15, 16, 20, 30, 40, 60};
    expect(prims_ruler_stroke(15) == 1, "15 px stroke");
    expect(prims_ruler_arm(15, PRIMS_RULER_LARGE) == 4, "15 px large arm");
    expect(prims_ruler_arm(15, PRIMS_RULER_MEDIUM) == 4, "15 px medium arm");
    expect(prims_ruler_dot(15, PRIMS_RULER_SMALL) == 1, "15 px smalls are dots");
    expect(prims_ruler_dot(15, PRIMS_RULER_LARGE) == 0, "large stays a cross");
    expect(prims_ruler_dot(15, PRIMS_RULER_MEDIUM) == 0, "medium stays a cross");
    expect(prims_ruler_arm(60, PRIMS_RULER_LARGE) == 18, "60 px large arm");
    expect(prims_ruler_arm(60, PRIMS_RULER_MEDIUM) == 15, "60 px medium arm");
    expect(prims_ruler_arm(60, PRIMS_RULER_SMALL) == 9, "60 px small arm");
    expect(prims_ruler_stroke(60) == 3, "60 px stroke");
    expect(prims_ruler_dot(60, PRIMS_RULER_SMALL) == 0, "60 px smalls stay crosses");
    for (i = 0; i < 8; ++i) expect(prims_ruler_gap_ok(cells[i]), "open gap");
    for (i = 0; i < 60 * 60; ++i) px[i] = 0xFFFFFFFFu;
    prims_grid_ruler(px, 60, 60, 60, 0, 0, 60, 60, 15, 0, 0xFF5F6368u, 0xFF8F9195u);
    expect(px[0] == 0xFF5F6368u, "origin large");
    expect(px[4] == 0xFF5F6368u && px[5] == 0xFFFFFFFFu, "large arm is 4");
    expect(px[15] == 0xFF8F9195u && px[14] == 0xFFFFFFFFu && px[16] == 0xFFFFFFFFu,
           "small is a 1 px dot");
    expect(px[60 + 15] == 0xFFFFFFFFu, "dot has no stem");
    expect(px[30] == 0xFF5F6368u && px[26] == 0xFF5F6368u && px[25] == 0xFFFFFFFFu,
           "medium every 30 px, arm 4");
    expect(px[59] == 0xFF5F6368u && px[55] == 0xFF5F6368u && px[54] == 0xFFFFFFFFu,
           "far edge sits on the last pixel");
    expect(px[4 * 60 + 59] == 0xFF5F6368u && px[5 * 60 + 59] == 0xFFFFFFFFu,
           "edge arm goes inward");
    expect(prims_ruler_gap_ok(10) && prims_ruler_gap_ok(40), "finer cells keep the gap");
    {
        uint32_t one = 0xFFFAFAFAu;
        uint32_t house[30 * 30];
        int n;
        prims_span_fill_blend(&one, 0, 1, 0xFF969698u, 66);
        for (n = 0; n < 30 * 30; ++n) house[n] = 0xFFFAFAFAu;
        prims_grid_ruler_cov(house, 30, 30, 30, 0, 0, 30, 30, 15, 0, 0xFF969698u, 66, 56, 41);
        expect(house[0] == one, "large mark is the construction blend");
        expect(house[0] != 0xFF5F6368u && house[0] != 0xFF969698u, "not the opaque inks");
        expect(((house[15] >> 16) & 255) > ((house[0] >> 16) & 255), "small coverage is lighter");
    }
    expect(prims_ruler_stroke(20) == 1, "20 px stroke");
    expect(prims_ruler_arm(20, PRIMS_RULER_LARGE) == 6, "20 px large arm");
    expect(prims_ruler_arm(20, PRIMS_RULER_MEDIUM) == 5, "20 px medium arm");
    expect(prims_ruler_arm(20, PRIMS_RULER_SMALL) == 3, "20 px small arm");
    expect(prims_ruler_dot(20, PRIMS_RULER_SMALL) == 0, "20 px smalls stay crosses");
    expect(prims_ruler_gap_ok_spaced(30, 20) && prims_ruler_gap_ok_spaced(60, 20),
           "fixed marks keep the gap at a wider spacing");
    {
        uint32_t fit[90 * 90], wide[90 * 90];
        int n, y, x;
        for (n = 0; n < 90 * 90; ++n) fit[n] = wide[n] = 0xFFFAFAFAu;
        prims_grid_ruler_spaced(fit, 90, 90, 90, 0, 0, 90, 90, 20, 20, 0, 0xFF969698u, 66, 56, 41);
        prims_grid_ruler_spaced(wide, 90, 90, 90, 0, 0, 90, 90, 30, 20, 0, 0xFF969698u, 66, 56, 41);
        for (y = 0; y <= 6; ++y)
            for (x = 0; x <= 6; ++x)
                expect(wide[y * 90 + x] == fit[y * 90 + x], "spacing keeps the reference mark");
        expect(wide[6] != 0xFFFAFAFAu && wide[7] == 0xFFFAFAFAu, "large arm stays 6");
        expect(wide[7 * 90] == 0xFFFAFAFAu, "large stem stays 6");
        expect(wide[30] != wide[0] && wide[30] != 0xFFFAFAFAu, "small sits on the wider lattice");
        expect(wide[27] == wide[30] && wide[26] == 0xFFFAFAFAu, "small arm stays 3");
        expect(wide[60] != wide[30] && wide[65] == wide[60] && wide[66] == 0xFFFAFAFAu,
               "medium arm stays 5");
    }
}

static void test_png(void)
{
    uint32_t px[4] = {0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu, 0xFFFFFFFFu};
    FILE *fp;
    unsigned char sig[8];
    expect(prims_write_png("/tmp/prims-test.png", px, 2, 2) == 0, "png write");
    fp = fopen("/tmp/prims-test.png", "rb");
    expect(fp != 0, "png open");
    if (fp) {
        expect(fread(sig, 1, 8, fp) == 8, "png sig read");
        expect(memcmp(sig, "\211PNG\r\n\032\n", 8) == 0, "png signature");
        fclose(fp);
    }
}

int main(void)
{
    test_spans();
    test_draw();
    test_z();
    test_ladder();
    test_grid();
    test_grid_edges();
    test_grid_style();
    test_ruler();
    test_png();
    if (fails) {
        fprintf(stderr, "prims: %d failed\n", fails);
        return 1;
    }
    printf("prims: all ok\n");
    return 0;
}
