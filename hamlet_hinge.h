/*
 * hamlet_hinge.h -- stub for athanor's tree-hinge stepper (GREY GOO).
 *
 * The game hands a heading and a starting tilt; this returns landed
 * log positions. Deterministic, integer math only. athanor is not
 * called and is not touched. The real stepper will replace the body
 * of hamlet_hinge_land; the arguments stay these.
 *
 * Headings are 1/65536 of a turn, 0 = +x (east), as in hamlet_fell.h.
 */
#ifndef HAMLET_HINGE_H
#define HAMLET_HINGE_H

#include "hamlet_fell.h"

#include <stdint.h>

enum { HAMLET_HINGE_LOGS_MAX = 16 };

typedef struct {
    int32_t hinge_x, hinge_y, hinge_z; /* mm: the cut */
    hamlet_heading heading;
    uint16_t tilt;                     /* from vertical; 0 is upright */
    uint32_t length_mm;                /* trunk above the cut */
    uint32_t nlogs;                    /* how many logs to place; at least 1 */
} hamlet_hinge_in;

typedef struct {
    int32_t x, y, z;                   /* mm: the log's centre */
    hamlet_heading heading;            /* the way it lies */
} hamlet_hinge_log;

typedef struct {
    uint32_t n;
    hamlet_hinge_log log[HAMLET_HINGE_LOGS_MAX];
} hamlet_hinge_out;

/* Place nlogs along the heading, end to end, on the ground at
 * hinge_z, starting just past the hinge. Always succeeds; nlogs is
 * clamped to 1..HAMLET_HINGE_LOGS_MAX. The stub does not use tilt
 * to change the landing: a real stepper will. */
void hamlet_hinge_land(const hamlet_hinge_in *in, hamlet_hinge_out *out);


/*
 * The fall, drawn (Hamlet's own stepper; athanor is not called).
 *
 * A rod of length_mm above a cut stump_mm high turns about the cut's
 * edge from a small tilt until its tip meets flat ground, then lies
 * there. The law is athanor's hinged rod (DESIGN-ENGINE VIII):
 * theta'' = k sin theta, k = 3 g / (2 L), semi-implicit Euler, the tip
 * landing at theta_g = pi / 2 + asin(stump / length). Here it is all
 * integer: theta and omega in Q30, a fixed 5 ms step, a sine from a
 * 129-point table, no libm. It moves nothing in the plate; the view
 * asks it for a pose. Angles out are Q16 radians (65536 = 1 rad).
 * Refused (0): length under 500 mm or over 64000 mm, a stump over
 * half the length.
 */
enum {
    HAMLET_HINGE_DT_MS = 5,         /* the fixed step */
    HAMLET_HINGE_G_MM_S2 = 9807,    /* the same g as athanor's 3D world */
    HAMLET_HINGE_TILT_MIN = 655,    /* 0.01 rad: less is taken as this */
    HAMLET_HINGE_MS_MAX = 20000     /* no fall is run longer */
};

/* The angle at which the tip meets flat ground, Q16 rad; 0 if refused. */
int32_t hamlet_hinge_theta_ground(uint32_t length_mm, uint32_t stump_mm);
/* Ms from the cut to the tip landing, a multiple of the step; 0 if
 * refused. */
uint32_t hamlet_hinge_fall_ms(uint32_t length_mm, uint32_t stump_mm,
                              uint16_t tilt);
/* The tilt from vertical, Q16 rad, t_ms after the cut: linear between
 * steps, and theta_g from the landing on. 0 if refused. */
int32_t hamlet_hinge_fall_theta(uint32_t length_mm, uint32_t stump_mm,
                                uint16_t tilt, uint32_t t_ms);
/* The sine and cosine of an angle in Q16 rad (any angle), Q16. */
void hamlet_hinge_sincos(int32_t theta, int32_t *s, int32_t *c);
/* The unit vector of a heading, Q16: east is (65536, 0), north a
 * quarter turn on. The table is finer than the stub's landing
 * (hamlet_hinge_land), which it does not replace. */
void hamlet_hinge_dir(hamlet_heading heading, int32_t *dx, int32_t *dy);

#endif
