/*
 * hamlet_skill.c -- ranks and bonuses. Integer math only.
 */
#include "hamlet_skill.h"

#include <stddef.h>

/* Working placeholders only. Rank names are open. */
static const char *const SKILL_NAME[HAMLET_NSKILL] = {
    "chopping", "mining", "fishing", "planting", "construction"
};

static const char *const RANK_NAME[HAMLET_SKILL_NRANK] = {
    "untrained", "trained", "expert", "master", "legendary"
};

static const int BONUS[HAMLET_SKILL_NRANK] = { 0, 2, 4, 6, 8 };

const char *hamlet_skill_name(int skill)
{
    if (skill < 0 || skill >= HAMLET_NSKILL)
        return NULL;
    return SKILL_NAME[skill];
}

const char *hamlet_skill_rank_name(int rank)
{
    if (rank < 0 || rank >= HAMLET_SKILL_NRANK)
        return NULL;
    return RANK_NAME[rank];
}

void hamlet_skills_init(hamlet_skills *s)
{
    int i;

    if (s == NULL)
        return;
    for (i = 0; i < HAMLET_NSKILL; i++)
        s->rank[i] = 0;
    s->adaptable_unspent = 1;
}

int hamlet_skill_bonus(int rank)
{
    if (rank < 0 || rank >= HAMLET_SKILL_NRANK)
        return -1;
    return BONUS[rank];
}

int hamlet_skills_bonus(const hamlet_skills *s, int skill)
{
    if (s == NULL || skill < 0 || skill >= HAMLET_NSKILL)
        return -1;
    return hamlet_skill_bonus(s->rank[skill]);
}

static int raise(hamlet_skills *s, int skill)
{
    if (s == NULL || skill < 0 || skill >= HAMLET_NSKILL)
        return -1;
    if (s->rank[skill] >= HAMLET_SKILL_NRANK - 1)
        return -1;
    s->rank[skill]++;
    return 0;
}

int hamlet_skills_spend_adaptable(hamlet_skills *s, int skill)
{
    if (s == NULL || s->adaptable_unspent != 1)
        return -1;
    if (raise(s, skill) != 0)
        return -1;
    s->adaptable_unspent = 0;
    return 0;
}

int hamlet_skills_grant(hamlet_skills *s, int skill)
{
    return raise(s, skill);
}
