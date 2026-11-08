/* scene.h -- the sacred-geometry backdrop: a frame of it, from a seed and a frame number.
 *
 * Provides: scene_draw_frame, and the constants SCENE_LEVELS and SCENE_PERIOD.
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

#endif
