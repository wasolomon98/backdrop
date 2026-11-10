/* comp.c -- panels, damage, span composite, input routing. */

#include "comp.h"

#include "prims.h"

#include <errno.h>
#include <string.h>

enum {
#define COMP_BLIT_ENUM(name) COMP_BLIT_##name,
    COMP_BLITS(COMP_BLIT_ENUM)
#undef COMP_BLIT_ENUM
    COMP_BLIT_COUNT
};

int comp_scene_init(comp_scene *s, int w, int h, const uint32_t *backdrop, int stride)
{
    if (!s || w < 1 || h < 1 || stride < w || !backdrop) {
        errno = EINVAL;
        return -1;
    }
    memset(s, 0, sizeof *s);
    s->w = w;
    s->h = h;
    s->backdrop = backdrop;
    s->backdrop_stride = stride;
    s->next_id = 1;
    s->focus = COMP_ID_BACKDROP;
    s->damage_full = 1;
    return 0;
}

void comp_scene_close(comp_scene *s)
{
    if (!s) return;
    memset(s, 0, sizeof *s);
}

int comp_panel_add(comp_scene *s, int x, int y, int w, int h, int z,
                   int solid, uint32_t argb, const uint32_t *px)
{
    comp_panel *p;
    if (!s || w < 1 || h < 1 || (!solid && !px)) {
        errno = EINVAL;
        return -1;
    }
    if (s->n >= COMP_PANEL_CAP) {
        errno = ENOSPC;
        return -1;
    }
    p = &s->panels[s->n++];
    memset(p, 0, sizeof *p);
    p->id = s->next_id++;
    p->x = x;
    p->y = y;
    p->w = w;
    p->h = h;
    p->z = z;
    p->solid = solid ? 1 : 0;
    p->argb = argb;
    p->px = solid ? 0 : px;
    p->mapped = 1;
    return p->id;
}

int comp_panel_focus(comp_scene *s, int id)
{
    int i;
    if (!s) {
        errno = EINVAL;
        return -1;
    }
    if (id == COMP_ID_BACKDROP) {
        s->focus = COMP_ID_BACKDROP;
        return 0;
    }
    for (i = 0; i < s->n; ++i) {
        if (s->panels[i].id == id && s->panels[i].mapped) {
            s->focus = id;
            return 0;
        }
    }
    errno = EINVAL;
    return -1;
}

void comp_damage(comp_scene *s, int x, int y, int w, int h)
{
    if (!s) return;
    s->damage_full = 0;
    s->damage_x = x;
    s->damage_y = y;
    s->damage_w = w;
    s->damage_h = h;
}

void comp_damage_full(comp_scene *s)
{
    if (!s) return;
    s->damage_full = 1;
}

static int overlap(int a0, int a1, int b0, int b1, int *o0, int *o1)
{
    *o0 = a0 > b0 ? a0 : b0;
    *o1 = a1 < b1 ? a1 : b1;
    return *o0 < *o1;
}

static void blit_opaque(uint32_t *row, int x0, int x1, const uint32_t *src, uint32_t argb)
{
    (void)src;
    prims_span_fill_opaque(row, x0, x1, argb);
}

static void blit_buffer(uint32_t *row, int x0, int x1, const uint32_t *src, uint32_t argb)
{
    int x;
    (void)argb;
    for (x = x0; x < x1; ++x) row[x] = src[x - x0];
}

static void blit(int solid, uint32_t *row, int x0, int x1, const uint32_t *src, uint32_t argb)
{
    int kind = solid ? COMP_BLIT_opaque : COMP_BLIT_buffer;
    switch (kind) {
#define COMP_BLIT_X(name) case COMP_BLIT_##name: blit_##name(row, x0, x1, src, argb); return;
        COMP_BLITS(COMP_BLIT_X)
#undef COMP_BLIT_X
    default:
        break;
    }
}

static void paint_panel(const comp_panel *p, uint32_t *dst, int stride,
                        int x0, int y0, int x1, int y1)
{
    int y;
    for (y = y0; y < y1; ++y) {
        uint32_t *row = dst + (size_t)y * (size_t)stride;
        const uint32_t *src = 0;
        if (!p->solid)
            src = p->px + (size_t)(y - p->y) * (size_t)p->w + (size_t)(x0 - p->x);
        blit(p->solid, row, x0, x1, src, p->argb);
    }
}

