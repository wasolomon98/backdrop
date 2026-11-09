#include "prims.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static int grow(void **ptr, size_t *cap, size_t need, size_t elem)
{
    size_t ncap;
    void *p;
    if (need <= *cap) return 0;
    ncap = *cap ? *cap : 32;
    while (ncap < need) {
        if (ncap > ((size_t)-1) / 2) return -1;
        ncap *= 2;
    }
    p = realloc(*ptr, ncap * elem);
    if (!p) return -1;
    *ptr = p;
    *cap = ncap;
    return 0;
}

int prims_frame_init(prims_frame *f, uint32_t *px, int w, int h)
{
    if (!f || w < 1 || h < 1) return -1;
    memset(f, 0, sizeof *f);
    f->px = px;
    f->w = w;
    f->h = h;
    f->stride = w;
    f->grid_on = 0;
    return 0;
}

void prims_frame_reset(prims_frame *f)
{
    if (!f) return;
    f->n = 0;
    f->pt_n = 0;
    f->solid_n = 0;
}

void prims_frame_free(prims_frame *f)
{
    if (!f) return;
    free(f->cmds);
    free(f->pts);
    free(f->solids);
    f->cmds = 0;
    f->pts = 0;
    f->solids = 0;
    f->n = f->cap = f->pt_n = f->pt_cap = f->solid_n = f->solid_cap = 0;
}

static void paint(prims_frame *f, int y, int x0, int x1, uint32_t argb, unsigned cov)
{
    uint32_t *row;
    if (!f->px || y < 0 || y >= f->h) return;
    if (x0 < 0) x0 = 0;
    if (x1 > f->w) x1 = f->w;
    if (x0 >= x1 || cov == 0) return;
    row = f->px + (size_t)y * (size_t)f->stride;
    if (cov >= 255u) prims_span_fill_opaque(row, x0, x1, argb);
    else prims_span_fill_blend(row, x0, x1, argb, cov);
}

void prims_clear(prims_frame *f, uint32_t argb)
{
    int y;
    if (!f || !f->px) return;
    for (y = 0; y < f->h; ++y)
        prims_span_fill_opaque(f->px + (size_t)y * (size_t)f->stride, 0, f->w, argb);
}

static prims_cmd *push_cmd(prims_frame *f)
{
    if (grow((void **)&f->cmds, &f->cap, f->n + 1, sizeof(prims_cmd)) != 0) return 0;
    return &f->cmds[f->n++];
}

static int push_solid(prims_frame *f, float yaw, float pitch, float size, unsigned *idx)
{
    prims_solid *s;
    if (grow((void **)&f->solids, &f->solid_cap, f->solid_n + 1, sizeof(prims_solid)) != 0)
        return -1;
    s = &f->solids[f->solid_n];
    s->yaw = yaw;
    s->pitch = pitch;
    s->size = size;
    *idx = (unsigned)f->solid_n;
    f->solid_n++;
    return 0;
}

int prims_line(prims_frame *f, int x0, int y0, int x1, int y1, uint32_t argb, unsigned z)
{
    prims_cmd *c = push_cmd(f);
    if (!c) return -1;
    c->kind = PRIMS_LINE;
    c->brush = 0;
    c->z = (unsigned short)z;
    c->x0 = x0;
    c->y0 = y0;
    c->x1 = x1;
    c->y1 = y1;
    c->pi = c->pn = 0;
    c->aux = 0;
    c->argb = argb;
    return 0;
}

int prims_rect(prims_frame *f, int x, int y, int w, int h, uint32_t argb, unsigned z)
{
    prims_cmd *c = push_cmd(f);
    if (!c) return -1;
    c->kind = PRIMS_RECT;
    c->brush = 0;
    c->z = (unsigned short)z;
    c->x0 = x;
    c->y0 = y;
    c->x1 = w;
    c->y1 = h;
    c->pi = c->pn = 0;
    c->aux = 0;
    c->argb = argb;
    return 0;
}

