/*
 * test/defs_load.c -- the lexicon tables load and resolve to ids.
 * Compiled by test.sh; not part of the hamlet binary.
 */
#include <stdio.h>
#include <string.h>

#include "hamlet_defs.h"

int main(void)
{
    int folk, leftover, blank, hide, tender, flesh, wall, grass, deep;
    const hamlet_kind *k;
    const hamlet_tile *t;
    const hamlet_category *c;

    if (hamlet_defs_load(0) != 0) {
        fprintf(stderr, "defs_load: failed to load defs\n");
        return 1;
    }
    blank = hamlet_defs_kind_id("tabula_rasa");
    folk = hamlet_defs_kind_id("folk");
    leftover = hamlet_defs_kind_id("leftover");
    if (blank < 0 || folk < 0 || leftover < 0)
        return 2;
    if (hamlet_defs_kind_id("stray") >= 0)
        return 3;
    k = hamlet_defs_kind(blank);
    if (k == NULL || k->glyph != '?' || k->flags != 0 ||
        k->attr[HAMLET_ATTR_STR] != 10)
        return 4;
    k = hamlet_defs_kind(folk);
    if (k == NULL || k->glyph != '@')
        return 5;
    if ((k->flags & HAMLET_TRAIT_LIVING) == 0 ||
        (k->flags & HAMLET_TRAIT_SAPIENT) == 0)
        return 6;
    k = hamlet_defs_kind(leftover);
    if (k == NULL || k->glyph != '%')
        return 7;
    if ((k->flags & HAMLET_TRAIT_INCOMPLETE) == 0)
        return 8;
    if (k->flags & HAMLET_TRAIT_LIVING)
        return 9;
    flesh = hamlet_defs_material_id("flesh");
    hide = hamlet_defs_feat_id("hide");
    tender = hamlet_defs_calling_id("tender");
    if (flesh < 0 || hide < 0 || tender < 0)
        return 10;
    if (hamlet_trait_bit("living") != HAMLET_TRAIT_LIVING)
        return 11;
    if (hamlet_trait_bit("awake") != HAMLET_TRAIT_AWAKE)
        return 12;

    /* Tiles, including glyph # which is a value, not a comment. */
    wall = hamlet_defs_tile_id("wall");
    grass = hamlet_defs_tile_id("grass");
    deep = hamlet_defs_tile_id("water_deep");
    t = hamlet_defs_tile(wall);
    if (t == NULL || t->glyph != '#' || t->walkable != 0)
        return 13;
    t = hamlet_defs_tile(grass);
    if (t == NULL || t->glyph != ',' || t->walkable != 1)
        return 14;
    t = hamlet_defs_tile(deep);
    if (t == NULL || t->glyph != '=' || t->walkable != 0)
        return 15;
    t = hamlet_defs_tile_by_glyph('~');
    if (t == NULL || strcmp(t->name, "water_shallow") != 0 || t->walkable != 1)
        return 16;
    t = hamlet_defs_tile_by_glyph('*');
    if (t == NULL || strcmp(t->name, "tree") != 0 || t->walkable != 0)
        return 17;
    if (hamlet_defs_tile_by_glyph('#') != hamlet_defs_tile(wall))
        return 18;

    c = hamlet_defs_category(hamlet_defs_category_id("stray"));
    if (c == NULL || c->glyph != 's')
        return 19;
    if (hamlet_defs_category_id("grown") >= 0)
        return 20;
    c = hamlet_defs_category(hamlet_defs_category_id("humanoid"));
    if (c == NULL || c->glyph != '@')
        return 20;

    /* flags.txt loads after kinds; living adds hunger, rest, eat, sleep. */
    if (hamlet_defs_flag_id("living") < 0)
        return 21;
    {
        unsigned actions = 0;
        int present[HAMLET_NNEED], rate[HAMLET_NNEED];
        int i;
        for (i = 0; i < HAMLET_NNEED; i++) {
            present[i] = 0;
            rate[i] = 0;
        }
        hamlet_defs_apply_flag_adds(HAMLET_TRAIT_LIVING, present, rate,
                                    &actions);
        if (!present[HAMLET_NEED_HUNGER] || !present[HAMLET_NEED_REST])
            return 22;
        if (rate[HAMLET_NEED_HUNGER] != 1 || rate[HAMLET_NEED_REST] != 1)
            return 23;
        if ((actions & HAMLET_ACT_EAT) == 0 ||
            (actions & HAMLET_ACT_SLEEP) == 0)
            return 24;
        /* Missing-only: already-present bits stay, nothing is removed. */
        actions = HAMLET_ACT_EAT | HAMLET_ACT_FIGHT;
        present[HAMLET_NEED_HUNGER] = 1;
        rate[HAMLET_NEED_HUNGER] = 9;
        hamlet_defs_apply_flag_adds(HAMLET_TRAIT_LIVING, present, rate,
                                    &actions);
        if (rate[HAMLET_NEED_HUNGER] != 9)
            return 25;
        if ((actions & HAMLET_ACT_FIGHT) == 0)
            return 26;
    }
    /* Leftover kind has no living, and its actions replace as a whole
     * (eat and sleep are dropped). Folk keeps inherited attr 10 and
     * gains eat/sleep from its own actions list. */
    k = hamlet_defs_kind(leftover);
    if (k == NULL || (k->actions & HAMLET_ACT_EAT) ||
        (k->actions & HAMLET_ACT_SLEEP) ||
        (k->actions & HAMLET_ACT_FLEE) == 0)
        return 27;
    if (k->need[HAMLET_NEED_HUNGER].present)
        return 28;
    if (!k->need[HAMLET_NEED_SAFETY].present)
        return 29;
    if (k->attr[HAMLET_ATTR_STR] != 8 || k->attr[HAMLET_ATTR_AGI] != 8)
        return 30;
    k = hamlet_defs_kind(folk);
    if (k == NULL || k->attr[HAMLET_ATTR_STR] != 10)
        return 31;
    if ((k->actions & HAMLET_ACT_EAT) == 0 ||
        (k->actions & HAMLET_ACT_TALK) == 0)
        return 32;

    /* Materials carry a plant flag; forage uses plant 1. */
    if (hamlet_defs_material_plant(hamlet_defs_material_id("fiber")) != 1)
        return 33;
    if (hamlet_defs_material_plant(hamlet_defs_material_id("stone")) != 0)
        return 34;
    if (hamlet_defs_material_plant(hamlet_defs_material_id("wood")) != 1)
        return 35;
    return 0;
}
