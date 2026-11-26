/*
 * test/view.c -- request E1-01a: the plate drawn in the round.
 * Compiled by test.sh with the plate, tools/plate_draw.c and sigl
 * (../sigl), where sigl is; not part of any binary.
 *
 * Usage: view MODE ...
 *   geometry     where points of the plate land on a canvas, against
 *                figures worked by hand: a tile is its width across
 *                and half that deep, a metre up is five eighths of it
 *   scale        the scale of a mark that grows, against figures
 *                worked by hand and a plain search: by volume
 *   board        pixels of boards laid by hand: each face in its
 *                mark's colour and its light, the nearer thing over
 *                the farther, a heap, what is held, and a body at a
 *                tile's edge
 *   silent SEED TICKS
 *                a plate drawn at every tick against one that is not:
 *                the same state hash at every tick, and athanor holds
 *                the same bytes at the end; and one plate drawn twice
 *                is the same pixels
 *   palette SEED TICKS EVERY
 *                every pixel of every frame is a colour of the
 *                palette, and the frames are not all one picture
 *   fall         a tree going over, on a board laid by hand: where its
 *                bar is at each tick and each frame of a glide, from
 *                the stepper's angle and the geometry worked here in
 *                doubles; the trunk not drawn until it has landed and
 *                lain; and the same picture as a plate that never cut
 *                the tree once it is done
 *   frame SEED TICKS TILE W H
 *                the sha256 of one frame's pixels, for a gold
 *   frame-at SEED TICKS TILE W H X Y PHASE PHASES EVERY
 *                the same, about the tile X, Y, and from frame PHASE
 *                of PHASES through EVERY ticks (PHASES 0: a plain frame)
 *   canvas PATH W H
 *                makes sigl's shared canvas at a path, as frame does:
 *                a new file put in the old one's place
 *   canvas-seq PATH
 *                a shared canvas's count of presents and its size
 * Exit 0 if the mode ran; a law's breaks are in what it prints. Exit
 * 1 if it could not run, with a line on stderr.
 */

/* Local Headers */
#include "board.h"
#include "hamlet_hinge.h"
#include "hamlet_plate.h"
#include "hamlet_sha256.h"
#include "plate_draw.h"

/* Standard Headers */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    PAPER = 0xFAFAFA,
    TOP = 100,                  /* a level top, lit to keep its fill */
    WEST = 55,                  /* a west wall: away from the NE/up sun */
    SOUTH = 55,                 /* a south wall: likewise, only ambient */
    MM = 1000
};

static int die(const char *what)
{
    fprintf(stderr, "view: %s\n", what);
    return 1;
}

static uint32_t lit(unsigned long rgb, int light)
{
    return (uint32_t)((((rgb >> 16) & 255) * (unsigned)light / 100) << 16 |
                      (((rgb >> 8) & 255) * (unsigned)light / 100) << 8 |
                      ((rgb & 255) * (unsigned)light / 100));
}

/* ---------------------------------------------------------------- */

static int mode_geometry(void)
{
    /* A view of tile 16 about (0, 0, 0) on a canvas 640 by 480: the
     * middle is pixel (320, 240), 256 steps to a pixel. A metre east
     * is 8 pixels right and 4 up; north, 8 left and 4 up; up, 10 up. */
    static const struct {
        long long x, y, z;
        long fx, fy;
    } by_hand[] = {
        { 0, 0, 0, 320 * 256, 240 * 256 },
        { 1000, 0, 0, 328 * 256, 236 * 256 },
        { 0, 1000, 0, 312 * 256, 236 * 256 },
        { 0, 0, 1000, 320 * 256, 230 * 256 },
        { 1000, 1000, 0, 320 * 256, 232 * 256 },
        { -1000, -1000, 0, 320 * 256, 248 * 256 },
        { 3000, -2000, 4000, 360 * 256, 196 * 256 },
        /* Half a metre: half of each step. */
        { 500, 0, 0, 324 * 256, 238 * 256 },
        { 0, 0, -500, 320 * 256, 245 * 256 },
        /* A millimetre east: 16 * 128 / 1000 steps across, down to a
         * whole one (2), and 16 * 64 / 1000 up (1.024, so 1 less,
         * rounded toward the top: 240 * 256 - 1). */
        { 1, 0, 0, 320 * 256 + 2, 240 * 256 - 1 },
        { -1, 0, 0, 320 * 256 - 3, 240 * 256 + 2 }
    };
    plate_view v;
    size_t i;
    long bad = 0;

    v.tile = 16;
    v.x = v.y = v.z = 0;
    for (i = 0; i < sizeof by_hand / sizeof by_hand[0]; i++) {
        sigl_ptfx at = plate_view_fx(&v, 640, 480, by_hand[i].x, by_hand[i].y,
                                     by_hand[i].z);

        if (at.x != by_hand[i].fx || at.y != by_hand[i].fy) {
            fprintf(stderr, "view: (%lld, %lld, %lld) lands on %ld, %ld, "
                    "not %ld, %ld\n", by_hand[i].x, by_hand[i].y,
                    by_hand[i].z, (long)at.x, (long)at.y, by_hand[i].fx,
                    by_hand[i].fy);
            bad++;
        }
    }
    /* The view's own point lands on the middle, whatever it is; and a
     * tile twice as wide moves everything twice as far. */
    v.x = -37123;
    v.y = 5001;
    v.z = 2999;
    for (v.tile = 8; v.tile <= 128; v.tile += 8) {
        sigl_ptfx mid = plate_view_fx(&v, 640, 480, v.x, v.y, v.z);
        sigl_ptfx a = plate_view_fx(&v, 640, 480, v.x + 4000, v.y - 1000,
                                    v.z + 2000);

        bad += mid.x != 320 * 256 || mid.y != 240 * 256;
        bad += a.x - mid.x != v.tile * 640 ||
               mid.y - a.y != v.tile * 192 + v.tile * 320;
    }
    printf("geometry %ld\n", bad);
    return 0;
}

/* The scale by a plain search: the greatest k whose cube's share of
 * FULL cubed is no more than the share held, then no less than the
 * mark's least. */
