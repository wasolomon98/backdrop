#include "prims.h"

#include <stdlib.h>

static int igcd(int a, int b)
{
    if (a < 0) a = -a;
    if (b < 0) b = -b;
    while (b) {
        int t = a % b;
        a = b;
        b = t;
    }
    return a;
}

static int align_rank(int d)
{
    if (d > 0 && (d & (d - 1)) == 0) return 0;
    if ((d % 8) == 0) return 1;
    return 2;
}

static int pick_divisor(const int *rungs, int n, int target)
{
    int i, best = 1, best_key;
    if (n < 1) return 1;
    if (target < 1) target = 1;
    best = rungs[0];
    best_key = (target > best ? target - best : best - target) + align_rank(best) * 8;
    for (i = 1; i < n; ++i) {
        int d = rungs[i];
        int dist = d > target ? d - target : target - d;
        int key = dist + align_rank(d) * 8;
        if (key < best_key || (key == best_key && d < best)) {
            best_key = key;
            best = d;
        }
    }
    return best;
}

int prims_cell_size(int w, int h, int target)
{
    prims_ladder L;
    int cell;
    if (prims_ladder_init(&L, w, h) != 0) return 1;
    cell = prims_ladder_seek(&L, target);
    prims_ladder_free(&L);
    return cell;
}

int prims_ladder_init(prims_ladder *L, int w, int h)
{
    int g, d, n;
    if (!L) return -1;
    L->rungs = 0;
    L->n = 0;
    L->index = 0;
    L->major_rungs = 0;
    if (w < 1 || h < 1) return -1;
    g = igcd(w, h);
    if (g < 1) g = 1;
    n = 0;
    for (d = 1; d <= g; ++d)
        if (g % d == 0) ++n;
    L->rungs = (int *)malloc((size_t)n * sizeof(int));
    if (!L->rungs) return -1;
    n = 0;
    for (d = 1; d <= g; ++d)
        if (g % d == 0) L->rungs[n++] = d;
    L->n = n;
    return 0;
}

void prims_ladder_free(prims_ladder *L)
{
    if (!L) return;
    free(L->rungs);
    L->rungs = 0;
    L->n = 0;
    L->index = 0;
}

int prims_ladder_seek(prims_ladder *L, int target)
{
    int want, i;
    if (!L || L->n < 1) return 1;
    want = pick_divisor(L->rungs, L->n, target);
    L->index = 0;
    for (i = 0; i < L->n; ++i) {
        if (L->rungs[i] == want) {
            L->index = i;
            break;
        }
    }
    return L->rungs[L->index];
}

int prims_ladder_step(prims_ladder *L, int m)
{
    long i;
    if (!L || L->n < 1) return 1;
    i = (long)L->index + (long)m;
    if (i < 0) i = 0;
    if (i >= L->n) i = L->n - 1;
    L->index = (int)i;
    return L->rungs[L->index];
}

int prims_ladder_cell(const prims_ladder *L)
{
    if (!L || L->n < 1 || L->index < 0 || L->index >= L->n) return 1;
    return L->rungs[L->index];
}

int prims_ladder_major(const prims_ladder *L)
{
    int i;
    if (!L || L->major_rungs <= 0 || L->n < 1) return 0;
    i = L->index + L->major_rungs;
    if (i >= L->n) i = L->n - 1;
    if (i < 0) i = 0;
    return L->rungs[i];
}

void prims_layout(prims_node *n)
{
    int i;
    if (!n || n->nkids <= 0 || !n->kids) return;
    if (n->kind == PRIMS_VBOX) {
        int used = 0;
        int each = n->h / n->nkids;
        for (i = 0; i < n->nkids; ++i) {
            int h = (i == n->nkids - 1) ? n->h - used : each;
            n->kids[i].x = n->x;
            n->kids[i].y = n->y + used;
            n->kids[i].w = n->w;
            n->kids[i].h = h;
            used += h;
            prims_layout(&n->kids[i]);
        }
    } else if (n->kind == PRIMS_HBOX) {
        int used = 0;
        int each = n->w / n->nkids;
        for (i = 0; i < n->nkids; ++i) {
            int w = (i == n->nkids - 1) ? n->w - used : each;
            n->kids[i].x = n->x + used;
            n->kids[i].y = n->y;
            n->kids[i].w = w;
            n->kids[i].h = n->h;
            used += w;
            prims_layout(&n->kids[i]);
        }
    } else {
        int cols = n->cols > 0 ? n->cols : 1;
        int cw = n->cell > 0 ? n->cell : (n->w / cols > 0 ? n->w / cols : 1);
        int ch = n->cell > 0 ? n->cell : cw;
        for (i = 0; i < n->nkids; ++i) {
            int col = i % cols;
            int row = i / cols;
            n->kids[i].x = n->x + col * cw;
            n->kids[i].y = n->y + row * ch;
            n->kids[i].w = cw;
            n->kids[i].h = ch;
            prims_layout(&n->kids[i]);
        }
    }
}

