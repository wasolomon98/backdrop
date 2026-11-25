/*
 * hamlet_hinge.c -- a deterministic stub of athanor's hinge stepper.
 * Provides hamlet_hinge_land. ISO C99, integer math only; no libm,
 * and no call into athanor.
 */

/* Local Headers */
#include "hamlet_hinge.h"

#include <stddef.h>
#include <string.h>

/* The cosine of 0 to 90 degrees by fifteens, times 65536: the same
 * table plate_draw uses for a drum. */
static const int32_t COS[7] = { 65536, 63303, 56756, 46341, 32768, 16962, 0 };

/* Heading 0 = +x, a quarter turn = +y. Returns 65536 * cos, approx. */
static int32_t heading_cos(hamlet_heading h)
{
    unsigned q, a, step, rem;
    int32_t c;

    q = (unsigned)h / 16384u;
    a = (unsigned)h % 16384u;
    if (q == 1 || q == 3)
        a = 16384u - a;
    step = a / 2730u; /* 15 deg ~ 2730.67 */
    if (step > 6)
        step = 6;
    rem = a % 2730u;
    /* Blend this step and the next, when there is one. */
    if (step < 6 && rem != 0)
        c = COS[step] + ((COS[step + 1] - COS[step]) * (int32_t)rem) / 2730;
    else
        c = COS[step];
    if (q == 1 || q == 2)
        return -c;
    return c;
}

static int32_t heading_sin(hamlet_heading h)
{
    /* sin(h) = cos(h - a quarter turn), with wrap in 16 bits. */
    return heading_cos((hamlet_heading)(uint16_t)(h - 16384));
}

void hamlet_hinge_land(const hamlet_hinge_in *in, hamlet_hinge_out *out)
{
    uint32_t n, i, piece;
    int32_t cs, sn;
    int64_t reach;

    if (out == NULL)
        return;
    memset(out, 0, sizeof(*out));
    if (in == NULL || in->length_mm == 0)
        return;
    n = in->nlogs;
    if (n < 1)
        n = 1;
    if (n > HAMLET_HINGE_LOGS_MAX)
        n = HAMLET_HINGE_LOGS_MAX;
    cs = heading_cos(in->heading);
    sn = heading_sin(in->heading);
    reach = (int64_t)in->length_mm;
    piece = (uint32_t)(reach / (int64_t)n);
    if (piece == 0)
        piece = 1;
    /* Centres sit at (i+1/2) * piece along the heading, z = hinge_z.
     * tilt is accepted and unused: the real stepper will use it. */
    (void)in->tilt;
    for (i = 0; i < n; i++) {
        int64_t mid = (int64_t)piece * (int64_t)i + (int64_t)(piece / 2);

        out->log[i].x = in->hinge_x + (int32_t)((mid * (int64_t)cs) / 65536);
        out->log[i].y = in->hinge_y + (int32_t)((mid * (int64_t)sn) / 65536);
        out->log[i].z = in->hinge_z;
        out->log[i].heading = in->heading;
    }
    out->n = n;
}