static int want_scale(const hamlet_mark *m, long long num, long long den)
{
    long long k = 50, least;

    if (m->least == 0)
        return 50;
    if (num > den)
        num = den;
    while (k > 1 && k * k * k * den > 125000 * num)
        k--;
    least = (m->least * 50 + m->size[0] - 1) / m->size[0];
    return (int)(k < least ? least : k);
}

static int mode_scale(void)
{
    static const struct {
        int size, least;
        long long num, den;
        int want;
    } by_hand[] = {
        /* A node of eight pieces, as pieces are taken: half the wood
         * is 39 fiftieths each way, an eighth is half. */
        { 900, 400, 8, 8, 50 }, { 900, 400, 7, 8, 47 },
        { 900, 400, 6, 8, 45 }, { 900, 400, 5, 8, 42 },
        { 900, 400, 4, 8, 39 }, { 900, 400, 3, 8, 36 },
        { 900, 400, 2, 8, 31 }, { 900, 400, 1, 8, 25 },
        /* A stack in a tile of sixteen. Its least is 17 (16.7, up). */
        { 900, 300, 1, 16, 19 }, { 900, 300, 2, 16, 25 },
        { 900, 300, 4, 16, 31 }, { 900, 300, 8, 16, 39 },
        { 900, 300, 16, 16, 50 },
        /* A sixty-fourth is a quarter each way: under the least. */
        { 900, 300, 1, 64, 17 }, { 900, 300, 0, 16, 17 },
        { 900, 300, 99, 16, 50 },
        /* A mark with no least is always full. */
        { 600, 0, 1, 16, 50 }
    };
    hamlet_mark mk;
    long long num, den;
    size_t i;
    long bad = 0, tried = 0;

    memset(&mk, 0, sizeof mk);
    for (i = 0; i < sizeof by_hand / sizeof by_hand[0]; i++) {
        mk.size[0] = mk.size[1] = mk.size[2] = by_hand[i].size;
        mk.least = by_hand[i].least;
        if (plate_draw_scale(&mk, by_hand[i].num, by_hand[i].den) !=
            by_hand[i].want) {
            fprintf(stderr, "view: scale of %lld in %lld, least %d of %d: "
                    "%d, not %d\n", by_hand[i].num, by_hand[i].den,
                    by_hand[i].least, by_hand[i].size,
                    plate_draw_scale(&mk, by_hand[i].num, by_hand[i].den),
                    by_hand[i].want);
            bad++;
        }
    }
    mk.size[0] = mk.size[1] = mk.size[2] = 800;
    for (mk.least = 100; mk.least <= 800; mk.least += 100) {
        for (den = 1; den <= 1000000; den = den * 7 + 3) {
            for (num = 0; num <= den; num += 1 + den / 97) {
                tried++;
                bad += plate_draw_scale(&mk, num, den) !=
                       want_scale(&mk, num, den);
            }
        }
    }
    printf("scale %ld\n", bad);
    printf("tried %ld\n", tried);
    return 0;
}

/* ---------------------------------------------------------------- */
/* Boards                                                            */

typedef struct {
    hamlet_plate p;
    plate_view v;
    sigl_canvas *f;
    long bad;
} shot;

/* The colour of the pixel a point of the plate lands in. */
static uint32_t seen(const shot *s, long long x, long long y, long long z)
{
    sigl_ptfx at = plate_view_fx(&s->v, s->f->w, s->f->h, x, y, z);
    int px = at.x >> 8, py = at.y >> 8;

    if (px < 0 || py < 0 || px >= s->f->w || py >= s->f->h)
        return 0xFF000000u;
    return *sigl_px(s->f, px, py) & 0xFFFFFFu;
}

static void want(shot *s, const char *what, uint32_t have, uint32_t colour)
{
    if (have != colour) {
        fprintf(stderr, "view: %s is %06lX, not %06lX\n", what,
                (unsigned long)have, (unsigned long)colour);
        s->bad++;
    }
}

static void want_one_of(shot *s, const char *what, uint32_t have, uint32_t a,
                        uint32_t b)
{
    if (have != a && have != b) {
        fprintf(stderr, "view: %s is %06lX, not %06lX or %06lX\n", what,
                (unsigned long)have, (unsigned long)a, (unsigned long)b);
        s->bad++;
    }
}

static int shoot(shot *s)
{
    return plate_draw(&s->p, &s->v, s->f);
}