#ifdef PRIMS_HAVE_PLUS
#include "berkeley_plus.h"
#endif

/* One scanline of short runs. Clipped to the box and the canvas, then the
 * opaque bitwise fill. Coverage below 255 is the only blend. */
static void run(uint32_t *row, int canvas_w, int box0, int box1,
                int x0, int x1, uint32_t argb, unsigned cov)
{
    if (x0 < box0) x0 = box0;
    if (x1 > box1) x1 = box1;
    if (x0 < 0) x0 = 0;
    if (x1 > canvas_w) x1 = canvas_w;
    if (x0 >= x1) return;
    if (cov >= 255u) prims_span_fill_opaque(row, x0, x1, argb);
    else prims_span_fill_blend(row, x0, x1, argb, cov);
}

#ifdef PRIMS_HAVE_PLUS
/* Inclusive upper index. n = size/cell, and i runs 0 .. n. */
static int lattice_n(int size, int cell)
{
    return size / cell;
}

/* i * cell. When that lands on size, the point is the boundary, which is
 * not a pixel. Clip the centre to the last pixel inside the frame. */
static int lattice_at(int i, int cell, int size)
{
    int c = i * cell;
    if (c >= size) return size > 0 ? size - 1 : 0;
    return c;
}

/* rel is a drawable centre: a multiple of the cell inside the box, or the
 * clipped boundary centre when the cell divides the size. */
static int on_lattice(int rel, int cell, int size)
{
    if (rel < 0 || rel >= size || cell < 1) return 0;
    if ((rel % cell) == 0) return 1;
    return rel == size - 1 && (size % cell) == 0;
}

typedef struct plus_span {
    short dy, dx0, dx1;
    unsigned char cov;
} plus_span;

/* The glyph becomes a handful of horizontal runs, once per overlay. */
static int flatten_plus(plus_span *out, int cap)
{
    int n = 0, row, col;
    int ox = prims_plus_w / 2;
    int oy = prims_plus_h / 2;
    for (row = 0; row < prims_plus_h; ++row) {
        col = 0;
        while (col < prims_plus_w) {
            unsigned cov;
            int run;
            const unsigned char *bits = prims_plus_bits + row * prims_plus_w;
            while (col < prims_plus_w && bits[col] == 0) ++col;
            if (col >= prims_plus_w) break;
            cov = bits[col];
            run = col + 1;
            while (run < prims_plus_w && bits[run] == cov) ++run;
            if (n < cap) {
                out[n].dy = (short)(row - oy);
                out[n].dx0 = (short)(col - ox);
                out[n].dx1 = (short)(run - ox);
                out[n].cov = (unsigned char)cov;
                ++n;
            }
            col = run;
        }
    }
    return n;
}

static void stamp_rows(uint32_t *px, int stride, int canvas_w, int canvas_h,
                       int x, int y, int w, int h, int cell,
                       const plus_span *tmpl, int nt, uint32_t argb)
{
    int py, nx;
    int y1 = y + h;
    int x1 = x + w;
    if (cell < 1 || w < 1 || h < 1) return;
    nx = lattice_n(w, cell);
    for (py = y; py < y1; ++py) {
        uint32_t *row;
        int s;
        if ((unsigned)py >= (unsigned)canvas_h) continue;
        row = 0;
        for (s = 0; s < nt; ++s) {
            int rel_c = (py - y) - (int)tmpl[s].dy;
            int i, prev, have;
            if (!on_lattice(rel_c, cell, h)) continue;
            if (!row) row = px + (size_t)py * (size_t)stride;
            prev = 0;
            have = 0;
            for (i = 0; i <= nx; ++i) {
                int cx = x + lattice_at(i, cell, w);
                if (have && cx == prev) continue;
                have = 1;
                prev = cx;
                run(row, canvas_w, x, x1, cx + tmpl[s].dx0, cx + tmpl[s].dx1,
                    argb, tmpl[s].cov);
            }
        }
    }
}
#endif

