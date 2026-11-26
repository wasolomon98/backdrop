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

/* ---------------------------------------------------------------- */
/* The fall, drawn. */

/* sin(i * pi / 256) times 2^30, for i from 0 to 128 (a quarter turn). */
static const int64_t QS[129] = {
    0LL, 13176464LL, 26350943LL, 39521455LL,
    52686014LL, 65842639LL, 78989349LL, 92124163LL,
    105245103LL, 118350194LL, 131437462LL, 144504935LL,
    157550647LL, 170572633LL, 183568930LL, 196537583LL,
    209476638LL, 222384147LL, 235258165LL, 248096755LL,
    260897982LL, 273659918LL, 286380643LL, 299058239LL,
    311690799LL, 324276419LL, 336813204LL, 349299266LL,
    361732726LL, 374111709LL, 386434353LL, 398698801LL,
    410903207LL, 423045732LL, 435124548LL, 447137835LL,
    459083786LL, 470960600LL, 482766489LL, 494499676LL,
    506158392LL, 517740883LL, 529245404LL, 540670223LL,
    552013618LL, 563273883LL, 574449320LL, 585538248LL,
    596538995LL, 607449906LL, 618269338LL, 628995660LL,
    639627258LL, 650162530LL, 660599890LL, 670937767LL,
    681174602LL, 691308855LL, 701339000LL, 711263525LL,
    721080937LL, 730789757LL, 740388522LL, 749875788LL,
    759250125LL, 768510122LL, 777654384LL, 786681534LL,
    795590213LL, 804379079LL, 813046808LL, 821592095LL,
    830013654LL, 838310216LL, 846480531LL, 854523370LL,
    862437520LL, 870221790LL, 877875009LL, 885396022LL,
    892783698LL, 900036924LL, 907154608LL, 914135678LL,
    920979082LL, 927683790LL, 934248793LL, 940673101LL,
    946955747LL, 953095785LL, 959092290LL, 964944360LL,
    970651112LL, 976211688LL, 981625251LL, 986890984LL,
    992008094LL, 996975812LL, 1001793390LL, 1006460100LL,
    1010975242LL, 1015338134LL, 1019548121LL, 1023604567LL,
    1027506862LL, 1031254418LL, 1034846671LL, 1038283080LL,
    1041563127LL, 1044686319LL, 1047652185LL, 1050460278LL,
    1053110176LL, 1055601479LL, 1057933813LL, 1060106826LL,
    1062120190LL, 1063973603LL, 1065666786LL, 1067199483LL,
    1068571464LL, 1069782521LL, 1070832474LL, 1071721163LL,
    1072448455LL, 1073014240LL, 1073418433LL, 1073660973LL,
    1073741824LL
};

/* pi and half of it times 2^30, rounded. */
static const int64_t Q30_PI = 3373259426LL;
static const int64_t Q30_HALF_PI = 1686629713LL;

/* A Q30 value to Q16, rounded half away from zero. */
static int32_t q30_to_q16(int64_t v)
{
    return (int32_t)(v >= 0 ? (v + 8192) / 16384 : -((-v + 8192) / 16384));
}

/* The sine of num/den of a quarter turn (0 to 1 of it), Q30: the
 * table, linear between its points. */
static int64_t qsin_frac(int64_t num, int64_t den)
{
    int64_t pos = num * 128, i = pos / den, r = pos % den;

    if (i >= 128)
        return QS[128];
    return QS[i] + (QS[i + 1] - QS[i]) * r / den;
}

/* The sine of an angle in Q30 rad, 0 to pi, Q30. */
static int64_t qsin_half(int64_t th)
{
    if (th > Q30_HALF_PI)
        th = Q30_PI - th;
    return qsin_frac(th, Q30_HALF_PI);
}

/* The sine of any angle in Q30 rad, Q30. */
static int64_t qsin_rad(int64_t th)
{
    th %= 2 * Q30_PI;
    if (th < 0)
        th += 2 * Q30_PI;
    return th > Q30_PI ? -qsin_half(th - Q30_PI) : qsin_half(th);
}

void hamlet_hinge_sincos(int32_t theta, int32_t *s, int32_t *c)
{
    int64_t th = (int64_t)theta * 16384; /* Q16 to Q30 */

    if (s != NULL)
        *s = q30_to_q16(qsin_rad(th));
    /* cos(th) = sin(pi/2 - th); the odd extension covers th > pi/2. */
    if (c != NULL)
        *c = q30_to_q16(qsin_rad(Q30_HALF_PI - th));
}