static int mode_board(void)
{
    const hamlet_tab_world *wd = hamlet_tab_world_get();
    const hamlet_node_kind *tree = board_kind(0);
    const hamlet_form *log = board_piece(0), *bunch = board_piece(1);
    const hamlet_mark *dirt, *stone, *folk, *mtree, *mlog, *mbunch, *mheld;
    hamlet_creature *c;
    shot s;
    long long top, cx, cy;
    int a, b, d, e, k;

    memset(&s, 0, sizeof s);
    s.f = sigl_canvas_alloc(640, 480);
    if (s.f == NULL || tree == NULL || log == NULL || bunch == NULL)
        return die("no canvas, or no kinds to lay a board with");

    /* 1. Bare ground, 8 by 5 with its top at z = 0: a surface a metre
     * up, dirt two tiles deep and stone under it, in the three
     * lights; and paper around it. */
    if (board_new(&s.p, 1, 8, 5) != 0)
        return die("a board could not be laid");
    dirt = hamlet_tab_mark_of(HAMLET_MARK_GROUND, wd->kind_material[
               hamlet_ground_kind(&s.p.ground, 1, 1, 0)]);
    stone = hamlet_tab_mark_of(HAMLET_MARK_GROUND, wd->kind_material[
                hamlet_ground_kind(&s.p.ground, 1, 1, -3)]);
    if (dirt == NULL || stone == NULL || dirt == stone)
        return die("the board's ground has no marks");
    plate_view_at(&s.p, 32, 4, 2, &s.v);
    if (s.v.x != 4500 || s.v.y != 2500 || s.v.z != 1000 || shoot(&s) != 0)
        return die("the bare board could not be drawn");
    want_one_of(&s, "a tile's top", seen(&s, 1500, 1500, 1000),
                lit(dirt->fill, 95), lit(dirt->fill, TOP));
    want_one_of(&s, "the far corner's top", seen(&s, 7900, 4900, 1000),
                lit(dirt->fill, 95), lit(dirt->fill, TOP));
    want_one_of(&s, "the south side, in soil", seen(&s, 1500, 0, 500),
                lit(dirt->fill, SOUTH), lit(dirt->fill, SOUTH + 5));
    want_one_of(&s, "the south side, a tile down", seen(&s, 1500, 0, -500),
                lit(dirt->fill, SOUTH), lit(dirt->fill, SOUTH + 5));
    want_one_of(&s, "the south side, in stone", seen(&s, 1500, 0, -1500),
                lit(stone->fill, SOUTH), lit(stone->fill, SOUTH + 5));
    want_one_of(&s, "the west side, in soil", seen(&s, 0, 1500, 500),
                lit(dirt->fill, WEST), lit(dirt->fill, WEST + 5));
    want_one_of(&s, "the west side, in stone", seen(&s, 0, 1500, -2500),
                lit(stone->fill, WEST), lit(stone->fill, WEST + 5));
    want(&s, "the canvas's corner", *sigl_px(s.f, 0, 0) & 0xFFFFFFu, PAPER);
    want(&s, "the canvas's far corner", *sigl_px(s.f, 639, 0) & 0xFFFFFFu,
         PAPER);
    hamlet_plate_close(&s.p);

    /* 2. A founder: a drum 1.7 m tall on the ground, its top in full
     * light, its wall in the west's light on the west and the south's
     * on the south. */
    if (board_new(&s.p, 1, 8, 5) != 0 ||
        (a = hamlet_board_creature(&s.p, 2, 2)) < 1)
        return die("a board could not be laid");
    folk = hamlet_tab_mark_of(HAMLET_MARK_CREATURE,
                              hamlet_plate_creature(&s.p, a)->kind);
    if (folk == NULL || folk->shape != HAMLET_SHAPE_DISC)
        return die("the founders' kind has no drum for a mark");
    top = 1000 + folk->size[2];
    plate_view_at(&s.p, 32, 4, 2, &s.v);
    if (shoot(&s) != 0)
        return die("a board could not be drawn");
    want(&s, "a founder's top", seen(&s, 2500, 2500, top),
         lit(folk->fill, TOP));
    want(&s, "a founder's west side",
         seen(&s, 2500 - folk->size[0] / 2 + 20, 2500, 1000 + 800),
         lit(folk->fill, WEST));
    want(&s, "a founder's south side",
         seen(&s, 2500, 2500 - folk->size[1] / 2 + 20, 1000 + 800),
         lit(folk->fill, SOUTH));
    want_one_of(&s, "the ground beside a founder", seen(&s, 3500, 1500, 1000),
                lit(dirt->fill, 95), lit(dirt->fill, TOP));
    /* 3. A body at a tile's edge is painted with the nearer tile, so
     * that tile's top does not cover its foot. */
    c = &s.p.creature[0];
    c->mx -= 400;
    if (shoot(&s) != 0)
        return die("a board could not be drawn");
    want(&s, "the foot of a founder at a tile's edge",
         seen(&s, c->mx - folk->size[0] / 2 + 20, c->my, 1000 + 60),
         lit(folk->fill, WEST));
    hamlet_plate_close(&s.p);

    /* 4. What covers what. A full node six metres tall at (5, 3); a
     * founder one tile farther on each axis, straight behind it, and
     * one nearer, straight before it. The one behind is not seen; the
     * one before is. */
    if (board_new(&s.p, 1, 9, 6) != 0 ||
        hamlet_board_node(&s.p, 5, 3, tree->name, tree->amount) != 0 ||
        (a = hamlet_board_creature(&s.p, 6, 4)) < 1 ||
        (b = hamlet_board_creature(&s.p, 4, 2)) < 1)
        return die("a board could not be laid");
    mtree = hamlet_tab_mark_of(HAMLET_MARK_NODE_FULL, hamlet_tab_node_id(
                                   tree->name));
    if (mtree == NULL || mtree->size[2] < 3 * folk->size[2] ||
        mtree->size[0] <= folk->size[0])
        return die("the node's mark does not stand over a founder");
    plate_view_at(&s.p, 32, 5, 3, &s.v);
    if (shoot(&s) != 0)
        return die("a board could not be drawn");
    want_one_of(&s, "where the founder behind would be",
                seen(&s, 6500, 4500, top), lit(mtree->fill, WEST),
                lit(mtree->fill, SOUTH));
    want(&s, "the founder before the node", seen(&s, 4500, 2500, top),
         lit(folk->fill, TOP));
    want(&s, "the node's top", seen(&s, 5500, 3500, 1000 + mtree->size[2]),
         lit(mtree->fill, TOP));
    hamlet_plate_close(&s.p);

    /* 5. A heap, a stack of one, and a thing in hand. Eight pieces of
     * the first kind in a tile are half its room: 39 fiftieths each
     * way. What lies on them lies on top; one piece alone is 19. */
    if (board_new(&s.p, 1, 8, 5) != 0 ||
        (d = hamlet_board_thing(&s.p, 1, 3, log->name, 8)) < 1 ||
        (e = hamlet_board_thing(&s.p, 1, 3, bunch->name, 8)) < 1 ||
        hamlet_board_thing(&s.p, 6, 1, log->name, 1) < 1 ||
        (a = hamlet_board_creature(&s.p, 3, 1)) < 1 ||
        hamlet_board_give(&s.p, a, log->name, 1) < 1)
        return die("a board could not be laid");
    mlog = hamlet_tab_mark_of(HAMLET_MARK_THING, hamlet_tab_form_id(log->name));
    mbunch = hamlet_tab_mark_of(HAMLET_MARK_THING,
                                hamlet_tab_form_id(bunch->name));
    mheld = hamlet_tab_mark_of(HAMLET_MARK_HELD, hamlet_tab_form_id(log->name));
    if (mlog == NULL || mbunch == NULL || mheld == NULL ||
        mlog->depth >= mbunch->depth || mlog->fill == mbunch->fill ||
        mlog->shape != HAMLET_SHAPE_RECT || 8 * log->ml * 2 != HAMLET_ML_PER_TILE)
        return die("the pieces' marks do not make this heap");
    (void)d;
    (void)e;
    plate_view_at(&s.p, 32, 4, 2, &s.v);
    if (shoot(&s) != 0)
        return die("a board could not be drawn");
    k = want_scale(mlog, 1, 2);
    top = 1000 + (long long)mlog->size[2] * k / 50;
    cx = 1500;
    cy = 3500;
    want(&s, "the top of a stack of eight, off its middle",
         seen(&s, cx + (long long)mlog->size[0] * k / 100 - 60, cy, top),
         lit(mlog->fill, TOP));
    want(&s, "what lies on the stack",
         seen(&s, cx, cy, top + (long long)mbunch->size[2] *
                                    want_scale(mbunch, 8 * bunch->ml,
                                               HAMLET_ML_PER_TILE) / 50),
         lit(mbunch->fill, TOP));
    k = want_scale(mlog, log->ml, HAMLET_ML_PER_TILE);
    want(&s, "the top of a stack of one",
         seen(&s, 6500, 1500, 1000 + (long long)mlog->size[2] * k / 50),
         lit(mlog->fill, TOP));
    if (seen(&s, 6500, 1500, top) == lit(mlog->fill, TOP) ||
        seen(&s, 6500, 1500, top) == lit(mlog->fill, WEST) ||
        seen(&s, 6500, 1500, top) == lit(mlog->fill, SOUTH)) {
        fprintf(stderr, "view: a stack of one is as tall as one of eight\n");
        s.bad++;
    }
    want(&s, "what a founder holds, over its head",
         seen(&s, 3500, 1500, 1000 + folk->size[2] + mheld->size[2]),
         lit(mheld->fill, TOP));
    hamlet_plate_close(&s.p);

    sigl_canvas_free(s.f);
    printf("board %ld\n", s.bad);
    return 0;
}