static int floor_div(int a, int b)
{
    int q = a / b;
    int r = a % b;
    if (r && ((a < 0 && b > 0) || (a > 0 && b < 0))) --q;
    return q;
}

/* Fallback +. Interior centres are a stride of `cell`. When the cell divides
 * the side, index i = n sits on the boundary and is clipped to the last pixel:
 * a half-plus on that edge, a quarter-plus where both axes clip. cell == 1
 * already steps on that pixel. On a centre row, one horizontal run per column.
 * On a row that only cuts a vertical arm, one 1px run per column. */
static void plus_rows(uint32_t *px, int stride, int canvas_w, int canvas_h,
                      int x, int y, int w, int h, int cell, int arm, uint32_t argb)
{
    int py;
    int y1 = y + h;
    int x1 = x + w;
    int x_edge, y_edge, y_n;
    if (cell < 1 || arm < 0 || w < 1 || h < 1) return;
    x_edge = (w % cell) == 0 && cell > 1;
    y_edge = (h % cell) == 0 && cell > 1;
    y_n = h / cell;
    for (py = y; py < y1; ++py) {
        int rel, horiz, vert, j0, j1, j, px0;
        uint32_t *row;
        if ((unsigned)py >= (unsigned)canvas_h) continue;
        rel = py - y;
        horiz = (rel % cell) == 0;
        if (!horiz && y_edge && rel == h - 1) horiz = 1;
        vert = 0;
        if (!horiz && arm > 0) {
            j0 = floor_div(rel - arm, cell);
            j1 = floor_div(rel + arm, cell);
            /* The clipped boundary centre is one pixel inside i * cell == h,
             * so its tip row falls just outside that window. */
            if (y_edge) {
                int edge = rel - (h - 1);
                if (edge < 0) edge = -edge;
                if (edge <= arm && j1 < y_n) j1 = y_n;
            }
            for (j = j0; j <= j1; ++j) {
                int cy = j * cell;
                int draw = cy == h ? h - 1 : cy;
                int d;
                if (draw < 0 || draw >= h || cy > h) continue;
                d = rel - draw;
                if (d < 0) d = -d;
                if (d > 0 && d <= arm) {
                    vert = 1;
                    break;
                }
            }
        }
        if (!horiz && !vert) continue;
        row = px + (size_t)py * (size_t)stride;
        for (px0 = x; px0 < x1; px0 += cell) {
            if (horiz)
                run(row, canvas_w, x, x1, px0 - arm, px0 + arm + 1, argb, 255u);
            else
                run(row, canvas_w, x, x1, px0, px0 + 1, argb, 255u);
        }
        if (x_edge) {
            int cx = x1 - 1;
            if (horiz)
                run(row, canvas_w, x, x1, cx - arm, cx + arm + 1, argb, 255u);
            else
                run(row, canvas_w, x, x1, cx, cx + 1, argb, 255u);
        }
    }
}

/* Stroke of `thick` pixels around `center`, kept inside [0, limit). Even
 * widths sit on the centre pixel and the neighbour toward the origin, then
 * slide inward at an edge so the stroke is not clipped down to one pixel. */
static void thick_span(int center, int thick, int limit, int *a, int *b)
{
    int t = thick;
    int o;
    if (t < 1) t = 1;
    if (t > limit) t = limit;
    o = -(t / 2);
    if (center + o < 0) o = -center;
    if (center + o + t > limit) o = limit - center - t;
    if (center + o < 0) o = -center;
    *a = center + o;
    *b = *a + t;
}

/* Same lattice as plus_rows. thick == 1 delegates. A thicker stroke is still
 * one scanline pass: a row either cuts the horizontal bar or only the stem. */
