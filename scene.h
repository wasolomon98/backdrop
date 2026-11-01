/* scene.h -- the sacred-geometry backdrop: a frame of it, from a seed and a frame number.
 *
 * Provides: scene_draw_frame, and the constants SCENE_LEVELS and SCENE_PERIOD.
 * Assumes: a frame is a pure function of (seed, frame, period, canvas size). Nothing
 * else is read: no clock, no files. The one thing kept between calls is a cache of the
 * ground for the last canvas size (a static: not for threads), which never changes a
 * picture. Frame 0 of seed 0 is the original composition; the animation closes a loop at
 * every multiple of the period. */
#ifndef SCENE_H
#define SCENE_H

/* Local Headers */
#include "sigl.h"

/* Standard Headers */
#include <stdint.h>

/* Constants */
#define SCENE_LEVELS 6          // the nesting depth: each level is half the size of the one outside it
#define SCENE_PERIOD 1200L      // frames per loop: 20 minutes at 1 a second, 40 s at 30 (-p overrides)

/* Draws frame number frame_no of the scene for seed over the whole canvas, replacing
 * what was there. period_frames is the loop length and must be positive; frame_no may
 * be any non-negative number. */
void scene_draw_frame(sigl_fb *canvas, uint64_t seed, long frame_no, long period_frames);

#endif
