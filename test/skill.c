/*
 * test/skill.c -- ranks, bonuses, Adaptable, work speed, and job grants.
 * Compiled by test.sh. Integer math only.
 */
#include <stdio.h>
#include <string.h>

#include "hamlet_skill.h"

static int fails;

static void bad(const char *what)
{
    fprintf(stderr, "skill: fail: %s\n", what);
    fails++;
}

static void t_bonus(void)
{
    static const int want[5] = { 0, 2, 4, 6, 8 };
    int i;

    for (i = 0; i < 5; i++) {
        if (hamlet_skill_bonus(i) != want[i])
            bad("bonus ladder");
    }
    if (hamlet_skill_bonus(-1) != -1 || hamlet_skill_bonus(5) != -1)
        bad("bonus out of range");
}

static void t_init(void)
{
    hamlet_skills s;
    int i;

    hamlet_skills_init(&s);
    if (s.adaptable_unspent != 1)
        bad("Adaptable starts unspent");
    for (i = 0; i < HAMLET_NSKILL; i++) {
        if (s.rank[i] != 0 || hamlet_skills_bonus(&s, i) != 0)
            bad("fresh ranks are +0");
    }
    if (hamlet_skill_name(HAMLET_SKILL_CHOPPING) == NULL)
        bad("skill names");
    /* Rank names are accepted. */
    if (strcmp(hamlet_skill_rank_name(0), "untrained") != 0 ||
        strcmp(hamlet_skill_rank_name(1), "trained") != 0 ||
        strcmp(hamlet_skill_rank_name(2), "expert") != 0 ||
        strcmp(hamlet_skill_rank_name(3), "master") != 0 ||
        strcmp(hamlet_skill_rank_name(4), "legendary") != 0 ||
        hamlet_skill_rank_name(5) != NULL)
        bad("accepted rank names");
}

static void t_adaptable(void)
{
    hamlet_skills s;

    hamlet_skills_init(&s);
    if (hamlet_skills_spend_adaptable(&s, HAMLET_SKILL_CONSTRUCTION) != 0)
        bad("spend Adaptable");
    if (s.adaptable_unspent != 0 ||
        s.rank[HAMLET_SKILL_CONSTRUCTION] != 1 ||
        hamlet_skills_bonus(&s, HAMLET_SKILL_CONSTRUCTION) != 2)
        bad("Adaptable raises one skill to +2");
    if (s.rank[HAMLET_SKILL_CHOPPING] != 0)
        bad("other skills stay at +0");
    if (hamlet_skills_spend_adaptable(&s, HAMLET_SKILL_MINING) != -1)
        bad("Adaptable is spent once");
}

/* Weighted pick among untrained skills; a high Strength favors
 * chopping, mining and (placeholder) construction. */
static void t_pick(void)
{
    hamlet_skills s;
    int attr[HAMLET_NATTR];
    int i, n_str, n_agi, n_wis, w, pick;

    for (i = 0; i < HAMLET_NATTR; i++)
        attr[i] = 10;
    hamlet_skills_init(&s);
    w = hamlet_skills_adaptable_weight(&s, attr);
    if (w != 50)
        bad("uniform folk attrs weigh 10 each");
    /* Draws 0..9 chopping, 10..19 mining, 20..29 fishing, 30..39
     * planting, 40..49 construction. */
    if (hamlet_skills_pick_adaptable(&s, attr, 0) != HAMLET_SKILL_CHOPPING ||
        hamlet_skills_pick_adaptable(&s, attr, 19) != HAMLET_SKILL_MINING ||
        hamlet_skills_pick_adaptable(&s, attr, 20) != HAMLET_SKILL_FISHING ||
        hamlet_skills_pick_adaptable(&s, attr, 39) != HAMLET_SKILL_PLANTING ||
        hamlet_skills_pick_adaptable(&s, attr, 49) != HAMLET_SKILL_CONSTRUCTION)
        bad("uniform pick walk");

    attr[HAMLET_ATTR_STR] = 30;
    attr[HAMLET_ATTR_AGI] = 5;
    attr[HAMLET_ATTR_WIS] = 5;
    hamlet_skills_init(&s);
    w = hamlet_skills_adaptable_weight(&s, attr);
    /* chopping 30, mining 30, fishing 5, planting 5, construction 30 */
    if (w != 100)
        bad("Strength-heavy weight");
    n_str = n_agi = n_wis = 0;
    for (i = 0; i < w; i++) {
        pick = hamlet_skills_pick_adaptable(&s, attr, (unsigned)i);
        if (pick == HAMLET_SKILL_CHOPPING || pick == HAMLET_SKILL_MINING ||
            pick == HAMLET_SKILL_CONSTRUCTION)
            n_str++;
        else if (pick == HAMLET_SKILL_FISHING)
            n_agi++;
        else if (pick == HAMLET_SKILL_PLANTING)
            n_wis++;
        else
            bad("pick out of range");
    }
    if (n_str != 90 || n_agi != 5 || n_wis != 5)
        bad("high Strength does not favor Strength-keyed skills");
}

static void t_speed(void)
{
    int plain;

    plain = hamlet_work_speed(10, 0, HAMLET_WORK_TOOL_BARE);
    if (plain != HAMLET_WORK_PLAIN)
        bad("baseline speed is plain labour");
    /* Trained is +2; PLACEHOLDER weight 50 -> 1100 at attr 10. */
    if (hamlet_work_speed(10, 2, HAMLET_WORK_TOOL_BARE) != 1100)
        bad("trained speed");
    /* attr 20, untrained, bare: 2000. */
    if (hamlet_work_speed(20, 0, HAMLET_WORK_TOOL_BARE) != 2000)
        bad("high attribute speed");
    if (hamlet_work_tool_factor(-1, HAMLET_SKILL_MINING) != HAMLET_WORK_TOOL_BARE)
        bad("bare tool factor");
    if (hamlet_skill_attr(HAMLET_SKILL_CHOPPING) != HAMLET_ATTR_STR ||
        hamlet_skill_attr(HAMLET_SKILL_MINING) != HAMLET_ATTR_STR)
        bad("Strength-keyed skills");
}

static void t_grant(void)
{
    hamlet_skills s;
    int i;

    hamlet_skills_init(&s);
    /* A job or trainer can grant ranks; use does not, here. */
    for (i = 0; i < 4; i++) {
        if (hamlet_skills_grant(&s, HAMLET_SKILL_MINING) != 0)
            bad("grant");
    }
    if (s.rank[HAMLET_SKILL_MINING] != 4 ||
        hamlet_skills_bonus(&s, HAMLET_SKILL_MINING) != 8)
        bad("grant to +8");
    if (hamlet_skills_grant(&s, HAMLET_SKILL_MINING) != -1)
        bad("grant past the cap");
    if (s.adaptable_unspent != 1)
        bad("a job grant does not spend Adaptable");
}

int main(int argc, char **argv)
{
    const char *which = argc > 1 ? argv[1] : "all";

    if (strcmp(which, "bonus") == 0 || strcmp(which, "all") == 0)
        t_bonus();
    if (strcmp(which, "init") == 0 || strcmp(which, "all") == 0)
        t_init();
    if (strcmp(which, "adaptable") == 0 || strcmp(which, "all") == 0)
        t_adaptable();
    if (strcmp(which, "pick") == 0 || strcmp(which, "all") == 0)
        t_pick();
    if (strcmp(which, "speed") == 0 || strcmp(which, "all") == 0)
        t_speed();
    if (strcmp(which, "grant") == 0 || strcmp(which, "all") == 0)
        t_grant();
    if (fails == 0)
        return 0;
    return 1;
}
