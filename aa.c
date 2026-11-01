/* aa.c -- antialiased, alpha-blended lines, circles and dots on a sigl canvas.
 *
 * Provides: the four functions in aa.h. Coverage is the exact-enough distance
 * to the shape's centre line: a pixel is fully covered when it lies inside the
 * half-width and fades linearly over one pixel, so edges are smooth at any
 * angle. A line is walked along its major axis, so the cost is its length times
 * its width, never the area of its bounding box.
 * Assumes: see aa.h. Pure C99 plus libm. */
#include "aa.h"

#include <math.h>

#define AA_TAU 6.28318530717958647692
#define AA_PI  3.14159265358979323846

static double clamp01(double v)
{
    return v < 0 ? 0 : (v > 1 ? 1 : v);
}

void aa_blend_pixel(sigl_fb *canvas, int x, int y, uint32_t rgb, double alpha)
{
    if (x < 0 || y < 0 || x >= canvas->w || y >= canvas->h || !(alpha > 0)) return;
    if (alpha > 1) alpha = 1;
    uint32_t *p = sigl_px(canvas, x, y);
    uint32_t dst = *p;
    int ch[3];
    for (int i = 0; i < 3; i++) {
        int shift = 16 - 8 * i;
        int d = (int)((dst >> shift) & 0xff);
        int s = (int)((rgb >> shift) & 0xff);
        ch[i] = (int)((double)d + (double)(s - d) * alpha + 0.5);   // always within 0..255
    }
    *p = sigl_rgb((uint8_t)ch[0], (uint8_t)ch[1], (uint8_t)ch[2]);
}

/* Dash coverage at distance along_px from the start: 1 inside a dash, fading over a pixel at its end. */
static double dash_cover(double along_px, double dash_px, double gap_px)
{
    if (!(dash_px > 0)) return 1;
    double m = fmod(along_px < 0 ? 0 : along_px, dash_px + (gap_px > 0 ? gap_px : 0));
    return clamp01(dash_px - m + 0.5);
}

struct seg {
    double x0, y0, ux, uy, len, hw, ext, dash, gap, alpha;
    uint32_t rgb;
};

static void seg_pixel(sigl_fb *canvas, const struct seg *s, int x, int y)
{
    double rx = (double)x + 0.5 - s->x0, ry = (double)y + 0.5 - s->y0;
    double t = rx * s->ux + ry * s->uy;                 // distance along the segment
    double d = fabs(-rx * s->uy + ry * s->ux);          // distance across it
    double c = clamp01(s->hw + 0.5 - d);
    if (c <= 0) return;
    c *= clamp01(t + s->ext + 0.5) * clamp01(s->len + s->ext - t + 0.5);
    if (c <= 0) return;
    c *= dash_cover(t, s->dash, s->gap);
    aa_blend_pixel(canvas, x, y, s->rgb, s->alpha * c);
}

void aa_draw_line(sigl_fb *canvas, double x0_px, double y0_px, double x1_px, double y1_px,
                  double width_px, uint32_t rgb, double alpha, double dash_px, double gap_px)
{
    double dx = x1_px - x0_px, dy = y1_px - y0_px;
    double len = sqrt(dx * dx + dy * dy);
    if (!isfinite(len) || !(len > 0) || !(width_px > 0)) return;
    struct seg s = { x0_px, y0_px, dx / len, dy / len, len, width_px / 2, width_px / 4,
                     dash_px, gap_px, alpha, rgb };
    double reach = s.hw + 0.5 + s.ext;                  // how far coverage can stray from the ends
    if (fabs(dx) >= fabs(dy)) {                         // walk the columns
        int xa = (int)floor((x0_px < x1_px ? x0_px : x1_px) - reach - 1);
        int xb = (int)ceil((x0_px > x1_px ? x0_px : x1_px) + reach + 1);
        double band = (s.hw + 0.5) * len / fabs(dx) + 1;
        for (int x = xa < 0 ? 0 : xa; x <= xb && x < canvas->w; x++) {
            double yc = y0_px + ((double)x + 0.5 - x0_px) * dy / dx;
            int ya = (int)floor(yc - band), yb = (int)ceil(yc + band);
            for (int y = ya < 0 ? 0 : ya; y <= yb && y < canvas->h; y++) seg_pixel(canvas, &s, x, y);
        }
    } else {                                            // walk the rows
        int ya = (int)floor((y0_px < y1_px ? y0_px : y1_px) - reach - 1);
        int yb = (int)ceil((y0_px > y1_px ? y0_px : y1_px) + reach + 1);
        double band = (s.hw + 0.5) * len / fabs(dy) + 1;
        for (int y = ya < 0 ? 0 : ya; y <= yb && y < canvas->h; y++) {
            double xc = x0_px + ((double)y + 0.5 - y0_px) * dx / dy;
            int xa = (int)floor(xc - band), xb = (int)ceil(xc + band);
            for (int x = xa < 0 ? 0 : xa; x <= xb && x < canvas->w; x++) seg_pixel(canvas, &s, x, y);
        }
    }
}

