/*
 * test/plate_draw_rect.c -- plate_draw_rect writes only inside the
 * given rectangle. Optional; built by `make draw-rect-check`, not by
 * `make test` (it needs sigl). A seed-1 plate, tile 16.
 */
#include "plate_draw.h"

#include <stdio.h>
#include <string.h>

static int fails;

static void bad(const char *what)
{
    fprintf(stderr, "plate-draw-rect: fail: %s\n", what);
    fails++;
}

static uint32_t sentinel(void)
{
    return sigl_rgb(18, 52, 86);
}

static int same_outside(const sigl_canvas *f, int x, int y, int w, int h,
                        uint32_t c)
{
    int i, j;

    for (j = 0; j < f->h; j++) {
        for (i = 0; i < f->w; i++) {
            if (i >= x && i < x + w && j >= y && j < y + h)
                continue;
            if (*sigl_px(f, i, j) != c)
                return 0;
        }
    }
    return 1;
}

static int painted_inside(const sigl_canvas *f, int x, int y, int w, int h,
                          uint32_t c)
{
    int i, j, n = 0;
    uint32_t first = 0, more = 0;

    for (j = y; j < y + h; j++) {
        for (i = x; i < x + w; i++) {
            uint32_t p = *sigl_px(f, i, j);

            if (p != c)
                n++;
            if (first == 0 && p != c)
                first = p;
            else if (p != c && p != first)
                more = 1;
        }
    }
    return n > 0 && more;
}

int main(void)
{
    hamlet_plate p;
    plate_view v;
    sigl_canvas *f;
    uint32_t c = sentinel();
    int why = 0;
    int x = 24, y = 32, w = 200, h = 160;

    if (plate_draw_load() != 0) {
        bad("marks");
        printf("plate-draw-rect: %d failed\n", fails);
        return 1;
    }
    memset(&p, 0, sizeof p);
    if (hamlet_plate_open(&p, 1, NULL, &why) != 0) {
        bad(hamlet_plate_error_text(why));
        printf("plate-draw-rect: %d failed\n", fails);
        return 1;
    }
    plate_view_home(&p, 16, &v);

    if (plate_draw_rect(NULL, &v, (sigl_canvas *)1, x, y, w, h) == 0)
        bad("NULL plate accepted");
    if (plate_draw_rect(&p, &v, (sigl_canvas *)1, x, y, 0, h) == 0)
        bad("zero width accepted");

    f = sigl_canvas_alloc(400, 300);
    if (f == NULL) {
        bad("canvas");
        hamlet_plate_close(&p);
        printf("plate-draw-rect: %d failed\n", fails);
        return 1;
    }
    sigl_fill(f, c);
    v.tile = 7;
    if (plate_draw_rect(&p, &v, f, x, y, w, h) == 0)
        bad("bad tile accepted");
    if (!same_outside(f, 0, 0, 0, 0, c))
        bad("bad tile painted the canvas");
    v.tile = 16;
    if (plate_draw_rect(&p, &v, f, x, y, w, h) != 0)
        bad("draw");
    if (!same_outside(f, x, y, w, h, c))
        bad("pixels outside the rect changed");
    if (!painted_inside(f, x, y, w, h, c))
        bad("rect was not painted as a plate");

    sigl_canvas_free(f);
    hamlet_plate_close(&p);
    if (fails != 0) {
        printf("plate-draw-rect: %d failed\n", fails);
        return 1;
    }
    printf("plate-draw-rect: ok\n");
    return 0;
}
