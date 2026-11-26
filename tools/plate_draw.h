/*
 * tools/plate_draw.h -- the plate drawn in the round, through sigl
 * (request E1-01a). A tool's, not the library's: nothing vigil links
 * and nothing the plate needs.
 *
 * Provides: one picture of a plate on a sigl canvas. The plate is a
 * grid of cubes a metre on a side (WORLD-3), and it is drawn as one:
 * every column of ground with its top and the sides that show, in
 * the materials it is made of down its side; water at the sea's
 * level; and on the ground what stands and lies there, each as its
 * mark says (hamlet_tables.h): a box or a drum of its own height,
 * as large as what it holds makes it.
 *
 * The view is athanor's observer with a pose in three dimensions
 * (its DESIGN-SCENE.md, IV): orthographic, heading north-east and
 * looking down by thirty degrees, taken to whole pixels. A tile is
 * `tile` pixels across on the canvas and half that from front to
 * back, and a metre of height is five eighths of it. Nearer things
 * cover farther ones because they are painted later: columns from
 * the north-east to the south-west, each from the ground up.
 *
 * Every vertex is worked in whole numbers from millimetres and
 * already on sigl's grid, so faces that share an edge meet with no
 * gap and no overlap, and the same plate gives the same pixels on
 * any machine. Fills are exact: every pixel is one of the colours
 * plate_draw_palette names, which is what sigl's gif target asks
 * for (222 colours, 34 free). Terrain is painted by a per-sample
 * integer rasterizer that follows sigl_tri_fx's fill rule: mixed
 * tiles are a world-space Bayer mix of their two largest materials;
 * cavity AO and slope contours grade the Lambert light (a fixed sun
 * plus ambient); triplanar 8x8 ramp-shift patterns; and seeded
 * decals sit on dry level ground. Items, drums and boxes stay on
 * solid sigl_tri_fx.
 *
 * Shadows fall onto the surface, not over it: a tree's or a body's
 * shadow is a polygon on the ground along the sun, and each terrain
 * sample inside it is lit 30 per cent lower on its own material's
 * ramp (not below 40), so its grain, dither and contours still show.
 * The sea is a layer over its bed: the bed is painted first, then the
 * sea surface is written over it through an ordered (Bayer) mask,
 * a world-space screen door whose opacity runs from 10/64 at the
 * shore to 48/64 at four metres of depth. A palettized frame (and a
 * GIF) has no partial alpha, so this needs no colour of its own.
 *
 * Reads the plate and changes nothing; looks into no chunk
 * (GAME-50i). Needs sigl (../sigl, a sibling house library).
 */
#ifndef PLATE_DRAW_H
#define PLATE_DRAW_H

/* Local Headers */
#include "hamlet_plate.h"
#include "sigl.h"

enum {
    PLATE_DRAW_FULL = 50,           /* the scale of a mark at its size */
    PLATE_DRAW_TILE_MIN = 8,        /* pixels across a tile: a multiple */
    PLATE_DRAW_TILE_MAX = 128       /* of 8 between these */
};

/* Where the observer looks: the point of the plate, in millimetres,
 * that lands on the middle of the canvas, and how large a tile is. */
typedef struct {
    int tile;                       /* pixels across a tile */
    int x, y, z;                    /* mm: east, north, up */
#ifdef HAMLET_TRI_GRAD
    int dither_bits;                /* 0: sigl_tri_grad_fx; 1-8: dither */
#endif
    /* Sub-tick (or last-emitted to now) pose, drawing only. Each body
     * is already drawn at its millimetre point, not the tile centre.
     * With phases >= 2 these fields interpolate from a previous point
     * to the current one (hamlet_plate_glide_point). phases < 2, or
     * prev_id == NULL, draws the plate as ticked. phase is 1..phases;
     * phase == phases is the current point exactly. */
    const int *prev_id, *prev_mx, *prev_my, *prev_mz;
    int nprev;
    int phase, phases;
    /* With phases >= 2: the ticks between the frame before and this
     * one (--every), so that a frame k of phases is the moment
     * (phases - k) / phases of that stretch before the plate's tick.
     * A tree going over reads it. 0 is 1. */
    int every;
} plate_view;

/* Loads the marks (and the tables under them). 0, or -1 with the
 * fault named on stderr. */
int plate_draw_load(void);
/* The view about a tile at its ground's height. A tile outside the
 * plate is taken at height 0. */
void plate_view_at(const hamlet_plate *p, int tile, int x, int y,
                   plate_view *v);
/* The view about the founding spot, or about the middle of a plate
 * that has none. */
void plate_view_home(const hamlet_plate *p, int tile, plate_view *v);
/* Where a point of the plate lands on a canvas w by h, in sigl's
 * fixed point (pixels times SIGL_SUBPX). */
sigl_ptfx plate_view_fx(const plate_view *v, int w, int h, long long x,
                        long long y, long long z);
/* The scale a mark is drawn at when it holds num of den: the whole
 * part of FULL times the cube root of the share, so that what is
 * drawn has that share of the mark's volume; no less than the mark's
 * least, and no more than FULL. FULL for a mark with no least. */
int plate_draw_scale(const hamlet_mark *m, long long num, long long den);
/* Draws the plate on the whole of a canvas. 0; or -1 for a view
 * whose tile is out of range or marks that are not loaded (EINVAL),
 * or out of memory (ENOMEM), with nothing promised of the canvas. */
int plate_draw(const hamlet_plate *p, const plate_view *v, sigl_canvas *f);
/* Every colour a picture can hold: the paper, plus each unique mark
 * fill at the 5% light ramp from 40 to 100: 55 to 100 for the lit
 * ground and 40 to 50 for a sample in a shadow (222 colours, 34
 * free). 0, or -1 if there are more than a
 * palette holds. */
int plate_draw_palette(sigl_palette *pal);

#endif