int prims_square(prims_frame *f, int x, int y, int side, uint32_t argb, unsigned z)
{
    return prims_rect(f, x, y, side, side, argb, z);
}

int prims_ellipse(prims_frame *f, int cx, int cy, int rx, int ry, uint32_t argb, unsigned z)
{
    prims_cmd *c = push_cmd(f);
    if (!c) return -1;
    c->kind = PRIMS_ELLIPSE;
    c->brush = 0;
    c->z = (unsigned short)z;
    c->x0 = cx;
    c->y0 = cy;
    c->x1 = rx;
    c->y1 = ry;
    c->pi = c->pn = 0;
    c->aux = 0;
    c->argb = argb;
    return 0;
}

int prims_circle(prims_frame *f, int cx, int cy, int r, uint32_t argb, unsigned z)
{
    return prims_ellipse(f, cx, cy, r, r, argb, z);
}

int prims_polygon(prims_frame *f, const prims_pt *pts, int n, uint32_t argb, unsigned z)
{
    prims_cmd *c;
    if (!f || n < 3 || !pts) return -1;
    if (grow((void **)&f->pts, &f->pt_cap, f->pt_n + (size_t)n, sizeof(prims_pt)) != 0)
        return -1;
    c = push_cmd(f);
    if (!c) return -1;
    memcpy(f->pts + f->pt_n, pts, (size_t)n * sizeof(prims_pt));
    c->kind = PRIMS_POLYGON;
    c->brush = 0;
    c->z = (unsigned short)z;
    c->x0 = c->y0 = c->x1 = c->y1 = 0;
    c->pi = (unsigned)f->pt_n;
    c->pn = (unsigned)n;
    c->aux = 0;
    c->argb = argb;
    f->pt_n += (size_t)n;
    return 0;
}

static int push_solid_cmd(prims_frame *f, prims_kind kind, int cx, int cy,
                          float size, float yaw, float pitch, uint32_t argb, unsigned z)
{
    prims_cmd *c;
    unsigned idx;
    if (push_solid(f, yaw, pitch, size, &idx) != 0) return -1;
    c = push_cmd(f);
    if (!c) return -1;
    c->kind = (unsigned char)kind;
    c->brush = 0;
    c->z = (unsigned short)z;
    c->x0 = cx;
    c->y0 = cy;
    c->x1 = c->y1 = 0;
    c->pi = idx;
    c->pn = 0;
    c->aux = 0;
    c->argb = argb;
    return 0;
}

int prims_cube(prims_frame *f, int cx, int cy, float size, float yaw, float pitch,
               uint32_t argb, unsigned z)
{
    return push_solid_cmd(f, PRIMS_CUBE, cx, cy, size, yaw, pitch, argb, z);
}

int prims_octahedron(prims_frame *f, int cx, int cy, float size, float yaw, float pitch,
                     uint32_t argb, unsigned z)
{
    return push_solid_cmd(f, PRIMS_OCTAHEDRON, cx, cy, size, yaw, pitch, argb, z);
}

int prims_brush(prims_frame *f, prims_kind brush, int x0, int y0, int x1, int y1,
                int step, int size, uint32_t argb, unsigned z)
{
    prims_cmd *c = push_cmd(f);
    if (!c) return -1;
    if (step < 1) step = 1;
    if (size < 1) size = 1;
    c->kind = PRIMS_BRUSH;
    c->brush = (unsigned char)brush;
    c->z = (unsigned short)z;
    c->x0 = x0;
    c->y0 = y0;
    c->x1 = x1;
    c->y1 = y1;
    c->pi = 0;
    c->pn = (unsigned)step;
    c->aux = size;
    c->argb = argb;
    return 0;
}