/* ---------------------------------------------------------------- */

static int mode_silent(int seed, long long ticks)
{
    hamlet_plate p, q;
    plate_view v;
    sigl_canvas *f = sigl_canvas_alloc(320, 240);
    sigl_canvas *g = sigl_canvas_alloc(320, 240);
    long long t, breaks = 0, twice = 0;
    char a[65], b[65];
    int y;

    if (f == NULL || g == NULL ||
        hamlet_plate_open(&p, (uint32_t)seed, NULL, NULL) != 0 ||
        hamlet_plate_open(&q, (uint32_t)seed, NULL, NULL) != 0)
        return die("a plate could not be made");
    plate_view_home(&p, 8, &v);
    for (t = 0; t <= ticks; t++) {
        if (t > 0 && (hamlet_plate_tick(&p) != 0 || hamlet_plate_tick(&q) != 0))
            return die("a plate stopped");
        if (plate_draw(&p, &v, f) != 0)
            return die("a frame could not be drawn");
        hamlet_plate_hash(&p, a);
        hamlet_plate_hash(&q, b);
        breaks += strcmp(a, b) != 0;
        if (t % 97 == 0) {
            if (plate_draw(&p, &v, g) != 0)
                return die("a frame could not be drawn");
            for (y = 0; y < f->h; y++)
                twice += memcmp(sigl_px(f, 0, y), sigl_px(g, 0, y),
                                (size_t)f->w * 4) != 0;
        }
    }
    printf("hash %lld\n", breaks);
    printf("chunks %d\n",
           chunk_box_bytes(&p.ground.box) != chunk_box_bytes(&q.ground.box) ||
           p.ground.box.dense != q.ground.box.dense);
    printf("twice %lld\n", twice);
    hamlet_plate_close(&p);
    hamlet_plate_close(&q);
    sigl_canvas_free(f);
    sigl_canvas_free(g);
    return 0;
}

/* The sha256 of a canvas's pixels, row by row, as bytes of memory. */
static void canvas_sha(const sigl_canvas *f, char hex[65])
{
    unsigned char *buf = malloc((size_t)f->w * (size_t)f->h * 4);
    int y;

    hex[0] = '\0';
    if (buf == NULL)
        return;
    for (y = 0; y < f->h; y++)
        memcpy(buf + (size_t)y * (size_t)f->w * 4, sigl_px(f, 0, y),
               (size_t)f->w * 4);
    hamlet_sha256_of(buf, (size_t)f->w * (size_t)f->h * 4, hex);
    free(buf);
}

static int mode_palette(int seed, long long ticks, long every)
{
    hamlet_plate p;
    plate_view v;
    sigl_palette pal;
    sigl_canvas *f = sigl_canvas_alloc(640, 360);
    long long t, off = 0, frames = 0, changed = 0;
    char last[65] = "", now[65];
    int x, y;

    if (f == NULL || hamlet_plate_open(&p, (uint32_t)seed, NULL, NULL) != 0 ||
        plate_draw_palette(&pal) != 0)
        return die("a plate or its palette could not be made");
    plate_view_home(&p, 16, &v);
    for (t = 0; t <= ticks; t++) {
        if (t > 0 && hamlet_plate_tick(&p) != 0)
            return die("a plate stopped");
        if (t % every != 0)
            continue;
        if (plate_draw(&p, &v, f) != 0)
            return die("a frame could not be drawn");
        for (y = 0; y < f->h; y++) {
            for (x = 0; x < f->w; x++)
                off += sigl_palette_index(&pal, *sigl_px(f, x, y) &
                                                    0xFFFFFFu) < 0;
        }
        canvas_sha(f, now);
        changed += frames > 0 && strcmp(now, last) != 0;
        strcpy(last, now);
        frames++;
    }
    printf("off-palette %lld\n", off);
    printf("frames %lld\n", frames);
    printf("changed %lld\n", changed);
    printf("colours %d\n", pal.n);
    hamlet_plate_close(&p);
    sigl_canvas_free(f);
    return 0;
}

static int on_ramp(unsigned long rgb, uint32_t px)
{
    int l;

    for (l = 55; l <= 100; l += 5) {
        if (px == lit(rgb, l))
            return l;
    }
    return -1;
}

