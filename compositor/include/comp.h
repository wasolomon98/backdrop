#ifndef COMP_H
#define COMP_H

/* comp.h -- nested compositor core.
 * Panels over a held backdrop, one damage rectangle, input to the focus.
 * No display is opened here. Buffers are ARGB8888. A borrowed buffer stays
 * valid until the caller replaces it or stops using the scene. The scene
 * does not free borrowed memory. Y grows down. Spans are half-open. */

#include <stdint.h>

#define COMP_INPUTS(X) \
    X(MOTION)          \
    X(BUTTON)          \
    X(KEY)

#define COMP_BLITS(X) \
    X(opaque)         \
    X(buffer)

typedef enum comp_input_kind {
#define COMP_INPUT_KIND(name) COMP_INPUT_##name,
    COMP_INPUTS(COMP_INPUT_KIND)
#undef COMP_INPUT_KIND
    COMP_INPUT_COUNT
} comp_input_kind;

enum { COMP_PANEL_CAP = 8, COMP_ID_BACKDROP = 0 };

typedef struct comp_panel {
    int id;
    int x, y, w, h;
    int z;             /* larger is nearer */
    int solid;         /* 1: fill argb; 0: copy px, stride w */
    uint32_t argb;
    const uint32_t *px;
    int mapped;
} comp_panel;

typedef struct comp_scene {
    int w, h;
    const uint32_t *backdrop; /* borrowed live pixels; not a copy, not a panel */
    int backdrop_stride;      /* pixels, >= w; sigl row padding is allowed */
    comp_panel panels[COMP_PANEL_CAP];
    int n;
    int next_id;
    int focus; /* panel id, or COMP_ID_BACKDROP */
    int damage_x, damage_y, damage_w, damage_h;
    int damage_full;
    int painted; /* pixels written by the last composite, backdrop spans plus panels */
} comp_scene;

/* backdrop is borrowed. stride is in pixels and may be greater than w. */
int comp_scene_init(comp_scene *s, int w, int h, const uint32_t *backdrop, int stride);
void comp_scene_close(comp_scene *s);

/* Returns the new panel id, or -1 with errno. px is borrowed when solid is 0. */
int comp_panel_add(comp_scene *s, int x, int y, int w, int h, int z,
                   int solid, uint32_t argb, const uint32_t *px);
int comp_panel_focus(comp_scene *s, int id);

/* One rectangle. A later call replaces it. */
void comp_damage(comp_scene *s, int x, int y, int w, int h);
void comp_damage_full(comp_scene *s);

/* Writes the damage rectangle into dst. Other pixels stay as they were. */
int comp_composite(comp_scene *s, uint32_t *dst, int stride);

/* *target receives the route (0 is the backdrop). BUTTON with code > 0
 * focuses the hit panel. KEY ignores x,y and reports the focus.
 * The walk is the ctrl package: the same hit, in local coordinates,
 * with focus enter and leave. See comp_route.h. */
int comp_input(comp_scene *s, int kind, int x, int y, unsigned code, int *target);
int comp_hit(const comp_scene *s, int x, int y);
const char *comp_input_name(int kind);

#endif
