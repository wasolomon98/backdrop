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

#endif