static int mode_texture(void)
{
    const hamlet_tab_world *wd = hamlet_tab_world_get();
    const hamlet_mark *dirt, *sand, *stone, *water, *stock;
    hamlet_plate p, q;
    plate_view v1, v2;
    sigl_canvas *f1 = sigl_canvas_alloc(640, 360);
    sigl_canvas *f2 = sigl_canvas_alloc(640, 360);
    sigl_canvas *fb = sigl_canvas_alloc(320, 240);
    int dirt_m, sand_m;
    long bad = 0;
    int x, y;

    if (wd == NULL || f1 == NULL || f2 == NULL || fb == NULL)
        return die("no canvas or world table");
    dirt_m = wd->kind_material[CHUNK_DIRT];
    sand_m = wd->kind_material[CHUNK_SAND];
    dirt = hamlet_tab_mark_of(HAMLET_MARK_GROUND, dirt_m);
    sand = hamlet_tab_mark_of(HAMLET_MARK_GROUND, sand_m);
    stone = hamlet_tab_mark_of(HAMLET_MARK_GROUND, wd->kind_material[CHUNK_STONE]);
    water = hamlet_tab_mark_of(HAMLET_MARK_GROUND, wd->kind_material[CHUNK_WATER]);
    stock = hamlet_tab_mark_of(HAMLET_MARK_STOCK, -1);
    if (dirt == NULL || sand == NULL || stone == NULL || water == NULL ||
        stock == NULL)
        return die("missing ground or stock marks");

    /* 1. T1: unsnapped ratio 23/64 sand + 41/64 dirt uses pure ramps (zero
     * blended colours) and matches ~36% sand (distinct from 25% and 50%). */
    if (board_new(&p, 1, 9, 9) != 0)
        return die("texture board 1 failed");
    if (hamlet_plate_fill_sub(&p, 4, 4, 0, (uint16_t)dirt_m, 64) != 0 ||
        hamlet_plate_fill_add(&p, 4, 4, 0, (uint16_t)dirt_m, 41) != 0 ||
        hamlet_plate_fill_add(&p, 4, 4, 0, (uint16_t)sand_m, 23) != 0)
        return die("mixed tile setup failed");
    plate_view_at(&p, 64, 4, 4, &v1);
    if (plate_draw(&p, &v1, fb) != 0)
        return die("mixed tile draw failed");
    {
        int n_sand = 0, n_dirt = 0, n_other = 0;

        for (y = 120 - 8; y <= 120 + 8; y++) {
            for (x = 160 - 16; x <= 160 + 16; x++) {
                uint32_t px = *sigl_px(fb, x, y) & 0xFFFFFFu;

                if (on_ramp(sand->fill, px) >= 0)
                    n_sand++;
                else if (on_ramp(dirt->fill, px) >= 0)
                    n_dirt++;
                else
                    n_other++;
            }
        }
        if (n_other > 0 || n_sand + n_dirt == 0) {
            fprintf(stderr, "view: T1 mix had non-ramp pixels (%d)\n", n_other);
            bad++;
        } else {
            int pct = (n_sand * 100) / (n_sand + n_dirt);

            if (pct <= 27 || pct >= 45) {
                fprintf(stderr, "view: T1 23/64 ratio pct=%d out of range\n",
                        pct);
                bad++;
            }
        }
    }
    hamlet_plate_close(&p);

    /* 2. T2 + T3: dug pit cavity AO, slope contours, and exposed stone. */
    if (board_new(&p, 1, 9, 9) != 0)
        return die("texture board 2 failed");
    if (hamlet_plate_fill_sub(&p, 4, 4, 0, (uint16_t)dirt_m, 64) != 0 ||
        hamlet_plate_fill_sub(&p, 2, 4, 0, (uint16_t)dirt_m, 64) != 0 ||
        hamlet_plate_fill_sub(&p, 2, 4, -1, (uint16_t)dirt_m, 64) != 0)
        return die("pit setup failed");
    plate_view_at(&p, 32, 4, 4, &v1);
    if (plate_draw(&p, &v1, fb) != 0)
        return die("pit draw failed");
    {
        sigl_ptfx pit = plate_view_fx(&v1, fb->w, fb->h, 4500, 4500,
                                      hamlet_plate_surface_mm(&p, 4500, 4500));
        uint32_t pit_px = *sigl_px(fb, pit.x >> 8, pit.y >> 8) & 0xFFFFFFu;
        int pit_l = on_ramp(dirt->fill, pit_px);
        int stone_n = 0, dark_slope = 0;

        if (pit_l < 0 || pit_l > 90) {
            fprintf(stderr, "view: T2 pit AO light=%d not darkened\n", pit_l);
            bad++;
        }
        for (y = 0; y < fb->h; y++) {
            for (x = 0; x < fb->w; x++) {
                uint32_t px = *sigl_px(fb, x, y) & 0xFFFFFFu;
                int dl = on_ramp(dirt->fill, px);

                if (dl >= 55 && dl <= 80)
                    dark_slope++;
                if (on_ramp(stone->fill, px) >= 0)
                    stone_n++;
            }
        }
        if (dark_slope == 0) {
            fprintf(stderr, "view: T2 slope contour/shading missing\n");
            bad++;
        }
        if (stone_n == 0) {
            fprintf(stderr, "view: T3 exposed stone missing\n");
            bad++;
        }
    }
    hamlet_plate_close(&p);

    /* 3. Pan-shimmer world lock + T3 water/stock multi-step check. */
    if (hamlet_plate_open(&p, 1, NULL, NULL) != 0)
        return die("seed 1 open failed");
    plate_view_home(&p, 16, &v1);
    plate_view_at(&p, 16, p.found_x + 2, p.found_y - 1, &v2);
    if (plate_draw(&p, &v1, f1) != 0 || plate_draw(&p, &v2, f2) != 0)
        return die("pan draw failed");
    {
        sigl_ptfx shift = plate_view_fx(&v2, f2->w, f2->h, v1.x, v1.y, v1.z);
        int sx = (shift.x >> 8) - f2->w / 2;
        int sy = (shift.y >> 8) - f2->h / 2;
        long pan_diff = 0, water_mask = 0, stock_mask = 0;

        if ((shift.x & 255) != 0 || (shift.y & 255) != 0) {
            fprintf(stderr, "view: pan shift not whole pixels\n");
            bad++;
        }
        for (y = 0; y < f1->h; y++) {
            int y2 = y + sy;

            for (x = 0; x < f1->w; x++) {
                int x2 = x + sx;
                uint32_t c1 = *sigl_px(f1, x, y) & 0xFFFFFFu;
                int wl = on_ramp(water->fill, c1);
                int sl = on_ramp(stock->fill, c1);

                if (wl >= 0)
                    water_mask |= 1L << ((wl - 55) / 5);
                if (sl >= 0)
                    stock_mask |= 1L << ((sl - 55) / 5);
                if (x2 >= 0 && x2 < f2->w && y2 >= 0 && y2 < f2->h) {
                    uint32_t c2 = *sigl_px(f2, x2, y2) & 0xFFFFFFu;

                    if (c1 != c2)
                        pan_diff++;
                }
            }
        }
        if (pan_diff != 0) {
            fprintf(stderr, "view: pan shimmer mismatch count=%ld\n", pan_diff);
            bad++;
        }
        if ((water_mask & (water_mask - 1)) == 0) {
            fprintf(stderr, "view: T3 water pattern flat (mask=%ld)\n",
                    water_mask);
            bad++;
        }
        if ((stock_mask & (stock_mask - 1)) == 0) {
            fprintf(stderr, "view: T3 stock weave flat (mask=%ld)\n",
                    stock_mask);
            bad++;
        }
    }
    hamlet_plate_close(&p);

    /* 4. T4 seeded decals: deterministic for same seed, differs across seeds. */
    if (board_new(&p, 1, 16, 16) != 0 || board_new(&q, 2, 16, 16) != 0)
        return die("decal boards failed");
    plate_view_at(&p, 24, 8, 8, &v1);
    plate_view_at(&q, 24, 8, 8, &v2);
    if (plate_draw(&p, &v1, f1) != 0 || plate_draw(&q, &v2, f2) != 0)
        return die("decal draws failed");
    {
        long diff_seed = 0;

        for (y = 0; y < f1->h; y++) {
            for (x = 0; x < f1->w; x++) {
                if ((*sigl_px(f1, x, y) & 0xFFFFFFu) !=
                    (*sigl_px(f2, x, y) & 0xFFFFFFu))
                    diff_seed++;
            }
        }
        if (diff_seed == 0) {
            fprintf(stderr, "view: T4 decals did not vary by seed\n");
            bad++;
        }
    }
    hamlet_plate_close(&p);
    hamlet_plate_close(&q);

    sigl_canvas_free(f1);
    sigl_canvas_free(f2);
    sigl_canvas_free(fb);
    printf("texture %ld\n", bad);
    return 0;
}