static const comp_panel *next_panel(const comp_scene *s, const unsigned char *done)
{
    const comp_panel *best = 0;
    int i;
    for (i = 0; i < s->n; ++i) {
        const comp_panel *p = &s->panels[i];
        if (!p->mapped || done[i]) continue;
        if (!best || p->z < best->z || (p->z == best->z && p->id < best->id)) best = p;
    }
    return best;
}

int comp_composite(comp_scene *s, uint32_t *dst, int stride)
{
    int dx0, dy0, dx1, dy1, y, i, painted;
    unsigned char done[COMP_PANEL_CAP];
    if (!s || !dst || !s->backdrop || stride < s->w) {
        errno = EINVAL;
        return -1;
    }
    if (s->damage_full) {
        dx0 = 0;
        dy0 = 0;
        dx1 = s->w;
        dy1 = s->h;
    } else {
        if (s->damage_w < 1 || s->damage_h < 1) return 0;
        dx0 = s->damage_x;
        dy0 = s->damage_y;
        dx1 = s->damage_x + s->damage_w;
        dy1 = s->damage_y + s->damage_h;
        if (dx0 < 0) dx0 = 0;
        if (dy0 < 0) dy0 = 0;
        if (dx1 > s->w) dx1 = s->w;
        if (dy1 > s->h) dy1 = s->h;
        if (dx0 >= dx1 || dy0 >= dy1) {
            s->painted = 0;
            return 0;
        }
    }
    painted = 0;
    for (y = dy0; y < dy1; ++y) {
        uint32_t *row = dst + (size_t)y * (size_t)stride;
        const uint32_t *src = s->backdrop + (size_t)y * (size_t)s->backdrop_stride + (size_t)dx0;
        blit(0, row, dx0, dx1, src, 0);
        painted += dx1 - dx0;
    }
    memset(done, 0, sizeof done);
    for (i = 0; i < s->n; ++i) {
        const comp_panel *p = next_panel(s, done);
        int x0, y0, x1, y1, slot;
        if (!p) break;
        for (slot = 0; slot < s->n; ++slot)
            if (&s->panels[slot] == p) done[slot] = 1;
        if (!overlap(p->x, p->x + p->w, dx0, dx1, &x0, &x1)) continue;
        if (!overlap(p->y, p->y + p->h, dy0, dy1, &y0, &y1)) continue;
        paint_panel(p, dst, stride, x0, y0, x1, y1);
        painted += (x1 - x0) * (y1 - y0);
    }
    s->painted = painted;
    return 0;
}

int comp_hit(const comp_scene *s, int x, int y)
{
    int i, best_z, best_id, found;
    if (!s) return COMP_ID_BACKDROP;
    best_z = 0;
    best_id = COMP_ID_BACKDROP;
    found = 0;
    for (i = 0; i < s->n; ++i) {
        const comp_panel *p = &s->panels[i];
        if (!p->mapped) continue;
        if (x < p->x || y < p->y || x >= p->x + p->w || y >= p->y + p->h) continue;
        if (!found || p->z > best_z || (p->z == best_z && p->id > best_id)) {
            best_z = p->z;
            best_id = p->id;
            found = 1;
        }
    }
    return best_id;
}

static int on_MOTION(comp_scene *s, int x, int y, unsigned code, int *target)
{
    (void)code;
    *target = comp_hit(s, x, y);
    return 0;
}

static int on_BUTTON(comp_scene *s, int x, int y, unsigned code, int *target)
{
    int id = comp_hit(s, x, y);
    *target = id;
    if (code > 0) s->focus = id;
    return 0;
}

static int on_KEY(comp_scene *s, int x, int y, unsigned code, int *target)
{
    (void)x;
    (void)y;
    (void)code;
    *target = s->focus;
    return 0;
}

int comp_input(comp_scene *s, int kind, int x, int y, unsigned code, int *target)
{
    if (!s || !target) {
        errno = EINVAL;
        return -1;
    }
    switch (kind) {
#define COMP_INPUT_X(name) case COMP_INPUT_##name: return on_##name(s, x, y, code, target);
        COMP_INPUTS(COMP_INPUT_X)
#undef COMP_INPUT_X
    default:
        errno = EINVAL;
        return -1;
    }
}

const char *comp_input_name(int kind)
{
    static const char *const names[] = {
#define COMP_INPUT_NAME(name) #name,
        COMP_INPUTS(COMP_INPUT_NAME)
#undef COMP_INPUT_NAME
    };
    if (kind < 0 || kind >= COMP_INPUT_COUNT) return "?";
    return names[kind];
}
