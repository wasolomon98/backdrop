/* backend_headless.c -- present into a caller buffer. No display. */

#include "comp_backend.h"

#include <errno.h>
#include <string.h>

static int present(comp_backend *b, const uint32_t *px, int w, int h, int stride)
{
    int y;
    if (!b || !b->dst || !px || w != b->w || h != b->h || stride < w) {
        errno = EINVAL;
        return -1;
    }
    if (px == b->dst && stride == b->stride) return 0;
    for (y = 0; y < h; ++y) {
        memcpy(b->dst + (size_t)y * (size_t)b->stride,
               px + (size_t)y * (size_t)stride,
               (size_t)w * sizeof(uint32_t));
    }
    return 0;
}

static void close_backend(comp_backend *b)
{
    if (!b) return;
    b->present = 0;
    b->close = 0;
    b->dst = 0;
    b->user = 0;
    b->w = b->h = b->stride = 0;
}

int comp_backend_headless_open(comp_backend *b, uint32_t *dst, int w, int h, int stride)
{
    if (!b || !dst || w < 1 || h < 1 || stride < w) {
        errno = EINVAL;
        return -1;
    }
    memset(b, 0, sizeof *b);
    b->name = "headless";
    b->present = present;
    b->close = close_backend;
    b->dst = dst;
    b->w = w;
    b->h = h;
    b->stride = stride;
    return 0;
}