static void ring_pixel(sigl_fb *canvas, double cx, double cy, double r, double hw,
                       uint32_t rgb, double alpha, double dash, double gap, int x, int y)
{
    double px = (double)x + 0.5 - cx, py = (double)y + 0.5 - cy;
    double d = sqrt(px * px + py * py);
    double c = clamp01(hw + 0.5 - fabs(d - r));
    if (c <= 0) return;
    if (dash > 0) {
        double a = atan2(-py, px);                      // counter-clockwise on screen
        if (a < 0) a += AA_TAU;
        c *= dash_cover(a * r, dash, gap);
    }
    aa_blend_pixel(canvas, x, y, rgb, alpha * c);
}

void aa_draw_circle(sigl_fb *canvas, double cx_px, double cy_px, double radius_px,
                    double width_px, uint32_t rgb, double alpha, double dash_px, double gap_px)
{
    if (!isfinite(cx_px) || !isfinite(cy_px) || !isfinite(radius_px) || !(radius_px >= 0) ||
        !(width_px > 0)) return;
    double hw = width_px / 2;
    double outer = radius_px + hw + 1;
    double inner = radius_px - hw - 1;
    if (inner < 0) inner = 0;
    int ya = (int)floor(cy_px - outer), yb = (int)ceil(cy_px + outer);
    for (int y = ya < 0 ? 0 : ya; y <= yb && y < canvas->h; y++) {
        double dy = (double)y + 0.5 - cy_px;
        if (fabs(dy) >= outer) continue;
        double xo = sqrt(outer * outer - dy * dy);
        double xi = fabs(dy) < inner ? sqrt(inner * inner - dy * dy) : 0;
        int xa = (int)floor(cx_px - xo), xb = (int)ceil(cx_px - xi);
        if (xi < 1) xb = (int)ceil(cx_px + xo);          // the hole is under a pixel: one span
        for (int x = xa < 0 ? 0 : xa; x <= xb && x < canvas->w; x++)
            ring_pixel(canvas, cx_px, cy_px, radius_px, hw, rgb, alpha, dash_px, gap_px, x, y);
        if (xi < 1) continue;
        xa = (int)floor(cx_px + xi); xb = (int)ceil(cx_px + xo);
        for (int x = xa < 0 ? 0 : xa; x <= xb && x < canvas->w; x++)
            ring_pixel(canvas, cx_px, cy_px, radius_px, hw, rgb, alpha, dash_px, gap_px, x, y);
    }
}

void aa_draw_dot(sigl_fb *canvas, double cx_px, double cy_px, double radius_px,
                 uint32_t rgb, double alpha)
{
    aa_draw_circle(canvas, cx_px, cy_px, 0, 2 * radius_px, rgb, alpha, 0, 0);
}

#ifdef AA_TEST
#include <stdio.h>
#include <stdlib.h>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static int grey(const sigl_fb *f, int x, int y)       // the red channel: tests draw on grey
{
    return (int)((*sigl_px(f, x, y) >> 16) & 0xff);
}

static int channel(const sigl_fb *f, int x, int y, int shift)
{
    return (int)((*sigl_px(f, x, y) >> shift) & 0xff);
}

static sigl_fb *white(int w, int h)
{
    sigl_fb *f = sigl_fb_alloc(w, h);
    if (!f) { puts("FAIL alloc"); exit(1); }
    sigl_fill(f, 0xffffff);
    return f;
}

static int count_not_white(const sigl_fb *f)
{
    int n = 0;
    for (int y = 0; y < f->h; y++)
        for (int x = 0; x < f->w; x++) if (*sigl_px(f, x, y) != 0xffffff) n++;
    return n;
}