void hamlet_hinge_dir(hamlet_heading heading, int32_t *dx, int32_t *dy)
{
    unsigned q = (unsigned)heading / 16384u, a = (unsigned)heading % 16384u;
    int64_t sn = qsin_frac((int64_t)a, 16384);
    int64_t cs = qsin_frac(16384 - (int64_t)a, 16384);
    int64_t x, y;

    switch (q) {
    case 0: x = cs;  y = sn;  break;
    case 1: x = -sn; y = cs;  break;
    case 2: x = -cs; y = -sn; break;
    default: x = sn; y = -cs; break;
    }
    if (dx != NULL)
        *dx = q30_to_q16(x);
    if (dy != NULL)
        *dy = q30_to_q16(y);
}

/* asin of x/2^30, for x up to one half, by its series: the first four
 * terms are good to 1.2e-4 rad there. Q30. */
static int64_t qasin_small(int64_t x)
{
    int64_t x2 = x * x >> 30, x3 = x2 * x >> 30, x5 = x3 * x2 >> 30;
    int64_t x7 = x5 * x2 >> 30;

    return x + x3 / 6 + x5 * 3 / 40 + x7 * 15 / 336;
}

static int fall_ok(uint32_t length_mm, uint32_t stump_mm)
{
    return length_mm >= 500 && length_mm <= 64000 &&
           stump_mm <= length_mm / 2;
}

static int64_t theta_g(uint32_t length_mm, uint32_t stump_mm)
{
    return Q30_HALF_PI +
           qasin_small(((int64_t)stump_mm << 30) / (int64_t)length_mm);
}

int32_t hamlet_hinge_theta_ground(uint32_t length_mm, uint32_t stump_mm)
{
    if (!fall_ok(length_mm, stump_mm))
        return 0;
    return q30_to_q16(theta_g(length_mm, stump_mm));
}

/* Runs the stepper to t_ms or to the landing, whichever is first.
 * Returns theta, Q30; *land is the ms of the landing if it came
 * within t_ms, else 0. */
static int64_t fall_walk(uint32_t length_mm, uint32_t stump_mm,
                         uint16_t tilt, uint32_t t_ms, uint32_t *land)
{
    int64_t k16 = 3LL * HAMLET_HINGE_G_MM_S2 * 65536 / (2 * (int64_t)length_mm);
    int64_t tg = theta_g(length_mm, stump_mm);
    int64_t th, om = 0, prev;
    uint32_t n, nmax = HAMLET_HINGE_MS_MAX / HAMLET_HINGE_DT_MS;

    *land = 0;
    if (tilt < HAMLET_HINGE_TILT_MIN)
        tilt = HAMLET_HINGE_TILT_MIN;
    th = (int64_t)tilt * 16384;
    for (n = 0; n < nmax; n++) {
        uint32_t t0 = n * HAMLET_HINGE_DT_MS, t1 = t0 + HAMLET_HINGE_DT_MS;
        int landed = 0;

        prev = th;
        om += k16 * qsin_rad(th) * HAMLET_HINGE_DT_MS / (1000LL * 65536);
        th += om * HAMLET_HINGE_DT_MS / 1000;
        if (th >= tg || n + 1 == nmax) {
            th = tg;
            landed = 1;
        }
        if (t_ms <= t1) {
            if (landed)
                *land = t1;
            return prev + (th - prev) * (int64_t)(t_ms - t0) /
                              HAMLET_HINGE_DT_MS;
        }
        if (landed) {
            *land = t1;
            return th;
        }
    }
    return tg;
}

uint32_t hamlet_hinge_fall_ms(uint32_t length_mm, uint32_t stump_mm,
                              uint16_t tilt)
{
    uint32_t land;

    if (!fall_ok(length_mm, stump_mm))
        return 0;
    (void)fall_walk(length_mm, stump_mm, tilt, 0xFFFFFFFFu, &land);
    return land;
}

int32_t hamlet_hinge_fall_theta(uint32_t length_mm, uint32_t stump_mm,
                                uint16_t tilt, uint32_t t_ms)
{
    uint32_t land;
    int64_t th;

    if (!fall_ok(length_mm, stump_mm))
        return 0;
    th = fall_walk(length_mm, stump_mm, tilt, t_ms, &land);
    return q30_to_q16(th);
}
