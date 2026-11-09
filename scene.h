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

/* Same rings picture on an explicit ground colour. 0xFAFAFA matches
 * scene_draw_avatar. The caller owns the canvas. Same failure contract. */
int scene_draw_avatar_ground(sigl_canvas *canvas, long frame_no, long period_frames,
                             uint32_t ground);

/* Optional rings picture: same radii, rates and spins, with quieter inner
 * strokes and a few static guide lines, on white. Does not replace
 * scene_draw_avatar. Design note (unreviewed by Solomon). */
int scene_draw_avatar_depth(sigl_canvas *canvas, long frame_no, long period_frames);

/* Ground of the square-fold pictures: exact white. Coverage blends onto it. */
#define SCENE_SQUARES_BG 0xFFFFFFu

/* Depth picture plus square treatment, on SCENE_SQUARES_BG. Quiet fixed
 * outline, and a copy that folds about the vertical axis. Even depths sit
 * diamond, odd depths upright. Stroke floors are a display compromise for a
 * 512 file shown near 32 px and near 100 px. Design note, unreviewed. */
int scene_draw_avatar_squares(sigl_canvas *canvas, long frame_no, long period_frames);

/* Optional comparison: fewer inner levels, heavier outer strokes, same ground,
 * folds, and loop. Not a replacement for scene_draw_avatar_squares. */
int scene_draw_avatar_squares_legible(sigl_canvas *canvas, long frame_no,
                                      long period_frames);

/* Optional picture after the legible comparison. Three circles, quiet squares,
 * and only the innermost square folds. The flat pose keeps the incoming half
 * of each circle in front. Same ground and loop length. Not a replacement. */
int scene_draw_avatar_heart(sigl_canvas *canvas, long frame_no, long period_frames);

/* Heart, plus the outer two squares turning in the picture plane. Level 0
 * starts diamond, level 1 upright. Not a replacement for scene_draw_avatar_heart. */
int scene_draw_avatar_heart_z(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-z plus a quiet fixed diamond, a quiet fixed upright square, and the
 * construction pentagram in each of the two outer pentagons. */
int scene_draw_avatar_heart_soft(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-soft with softer inner inks. The outer two fixed squares are unit
 * lines at alpha 0.22. The innermost quiet diamond stays the shape stroke. */
int scene_draw_avatar_heart_tone(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-tone, except the back half of the outer circle uses #41E341. */
int scene_draw_avatar_heart_back(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-back plus a second inner diamond folded about X, a quarter turn
 * ahead, four light vertex links, and a short red-green L at the centre. */
int scene_draw_avatar_heart_gem(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-gem, except the middle circle folds about the upward axis. */
int scene_draw_avatar_heart_midy(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-midy without the outer ring's fixed circle in the back layer. */
int scene_draw_avatar_heart_sphere(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-sphere plus one companion outer ring about the upward axis. */
int scene_draw_avatar_heart_hoop(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-midy with a 3.5 px centre L and a faint half-height diamond behind it. */
int scene_draw_avatar_heart_eye(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-eye, plus a lighter inner triangle and one static upright triangle. */
int scene_draw_avatar_heart_tri(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-tri with a darker still triangle and a darker half-height eye. */
int scene_draw_avatar_heart_pyramid(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-pyramid, triangle inscribed in the middle ring and drawn behind
 * every ring, with the inner triangle folding Y then X. */
int scene_draw_avatar_heart_body(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-body with a fixed near-to-far nesting and one stroke scale. */
int scene_draw_avatar_heart_nested(sigl_canvas *canvas, long frame_no, long period_frames);

/* heart-nested, except the still pyramid is one ink step darker. */
int scene_draw_avatar_heart_final(sigl_canvas *canvas, long frame_no, long period_frames);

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

/* The phase-candidate offsets, in turns. The caller owns both arrays. */
void scene_layers_phases_offsets(double fold[16], double orient[16]);

/* Optional motif pose from choreograph --objective motif, seed 20261109.
 * Does not replace layers or the phase-only candidate. Design note
 * (unreviewed by Solomon): sixtieths of a turn, not a new shape or axis. */
int scene_draw_avatar_motifs(sigl_canvas *canvas, long frame_no, long period_frames);

/* The motif-candidate offsets, in turns. The caller owns both arrays. */
void scene_layers_motifs_offsets(double fold[16], double orient[16]);

/* Attainable open-pose qualities at one loop position, each in [0, 1].
 * triangle: depths 0 and 2 at a half-step (opposing apexes).
 * square: depths 0 and 3 at a half-step (45 degrees).
 * pentagon: depths 1 and 3 at a half-step (36 degrees).
 * compound: the outer triangle and square open with vertices apart.
 * Nested pairs sit inside each other; this is not a hexagram, octagram,
 * pentagram, or vesica. Design note (unreviewed by Solomon). */
struct scene_layers_motif {
    double triangle;
    double square;
    double pentagon;
    double compound;
};

void scene_layers_motif_at(double loop_pos, const double fold_phase[16],
                           const double orient[16], struct scene_layers_motif *out);

/* term 0..3 as above. offset_deg is the measured pointing difference, or for
 * the compound the minimum vertex separation. target_deg is 60, 45, 36, or the
 * 12-degree separation that saturates the compound term. crossings is the
 * number of proper edge intersections, or -1 if either polygon is too folded
 * to judge. contained is 1 when the smaller circumradius is inside the larger
 * inradius, so those edges cannot meet while both are face-on. */
void scene_layers_motif_term(int term, double loop_pos, const double fold_phase[16],
                             const double orient[16], double *quality, double *face_a,
                             double *face_b, double *offset_deg, double *target_deg,
                             int *crossings, int *contained);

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
