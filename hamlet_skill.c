/*
 * hamlet_skill.c -- ranks, bonuses, the Adaptable pick, and work
 * speed. Integer math only.
 */
#include "hamlet_skill.h"

#include <stddef.h>

static const char *const SKILL_NAME[HAMLET_NSKILL] = {
    "chopping", "mining", "fishing", "planting", "construction"
};

static const char *const RANK_NAME[HAMLET_SKILL_NRANK] = {
    "untrained", "trained", "expert", "master", "legendary"
};

static const int BONUS[HAMLET_SKILL_NRANK] = { 0, 2, 4, 6, 8 };

/* PLACEHOLDER map, except chopping and mining -> Strength. */
static const int SKILL_ATTR[HAMLET_NSKILL] = {
    HAMLET_ATTR_STR,    /* chopping */
    HAMLET_ATTR_STR,    /* mining */
    HAMLET_ATTR_AGI,    /* fishing; PLACEHOLDER */
    HAMLET_ATTR_WIS,    /* planting; PLACEHOLDER */
    HAMLET_ATTR_STR     /* construction; PLACEHOLDER */
};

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

int hamlet_skill_attr(int skill)
{
    if (skill < 0 || skill >= HAMLET_NSKILL)
        return -1;
    return SKILL_ATTR[skill];
}

int hamlet_skills_adaptable_weight(const hamlet_skills *s,
                                   const int attr[HAMLET_NATTR])
{
    int i, sum = 0;

    if (s == NULL || attr == NULL)
        return 0;
    for (i = 0; i < HAMLET_NSKILL; i++) {
        int a, key;

        if (s->rank[i] != 0)
            continue;
        key = SKILL_ATTR[i];
        a = (key >= 0 && key < HAMLET_NATTR) ? attr[key] : 1;
        if (a < 1)
            a = 1;
        sum += a;
    }
    return sum;
}

int hamlet_skills_pick_adaptable(const hamlet_skills *s,
                                 const int attr[HAMLET_NATTR],
                                 unsigned draw)
{
    int i, sum;

    sum = hamlet_skills_adaptable_weight(s, attr);
    if (sum <= 0)
        return -1;
    draw %= (unsigned)sum;
    for (i = 0; i < HAMLET_NSKILL; i++) {
        int a, key;

        if (s->rank[i] != 0)
            continue;
        key = SKILL_ATTR[i];
        a = (key >= 0 && key < HAMLET_NATTR) ? attr[key] : 1;
        if (a < 1)
            a = 1;
        if (draw < (unsigned)a)
            return i;
        draw -= (unsigned)a;
    }
    return -1;
}

int hamlet_work_speed(int attr, int skill_bonus, int tool_pmille)
{
    long long r;

    if (attr < 1)
        attr = 1;
    if (skill_bonus < 0)
        skill_bonus = 0;
    if (tool_pmille <= 0)
        tool_pmille = HAMLET_WORK_TOOL_BARE;
    r = HAMLET_WORK_PLAIN;
    r = r * attr / HAMLET_WORK_ATTR_BASE;
    r = r * (1000 + (long long)HAMLET_WORK_SKILL_WEIGHT * skill_bonus) / 1000;
    r = r * tool_pmille / 1000;
    if (r < 1)
        r = 1;
    if (r > 1000000)
        r = 1000000;
    return (int)r;
}

int hamlet_work_tool_factor(int form, int skill)
{
    /* PLACEHOLDER: no tool forms are defined yet. */
    (void)form;
    (void)skill;
    return HAMLET_WORK_TOOL_BARE;
}