static void plus_rows_thick(uint32_t *px, int stride, int canvas_w, int canvas_h,
                            int x, int y, int w, int h, int cell, int arm,
                            int thick, uint32_t argb)
{
    int py;
    int y1 = y + h;
    int x1 = x + w;
    int x_edge, y_edge, y_n;
    if (thick <= 1) {
        plus_rows(px, stride, canvas_w, canvas_h, x, y, w, h, cell, arm, argb);
        return;
    }
    if (cell < 1 || arm < 0 || w < 1 || h < 1) return;
    x_edge = (w % cell) == 0 && cell > 1;
    y_edge = (h % cell) == 0 && cell > 1;
    y_n = h / cell;
    for (py = y; py < y1; ++py) {
        int rel, j0, j1, j, hit_bar, hit_vert, px0;
        uint32_t *row;
        if ((unsigned)py >= (unsigned)canvas_h) continue;
        rel = py - y;
        j0 = floor_div(rel - arm - thick, cell);
        j1 = floor_div(rel + arm + thick, cell);
        if (j0 < 0) j0 = 0;
        if (j1 > y_n) j1 = y_n;
        if (y_edge) {
            int edge = rel - (h - 1);
            if (edge < 0) edge = -edge;
            if (edge <= arm && j1 < y_n) j1 = y_n;
        }
        hit_bar = 0;
        hit_vert = 0;
        for (j = j0; j <= j1; ++j) {
            int cy = j * cell;
            int draw = cy == h ? h - 1 : cy;
            int ya, yb, d;
            if (draw < 0 || draw >= h || cy > h) continue;
            thick_span(draw, thick, h, &ya, &yb);
            if (rel >= ya && rel < yb) hit_bar = 1;
            d = rel - draw;
            if (d < 0) d = -d;
            if (d > 0 && d <= arm) hit_vert = 1;
        }
        if (!hit_bar && !hit_vert) continue;
        row = px + (size_t)py * (size_t)stride;
        for (px0 = x; px0 < x1; px0 += cell) {
            if (hit_bar)
                run(row, canvas_w, x, x1, px0 - arm, px0 + arm + 1, argb, 255u);
            else {
                int xa, xb;
                thick_span(px0 - x, thick, w, &xa, &xb);
                run(row, canvas_w, x, x1, x + xa, x + xb, argb, 255u);
            }
        }
        if (x_edge) {
            int cx = w - 1;
            if (hit_bar)
                run(row, canvas_w, x, x1, (x + cx) - arm, (x + cx) + arm + 1, argb, 255u);
            else {
                int xa, xb;
                thick_span(cx, thick, w, &xa, &xb);
                run(row, canvas_w, x, x1, x + xa, x + xb, argb, 255u);
            }
        }
    }
}

/* Round (cell * num) / den. A tie lands on the even quotient. */
static int round_ratio(int cell, int num, int den)
{
    long prod, q, r;
    if (cell < 1 || den < 1 || num < 0) return 0;
    prod = (long)cell * (long)num;
    q = prod / den;
    r = prod % den;
    if (r * 2 < den) return (int)q;
    if (r * 2 > den) return (int)q + 1;
    if ((q & 1L) == 0) return (int)q;
    return (int)q + 1;
}

static int lattice_draw(int i, int cell, int size)
{
    int c = i * cell;
    if (c >= size) return size > 0 ? size - 1 : 0;
    return c;
}

int prims_ruler_stroke(int cell)
{
    int s = round_ratio(cell, 1, 20);
    if (s < 1) s = 1;
    return s;
}

int prims_ruler_arm(int cell, int rank)
{
    if (rank >= PRIMS_RULER_LARGE) return round_ratio(cell, 3, 10);
    if (rank == PRIMS_RULER_MEDIUM) return round_ratio(cell, 1, 4);
    return round_ratio(cell, 3, 20);
}

int prims_ruler_dot(int cell, int rank)
{
    int stroke, arm;
    if (rank != PRIMS_RULER_SMALL) return 0;
    stroke = prims_ruler_stroke(cell);
    arm = prims_ruler_arm(cell, rank);
    return arm < 3 * stroke;
}

int prims_ruler_rank(int i, int j)
{
    if (i < 0) i = -i;
    if (j < 0) j = -j;
    if ((i % 4) == 0 && (j % 4) == 0) return PRIMS_RULER_LARGE;
    if ((i % 2) == 0 && (j % 2) == 0) return PRIMS_RULER_MEDIUM;
    return PRIMS_RULER_SMALL;
}

int prims_ruler_reach(int cell, int i, int j)
{
    int rank = prims_ruler_rank(i, j);
    int stroke;
    if (prims_ruler_dot(cell, rank)) {
        stroke = prims_ruler_stroke(cell);
        return (stroke - 1) / 2;
    }
    return prims_ruler_arm(cell, rank);
}

