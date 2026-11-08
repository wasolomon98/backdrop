/* scene.h -- the sacred-geometry backdrop: a frame of it, from a seed and a frame number.
 *
 * Provides: scene_draw_frame, the avatar drawers, and SCENE_LEVELS and SCENE_PERIOD.
 * Assumes: a frame is a pure function of (seed, frame, period, canvas size). Nothing
 * else is read: no clock, no files, nothing kept between calls. Frame 0 of seed 0 is the
 * original composition; the animation closes a loop at every multiple of the period. */
#ifndef SCENE_H
#define SCENE_H

/* Local Headers */
#include "sigl.h"

/* Standard Headers */
#include <stdint.h>

/* Constants */
#define SCENE_LEVELS 6          // nesting depth: each level is half the size of the one outside
#define SCENE_PERIOD 1200L      // frames per loop: 20 min at 1 a second, 40 s at 30 (-p sets it)

/* Draws frame number frame_no of the scene for seed over the whole canvas, replacing
 * what was there. period_frames is the loop length and must be positive; frame_no may
 * be any non-negative number. */
void scene_draw_frame(sigl_canvas *canvas, uint64_t seed, long frame_no, long period_frames);

/* Offline square avatar variant: fixed radii, original seed 0, complete symmetry loop.
 * Square canvas >= 16 pixels; frame_no >= 0 and period_frames > 0.
 * The caller owns the canvas. Never opens a surface or reads the live canvas.
 * Returns 0, or -1 on coverage/scratch allocation or stroke failure; the caller
 * must discard the frame on failure. errno is propagated from allocation/sigl. */
int scene_draw_avatar(sigl_canvas *canvas, long frame_no, long period_frames);

/* Optional four depths with per-shape X/Y/Z/non-folding-Z categories.
 * Per-shape integer rates form a shuffled 4x4 Latin square (circle/triangle/square/pentagon).
 * Same ownership, size, frame/period and failure contract as scene_draw_avatar. */
int scene_draw_avatar_layers(sigl_canvas *canvas, long frame_no, long period_frames);

/* Same picture as scene_draw_avatar_layers when every offset is zero or NULL.
 * fold_phase and orient are 16 turn offsets, depth-major, then circle, triangle,
 * square, pentagon. Folding polygons read orient as an in-plane turn before the
 * fold. In-plane cells read fold_phase as their spin and ignore orient. Uniform
 * in-plane circles ignore both. Design note (unreviewed by Solomon): offsets are
 * a choreography parameter, not a new axis, body, or collision constraint. */
int scene_draw_avatar_layers_phased(sigl_canvas *canvas, long frame_no, long period_frames,
                                    const double fold_phase[16], const double orient[16]);

/* Optional phase-offset pose. Same rates, axes, fit and compositing as layers.
 * Does not replace scene_draw_avatar_layers. Design note (unreviewed by Solomon):
 * the offsets are the choreograph seed-20261108 candidate, in twelfths of a turn. */
int scene_draw_avatar_phases(sigl_canvas *canvas, long frame_no, long period_frames);

/* 1 when cell (depth * 4 + shape) folds about X or Y. */
int scene_layers_cell_folds(int cell);

/* Pair weight: 4 at one depth, 2 at neighboring depths, 1 otherwise. */
double scene_layers_pair_weight(int cell_a, int cell_b);

/* Union coverage of one cell into dst, length canvas->w * canvas->h.
 * The canvas is square, 16..512, and is not drawn on. The caller owns dst.
 * Returns 0, or -1 if the mask cannot be built. */
int scene_layers_paint_cell(sigl_canvas *canvas, int cell, double loop_pos,
                            const double fold_phase[16], const double orient[16],
                            unsigned char *dst);

/* Weighted rendered stroke-overlap mass at one loop position in [0, 1).
 * Pair weight is 4 at the same depth, 2 at adjacent depths, and 1 otherwise.
 * Mass is the sum over pairs of weight * sum(min(coverage)) / 255.
 * size is the square side, 16..512. Returns 0, or -1 if a mask cannot be built.
 * The caller owns *mass. Design note (unreviewed by Solomon): this is painted
 * stroke overlap, not a physical intersection test. */
int scene_layers_overlap_mass(int size, double loop_pos, const double fold_phase[16],
                              const double orient[16], double *mass);

#endif
