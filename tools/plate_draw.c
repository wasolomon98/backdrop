/*
 * tools/plate_draw.c -- the plate drawn in the round, through sigl
 * (request E1-01a).
 * Provides: tools/plate_draw.h.
 * How: the painter's order of a grid. Seen from the south-west and
 * above, a cube can hide another only if it is no farther east, no
 * farther north and no lower; so columns are painted from the
 * north-east corner to the south-west one, each from its ground up
 * to what stands on it, and whatever is painted later is nearer.
 * Everything is triangles on sigl's own grid (sigl_tri_fx, 24.8 fixed
 * point), worked in whole numbers from millimetres: no fraction is
 * kept and libm is not asked.
 * Assumptions: ISO C99; sigl's public contract (include/sigl.h) and
 * the plate's public header. A tool's file: it may not change the
 * plate, and does not.
 */

/* Local Headers */
#include "plate_draw.h"

/* Standard Headers */
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

enum {
    TILE_MM = 1000,
    PAPER = 0xFAFAFA,           /* Graphite's paper, as the old view's */
    /* The light a face is drawn in, per cent of its mark's fill: what
     * faces up, what faces west and what faces south. */
    LIGHT_TOP = 100,
    LIGHT_WEST = 80,
    LIGHT_SOUTH = 62,
    RING = 24,                  /* corners of a drum */
    RING_WEST = 9,              /* the corner at 135 degrees: the first
                                 * of the half that faces the observer */
    RING_SOUTH = 15,            /* 225 degrees: from here it faces south */
    RING_END = 21               /* 315 degrees: the last */
};

/* The cosine of 0 to 90 degrees by fifteens, times 65536. */
static const long COS[7] = { 65536, 63303, 56756, 46341, 32768, 16962, 0 };

static long ring_cos(int i)
{
    int q = (i % RING) / 6, r = (i % RING) % 6;

    return q == 0 ? COS[r] : q == 1 ? -COS[6 - r] : q == 2 ? -COS[r]
                                                           : COS[6 - r];
}

static long ring_sin(int i)
{
    return ring_cos(i + 18);
}

/* Floor division by a positive number. */
static long long fdiv(long long a, long long b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

/* To the nearest whole, half away from zero. */
static long long rdiv(long long a, long long b)
{
    return a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b);
}

static uint32_t lit(unsigned long rgb, int light)
{
    unsigned r = (unsigned)((rgb >> 16) & 255) * (unsigned)light / 100;
    unsigned g = (unsigned)((rgb >> 8) & 255) * (unsigned)light / 100;
    unsigned b = (unsigned)(rgb & 255) * (unsigned)light / 100;

    return sigl_rgb((uint8_t)r, (uint8_t)g, (uint8_t)b);
}

int plate_draw_load(void)
{
    return hamlet_marks_load();
}

static int tile_ok(int tile)
{
    return tile >= PLATE_DRAW_TILE_MIN && tile <= PLATE_DRAW_TILE_MAX &&
           tile % 8 == 0;
}

void plate_view_at(const hamlet_plate *p, int tile, int x, int y,
                   plate_view *v)
{
    int top = hamlet_ground_top(&p->ground, x, y);

    v->tile = tile;
    v->x = x * TILE_MM + TILE_MM / 2;
    v->y = y * TILE_MM + TILE_MM / 2;
    v->z = (top < 0 ? 0 : top + 1) * TILE_MM;
}

void plate_view_home(const hamlet_plate *p, int tile, plate_view *v)
{
    if (p->stock_east > 0)
        plate_view_at(p, tile, p->found_x, p->found_y, v);
    else
        plate_view_at(p, tile, p->ground.x0 + p->ground.nx / 2,
                      p->ground.y0 + p->ground.ny / 2, v);
}

sigl_ptfx plate_view_fx(const plate_view *v, int w, int h, long long x,
                        long long y, long long z)
{
    long long dx = x - v->x, dy = y - v->y, dz = z - v->z;
    sigl_ptfx o;

    /* In pixels times 256, from the canvas's middle: a metre east is
     * half a tile across and a quarter up, a metre north half a tile
     * back across and a quarter up, a metre up five eighths up. */
    o.x = (int32_t)(w * 128LL + fdiv((dx - dy) * v->tile * 128, TILE_MM));
    o.y = (int32_t)(h * 128LL - fdiv((dx + dy) * v->tile * 64 +
                                     dz * v->tile * 160, TILE_MM));
    return o;
}

