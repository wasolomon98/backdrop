/*
 * test/lucky.c -- INTERIM Lucky ranks and the classed-roll hook.
 * Compiled by test.sh. Integer math only. The feat is not granted
 * to anyone here; this only checks the dice.
 */
#include <stdio.h>
#include <string.h>

#include "hamlet_roll.h"

static int fails;

static void bad(const char *what)
{
    fprintf(stderr, "lucky: fail: %s\n", what);
    fails++;
}

static void t_ranks(void)
{
    static const int want[5] = { 5, 10, 15, 20, 25 };
    int i;

    for (i = 1; i <= 5; i++) {
        if (hamlet_lucky_percent(i) != want[i - 1])
            bad("Lucky I-V percents");
    }
    if (hamlet_lucky_percent(0) != -1 || hamlet_lucky_percent(6) != -1)
        bad("Lucky rank out of range");
}

/* L of 0, or no classes, is hamlet_roll itself. */
static void t_identity(void)
{
    unsigned char cls[7];
    unsigned seed, n, why;
    int64_t tick;
    uint32_t who;

    memset(cls, HAMLET_ROLL_POS, sizeof cls);
    cls[3] = HAMLET_ROLL_NEG;
    for (seed = 1; seed < 40; seed++) {
        tick = (int64_t)seed * 17;
        who = seed * 3u + 1u;
        why = (uint32_t)HAMLET_WHY_TEST;
        for (n = 1; n <= 7; n++) {
            uint32_t plain = hamlet_roll(seed, tick, who, why, n);
            uint32_t z = hamlet_roll_classed(seed, tick, who, why, n,
                                             cls, 0);
            uint32_t none = hamlet_roll_classed(seed, tick, who, why, n,
                                                NULL, 25);

            if (z != plain || none != plain)
                bad("L=0 or no classes must match hamlet_roll");
        }
    }
    if (hamlet_roll_classed(1, 0, 1, HAMLET_WHY_TEST, 0, cls, 25) != 0)
        bad("n=0");
}

/* Solomon's illustration, as equal slots: 1 positive of 100 (1%),
 * 40 negative (40%), 59 neutral. At Lucky V, L=25, the unnormalized
 * weights are 1*125, 40*75 and 59*100, total 9025, so the first
 * slot has 125 of 9025 after renormalization. */
static void t_weights(void)
{
    unsigned char cls[100];
    unsigned i;
    uint32_t w_pos, w_neg, w_neu, total, hit, seed;
    const unsigned L = 25;

    memset(cls, HAMLET_ROLL_NEUTRAL, sizeof cls);
    cls[0] = HAMLET_ROLL_POS;
    for (i = 1; i <= 40; i++)
        cls[i] = HAMLET_ROLL_NEG;
    w_pos = 100 + L;
    w_neg = (100 - L) * 40;
    w_neu = 100 * 59;
    total = w_pos + w_neg + w_neu;
    if (w_pos != 125 || w_neg != 3000 || w_neu != 5900 || total != 9025)
        bad("Lucky V weights on a 1/40/59 split");

    /* The hook is deterministic, and a pick in [0, 125) is slot 0. */
    hit = 0;
    for (seed = 1; seed <= 9025; seed++) {
        uint32_t r = hamlet_roll_classed(seed, 0, 1, HAMLET_WHY_TEST,
                                         100, cls, L);
        uint32_t raw = hamlet_roll(seed, 0, 1, HAMLET_WHY_TEST, total);

        if (r > 99)
            bad("classed roll out of range");
        if (raw < w_pos) {
            if (r != 0)
                bad("weight walk missed the positive slot");
            hit++;
        } else if (raw < w_pos + w_neg) {
            if (r < 1 || r > 40)
                bad("weight walk missed a negative slot");
        } else {
            if (r < 41)
                bad("weight walk missed a neutral slot");
        }
    }
    if (hit == 0)
        bad("no positive slot in 9025 named draws");
}

/* A later draw with the same name is the same number. */
static void t_stable(void)
{
    unsigned char cls[5];
    uint32_t a, b;

    cls[0] = HAMLET_ROLL_POS;
    cls[1] = HAMLET_ROLL_POS;
    cls[2] = HAMLET_ROLL_NEUTRAL;
    cls[3] = HAMLET_ROLL_NEG;
    cls[4] = HAMLET_ROLL_NEG;
    a = hamlet_roll_classed(9, 4, 2, HAMLET_WHY_TEST, 5, cls, 15);
    b = hamlet_roll_classed(9, 4, 2, HAMLET_WHY_TEST, 5, cls, 15);
    if (a != b || a > 4)
        bad("classed roll is not deterministic");
}

int main(void)
{
    t_ranks();
    t_identity();
    t_weights();
    t_stable();
    return fails == 0 ? 0 : 1;
}
