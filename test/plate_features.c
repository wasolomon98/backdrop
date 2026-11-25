/*
 * test/plate_features.c -- H4a: stockpile growth, mining, felling
 * (trunk, stump, roots and a further chop), fishing and planting on
 * a hand-laid board. Compiled by test.sh.
 */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hamlet_plate.h"
#include "hamlet_plate_in.h"
#include "vendor/athanor/chunk.h"

static int fails;

static void bad(const char *what)
{
    fprintf(stderr, "plate-features: fail: %s\n", what);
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

static void t_skills_on_founder(void)
{
    hamlet_plate p;
    int id;

    if (open_board(&p, 8, 6) != 0)
        return;
    id = hamlet_board_creature(&p, 1, 1);
    if (id < 1) {
        bad("founder");
        hamlet_plate_close(&p);
        return;
    }
    if (p.creature[id - 1].skills.adaptable_unspent != 1 ||
        hamlet_skills_bonus(&p.creature[id - 1].skills,
                            HAMLET_SKILL_CHOPPING) != 0)
        bad("founder starts Human/Adaptable, ranks +0");
    hamlet_plate_close(&p);
}

static void t_build(void)
{
    hamlet_plate p;
    int i;

    if (open_board(&p, 10, 6) != 0)
        return;
    if (hamlet_board_stock(&p, 2, 2, 2, 1) != 0) {
        bad("stock");
        hamlet_plate_close(&p);
        return;
    }
    /* Fill both tiles so a log will not fit, then grow east. */
    if (hamlet_tab_form_id("log") < 0) {
        bad("log form");
        hamlet_plate_close(&p);
        return;
    }
    /* A board with no lying goods and no nodes is not "blocked". */
    if (hamlet_plate_stock_can_grow(&p) != 1) {
        bad("can grow onto clear east tiles");
        hamlet_plate_close(&p);
        return;
    }
    if (hamlet_plate_stock_grow(&p) != 0 || p.stock_east != 3)
        bad("grow east");
    if (hamlet_pl_nstock(&p) != 3)
        bad("nstock after grow");
    for (i = 0; i < 3; i++) {
        if (hamlet_pl_stock_col(&p, i) < 0)
            bad("stock col");
    }
    /* Growing again should still be possible while land is clear. */
    if (hamlet_plate_stock_grow(&p) != 0 || p.stock_east != 4)
        bad("grow again");
    /* A log on the next east tile does not block the growth; it
     * becomes the settlement's when the tile joins. */
    if (hamlet_board_thing(&p, p.stock_x + p.stock_east, p.stock_y,
                           "log", 1) < 0)
        bad("log on growth tile");
    if (hamlet_plate_stock_can_grow(&p) != 1)
        bad("can grow over a lying log");
    {
        int gx = p.stock_x + p.stock_east, gy = p.stock_y, i, owned = 0;

        if (hamlet_plate_stock_grow(&p) != 0 || p.stock_east != 5)
            bad("grow over a log");
        for (i = 0; i < p.nthing; i++) {
            if (p.thing[i].id != 0 && p.thing[i].owner != 0 &&
                p.thing[i].x == gx && p.thing[i].y == gy)
                owned = 1;
        }
        if (!owned)
            bad("the log on the new tile was not claimed");
    }
    hamlet_plate_close(&p);
}

static void t_mine(void)
{
    hamlet_plate p;
    int x, y, z, stone, form;
    const hamlet_fill *f;
    unsigned before, after;
    int found = 0;

    if (open_board(&p, 8, 6) != 0)
        return;
    stone = hamlet_defs_material_id("stone");
    form = hamlet_tab_form_id("stone");
    if (stone < 0 || form < 0) {
        bad("stone ids");
        hamlet_plate_close(&p);
        return;
    }
    /* Find a column that already has stone in its fill (the land rule). */
    for (y = 0; y < 6 && !found; y++) {
        for (x = 0; x < 8 && !found; x++) {
            z = hamlet_plate_stone_z(&p, x, y);
            if (z != INT_MIN) {
                found = 1;
                break;
            }
        }
    }
    if (!found) {
        bad("board has no stone");
        hamlet_plate_close(&p);
        return;
    }
    /* Prefer a surface dest: the mined column's stand tile. */
    /* After mining, a stone item lies there and settle has run. */
    f = hamlet_plate_fill(&p, x, y, z);
    before = f != NULL ? hamlet_fill_count(f, (uint16_t)stone) : 0;
    /* dest_col: use x,y */
    {
        /* compute dest as the column of (x,y) via a fake grow? use mine_at
         * dest - we need the column index. board starts at (0,0). */
        int col_guess = y * 8 + x;

        if (hamlet_plate_mine_at(&p, x, y, col_guess) != 0)
            bad("mine_at");
        f = hamlet_plate_fill(&p, x, y, z);
        after = f != NULL ? hamlet_fill_count(f, (uint16_t)stone) : 0;
        if (after != before - 1)
            bad("stone unit removed");
        if (hamlet_pl_lying(&p, col_guess, form, stone, 0) == NULL)
            bad("stone item stack");
    }
    hamlet_plate_close(&p);
}

static void t_mine_mixed(void)
{
    hamlet_plate p;
    int dirt, stone, fd, fs, col, z = 0;
    const hamlet_fill *f;
    unsigned ds, st;

    if (open_board(&p, 8, 6) != 0)
        return;
    dirt = hamlet_defs_material_id("dirt");
    stone = hamlet_defs_material_id("stone");
    fd = hamlet_tab_form_id("dirt");
    fs = hamlet_tab_form_id("stone");
    if (dirt < 0 || stone < 0 || fd < 0 || fs < 0) {
        bad("mixed ids");
        hamlet_plate_close(&p);
        return;
    }
    /* A gravel tile: 32 dirt and 32 stone, no new block type. */
    f = hamlet_plate_fill(&p, 2, 2, 0);
    if (f != NULL && f->used > 0) {
        uint16_t m = f->slot[0].mat;
        unsigned n = f->used;

        if (hamlet_plate_fill_sub(&p, 2, 2, 0, m, n) != 0)
            bad("clear for gravel");
    }
    if (hamlet_plate_fill_add(&p, 2, 2, 0, (uint16_t)dirt, 32) != 0 ||
        hamlet_plate_fill_add(&p, 2, 2, 0, (uint16_t)stone, 32) != 0)
        bad("lay gravel");
    col = 2 + 2 * 8;
    if (hamlet_plate_mine_at(&p, 2, 2, col) != 0)
        bad("mine mixed");
    f = hamlet_plate_fill(&p, 2, 2, z);
    ds = f != NULL ? hamlet_fill_count(f, (uint16_t)dirt) : 0;
    st = f != NULL ? hamlet_fill_count(f, (uint16_t)stone) : 0;
    if (ds != 31 || st != 31)
        bad("mixed counts after one stroke");
    if (hamlet_pl_lying(&p, col, fd, dirt, 0) == NULL)
        bad("dirt item from mixed tile");
    if (hamlet_pl_lying(&p, col, fs, stone, 0) == NULL)
        bad("stone item from mixed tile");
    hamlet_plate_close(&p);
}

static void t_fell(void)
{
    hamlet_plate p;
    int logs, form, who, n, i, lying = 0, kind;
    const hamlet_form *f;
    long long amt;

    if (open_board(&p, 10, 8) != 0)
        return;
    form = hamlet_tab_form_id("log");
    f = hamlet_tab_form(form);
    if (f == NULL || hamlet_board_node(&p, 4, 4, "tree", 0) != 0) {
        /* 0 ml not allowed; use full amount */
    }
    hamlet_plate_close(&p);
    if (open_board(&p, 10, 8) != 0)
        return;
    if (hamlet_board_node(&p, 4, 4, "tree", -1) != 0) {
        /* -1 not allowed; look up amount */
    }
    /* Close and reopen cleanly with full amount. */
    hamlet_plate_close(&p);
    if (open_board(&p, 10, 8) != 0)
        return;
    f = hamlet_tab_form(hamlet_tab_form_id("log"));
    if (f == NULL) {
        bad("log form");
        return;
    }
    {
        const hamlet_node_kind *k = hamlet_tab_node(hamlet_tab_node_id("tree"));

        if (k == NULL || hamlet_board_node(&p, 4, 4, "tree", k->amount) != 0) {
            bad("tree node");
            hamlet_plate_close(&p);
            return;
        }
        logs = (int)(k->amount / f->ml);
    }
    who = hamlet_board_creature(&p, 3, 4);
    if (who < 1) {
        bad("chopper");
        hamlet_plate_close(&p);
        return;
    }
    if (hamlet_plate_fell_at(&p, 4, 4, who, 0, 0) != 0)
        bad("fell_at");
    amt = hamlet_pl_node_amount(&p, /* col of 4,4 = 4+4*10 */ 44, &kind);
    /* if API returns -1 when spent, good */
    (void)amt;
    {
        int trunk = hamlet_tab_form_id("trunk");
        int stump = hamlet_tab_form_id("stump");
        int logf = hamlet_tab_form_id("log");
        int ntrunk = 0, nstump = 0, nlog = 0;
        long long trunk_ml, stump_ml, roots_ml, body;
        const hamlet_form *trf, *stf;

        pl_tree_split(hamlet_tab_node(hamlet_tab_node_id("tree"))->amount,
                      f->ml, (long)HAMLET_ML_PER_PART,
                      &trunk_ml, &stump_ml, &roots_ml);
        trf = hamlet_tab_form(trunk);
        stf = hamlet_tab_form(stump);
        for (i = 0; i < p.nthing; i++) {
            if (p.thing[i].id == 0 || p.thing[i].holder != 0)
                continue;
            if (p.thing[i].form == trunk)
                ntrunk += (int)p.thing[i].count;
            else if (p.thing[i].form == stump)
                nstump += (int)p.thing[i].count;
            else if (p.thing[i].form == logf)
                nlog += (int)p.thing[i].count;
        }
        if (trf == NULL || stf == NULL ||
            ntrunk != (int)(trunk_ml / trf->ml) ||
            nstump != (int)(stump_ml / stf->ml) || nlog != 0)
            bad("fell did not leave the split trunk and stump");
        body = (long long)ntrunk * trf->ml + (long long)nstump * stf->ml;
        if (body + roots_ml !=
            hamlet_tab_node(hamlet_tab_node_id("tree"))->amount)
            bad("trunk, stump and roots do not conserve the tree");
        /* Chop every unit into logs. */
        for (i = 0; i < p.nthing; ) {
            hamlet_thing *th = &p.thing[i];
            int id;

            if (th->id == 0 || (th->form != trunk && th->form != stump)) {
                i++;
                continue;
            }
            id = th->id;
            if (hamlet_plate_chop_at(&p, id, who) != 0) {
                bad("chop_at");
                break;
            }
            i = 0;
        }
        n = 0;
        for (i = 0; i < p.nthing; i++) {
            if (p.thing[i].id != 0 && p.thing[i].form == logf)
                n += (int)p.thing[i].count;
        }
        if (n != ntrunk + nstump)
            bad("chop did not yield a log per trunk and stump unit");
        (void)logs;
        (void)lying;
        (void)form;
    }
    hamlet_plate_close(&p);
}

static void t_fish(void)
{
    hamlet_plate p;
    int x, y, col, found = 0, form;

    if (open_board(&p, 16, 16) != 0)
        return;
    form = hamlet_tab_form_id("fish");
    if (form < 0) {
        bad("fish form");
        hamlet_plate_close(&p);
        return;
    }
    if (!hamlet_tab_form_has_tag(form, HAMLET_TAG_MEAT) ||
        !hamlet_tab_form_has_tag(form, HAMLET_TAG_FOOD) ||
        !hamlet_tab_form_has_tag(form, HAMLET_TAG_RAW) ||
        hamlet_tab_form(form)->nutrition <= 0 ||
        hamlet_tab_occupancy(hamlet_tab_form_id("stone")) != 2)
        bad("fish tags, nutrition or stone occupancy");
    /* A flat board is all dry; no shore. Plant a failure check, then
     * skip if the board has no water. */
    for (y = 0; y < 16 && !found; y++) {
        for (x = 0; x < 16 && !found; x++) {
            if (hamlet_plate_is_shore(&p, x, y)) {
                found = 1;
                break;
            }
        }
    }
    if (!found) {
        /* Expected on a flat dry board: fishing refuses. */
        if (hamlet_plate_fish_at(&p, 0) != -1)
            bad("fish on a dry board should fail");
        hamlet_plate_close(&p);
        return;
    }
    col = y * 16 + x;
    if (hamlet_plate_fish_at(&p, col) != 0)
        bad("fish_at shore");
    if (hamlet_pl_lying(&p, col, form,
                        hamlet_tab_form(form)->material, 0) == NULL)
        bad("fish item");
    if (!hamlet_tab_form_has_tag(form, HAMLET_TAG_MEAT | HAMLET_TAG_FOOD |
                                       HAMLET_TAG_RAW))
        bad("fish tags");
    hamlet_plate_close(&p);
}

static void t_plant(void)
{
    hamlet_plate p;
    int kind, col, x = 3, y = 3;

    if (open_board(&p, 8, 6) != 0)
        return;
    if (hamlet_plate_plant_at(&p, x, y) != 0)
        bad("plant_at");
    col = y * 8 + x;
    kind = -1;
    if (p.site[col] < 0)
        bad("planted site");
    if (hamlet_tab_node(p.site[col]) == NULL ||
        strcmp(hamlet_tab_node(p.site[col])->name, "bush") != 0)
        bad("planted a bush");
    /* A second plant on the same tile must fail. */
    if (hamlet_plate_plant_at(&p, x, y) != -1)
        bad("plant twice");
    (void)kind;
    hamlet_plate_close(&p);
}

static void t_determinism(void)
{
    hamlet_plate a, b;
    const hamlet_node_kind *k = hamlet_tab_node(hamlet_tab_node_id("tree"));
    int who_a, who_b, i, na = 0, nb = 0;

    if (k == NULL) {
        bad("tree kind");
        return;
    }
    if (open_board(&a, 10, 8) != 0)
        return;
    if (open_board(&b, 10, 8) != 0) {
        hamlet_plate_close(&a);
        return;
    }
    if (hamlet_board_node(&a, 4, 4, "tree", k->amount) != 0 ||
        hamlet_board_node(&b, 4, 4, "tree", k->amount) != 0) {
        bad("twin trees");
        hamlet_plate_close(&a);
        hamlet_plate_close(&b);
        return;
    }
    who_a = hamlet_board_creature(&a, 3, 4);
    who_b = hamlet_board_creature(&b, 3, 4);
    if (hamlet_plate_fell_at(&a, 4, 4, who_a, 12, 2) != 0 ||
        hamlet_plate_fell_at(&b, 4, 4, who_b, 12, 2) != 0)
        bad("twin fell");
    for (i = 0; i < a.nthing; i++)
        if (a.thing[i].id)
            na += (int)a.thing[i].count;
    for (i = 0; i < b.nthing; i++)
        if (b.thing[i].id)
            nb += (int)b.thing[i].count;
    if (na != nb)
        bad("fell is not deterministic");
    if (na > 0) {
        if (a.thing[0].x != b.thing[0].x || a.thing[0].y != b.thing[0].y)
            bad("landed trunk or stump place differs");
    }
    hamlet_plate_close(&a);
    hamlet_plate_close(&b);
}

static void t_tick_fell(void)
{
    hamlet_plate p;
    const hamlet_node_kind *k;
    const hamlet_form *f;
    int who, kind = 0, ticks, logs = 0, i;
    long long amt;

    if (open_board(&p, 10, 8) != 0)
        return;
    k = hamlet_tab_node(hamlet_tab_node_id("tree"));
    f = hamlet_tab_form(hamlet_tab_form_id("log"));
    if (k == NULL || f == NULL) {
        bad("tick-fell tables");
        hamlet_plate_close(&p);
        return;
    }
    if (hamlet_board_stock(&p, 0, 0, 4, 1) != 0 ||
        hamlet_board_node(&p, 4, 4, "tree", k->amount) != 0) {
        bad("tick-fell setup");
        hamlet_plate_close(&p);
        return;
    }
    who = hamlet_board_creature(&p, 3, 4);
    if (who < 1) {
        bad("tick-fell creature");
        hamlet_plate_close(&p);
        return;
    }
    /* A fell now lays a trunk and a stump; logs come from later
     * chop jobs, so keep ticking after the tree is spent. */
    for (ticks = 0; ticks < 4000; ticks++) {
        if (hamlet_plate_tick(&p) != 0) {
            bad("tick-fell tick");
            break;
        }
        amt = hamlet_pl_node_amount(&p, 4 + 4 * 10, &kind);
        logs = 0;
        for (i = 0; i < p.nthing; i++) {
            if (p.thing[i].id != 0 &&
                p.thing[i].form == hamlet_tab_form_id("log"))
                logs += (int)p.thing[i].count;
        }
        if ((amt < 0 || kind < 0) && logs >= 1)
            break;
    }
    if (logs < 1)
        bad("tick-fell produced no logs");
    (void)amt;
    hamlet_plate_close(&p);
}

int main(void)
{
    t_tick_fell();

    t_skills_on_founder();
    t_build();
    t_mine();
    t_mine_mixed();
    t_fell();
    t_fish();
    t_plant();
    t_determinism();
    return fails ? 1 : 0;
}