int plate_draw_scale(const hamlet_mark *m, long long num, long long den)
{
    const long long full = PLATE_DRAW_FULL;
    long long k = full, least;

    if (m == NULL || m->least == 0 || m->size[0] <= 0 || den <= 0)
        return PLATE_DRAW_FULL;
    if (num < 0)
        num = 0;
    if (num > den)
        num = den;
    while (k > 1 && k * k * k * den > full * full * full * num)
        k--;
    least = (m->least * full + m->size[0] - 1) / m->size[0];
    if (k < least)
        k = least;
    return (int)(k > full ? full : k);
}

/* ---------------------------------------------------------------- */

typedef struct {
    const hamlet_plate *p;
    const plate_view *v;
    sigl_canvas *f;
    int sea;                    /* the sea's top tile */
    const hamlet_mark *ground[HAMLET_TAB_KINDS];    /* by athanor's kind */
    const hamlet_mark *stock;
} painter;

/* Something on the ground: a mark at a place, as large as it is. */
typedef struct {
    long turn;                  /* the column it is painted with */
    long long far;              /* east plus north: the farther first */
    int layer, seq;
    const hamlet_mark *m;
    long long x, y, z;          /* the middle of its foot, mm */
    int k;
} item;

static sigl_ptfx at(const painter *t, long long x, long long y, long long z)
{
    return plate_view_fx(t->v, t->f->w, t->f->h, x, y, z);
}

/* A face of four corners, as two triangles that share a side. */
static void face(const painter *t, sigl_ptfx a, sigl_ptfx b, sigl_ptfx c,
                 sigl_ptfx d, uint32_t colour)
{
    sigl_tri_fx(t->f, a, b, c, colour);
    sigl_tri_fx(t->f, a, c, d, colour);
}

/* The mark of the matter in tile (x, y, z), or of the land rule if
 * the tile has no fill. */
static const hamlet_mark *tile_mark(const painter *t, int x, int y, int z)
{
    const hamlet_fill *f = hamlet_plate_fill(t->p, x, y, z);
    const hamlet_mark *m;
    const hamlet_ground *g = &t->p->ground;
    int kind, i, mat = 0, n = 0;

    if (f != NULL) {
        for (i = 0; i < f->nmat; i++) {
            if (f->slot[i].n > n && f->slot[i].mat != 0) {
                n = f->slot[i].n;
                mat = f->slot[i].mat;
            }
        }
        if (mat != 0) {
            m = hamlet_tab_mark_of(HAMLET_MARK_GROUND, mat);
            if (m != NULL)
                return m;
        }
    }
    kind = hamlet_ground_kind(g, x, y, z);
    return kind >= 0 && kind < HAMLET_TAB_KINDS ? t->ground[kind] : NULL;
}

static int solid_enough(const hamlet_plate *p, int x, int y, int z);

/* The mark of a column's top: stock, or the top solid, or the sea. */
static const hamlet_mark *column_mark(const painter *t, int x, int y)
{
    const hamlet_ground *g = &t->p->ground;
    const hamlet_mark *m;
    int z, kind;

    if (t->stock != NULL && hamlet_plate_is_stock(t->p, x, y))
        return t->stock;
    if (!hamlet_ground_dry(g, x, y)) {
        kind = hamlet_ground_face(g, x, y);
        return kind >= 0 && kind < HAMLET_TAB_KINDS ? t->ground[kind] : NULL;
    }
    for (z = g->z0 + g->nz - 1; z >= g->z0; z--) {
        m = tile_mark(t, x, y, z);
        if (m != NULL && hamlet_plate_fill(t->p, x, y, z) != NULL &&
            solid_enough(t->p, x, y, z))
            return m;
        if (m != NULL && hamlet_plate_fill(t->p, x, y, z) == NULL)
            return m;
    }
    kind = hamlet_ground_face(g, x, y);
    return kind >= 0 && kind < HAMLET_TAB_KINDS ? t->ground[kind] : NULL;
}

