/* aa.h -- antialiased, alpha-blended lines, circles and dots on a sigl canvas.
 *
 * Provides: aa_blend_pixel, aa_draw_line, aa_draw_circle, aa_draw_dot.
 * Assumes: the canvas is a sigl_fb (XRGB8888, top byte reserved); colours are
 * 0xRRGGBB; positions and widths are in pixels, doubles, with the pixel (x, y)
 * centred at (x + 0.5, y + 0.5); alpha is 0 (nothing) to 1 (opaque). Everything
 * clips: a shape wholly or partly off the canvas is safe.
 *
 * Why this is here and not in sigl: sigl draws 1-pixel, opaque, integer
 * shapes. These need subpixel coverage and blending. They are written against
 * the canvas only, so they can move into sigl whole if a second caller wants
 * them (STYLE M12: libraries precipitate from callers). */
#ifndef AA_H
#define AA_H

/* Local Headers */
#include "sigl.h"

/* Standard Headers */
#include <stdint.h>

/* Pixel (x, y) moves toward rgb by alpha. Off the canvas, or alpha <= 0: nothing. */
void aa_blend_pixel(sigl_fb *canvas, int x, int y, uint32_t rgb, double alpha);

/* A segment of the given width. dash_px > 0 draws dash_px on and gap_px off
 * along the segment, starting with a dash at the first end; dash_px <= 0 is
 * solid. Both ends are extended by a quarter of the width, so that the
 * corners of a closed outline meet. A zero-length or non-finite segment draws
 * nothing. */
void aa_draw_line(sigl_fb *canvas, double x0_px, double y0_px, double x1_px, double y1_px,
                  double width_px, uint32_t rgb, double alpha, double dash_px, double gap_px);

/* A ring of the given width centred on radius_px. dash_px as for lines, measured
 * along the circumference from angle 0 (east), counter-clockwise on screen. */
void aa_draw_circle(sigl_fb *canvas, double cx_px, double cy_px, double radius_px,
                    double width_px, uint32_t rgb, double alpha, double dash_px, double gap_px);

/* A filled disc. */
void aa_draw_dot(sigl_fb *canvas, double cx_px, double cy_px, double radius_px,
                 uint32_t rgb, double alpha);

#endif
