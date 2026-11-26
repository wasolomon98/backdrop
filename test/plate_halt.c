/*
 * test/plate_halt.c -- the plate's end state for a demo reset: the
 * stockpile is full and cannot grow, and every creature is idle with
 * nothing to do. Compiled by test.sh. The tick itself is unchanged;
 * this only reads the plate and reopens a seed.
 */
#include <stdio.h>
#include <string.h>

#include "hamlet_plate.h"

static int fails;

static void bad(const char *what)
{
    fprintf(stderr, "plate-halt: fail: %s\n", what);
    fails++;
}

static int open_board(hamlet_plate *p, int w, int h)
{
    int why = 0;

    memset(p, 0, sizeof *p);
    if (hamlet_plate_board(p, 1, "e1", w, h, &why) != 0) {
        bad("board");
        return -1;
    }
    return 0;
}

static int fill_stock_tile(hamlet_plate *p, int x, int y)
{
    /* Sixteen logs are 64 occupancy units, a full cell. */
    return hamlet_board_thing(p, x, y, "log", 16) < 0 ? -1 : 0;
}

/* A 3x1 board: two full stock tiles against the east edge, one
 * creature on the west tile. The stockpile cannot grow, nothing
 * remains to plant or haul, and after a few ticks the body is idle. */
static void t_full_and_idle(void)
{
    hamlet_plate p;
    long long i;
    int id;

    if (open_board(&p, 3, 1) != 0)
        return;
    if (hamlet_board_stock(&p, 1, 0, 2, 1) != 0) {
        bad("stock");
        hamlet_plate_close(&p);
        return;
    }
    if (hamlet_plate_stock_can_grow(&p))
        bad("stock at the east edge can still grow");
    if (fill_stock_tile(&p, 1, 0) != 0 || fill_stock_tile(&p, 2, 0) != 0) {
        bad("fill stock");
        hamlet_plate_close(&p);
        return;
    }
    if (hamlet_plate_stock_free(&p, 1, 0) != 0 ||
        hamlet_plate_stock_free(&p, 2, 0) != 0)
        bad("stock not full");
    id = hamlet_board_creature(&p, 0, 0);
    if (id < 1) {
        bad("creature");
        hamlet_plate_close(&p);
        return;
    }
    if (hamlet_plate_halted(&p))
        bad("halted before the body has said it is idle");
    for (i = 0; i < 32 && !hamlet_plate_halted(&p); i++) {
        if (hamlet_plate_tick(&p) != 0) {
            bad("tick");
            break;
        }
    }
    if (!hamlet_plate_halted(&p))
        bad("full stock and no work did not halt");
    else if (p.creature[id - 1].idle != 1 ||
             p.creature[id - 1].job != HAMLET_JOB_NONE)
        bad("halted but the body still has a job");
    hamlet_plate_close(&p);
}

/* A full-width stockpile that cannot grow, but still has room, and
 * no work left: the body goes idle, yet the plate is not halted,
 * because the stockpile is not full. */
static void t_idle_not_full(void)
{
    hamlet_plate p;
    long long i;
    int id, saw_idle = 0;

    if (open_board(&p, 3, 1) != 0)
        return;
    if (hamlet_board_stock(&p, 1, 0, 2, 1) != 0) {
        bad("stock");
        hamlet_plate_close(&p);
        return;
    }
    if (hamlet_plate_stock_can_grow(&p))
        bad("stock at the east edge can still grow");
    /* Eight logs are 32 of 64 occupancy units. */
    if (hamlet_board_thing(&p, 1, 0, "log", 8) < 0 ||
        hamlet_board_thing(&p, 2, 0, "log", 8) < 0) {
        bad("part-fill stock");
        hamlet_plate_close(&p);
        return;
    }
    id = hamlet_board_creature(&p, 0, 0);
    if (id < 1) {
        bad("creature");
        hamlet_plate_close(&p);
        return;
    }
    for (i = 0; i < 32; i++) {
        if (hamlet_plate_tick(&p) != 0) {
            bad("tick");
            break;
        }
        if (p.creature[id - 1].idle &&
            p.creature[id - 1].job == HAMLET_JOB_NONE)
            saw_idle = 1;
        if (hamlet_plate_halted(&p))
            bad("halted with room still in the stockpile");
    }
    if (!saw_idle)
        bad("never idle with a stockpile that still has room");
    if (hamlet_plate_halted(&p))
        bad("a stockpile with room reported halted");
    hamlet_plate_close(&p);
}

/* A busy seed is not halted; reopening the same seed is the same
 * plate as a fresh open, and a run that is not reset stays
 * byte-identical to one nobody watched. */
static void t_seed_and_reset(void)
{
    hamlet_plate a, b, c;
    char ha[65], hb[65], hc[65];
    int why = 0;
    long long i;

    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    memset(&c, 0, sizeof c);
    if (hamlet_plate_open(&a, 1, NULL, &why) != 0 ||
        hamlet_plate_open(&b, 1, NULL, &why) != 0) {
        bad("open seed 1");
        hamlet_plate_close(&a);
        hamlet_plate_close(&b);
        return;
    }
    if (hamlet_plate_halted(&a))
        bad("a fresh seed is halted");
    for (i = 0; i < 5760; i++) {
        if (hamlet_plate_tick(&a) != 0 || hamlet_plate_tick(&b) != 0) {
            bad("seed tick");
            break;
        }
        if (hamlet_plate_halted(&a))
            bad("seed 1 halted in a day");
    }
    hamlet_plate_hash(&a, ha);
    hamlet_plate_hash(&b, hb);
    if (strcmp(ha, hb) != 0)
        bad("two silent day-long runs differ");
    hamlet_plate_close(&a);
    memset(&a, 0, sizeof a);
    if (hamlet_plate_open(&c, 1, NULL, &why) != 0 ||
        hamlet_plate_open(&a, 1, NULL, &why) != 0)
        bad("reopen");
    else {
        hamlet_plate_hash(&c, hc);
        hamlet_plate_hash(&a, ha);
        if (strcmp(ha, hc) != 0)
            bad("reopening a seed is not a fresh plate");
    }
    hamlet_plate_close(&a);
    hamlet_plate_close(&b);
    hamlet_plate_close(&c);
}

int main(void)
{
    t_full_and_idle();
    t_idle_not_full();
    t_seed_and_reset();
    return fails ? 1 : 0;
}