static void edge_span(prims_frame *f, int y, float left, float right, uint32_t argb)
{
    int il, ir;
    float lc, rc, cov;
    if (right < left) {
        float t = left;
        left = right;
        right = t;
    }
    il = (int)floorf(left);
    ir = (int)floorf(right);
    if (il == ir) {
        cov = right - left;
        if (cov < 0.f) cov = 0.f;
        if (cov > 1.f) cov = 1.f;
        paint(f, y, il, il + 1, argb, (unsigned)(cov * 255.f + 0.5f));
        return;
    }
    lc = (float)(il + 1) - left;
    rc = right - (float)ir;
    if (lc > 0.f)
        paint(f, y, il, il + 1, argb, (unsigned)((lc > 1.f ? 1.f : lc) * 255.f + 0.5f));
    if (ir > il + 1) paint(f, y, il + 1, ir, argb, 255u);
    if (rc > 0.f)
        paint(f, y, ir, ir + 1, argb, (unsigned)((rc > 1.f ? 1.f : rc) * 255.f + 0.5f));
}

static void draw_rect(prims_frame *f, const prims_cmd *c)
{
    int x = c->x0, y = c->y0, w = c->x1, h = c->y1, row;
    if (w < 0) {
        x += w;
        w = -w;
    }
    if (h < 0) {
        y += h;
        h = -h;
    }
    for (row = y; row < y + h; ++row)
        paint(f, row, x, x + w, c->argb, 255u);
}

static void draw_ellipse(prims_frame *f, const prims_cmd *c)
{
    int cx = c->x0, cy = c->y0, rx = c->x1, ry = c->y1, y;
    if (rx < 1 || ry < 1) return;
    for (y = cy - ry; y <= cy + ry; ++y) {
        float dy, disc, dx;
        if (y < 0 || y >= f->h) continue;
        dy = ((float)y + 0.5f - (float)cy) / (float)ry;
        disc = 1.f - dy * dy;
        if (disc <= 0.f) continue;
        dx = (float)rx * sqrtf(disc);
        edge_span(f, y, (float)cx - dx, (float)cx + dx, c->argb);
    }
}

static void plot(prims_frame *f, int x, int y, unsigned cov, uint32_t argb, int steep)
{
    if (steep) {
        int t = x;
        x = y;
        y = t;
    }
    paint(f, y, x, x + 1, argb, cov);
}

static void draw_line(prims_frame *f, const prims_cmd *c)
{
    int x0 = c->x0, y0 = c->y0, x1 = c->x1, y1 = c->y1;
    int steep, dx, dy, x;
    float grad, y;
    if (y0 == y1) {
        if (x0 > x1) {
            int t = x0;
            x0 = x1;
            x1 = t;
        }
        paint(f, y0, x0, x1 + 1, c->argb, 255u);
        return;
    }
    if (x0 == x1) {
        if (y0 > y1) {
            int t = y0;
            y0 = y1;
            y1 = t;
        }
        for (x = y0; x <= y1; ++x)
            paint(f, x, x0, x0 + 1, c->argb, 255u);
        return;
    }
    steep = abs(y1 - y0) > abs(x1 - x0);
    if (steep) {
        int t = x0;
        x0 = y0;
        y0 = t;
        t = x1;
        x1 = y1;
        y1 = t;
    }
    if (x0 > x1) {
        int t = x0;
        x0 = x1;
        x1 = t;
        t = y0;
        y0 = y1;
        y1 = t;
    }
    dx = x1 - x0;
    dy = y1 - y0;
    grad = (float)dy / (float)dx;
    y = (float)y0;
    for (x = x0; x <= x1; ++x) {
        int iy = (int)floorf(y);
        float fpart = y - (float)iy;
        unsigned c0 = (unsigned)((1.f - fpart) * 255.f + 0.5f);
        unsigned c1 = (unsigned)(fpart * 255.f + 0.5f);
        plot(f, x, iy, c0, c->argb, steep);
        plot(f, x, iy + 1, c1, c->argb, steep);
        y += grad;
    }
}