/* 1 if the tile holds solid matter (not only water or air). */
static int solid_enough(const hamlet_plate *p, int x, int y, int z)
{
    const hamlet_fill *f = hamlet_plate_fill(p, x, y, z);
    const hamlet_tab_world *wd = hamlet_tab_world_get();
    unsigned water, i;

    if (f == NULL || f->used == 0)
        return 0;
    water = wd != NULL ? (unsigned)wd->kind_material[CHUNK_WATER] : 0;
    for (i = 0; i < f->nmat; i++) {
        if (f->slot[i].mat != 0 && f->slot[i].mat != (uint16_t)water &&
            f->slot[i].n > 0)
            return 1;
    }
    return 0;
}

/* A skirt at the box's west (south 0) or south (south 1) edge, from
 * the floor up to the sloped surface, in the materials of the column. */
static void skirt(const painter *t, int x, int y, int south)
{
    const hamlet_ground *g = &t->p->ground;
    long long t0, t1, x0, y0, x1, y1, lo, hi, a0, a1, top;
    int from, z;
    const hamlet_mark *m, *m2;

    t0 = hamlet_plate_corner_mm(t->p, x, y);
    if (south) {
        t1 = hamlet_plate_corner_mm(t->p, x + 1, y);
        x0 = (long long)x * TILE_MM;
        y0 = (long long)y * TILE_MM;
        x1 = x0 + TILE_MM;
        y1 = y0;
    } else {
        t1 = hamlet_plate_corner_mm(t->p, x, y + 1);
        x0 = (long long)x * TILE_MM;
        y0 = (long long)y * TILE_MM;
        x1 = x0;
        y1 = y0 + TILE_MM;
    }
    if (t0 == LLONG_MIN)
        t0 = (long long)g->z0 * TILE_MM;
    if (t1 == LLONG_MIN)
        t1 = (long long)g->z0 * TILE_MM;
    top = t0 > t1 ? t0 : t1;
    for (from = g->z0; (long long)from * TILE_MM < top; from = z) {
        m = tile_mark(t, x, y, from);
        for (z = from + 1; (long long)z * TILE_MM < top; z++) {
            m2 = tile_mark(t, x, y, z);
            if (m2 != m)
                break;
        }
        if (m == NULL)
            continue;
        lo = (long long)from * TILE_MM;
        hi = (long long)z * TILE_MM;
        a0 = t0 < lo ? lo : (t0 > hi ? hi : t0);
        a1 = t1 < lo ? lo : (t1 > hi ? hi : t1);
        if (t0 < lo && t1 < lo)
            continue;
        if (south)
            face(t, at(t, x0, y0, lo), at(t, x1, y1, lo),
                 at(t, x1, y1, a1), at(t, x0, y0, a0),
                 lit(m->fill, LIGHT_SOUTH));
        else
            face(t, at(t, x1, y1, lo), at(t, x0, y0, lo),
                 at(t, x0, y0, a0), at(t, x1, y1, a1),
                 lit(m->fill, LIGHT_WEST));
    }
}

/* A column of ground: a sloped top from its four corners (the count
 * of this tile and its neighbours), and a skirt at the box's west or
 * south edge. Interior steps are the one surface, not cliffs. */
static void column(const painter *t, int x, int y)
{
    const hamlet_ground *g = &t->p->ground;
    long long x0 = (long long)x * TILE_MM, y0 = (long long)y * TILE_MM;
    long long h00, h10, h01, h11;
    const hamlet_mark *m = column_mark(t, x, y);

    if (x == g->x0)
        skirt(t, x, y, 0);
    if (y == g->y0)
        skirt(t, x, y, 1);
    h00 = hamlet_plate_corner_mm(t->p, x, y);
    h10 = hamlet_plate_corner_mm(t->p, x + 1, y);
    h01 = hamlet_plate_corner_mm(t->p, x, y + 1);
    h11 = hamlet_plate_corner_mm(t->p, x + 1, y + 1);
    if (h00 == LLONG_MIN || h10 == LLONG_MIN || h01 == LLONG_MIN ||
        h11 == LLONG_MIN)
        return;
    if (m != NULL)
        face(t, at(t, x0, y0, h00), at(t, x0 + TILE_MM, y0, h10),
             at(t, x0 + TILE_MM, y0 + TILE_MM, h11), at(t, x0, y0 + TILE_MM, h01),
             lit(m->fill, LIGHT_TOP));
}