static int mode_frame(int seed, long long ticks, int tile, int w, int h)
{
    hamlet_plate p;
    plate_view v;
    sigl_canvas *f = sigl_canvas_alloc(w, h);
    char hex[65];

    if (f == NULL || hamlet_plate_open(&p, (uint32_t)seed, NULL, NULL) != 0)
        return die("a plate could not be made");
    if (hamlet_plate_run(&p, ticks) != ticks)
        return die("a plate stopped");
    plate_view_home(&p, tile, &v);
    if (plate_draw(&p, &v, f) != 0)
        return die("a frame could not be drawn");
    canvas_sha(f, hex);
    printf("%s\n", hex);
    hamlet_plate_close(&p);
    sigl_canvas_free(f);
    return 0;
}

/* ---------------------------------------------------------------- */
/* A tree going over                                                 */

/* The middle of the bar at a tilt (Q16 rad), in millimetres, worked in
 * doubles from the cut's record: the pivot is the cut's edge on the
 * side it falls toward, at the stump's top. */
static void bar_middle(const hamlet_pfall *f, double gz, double len,
                       double rad, int32_t theta, double out[3])
{
    double a = (double)f->heading * 2.0 * 3.14159265358979 / 65536.0;
    double th = (double)theta / 65536.0;
    double dx = cos(a), dy = sin(a);
    double px = ((double)f->x + 0.5) * MM + rad * dx;
    double py = ((double)f->y + 0.5) * MM + rad * dy;
    double pz = gz + (double)f->stump_mm;
    double bx = px - rad * cos(th) * dx, by = py - rad * cos(th) * dy;
    double bz = pz + rad * sin(th);

    out[0] = bx + len / 2.0 * sin(th) * dx;
    out[1] = by + len / 2.0 * sin(th) * dy;
    out[2] = bz + len / 2.0 * cos(th);
}

/* The sha of a shot, with the plate's cuts forgotten when asked. */
static int fall_sha(shot *s, int forget, char hex[65])
{
    long long n = s->p.nfall;
    int rc;

    if (forget)
        s->p.nfall = 0;
    rc = shoot(s);
    s->p.nfall = n;
    canvas_sha(s->f, hex);
    return rc;
}

/* The bar's middle is on the tree's colour ramp. */
static void want_bar(shot *s, const char *what, const hamlet_pfall *f,
                     double gz, double len, double rad, int32_t theta,
                     unsigned long fill, int should)
{
    double m[3];
    uint32_t px;

    bar_middle(f, gz, len, rad, theta, m);
    px = seen(s, (long long)llround(m[0]), (long long)llround(m[1]),
              (long long)llround(m[2]));
    if ((on_ramp(fill, px) >= 0) != should) {
        fprintf(stderr, "view: %s: the bar's middle is %06lX, which %s the tree's colours\n",
                what, (unsigned long)px, should ? "is not among" : "is among");
        s->bad++;
    }
}