static void draw_polygon(prims_frame *f, const prims_cmd *c)
{
    const prims_pt *pts;
    int n, i, y, ymin, ymax;
    if (c->pn < 3 || c->pi + c->pn > f->pt_n) return;
    pts = f->pts + c->pi;
    n = (int)c->pn;
    ymin = ymax = pts[0].y;
    for (i = 1; i < n; ++i) {
        if (pts[i].y < ymin) ymin = pts[i].y;
        if (pts[i].y > ymax) ymax = pts[i].y;
    }
    if (ymin < 0) ymin = 0;
    if (ymax >= f->h) ymax = f->h - 1;
    for (y = ymin; y <= ymax; ++y) {
        float xs[32];
        int nx = 0;
        float scan = (float)y + 0.5f;
        for (i = 0; i < n; ++i) {
            int j = (i + 1) % n;
            float ay = (float)pts[i].y, by = (float)pts[j].y;
            float ax = (float)pts[i].x, bx = (float)pts[j].x;
            float t, x;
            if (ay == by) continue;
            if (ay > by) {
                float ty = ay, tx = ax;
                ay = by;
                ax = bx;
                by = ty;
                bx = tx;
            }
            if (scan < ay || scan >= by) continue;
            t = (scan - ay) / (by - ay);
            x = ax + t * (bx - ax);
            if (nx < 32) xs[nx++] = x;
        }
        for (i = 1; i < nx; ++i) {
            float v = xs[i];
            int k = i;
            while (k > 0 && xs[k - 1] > v) {
                xs[k] = xs[k - 1];
                --k;
            }
            xs[k] = v;
        }
        for (i = 0; i + 1 < nx; i += 2)
            edge_span(f, y, xs[i], xs[i + 1], c->argb);
    }
}

static void project(float x, float y, float z, float yaw, float pitch,
                    float cx, float cy, float size, int *ox, int *oy)
{
    float cyaw = cosf(yaw), syaw = sinf(yaw);
    float cp = cosf(pitch), sp = sinf(pitch);
    float x1 = x * cyaw + z * syaw;
    float z1 = -x * syaw + z * cyaw;
    float y1 = y * cp - z1 * sp;
    float z2 = y * sp + z1 * cp;
    float s = size / (3.f + z2);
    *ox = (int)lrintf(cx + x1 * s);
    *oy = (int)lrintf(cy - y1 * s);
}

static void draw_edges(prims_frame *f, const int (*vert)[3], int nv,
                       const int (*edge)[2], int ne, const prims_cmd *c)
{
    prims_solid *sol;
    int i, xy[16][2];
    (void)nv;
    if (c->pi >= f->solid_n) return;
    sol = &f->solids[c->pi];
    for (i = 0; i < nv && i < 16; ++i)
        project((float)vert[i][0], (float)vert[i][1], (float)vert[i][2],
                sol->yaw, sol->pitch, (float)c->x0, (float)c->y0, sol->size,
                &xy[i][0], &xy[i][1]);
    for (i = 0; i < ne; ++i) {
        prims_cmd line = *c;
        int a = edge[i][0], b = edge[i][1];
        line.x0 = xy[a][0];
        line.y0 = xy[a][1];
        line.x1 = xy[b][0];
        line.y1 = xy[b][1];
        draw_line(f, &line);
    }
}