/* A box: its west side, its south side, its top. */
static void box(const painter *t, const item *it, long long hx, long long hy,
                long long hz)
{
    long long x0 = it->x - hx, x1 = it->x + hx, y0 = it->y - hy;
    long long y1 = it->y + hy, z0 = it->z, z1 = it->z + hz;

    face(t, at(t, x0, y1, z0), at(t, x0, y0, z0), at(t, x0, y0, z1),
         at(t, x0, y1, z1), lit(it->m->fill, LIGHT_WEST));
    face(t, at(t, x0, y0, z0), at(t, x1, y0, z0), at(t, x1, y0, z1),
         at(t, x0, y0, z1), lit(it->m->fill, LIGHT_SOUTH));
    face(t, at(t, x0, y0, z1), at(t, x1, y0, z1), at(t, x1, y1, z1),
         at(t, x0, y1, z1), lit(it->m->fill, LIGHT_TOP));
}

/* A drum: the half of its wall that faces the observer, in the west's
 * light and then the south's, and its top as a fan about the middle. */
static void drum(const painter *t, const item *it, long long hx, long long hy,
                 long long hz)
{
    sigl_ptfx foot[RING + 1], head[RING + 1], mid;
    int i;

    for (i = 0; i <= RING; i++) {
        long long x = it->x + rdiv(hx * ring_cos(i), 65536);
        long long y = it->y + rdiv(hy * ring_sin(i), 65536);

        foot[i] = at(t, x, y, it->z);
        head[i] = at(t, x, y, it->z + hz);
    }
    for (i = RING_WEST; i < RING_END; i++)
        face(t, foot[i], foot[i + 1], head[i + 1], head[i],
             lit(it->m->fill, i < RING_SOUTH ? LIGHT_WEST : LIGHT_SOUTH));
    mid = at(t, it->x, it->y, it->z + hz);
    for (i = 0; i < RING; i++)
        sigl_tri_fx(t->f, mid, head[i], head[i + 1],
                    lit(it->m->fill, LIGHT_TOP));
}

static void draw_item(const painter *t, const item *it)
{
    long long hx = (long long)it->m->size[0] * it->k / (2 * PLATE_DRAW_FULL);
    long long hy = (long long)it->m->size[1] * it->k / (2 * PLATE_DRAW_FULL);
    long long hz = (long long)it->m->size[2] * it->k / PLATE_DRAW_FULL;

    if (it->m->shape == HAMLET_SHAPE_RECT)
        box(t, it, hx, hy, hz);
    else
        drum(t, it, hx, hy, hz);
}

/* ---------------------------------------------------------------- */

typedef struct {
    item *list;
    int n, cap;
    int failed;
} items;

/* The turn of the column a foot at (x, y) reaching hx and hy is
 * painted with: the nearest column it stands in, so that no ground
 * painted later covers it. */
static long turn_of(const hamlet_plate *p, long long x, long long y,
                    long long hx, long long hy)
{
    const hamlet_ground *g = &p->ground;
    long long cx = fdiv(x - hx, TILE_MM), cy = fdiv(y - hy, TILE_MM);

    if (cx < g->x0)
        cx = g->x0;
    if (cx > g->x0 + g->nx - 1)
        cx = g->x0 + g->nx - 1;
    if (cy < g->y0)
        cy = g->y0;
    if (cy > g->y0 + g->ny - 1)
        cy = g->y0 + g->ny - 1;
    return (long)((g->y0 + g->ny - 1 - cy) * g->nx + (g->x0 + g->nx - 1 - cx));
}

static void add(items *s, const hamlet_plate *p, const hamlet_mark *m,
                long long x, long long y, long long z, int k)
{
    item *it;

    if (m == NULL || s->failed)
        return;
    if (s->n == s->cap) {
        int cap = s->cap ? 2 * s->cap : 512;
        item *list = realloc(s->list, (size_t)cap * sizeof *list);

        if (list == NULL) {
            s->failed = 1;
            return;
        }
        s->list = list;
        s->cap = cap;
    }
    it = &s->list[s->n];
    it->m = m;
    it->x = x;
    it->y = y;
    it->z = z;
    it->k = k;
    it->far = x + y;
    it->layer = m->depth;
    it->seq = s->n++;
    it->turn = turn_of(p, x, y,
                       (long long)m->size[0] * k / (2 * PLATE_DRAW_FULL),
                       (long long)m->size[1] * k / (2 * PLATE_DRAW_FULL));
}

