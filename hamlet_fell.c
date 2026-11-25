/*
 * hamlet_fell.c -- lean at growth, and the fall heading.
 * Provides the functions in hamlet_fell.h. ISO C99, integer math
 * only; no libm. Rolls go through hamlet_roll / hamlet_roll_at.
 */

/* Local Headers */
#include "hamlet_fell.h"
#include "hamlet_roll.h"

/* Standard Headers */
#include <stdint.h>

enum {
    HAMLET_ROLL_WHY_LEAN = 0x4c45414e /* 'LEAN' */
};

/* atan(2^-i) as 1/65536 of a turn, i = 0..15. */
static const uint16_t k_atan[16] = {
    8192, 4836, 2555, 1297,
     651,  326,  163,   81,
      41,   20,   10,    5,
       3,    1,    1,    0
};

static int64_t asr64(int64_t v, int s)
{
    uint64_t u;

    if (s <= 0)
        return v;
    u = (uint64_t)v;
    if (v < 0)
        return (int64_t)((u >> s) | (~0ULL << (64 - s)));
    return (int64_t)(u >> s);
}

/* 0 = +x (east), a quarter turn is +y (north). */
static hamlet_heading heading_atan2(int32_t dx, int32_t dy)
{
    int64_t x, y, nx, ny;
    int32_t ang;
    int i;

    if (dx == 0 && dy == 0)
        return 0;
    if (dy == 0)
        return dx > 0 ? 0 : (hamlet_heading)32768;
    if (dx == 0)
        return dy > 0 ? (hamlet_heading)16384 : (hamlet_heading)49152;
    /* Scale so right-shifts in the CORDIC keep precision; multiply
     * instead of left-shifting negative signed values (C99 UB). */
    x = (int64_t)dx * 4294967296LL;
    y = (int64_t)dy * 4294967296LL;
    ang = 0;
    if (x < 0) {
        x = -x;
        y = -y;
        ang = 32768;
    }
    for (i = 0; i < 16; i++) {
        if (y >= 0) {
            nx = x + asr64(y, i);
            ny = y - asr64(x, i);
            ang += (int32_t)k_atan[i];
        } else {
            nx = x - asr64(y, i);
            ny = y + asr64(x, i);
            ang -= (int32_t)k_atan[i];
        }
        x = nx;
        y = ny;
    }
    return (hamlet_heading)(uint16_t)ang;
}

hamlet_lean hamlet_tree_lean(uint32_t seed, int32_t x, int32_t y, int32_t z)
{
    hamlet_lean lean;

    lean.heading = (hamlet_heading)hamlet_roll_at(
        seed, 0, x, y, z, (uint32_t)HAMLET_ROLL_WHY_LEAN, "lean", 65536u);
    lean.magnitude = (uint16_t)hamlet_roll_at(
        seed, 0, x, y, z, (uint32_t)HAMLET_ROLL_WHY_LEAN, "lean-mag", 65536u);
    return lean;
}

hamlet_heading hamlet_heading_away(int32_t tree_x, int32_t tree_y,
                                   int32_t chopper_x, int32_t chopper_y)
{
    return heading_atan2(tree_x - chopper_x, tree_y - chopper_y);
}

hamlet_heading hamlet_fell_heading(hamlet_heading planned,
                                   hamlet_lean lean,
                                   uint32_t seed, int64_t tick,
                                   uint32_t who, uint32_t why,
                                   int chopping_bonus,
                                   uint16_t base_spread)
{
    int32_t delta, bias, roll;
    uint32_t spread, u;

    /* Signed smallest angle from planned to the lean heading. */
    delta = (int32_t)((int16_t)(lean.heading - planned));
    if (lean.magnitude == 0)
        bias = 0;
    else
        bias = (delta * (int32_t)lean.magnitude) / 65535;

    if (chopping_bonus < 0)
        chopping_bonus = 0;
    spread = ((uint32_t)base_spread * 8u) /
             (8u + (uint32_t)chopping_bonus);
    roll = 0;
    if (spread > 0) {
        u = hamlet_roll(seed, tick, who, why, 2u * spread + 1u);
        roll = (int32_t)u - (int32_t)spread;
    }
    return (hamlet_heading)(uint16_t)((int32_t)planned + bias + roll);
}