static int mode_fall(void)
{
    const hamlet_node_kind *tree = board_kind(0);
    const hamlet_mark *mtree, *mtrunk, *mstump;
    const hamlet_tab_time *tm = hamlet_tab_time_get();
    const hamlet_pfall *f;
    shot s;
    char with[65], without[65], other[65], lean[7][65];
    double gz, len, rad;
    long long cut = 10, age, last_age;
    uint32_t land;
    int who, kind, k, ph;
    int32_t th;
    long long ml;

    memset(&s, 0, sizeof s);
    s.f = sigl_canvas_alloc(640, 480);
    if (s.f == NULL || tree == NULL || tm == NULL)
        return die("no canvas, or no tree to lay a board with");
    if (board_new(&s.p, 1, 16, 12) != 0 ||
        hamlet_board_node(&s.p, 6, 5, tree->name, tree->amount) != 0 ||
        (who = hamlet_board_creature(&s.p, 5, 5)) < 1)
        return die("a board could not be laid");
    kind = hamlet_tab_node_id(tree->name);
    mtree = hamlet_tab_mark_of(HAMLET_MARK_NODE_FULL, kind);
    if (mtree == NULL || hamlet_plate_fell_at(&s.p, 6, 5, who, cut, 0) != 0 ||
        s.p.nfall != 1)
        return die("the tree could not be cut");
    f = &s.p.fall[0];
    mtrunk = hamlet_tab_mark_of(HAMLET_MARK_THING, f->trunk_form);
    mstump = hamlet_tab_mark_of(HAMLET_MARK_THING,
                                hamlet_tab_form_id("stump"));
    if (mtrunk == NULL || mstump == NULL || f->ntrunk < 1 ||
        f->tick != cut || f->x != 6 || f->y != 5)
        return die("the cut was not recorded as made");
    plate_view_at(&s.p, 32, 7, 5, &s.v);
    gz = (double)hamlet_plate_surface_mm(&s.p, 6500, 5500);
    len = (double)mtree->size[2] - (double)f->stump_mm;
    rad = (double)mtree->size[0] / 2.0;
    land = hamlet_hinge_fall_ms((uint32_t)len, (uint32_t)f->stump_mm, f->tilt);
    if (land < 1000 || land > 4000)
        return die("a fall of this tree is not between one and four seconds");
    last_age = (long long)(land + 1000) / tm->tick_ms;

    /* 1. Each tick from the cut's own on: the bar is where the stepper's
     * angle puts it; the standing tree is not where it stood. */
    for (age = 0; age <= last_age + 2; age++) {
        char what[64];
        int inside = age * tm->tick_ms < (long long)land + 1000;

        s.p.tick = cut + 1 + age;
        if (shoot(&s) != 0)
            return die("a board could not be drawn");
        snprintf(what, sizeof what, "age %lld ticks", age);
        th = hamlet_hinge_fall_theta((uint32_t)len, (uint32_t)f->stump_mm,
                                     f->tilt, (uint32_t)(age * tm->tick_ms));
        if (inside) {
            want_bar(&s, what, f, gz, len, rad, th, mtree->fill, 1);
            if (th > 100000 &&
                on_ramp(mtree->fill,
                        seen(&s, 6500, 5500, (long long)gz + 3000)) >= 0) {
                fprintf(stderr, "view: the tree still stands where it was cut, at age %lld\n",
                        age);
                s.bad++;
            }
        } else {
            want_bar(&s, what, f, gz, len, rad,
                     hamlet_hinge_theta_ground((uint32_t)len,
                                               (uint32_t)f->stump_mm),
                     mtree->fill, 0);
        }
    }

    /* 2. The picture of a plate that never cut the tree has the stump
     * and the trunk only once the fall is done: the same pixels then,
     * and not before. */
    s.p.tick = cut + 1 + last_age + 2;
    if (fall_sha(&s, 0, with) != 0 || fall_sha(&s, 1, without) != 0 ||
        strcmp(with, without) != 0) {
        fprintf(stderr, "view: a tree that has lain is still drawn falling\n");
        s.bad++;
    }
    for (age = 0; age * tm->tick_ms < (long long)land + 1000; age++) {
        s.p.tick = cut + 1 + age;
        if (fall_sha(&s, 0, with) != 0 || fall_sha(&s, 1, without) != 0)
            return die("a board could not be drawn");
        if (strcmp(with, without) == 0) {
            fprintf(stderr, "view: age %lld: a tree going over is not drawn\n",
                    age);
            s.bad++;
        }
    }

    /* 3. The trunk is not drawn under its fall, and is drawn after. */
    ml = (long long)f->ntrunk * hamlet_tab_form(f->trunk_form)->ml;
    k = want_scale(mtrunk, ml, HAMLET_ML_PER_TILE);
    {
        long long tx = (long long)f->tx * MM + MM / 2;
        long long ty = (long long)f->ty * MM + MM / 2;
        long long tz = (long long)gz + (long long)mtrunk->size[2] * k / 50;
        int same = f->tx == f->x && f->ty == f->y;

        s.p.tick = cut + 1;
        if (shoot(&s) != 0)
            return die("a board could not be drawn");
        if (!same && on_ramp(mtrunk->fill, seen(&s, tx, ty, tz)) >= 0) {
            fprintf(stderr, "view: the trunk is drawn while the tree is going over\n");
            s.bad++;
        }
        s.p.tick = cut + 1 + last_age + 2;
        if (shoot(&s) != 0)
            return die("a board could not be drawn");
        if (on_ramp(mtrunk->fill, seen(&s, tx, ty, tz)) < 0) {
            fprintf(stderr, "view: the trunk is not drawn once it has lain\n");
            s.bad++;
        }
        /* The stump stands the whole time, its lower side in view. */
        s.p.tick = cut + 1;
        if (shoot(&s) != 0)
            return die("a board could not be drawn");
        if (on_ramp(mstump->fill, seen(&s, 6500, 5500 - mstump->size[1] / 2 + 20,
                                       (long long)gz + 100)) < 0) {
            fprintf(stderr, "view: the stump is not drawn at the cut\n");
            s.bad++;
        }
    }

    /* 4. A glide: frame k of 8 through a tick, every 1, is the moment
     * (8 - k) / 8 of a tick before the plate's; the last frame is the
     * plate's own moment, the same pixels as a plain frame; and before
     * the cut's own tick the tree leans in from upright. */
    s.p.tick = cut + 1 + 2;
    if (fall_sha(&s, 0, with) != 0)
        return die("a board could not be drawn");
    s.v.phases = 8;
    s.v.every = 1;
    for (ph = 1; ph <= 8; ph++) {
        long long ms = 2 * (long long)tm->tick_ms -
                       (long long)(8 - ph) * tm->tick_ms / 8;
        char what[64];

        s.v.phase = ph;
        if (shoot(&s) != 0)
            return die("a board could not be drawn");
        snprintf(what, sizeof what, "glide frame %d of 8", ph);
        th = hamlet_hinge_fall_theta((uint32_t)len, (uint32_t)f->stump_mm,
                                     f->tilt, (uint32_t)ms);
        want_bar(&s, what, f, gz, len, rad, th, mtree->fill, 1);
        canvas_sha(s.f, other);
        if (ph == 8 && strcmp(other, with) != 0) {
            fprintf(stderr, "view: the last frame of a glide is not the plain frame\n");
            s.bad++;
        }
        if (ph < 8 && strcmp(other, with) == 0) {
            fprintf(stderr, "view: glide frame %d is the plain frame\n", ph);
            s.bad++;
        }
    }
    s.p.tick = cut + 1;
    for (ph = 1; ph <= 7; ph++) {
        long long age_ms = -(long long)(8 - ph) * tm->tick_ms / 8;
        long long t = tm->tick_ms + age_ms;
        char what[64];

        s.v.phase = ph;
        if (shoot(&s) != 0)
            return die("a board could not be drawn");
        snprintf(what, sizeof what, "lean-in frame %d of 8", ph);
        th = (int32_t)((long long)f->tilt * t / tm->tick_ms);
        want_bar(&s, what, f, gz, len, rad, th, mtree->fill, 1);
        /* The tip is on the bar's axis, and each frame of the lean is
         * a picture of its own: the tree is moving. */
        {
            double m[3];

            bar_middle(f, gz, 2.0 * (len - 100.0), rad, th, m);
            if (on_ramp(mtree->fill, seen(&s, llround(m[0]), llround(m[1]),
                                          llround(m[2]))) < 0) {
                fprintf(stderr, "view: %s: the tip is not where the lean puts it\n", what);
                s.bad++;
            }
            canvas_sha(s.f, lean[ph - 1]);
            for (k = 0; k < ph - 1; k++) {
                if (strcmp(lean[k], lean[ph - 1]) == 0) {
                    fprintf(stderr, "view: %s is the picture of frame %d\n", what, k + 1);
                    s.bad++;
                }
            }
        }
    }
    hamlet_plate_close(&s.p);
    sigl_canvas_free(s.f);
    printf("fall %ld\n", s.bad);
    return 0;
}