int main(void)
{
    sigl_fb *f = white(40, 40);

    // blend: half alpha black on white is mid grey, within rounding; the extremes are exact
    aa_blend_pixel(f, 1, 1, 0x000000, 0.5);
    CHECK(grey(f, 1, 1) == 128);
    aa_blend_pixel(f, 2, 2, 0x000000, 1.0);
    CHECK(*sigl_px(f, 2, 2) == 0x000000);
    aa_blend_pixel(f, 3, 3, 0x000000, 0.0);
    CHECK(*sigl_px(f, 3, 3) == 0xffffff);
    aa_blend_pixel(f, 4, 4, 0x000000, 7.0);                         // over 1 is 1
    CHECK(*sigl_px(f, 4, 4) == 0x000000);
    aa_blend_pixel(f, 5, 5, 0x000000, -1.0);                        // under 0 is nothing
    CHECK(*sigl_px(f, 5, 5) == 0xffffff);
    aa_blend_pixel(f, -1, 0, 0, 1); aa_blend_pixel(f, 0, -1, 0, 1); // off the canvas: no fault
    aa_blend_pixel(f, 40, 0, 0, 1); aa_blend_pixel(f, 0, 40, 0, 1);
    aa_blend_pixel(f, 7, 7, 0xff0000, 0.5);                         // each channel blends alone
    CHECK(channel(f, 7, 7, 16) == 255 && channel(f, 7, 7, 8) == 128 && channel(f, 7, 7, 0) == 128);

    // a horizontal line of width 2 centred on y = 20 covers rows 19 and 20 fully
    sigl_fill(f, 0xffffff);
    aa_draw_line(f, 5, 20, 35, 20, 2, 0x000000, 1, 0, 0);
    CHECK(grey(f, 20, 19) == 0 && grey(f, 20, 20) == 0);
    CHECK(grey(f, 20, 18) == 255 && grey(f, 20, 21) == 255);
    CHECK(grey(f, 20, 17) == 255 && grey(f, 20, 22) == 255);
    // ends: a quarter of the width (0.5 px) past each end, so x = 4 is half covered; x = 3 is clear
    CHECK(grey(f, 4, 20) > 100 && grey(f, 4, 20) < 160);
    CHECK(grey(f, 3, 20) == 255 && grey(f, 36, 20) == 255);

    // a line between pixel rows splits its coverage: width 1 on y = 20 (the seam) is 50 percent on two rows
    sigl_fill(f, 0xffffff);
    aa_draw_line(f, 5, 20, 35, 20, 1, 0x000000, 1, 0, 0);
    CHECK(grey(f, 20, 19) > 120 && grey(f, 20, 19) < 136 && grey(f, 20, 20) == grey(f, 20, 19));

    // total ink of a width-w line is about w times its length, at any angle (the coverage is honest)
    double angles[] = { 0, 10, 30, 45, 60, 80, 90, 135 };
    for (size_t k = 0; k < sizeof angles / sizeof angles[0]; k++) {
        sigl_fb *g = white(200, 200);
        double a = angles[k] * AA_PI / 180, r = 70;
        aa_draw_line(g, 100 - r * cos(a), 100 - r * sin(a), 100 + r * cos(a), 100 + r * sin(a),
                     3, 0x000000, 1, 0, 0);
        double ink = 0;
        for (int y = 0; y < 200; y++)
            for (int x = 0; x < 200; x++) ink += (255 - grey(g, x, y)) / 255.0;
        double want = 3 * (2 * r + 3 * 0.5);                        // width x (length + the end caps, a quarter of the width each)
        CHECK(fabs(ink - want) < ((angles[k] == 45 || angles[k] == 135) ? 0.02 : 0.005) * want);   // 45 degrees runs a little thin: distance is not area
        sigl_fb_free(g);
    }

    // a thick line (width 9) keeps its ink at an angle: the band walked must cover the whole width
    for (size_t k = 0; k < sizeof angles / sizeof angles[0]; k++) {
        sigl_fb *g = white(200, 200);
        double a = angles[k] * AA_PI / 180, r = 60;
        aa_draw_line(g, 100 - r * cos(a), 100 - r * sin(a), 100 + r * cos(a), 100 + r * sin(a),
                     9, 0x000000, 1, 0, 0);
        double ink = 0;
        for (int y = 0; y < 200; y++)
            for (int x = 0; x < 200; x++) ink += (255 - grey(g, x, y)) / 255.0;
        double want = 9 * (2 * r + 9 * 0.5);
        CHECK(fabs(ink - want) < ((angles[k] == 45 || angles[k] == 135) ? 0.02 : 0.005) * want);   // 45 degrees runs a little thin: distance is not area
        sigl_fb_free(g);
    }

    // a very thick line (width 20) at 30 and 60 degrees, where the band is widest in rows or columns
    double slants[] = { 30, 60 };
    for (size_t k = 0; k < 2; k++) {
        sigl_fb *g = white(200, 200);
        double a = slants[k] * AA_PI / 180, r = 55;
        aa_draw_line(g, 100 - r * cos(a), 100 - r * sin(a), 100 + r * cos(a), 100 + r * sin(a),
                     20, 0x000000, 1, 0, 0);
        double ink = 0;
        for (int y = 0; y < 200; y++)
            for (int x = 0; x < 200; x++) ink += (255 - grey(g, x, y)) / 255.0;
        double want = 20 * (2 * r + 20 * 0.5);
        CHECK(fabs(ink - want) < 0.005 * want);
        sigl_fb_free(g);
    }

    // direction does not matter
    sigl_fb *a = white(60, 60), *b = white(60, 60);
    aa_draw_line(a, 5, 7, 50, 40, 1.7, 0x203040, 0.8, 0, 0);
    aa_draw_line(b, 50, 40, 5, 7, 1.7, 0x203040, 0.8, 0, 0);
    int same = 1;
    for (int y = 0; y < 60; y++)
        for (int x = 0; x < 60; x++) if (abs(grey(a, x, y) - grey(b, x, y)) > 1) same = 0;
    CHECK(same);

    // dashes: 4 on, 4 off along a horizontal line: x 10..13 inked, 14..17 clear, 18..21 inked
    sigl_fb *d = white(60, 20);
    aa_draw_line(d, 10, 10.5, 50, 10.5, 1, 0x000000, 1, 4, 4);       // on the middle of row 10: full coverage
    CHECK(grey(d, 11, 10) < 20 && grey(d, 12, 10) < 20);
    CHECK(grey(d, 15, 10) == 255 && grey(d, 16, 10) == 255);
    CHECK(grey(d, 19, 10) < 20 && grey(d, 20, 10) < 20);

    // a dash that ends inside a pixel fades there: 2.5 on from x = 10, so pixel 12 (centre 12.5) is half inked
    sigl_fb *soft = white(60, 20);
    aa_draw_line(soft, 10, 10.5, 50, 10.5, 1, 0x000000, 1, 2.5, 2.5);
    CHECK(grey(soft, 12, 10) > 100 && grey(soft, 12, 10) < 160);
    sigl_fb_free(soft);

    // a negative gap is no gap: the dashes run together into a solid line
    sigl_fb *nogap = white(60, 20);
    aa_draw_line(nogap, 10, 10.5, 50, 10.5, 1, 0x000000, 1, 4, -4);
    CHECK(grey(nogap, 15, 10) < 20 && grey(nogap, 25, 10) < 20 && grey(nogap, 40, 10) < 20);
    sigl_fb_free(nogap);

    // degenerate and hostile input draws nothing and does not fault
    sigl_fill(f, 0xffffff);
    aa_draw_line(f, 5, 5, 5, 5, 2, 0, 1, 0, 0);
    aa_draw_line(f, 0, 0, NAN, 4, 2, 0, 1, 0, 0);
    aa_draw_line(f, 0, 0, INFINITY, 4, 2, 0, 1, 0, 0);
    aa_draw_line(f, 0, 0, 30, 30, 0, 0, 1, 0, 0);
    aa_draw_line(f, 0, 0, 30, 30, -3, 0, 1, 0, 0);
    aa_draw_line(f, 0, 0, 30, 30, NAN, 0, 1, 0, 0);
    aa_draw_circle(f, 20, 20, -5, 2, 0, 1, 0, 0);
    aa_draw_circle(f, NAN, 20, 5, 2, 0, 1, 0, 0);
    aa_draw_circle(f, 20, 20, 5, 0, 0, 1, 0, 0);
    CHECK(count_not_white(f) == 0);

    // clipping: shapes mostly or wholly off the canvas are safe (the real check is ASan)
    aa_draw_line(f, -1e6, -5, 1e6, 45, 3, 0, 1, 0, 0);
    aa_draw_line(f, -100, -100, -50, -80, 3, 0, 1, 0, 0);
    aa_draw_line(f, 20, -1e5, 20, 1e5, 2, 0, 1, 0, 0);
    aa_draw_circle(f, -500, -500, 300, 4, 0, 1, 0, 0);
    aa_draw_circle(f, 20, 20, 1e5, 4, 0, 1, 0, 0);
    aa_draw_dot(f, 1e5, 1e5, 10, 0, 1);
    CHECK(grey(f, 20, 10) < 255);                                    // the vertical line crossed the canvas

    // a circle of radius 15 and width 2: on the ring, ink; at the centre and well outside, none
    sigl_fill(f, 0xffffff);
    aa_draw_circle(f, 20, 20, 15, 2, 0x000000, 1, 0, 0);
    CHECK(grey(f, 20, 5) < 20 && grey(f, 20, 4) < 20);             // top: rows 4 and 5 straddle y = 5
    CHECK(grey(f, 35, 20) < 20 && grey(f, 34, 20) < 20);
    CHECK(grey(f, 20, 20) == 255 && grey(f, 20, 10) == 255);
    CHECK(grey(f, 0, 0) == 255 && grey(f, 39, 39) == 255);
    // symmetric in all four quadrants
    int sym = 1;
    for (int y = 0; y < 40; y++)
        for (int x = 0; x < 40; x++)
            if (abs(grey(f, x, y) - grey(f, 39 - x, y)) > 1 || abs(grey(f, x, y) - grey(f, x, 39 - y)) > 1) sym = 0;
    CHECK(sym);                                                      // centre at 20,20 on a 40x40 canvas

    // circle ink is about width x circumference
    sigl_fb *c = white(300, 300);
    aa_draw_circle(c, 150, 150, 100, 3, 0x000000, 1, 0, 0);
    double ink = 0;
    for (int y = 0; y < 300; y++)
        for (int x = 0; x < 300; x++) ink += (255 - grey(c, x, y)) / 255.0;
    CHECK(fabs(ink - 3 * AA_TAU * 100) < 0.02 * 3 * AA_TAU * 100);

    // a dashed circle has about half the ink (dash = gap) and gaps at known angles
    sigl_fb *e = white(300, 300);
    aa_draw_circle(e, 150, 150, 100, 3, 0x000000, 1, 10, 10);
    double ink2 = 0;
    for (int y = 0; y < 300; y++)
        for (int x = 0; x < 300; x++) ink2 += (255 - grey(e, x, y)) / 255.0;
    CHECK(fabs(ink2 - 0.5 * ink) < 0.08 * ink);
    CHECK(grey(e, 250, 149) < 100);                                  // angle 0 starts a dash
    CHECK(grey(e, 249, 149 - 14) > 200);                             // 14 px along: in the gap

    // dashes run counter-clockwise from east: with 20 on and 20 off, 25 px of arc up from east is a gap
    // (angle 0.25 rad: pixel 246, 125) and 25 px down is a dash (the circumference ends 28 into a period)
    sigl_fb *dir = white(300, 300);
    aa_draw_circle(dir, 150, 150, 100, 3, 0x000000, 1, 20, 20);
    CHECK(grey(dir, 246, 125) > 200);
    CHECK(grey(dir, 246, 174) < 130);
    sigl_fb_free(dir);

    // a dot: solid at the centre, fading to nothing past its radius
    sigl_fb *p = white(30, 30);
    aa_draw_dot(p, 15, 15, 5, 0x000000, 1);
    CHECK(grey(p, 15, 15) == 0 && grey(p, 14, 14) == 0);
    CHECK(grey(p, 15, 22) == 255 && grey(p, 22, 15) == 255);
    double area = 0;
    for (int y = 0; y < 30; y++)
        for (int x = 0; x < 30; x++) area += (255 - grey(p, x, y)) / 255.0;
    CHECK(fabs(area - AA_PI * 25) < 2.0);

    // alpha scales the ink
    sigl_fb *h = white(30, 30);
    aa_draw_dot(h, 15, 15, 5, 0x000000, 0.5);
    CHECK(grey(h, 15, 15) > 122 && grey(h, 15, 15) < 134);

    sigl_fb_free(f); sigl_fb_free(a); sigl_fb_free(b); sigl_fb_free(d);
    sigl_fb_free(c); sigl_fb_free(e); sigl_fb_free(p); sigl_fb_free(h);
    if (failures) { printf("aa: %d failed\n", failures); return 1; }
    puts("aa: all ok");
    return 0;
}
#endif