int prims_ruler_gap_ok_spaced(int spacing, int geom)
{
    int i, j;
    if (spacing < 1 || geom < 1) return 0;
    for (j = 0; j < 8; ++j) {
        for (i = 0; i < 8; ++i) {
            int a = prims_ruler_reach(geom, i, j);
            int right = prims_ruler_reach(geom, i + 1, j);
            int below = prims_ruler_reach(geom, i, j + 1);
            if (2L * (spacing - a - right) < spacing) return 0;
            if (2L * (spacing - a - below) < spacing) return 0;
        }
    }
    return 1;
}

int prims_ruler_gap_ok(int cell)
{
    return prims_ruler_gap_ok_spaced(cell, cell);
}

static void ruler_mark_row(uint32_t *row, int canvas_w, int box0, int box1,
                           int rel, int cx, int cy, int wlim, int hlim,
                           int arm, int stroke, int dot, uint32_t ink, unsigned cov)
{
    int ya, yb, d;
    thick_span(cy, stroke, hlim, &ya, &yb);
    if (dot) {
        int xa, xb;
        if (rel < ya || rel >= yb) return;
        thick_span(cx, stroke, wlim, &xa, &xb);
        run(row, canvas_w, box0, box1, box0 + xa, box0 + xb, ink, cov);
        return;
    }
    d = rel - cy;
    if (d < 0) d = -d;
    if (rel >= ya && rel < yb)
        run(row, canvas_w, box0, box1, box0 + cx - arm, box0 + cx + arm + 1, ink, cov);
    else if (d > 0 && d <= arm) {
        int xa, xb;
        thick_span(cx, stroke, wlim, &xa, &xb);
        run(row, canvas_w, box0, box1, box0 + xa, box0 + xb, ink, cov);
    }
}

static void ruler_rows(uint32_t *px, int stride, int canvas_w, int canvas_h,
                       int x, int y, int w, int h, int spacing, int geom, int drop_small,
                       uint32_t ink, int large_cov, int medium_cov, int small_cov)
{
    int py, nx, ny, stroke, max_arm;
    int y1 = y + h;
    int x1 = x + w;
    if (!px || spacing < 1 || geom < 1 || w < 1 || h < 1) return;
    nx = w / spacing;
    ny = h / spacing;
    stroke = prims_ruler_stroke(geom);
    max_arm = prims_ruler_arm(geom, PRIMS_RULER_LARGE);
    if (max_arm < stroke) max_arm = stroke;
    for (py = y; py < y1; ++py) {
        int rel, j0, j1, j, i, touch;
        uint32_t *row;
        if ((unsigned)py >= (unsigned)canvas_h) continue;
        rel = py - y;
        j0 = floor_div(rel - max_arm - stroke, spacing);
        j1 = floor_div(rel + max_arm + stroke, spacing);
        if (j0 < 0) j0 = 0;
        if (j1 > ny) j1 = ny;
        touch = 0;
        for (j = j0; j <= j1 && !touch; ++j) {
            int raw = j * spacing;
            int cy = raw >= h ? h - 1 : raw;
            int d;
            if (raw > h || cy < 0 || cy >= h) continue;
            d = rel - cy;
            if (d < 0) d = -d;
            if (d <= max_arm || d < stroke) touch = 1;
        }
        if (!touch) continue;
        row = px + (size_t)py * (size_t)stride;
        for (j = j0; j <= j1; ++j) {
            int raw = j * spacing;
            int cy = raw >= h ? h - 1 : raw;
            if (raw > h || cy < 0 || cy >= h) continue;
            for (i = 0; i <= nx; ++i) {
                int rank = prims_ruler_rank(i, j);
                int arm, dot, cx, cov;
                if (drop_small && rank == PRIMS_RULER_SMALL) continue;
                arm = prims_ruler_arm(geom, rank);
                dot = prims_ruler_dot(geom, rank);
                cx = lattice_draw(i, spacing, w);
                cov = rank == PRIMS_RULER_SMALL ? small_cov
                    : rank == PRIMS_RULER_MEDIUM ? medium_cov : large_cov;
                ruler_mark_row(row, canvas_w, x, x1, rel, cx, cy, w, h,
                               arm, stroke, dot, ink, (unsigned)cov);
            }
        }
    }
}