/* One frame of seed SEED at TICKS, at the tile X, Y, from a glide's
 * frame PHASE of PHASES through EVERY ticks (PHASES 0 for a plain
 * frame): the sha of its pixels, for a gold. */
static int mode_frame_at(int seed, long long ticks, int tile, int w, int h,
                         int x, int y, int phase, int phases, int every)
{
    hamlet_plate p;
    plate_view v;
    sigl_canvas *f = sigl_canvas_alloc(w, h);
    char hex[65];

    if (f == NULL || hamlet_plate_open(&p, (uint32_t)seed, NULL, NULL) != 0)
        return die("a plate could not be made");
    if (hamlet_plate_run(&p, ticks) != ticks)
        return die("a plate stopped");
    plate_view_at(&p, tile, x, y, &v);
    v.phase = phase;
    v.phases = phases;
    v.every = every;
    if (plate_draw(&p, &v, f) != 0)
        return die("a frame could not be drawn");
    canvas_sha(f, hex);
    printf("%s\n", hex);
    hamlet_plate_close(&p);
    sigl_canvas_free(f);
    return 0;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "geometry") == 0 && argc == 2)
        return mode_geometry();
    if (strcmp(mode, "canvas") == 0 && argc == 5) {
        sigl_shm *c = sigl_shm_create(argv[2], atoi(argv[3]), atoi(argv[4]));

        if (c == NULL)
            return die("a canvas could not be made");
        sigl_shm_close(c);
        return 0;
    }
    if (strcmp(mode, "canvas-seq") == 0 && argc == 3) {
        sigl_shm *c = sigl_shm_open(argv[2]);

        if (c == NULL)
            return die("no canvas there");
        printf("%lu %d %d\n", (unsigned long)sigl_shm_seq(c), c->fb.w, c->fb.h);
        sigl_shm_close(c);
        return 0;
    }
    if (plate_draw_load() != 0)
        return die("the marks did not load");
    if (strcmp(mode, "scale") == 0 && argc == 2)
        return mode_scale();
    if (strcmp(mode, "board") == 0 && argc == 2)
        return mode_board();
    if (strcmp(mode, "texture") == 0 && argc == 2)
        return mode_texture();
    if (strcmp(mode, "silent") == 0 && argc == 4)
        return mode_silent(atoi(argv[2]), atoll(argv[3]));
    if (strcmp(mode, "palette") == 0 && argc == 5)
        return mode_palette(atoi(argv[2]), atoll(argv[3]), atol(argv[4]));
    if (strcmp(mode, "fall") == 0 && argc == 2)
        return mode_fall();
    if (strcmp(mode, "frame-at") == 0 && argc == 12)
        return mode_frame_at(atoi(argv[2]), atoll(argv[3]), atoi(argv[4]),
                             atoi(argv[5]), atoi(argv[6]), atoi(argv[7]),
                             atoi(argv[8]), atoi(argv[9]), atoi(argv[10]),
                             atoi(argv[11]));
    if (strcmp(mode, "frame") == 0 && argc == 7)
        return mode_frame(atoi(argv[2]), atoll(argv[3]), atoi(argv[4]),
                          atoi(argv[5]), atoi(argv[6]));
    return die("usage: view geometry | scale | board | texture | silent SEED TICKS | "
               "palette SEED TICKS EVERY | frame SEED TICKS TILE W H | "
               "fall | frame-at SEED TICKS TILE W H X Y PHASE PHASES EVERY | "
               "canvas PATH W H | canvas-seq PATH");
}