static int by_turn(const void *a, const void *b)
{
    const item *x = a, *y = b;

    if (x->turn != y->turn)
        return (x->turn > y->turn) - (x->turn < y->turn);
    if (x->far != y->far)
        return (x->far < y->far) - (x->far > y->far);
    if (x->layer != y->layer)
        return (x->layer > y->layer) - (x->layer < y->layer);
    return (x->seq > y->seq) - (x->seq < y->seq);
}

/* A stack lying in a tile, before it is given its height in the heap. */
typedef struct {
    int col, layer, id, k;
    const hamlet_mark *m;
    long long x, y, z;
} lying;

static int by_heap(const void *a, const void *b)
{
    const lying *x = a, *y = b;

    if (x->col != y->col)
        return (x->col > y->col) - (x->col < y->col);
    if (x->layer != y->layer)
        return (x->layer > y->layer) - (x->layer < y->layer);
    return (x->id > y->id) - (x->id < y->id);
}

/* Everything that stands or lies on the plate, as items. */
static void gather(items *s, const hamlet_plate *p)
{
    const hamlet_ground *g = &p->ground;
    lying *heap;
    int i, n = 0;

    for (i = 0; i < p->nsite; i++) {
        int col = p->site_col[i];
        int x = g->x0 + col % g->nx, y = g->y0 + col / g->nx, kind;
        long long ml;
        const hamlet_mark *m;

        kind = hamlet_plate_node(p, x, y, &ml, NULL);
        if (kind < 0)
            continue;
        m = hamlet_tab_mark_of(ml > 0 ? HAMLET_MARK_NODE_FULL
                                      : HAMLET_MARK_NODE_BARE, kind);
        add(s, p, m, (long long)x * TILE_MM + TILE_MM / 2,
            (long long)y * TILE_MM + TILE_MM / 2,
            hamlet_plate_surface_mm(p, (long long)x * TILE_MM + TILE_MM / 2,
                                    (long long)y * TILE_MM + TILE_MM / 2),
            ml > 0 ? plate_draw_scale(m, ml, hamlet_tab_node(kind)->amount)
                   : PLATE_DRAW_FULL);
    }
    /* Stacks in one tile lie in a heap: each on the one before it, in
     * the order of their marks' depths. */
    heap = malloc((size_t)(p->nthing > 0 ? p->nthing : 1) * sizeof *heap);
    if (heap == NULL) {
        s->failed = 1;
        return;
    }
    for (i = 0; i < p->nthing; i++) {
        const hamlet_thing *t = &p->thing[i];
        const hamlet_form *form = hamlet_tab_form(t->form);
        const hamlet_mark *m = hamlet_tab_mark_of(HAMLET_MARK_THING, t->form);

        if (t->id == 0 || t->holder != 0 || m == NULL || form == NULL ||
            !hamlet_ground_has(g, t->x, t->y))
            continue;
        heap[n].col = (t->y - g->y0) * g->nx + (t->x - g->x0);
        heap[n].layer = m->depth;
        heap[n].id = t->id;
        heap[n].m = m;
        heap[n].k = plate_draw_scale(m, (long long)t->count * form->ml,
                                     HAMLET_ML_PER_TILE);
        heap[n].x = (long long)t->x * TILE_MM + TILE_MM / 2;
        heap[n].y = (long long)t->y * TILE_MM + TILE_MM / 2;
        heap[n].z = hamlet_plate_surface_mm(p, heap[n].x, heap[n].y);
        if (heap[n].z == LLONG_MIN)
            heap[n].z = (long long)t->z * TILE_MM;
        n++;
    }
    if (n > 1)
        qsort(heap, (size_t)n, sizeof *heap, by_heap);
    for (i = 0; i < n; i++) {
        if (i > 0 && heap[i].col == heap[i - 1].col)
            heap[i].z = heap[i - 1].z + (long long)heap[i - 1].m->size[2] *
                                            heap[i - 1].k / PLATE_DRAW_FULL;
        add(s, p, heap[i].m, heap[i].x, heap[i].y, heap[i].z, heap[i].k);
    }
    free(heap);
    for (i = 0; i < p->ncreature; i++) {
        const hamlet_creature *c = &p->creature[i];
        const hamlet_mark *m, *hm;
        int j;

        if (c->id == 0)
            continue;
        m = hamlet_tab_mark_of(HAMLET_MARK_CREATURE, c->kind);
        add(s, p, m, c->mx, c->my,
            hamlet_plate_surface_mm(p, c->mx, c->my) == LLONG_MIN
                ? (long long)c->z * TILE_MM
                : hamlet_plate_surface_mm(p, c->mx, c->my),
            PLATE_DRAW_FULL);
        if (c->holds == 0 || m == NULL)
            continue;
        /* What it holds, over its head. */
        for (j = 0; j < p->nthing; j++) {
            if (p->thing[j].id == c->holds)
                break;
        }
        if (j == p->nthing)
            continue;
        hm = hamlet_tab_mark_of(HAMLET_MARK_HELD, p->thing[j].form);
        {
            long long foot = hamlet_plate_surface_mm(p, c->mx, c->my);

            if (foot == LLONG_MIN)
                foot = (long long)c->z * TILE_MM;
            add(s, p, hm, c->mx, c->my, foot + m->size[2], PLATE_DRAW_FULL);
        }
    }
}