void prims_grid_ruler_spaced(uint32_t *px, int stride, int canvas_w, int canvas_h,
                             int x, int y, int w, int h, int spacing, int geom,
                             int drop_small, uint32_t ink,
                             int large_cov, int medium_cov, int small_cov)
{
    if (!px || w < 1 || h < 1 || stride < 1 || canvas_w < 1 || canvas_h < 1) return;
    if (spacing < 1 || geom < 1) return;
    if (large_cov < 0) large_cov = 0;
    if (medium_cov < 0) medium_cov = 0;
    if (small_cov < 0) small_cov = 0;
    ruler_rows(px, stride, canvas_w, canvas_h, x, y, w, h, spacing, geom, drop_small, ink,
               large_cov, medium_cov, small_cov);
}

void prims_grid_ruler_cov(uint32_t *px, int stride, int canvas_w, int canvas_h,
                          int x, int y, int w, int h, int cell, int drop_small,
                          uint32_t ink, int large_cov, int medium_cov, int small_cov)
{
    prims_grid_ruler_spaced(px, stride, canvas_w, canvas_h, x, y, w, h, cell, cell,
                            drop_small, ink, large_cov, medium_cov, small_cov);
}

void prims_grid_ruler(uint32_t *px, int stride, int canvas_w, int canvas_h,
                      int x, int y, int w, int h, int cell, int drop_small,
                      uint32_t strong, uint32_t weak)
{
    /* Two opaque inks: smalls use weak, the crosses use strong. The cov
     * path takes one ink, so paint smalls and crosses as two passes. */
    prims_grid_ruler_cov(px, stride, canvas_w, canvas_h, x, y, w, h, cell, 1,
                         strong, 255, 255, 0);
    if (!drop_small)
        prims_grid_ruler_cov(px, stride, canvas_w, canvas_h, x, y, w, h, cell, 0,
                             weak, 0, 0, 255);
}

void prims_grid_overlay(uint32_t *px, int stride, int canvas_w, int canvas_h,
                        int x, int y, int w, int h, int minor, int major,
                        uint32_t minor_argb, uint32_t major_argb)
{
#ifdef PRIMS_HAVE_PLUS
    plus_span tmpl[128];
    int nt;
#endif
    if (!px || w < 1 || h < 1 || stride < 1 || canvas_w < 1 || canvas_h < 1) return;
    if (minor < 1) return;
#ifdef PRIMS_HAVE_PLUS
    nt = flatten_plus(tmpl, 128);
    stamp_rows(px, stride, canvas_w, canvas_h, x, y, w, h, minor, tmpl, nt, minor_argb);
    if (major > minor)
        stamp_rows(px, stride, canvas_w, canvas_h, x, y, w, h, major, tmpl, nt, major_argb);
#else
    plus_rows(px, stride, canvas_w, canvas_h, x, y, w, h, minor, 2, minor_argb);
    if (major > minor)
        plus_rows(px, stride, canvas_w, canvas_h, x, y, w, h, major, 5, major_argb);
#endif
}

void prims_grid_overlay_ex(uint32_t *px, int stride, int canvas_w, int canvas_h,
                           int x, int y, int w, int h, int minor, int major,
                           uint32_t minor_argb, uint32_t major_argb,
                           int minor_arm, int major_arm,
                           int minor_thick, int major_thick)
{
    if (!px || w < 1 || h < 1 || stride < 1 || canvas_w < 1 || canvas_h < 1) return;
    if (minor < 1) return;
    if (minor_arm < 0) minor_arm = 2;
    if (major_arm < 0) major_arm = 5;
    if (minor_thick < 1) minor_thick = 1;
    if (major_thick < 1) major_thick = 1;
    plus_rows_thick(px, stride, canvas_w, canvas_h, x, y, w, h, minor, minor_arm,
                    minor_thick, minor_argb);
    if (major > minor)
        plus_rows_thick(px, stride, canvas_w, canvas_h, x, y, w, h, major, major_arm,
                        major_thick, major_argb);
}

void prims_hook(uint32_t *px, int w, int h, int stride)
{
    const char *e = getenv("PRIMS_GRID");
    prims_ladder L;
    int target = 32;
    int minor, major;
    if (!e || !e[0] || e[0] == '0') return;
    if (e[0] >= '1' && e[0] <= '9') target = atoi(e);
    if (prims_ladder_init(&L, w, h) != 0) return;
    L.major_rungs = 2;
    minor = prims_ladder_seek(&L, target);
    major = prims_ladder_major(&L);
    prims_grid_overlay(px, stride, w, h, 0, 0, w, h, minor, major,
                       0xFF40FF40u, 0xFF108010u);
    prims_ladder_free(&L);
}
