/*
 * test/skill.c -- ranks, bonuses, Adaptable, and job grants.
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
    if (hamlet_skill_name(HAMLET_SKILL_CHOPPING) == NULL ||
        hamlet_skill_rank_name(0) == NULL)
        bad("placeholder names");
    /* Names are placeholders: the words are not a ruling. */
    if (strcmp(hamlet_skill_rank_name(0), "untrained") != 0)
        bad("placeholder rank 0");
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
    if (strcmp(which, "grant") == 0 || strcmp(which, "all") == 0)
        t_grant();
    if (strcmp(which, "all") == 0 && fails == 0)
        return 0;
    if (strcmp(which, "all") != 0 && fails == 0)
        return 0;
    return 1;
}