int plate_draw(const hamlet_plate *p, const plate_view *v, sigl_canvas *f)
{
    const hamlet_tab_world *wd = hamlet_tab_world_get();
    const hamlet_ground *g;
    painter t;
    items s;
    int x, y, k, next = 0;
    long turn = 0;

    if (p == NULL || v == NULL || f == NULL || wd == NULL ||
        hamlet_tab_mark_count() == 0 || !tile_ok(v->tile) ||
        p->ground.top == NULL) {
        errno = EINVAL;
        return -1;
    }
    g = &p->ground;
    memset(&t, 0, sizeof t);
    t.p = p;
    t.v = v;
    t.f = f;
    t.sea = wd->sea;
    for (k = 0; k < HAMLET_TAB_KINDS; k++)
        t.ground[k] = hamlet_tab_mark_of(HAMLET_MARK_GROUND,
                                         wd->kind_material[k]);
    t.stock = hamlet_tab_mark_of(HAMLET_MARK_STOCK, -1);
    memset(&s, 0, sizeof s);
    gather(&s, p);
    if (s.failed) {
        free(s.list);
        errno = ENOMEM;
        return -1;
    }
    if (s.n > 1)
        qsort(s.list, (size_t)s.n, sizeof *s.list, by_turn);
    sigl_fill(f, PAPER);
    for (y = g->y0 + g->ny - 1; y >= g->y0; y--) {
        for (x = g->x0 + g->nx - 1; x >= g->x0; x--, turn++) {
            /* A column wholly off the canvas to a side is left out,
             * with nothing on it lost: what stands on it is no wider
             * than it. Above and below it is sigl that clips. */
            sigl_ptfx w = plate_view_fx(v, f->w, f->h,
                                        (long long)x * TILE_MM,
                                        (long long)(y + 1) * TILE_MM, 0);
            sigl_ptfx e = plate_view_fx(v, f->w, f->h,
                                        (long long)(x + 1) * TILE_MM,
                                        (long long)y * TILE_MM, 0);

            if (e.x >= -v->tile * SIGL_SUBPX &&
                w.x <= (f->w + v->tile) * SIGL_SUBPX)
                column(&t, x, y);
            for (; next < s.n && s.list[next].turn == turn; next++)
                draw_item(&t, &s.list[next]);
        }
    }
    free(s.list);
    return 0;
}

int plate_draw_palette(sigl_palette *pal)
{
    static const int light[3] = { LIGHT_TOP, LIGHT_WEST, LIGHT_SOUTH };
    int i, j;

    sigl_palette_init(pal);
    if (sigl_palette_add(pal, PAPER) < 0)
        return -1;
    for (i = 0; i < hamlet_tab_mark_count(); i++) {
        for (j = 0; j < 3; j++) {
            if (sigl_palette_add(pal, lit(hamlet_tab_mark(i)->fill,
                                          light[j])) < 0)
                return -1;
        }
    }
    return 0;
}
