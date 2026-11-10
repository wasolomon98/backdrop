#ifndef COMP_SLICE2_HEADER
#define COMP_SLICE2_HEADER

/* comp_slice2.h -- live sigl canvas as the backdrop, one moving panel.
 * The canvas pixels are borrowed. Nothing here copies the backdrop aside. */

#include "comp.h"
#include "sigl.h"

enum {
    COMP_SLICE2_W = 480,
    COMP_SLICE2_H = 270,
    COMP_SLICE2_FRAMES = 4,
    COMP_SLICE2_PX = 200,
    COMP_SLICE2_PY = 108,
    COMP_SLICE2_PW = 80,
    COMP_SLICE2_PH = 48
};

typedef struct comp_slice2 {
    sigl_canvas *canvas; /* owned; pixels are the backdrop */
    uint32_t *present;    /* owned export buffer, packed stride w */
    uint32_t *panel;      /* owned client buffer, packed */
    comp_scene scene;
    int panel_id;
    int frame;            /* last completed step, -1 before the first */
    double us;            /* composite only, not the scene draw */
} comp_slice2;

int comp_slice2_open(comp_slice2 *g);
/* grid: -1 the arm-clamped overlay, 0 the opaque ruler, 1 that ruler
 * without small marks, 2 the house construction blend at cell 10. */
int comp_slice2_open_grid(comp_slice2 *g, int grid);
int comp_slice2_step(comp_slice2 *g);
void comp_slice2_close(comp_slice2 *g);

#endif