static void draw_cube(prims_frame *f, const prims_cmd *c)
{
    static const int v[8][3] = {
        {-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
        {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}
    };
    static const int e[12][2] = {
        {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
        {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}
    };
    draw_edges(f, v, 8, e, 12, c);
}

static void draw_octahedron(prims_frame *f, const prims_cmd *c)
{
    static const int v[6][3] = {
        {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
    };
    static const int e[12][2] = {
        {0, 2}, {0, 3}, {0, 4}, {0, 5}, {1, 2}, {1, 3},
        {1, 4}, {1, 5}, {2, 4}, {2, 5}, {3, 4}, {3, 5}
    };
    draw_edges(f, v, 6, e, 12, c);
}

static void draw_brush(prims_frame *f, const prims_cmd *c)
{
    int dx = c->x1 - c->x0, dy = c->y1 - c->y0;
    int step = c->pn > 0 ? (int)c->pn : 1;
    int size = c->aux > 0 ? c->aux : 1;
    float len = sqrtf((float)dx * (float)dx + (float)dy * (float)dy);
    int n = (int)(len / (float)step);
    int i;
    if (n < 1) n = 1;
    for (i = 0; i <= n; ++i) {
        float t = (float)i / (float)n;
        int x = (int)lrintf((float)c->x0 + (float)dx * t);
        int y = (int)lrintf((float)c->y0 + (float)dy * t);
        prims_cmd stamp = *c;
        stamp.kind = c->brush;
        if (c->brush == PRIMS_ELLIPSE) {
            stamp.x0 = x;
            stamp.y0 = y;
            stamp.x1 = size;
            stamp.y1 = size;
            draw_ellipse(f, &stamp);
        } else {
            stamp.x0 = x - size / 2;
            stamp.y0 = y - size / 2;
            stamp.x1 = size;
            stamp.y1 = size;
            draw_rect(f, &stamp);
        }
    }
}

static void draw_LINE(prims_frame *f, const prims_cmd *c);
static void draw_RECT(prims_frame *f, const prims_cmd *c);
static void draw_ELLIPSE(prims_frame *f, const prims_cmd *c);
static void draw_POLYGON(prims_frame *f, const prims_cmd *c);
static void draw_CUBE(prims_frame *f, const prims_cmd *c);
static void draw_OCTAHEDRON(prims_frame *f, const prims_cmd *c);
static void draw_BRUSH(prims_frame *f, const prims_cmd *c);

static void dispatch(prims_frame *f, const prims_cmd *c)
{
    switch (c->kind) {
#define PRIMS_KIND_X(name) \
    case PRIMS_##name:     \
        draw_##name(f, c); \
        break;
        PRIMS_KINDS(PRIMS_KIND_X)
#undef PRIMS_KIND_X
    default:
        break;
    }
}

/* The X-macro names the raster entry draw_LINE, so the switch above needs
 * those spellings. Map them onto the static painters. */
static void draw_LINE(prims_frame *f, const prims_cmd *c) { draw_line(f, c); }
static void draw_RECT(prims_frame *f, const prims_cmd *c) { draw_rect(f, c); }
static void draw_ELLIPSE(prims_frame *f, const prims_cmd *c) { draw_ellipse(f, c); }
static void draw_POLYGON(prims_frame *f, const prims_cmd *c) { draw_polygon(f, c); }
static void draw_CUBE(prims_frame *f, const prims_cmd *c) { draw_cube(f, c); }
static void draw_OCTAHEDRON(prims_frame *f, const prims_cmd *c) { draw_octahedron(f, c); }
static void draw_BRUSH(prims_frame *f, const prims_cmd *c) { draw_brush(f, c); }

static int cmd_less(const void *va, const void *vb)
{
    const prims_cmd *a = va, *b = vb;
    if (a->z < b->z) return -1;
    if (a->z > b->z) return 1;
    if (a->kind < b->kind) return -1;
    if (a->kind > b->kind) return 1;
    return 0;
}

void prims_frame_draw(prims_frame *f)
{
    size_t i;
    if (!f) return;
    if (f->n > 1) qsort(f->cmds, f->n, sizeof(prims_cmd), cmd_less);
    for (i = 0; i < f->n; ++i)
        dispatch(f, &f->cmds[i]);
    if (f->grid_on && f->grid_cell > 0)
        prims_grid_overlay(f->px, f->stride, f->w, f->h, 0, 0, f->w, f->h,
                           f->grid_cell, f->grid_major, f->grid_argb, f->grid_major_argb);
}
