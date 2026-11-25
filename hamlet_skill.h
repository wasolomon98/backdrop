/*
 * hamlet_skill.h -- PF2e ranks for the Edition 1 skill list.
 *
 * Five skills: Chopping, Mining, Fishing, Planting, Construction
 * (Solomon, 20 November 2026). Bonuses are +0, +2, +4, +6, +8.
 * A rank is granted by a job or a trainer. Whether use also raises
 * a rank is open and is not implemented here.
 *
 * Rank names untrained, trained, expert, master and legendary are
 * accepted (Solomon, 21 November 2026, 1:48 PM CT).
 *
 * Every creature is Human / folk with Adaptable, which grants one
 * free skill training (unspent until spent). Generated founders
 * spend it on a seeded, weighted pick among untrained skills.
 * Lucky is INTERIM and is not granted here. Integer math only. C99.
 */
#ifndef HAMLET_SKILL_H
#define HAMLET_SKILL_H

#include "hamlet_defs.h"

enum {
    HAMLET_SKILL_CHOPPING = 0,
    HAMLET_SKILL_MINING,
    HAMLET_SKILL_FISHING,
    HAMLET_SKILL_PLANTING,
    HAMLET_SKILL_CONSTRUCTION,
    HAMLET_NSKILL
};

enum {
    HAMLET_SKILL_NRANK = 5
};

/* Plain labour, per mille. Matches HAMLET_RATE_PLAIN. */
enum {
    HAMLET_WORK_PLAIN = 1000
};

/*
 * PLACEHOLDER work-speed weights, not book numbers. At the folk
 * baseline attribute of 10 (ruled), untrained (+0) and no tool,
 * hamlet_work_speed equals HAMLET_WORK_PLAIN.
 */
enum {
    HAMLET_WORK_ATTR_BASE = 10,     /* folk baseline; ruled */
    HAMLET_WORK_SKILL_WEIGHT = 50,  /* PLACEHOLDER: per-mille per bonus point */
    HAMLET_WORK_TOOL_BARE = 1000    /* PLACEHOLDER: bare-hands factor, per mille */
};

typedef struct {
    int rank[HAMLET_NSKILL];    /* 0..4; 0 is untrained (+0) */
    int adaptable_unspent;      /* 1: the free Adaptable training */
} hamlet_skills;

const char *hamlet_skill_name(int skill);
const char *hamlet_skill_rank_name(int rank);   /* accepted book names */

void hamlet_skills_init(hamlet_skills *s);          /* ranks 0, one unspent */
int hamlet_skill_bonus(int rank);                   /* 0,2,4,6,8 or -1 */
int hamlet_skills_bonus(const hamlet_skills *s, int skill);
/* Spend the Adaptable training on a skill: raise it one rank. 0, or -1. */
int hamlet_skills_spend_adaptable(hamlet_skills *s, int skill);
/* A job or trainer grants one rank. 0, or -1 if the skill is at the cap. */
int hamlet_skills_grant(hamlet_skills *s, int skill);

/*
 * PLACEHOLDER skill-to-attribute keys, except that Chopping and
 * Mining key to Strength, which is the example Solomon gave
 * (a high Strength character favors strength-based skills).
 * Returns HAMLET_ATTR_, or -1.
 */
int hamlet_skill_attr(int skill);

/* Sum of Adaptable pick weights over untrained skills: each is
 * max(1, attr[hamlet_skill_attr(skill)]). 0 if none are untrained. */
int hamlet_skills_adaptable_weight(const hamlet_skills *s,
                                   const int attr[HAMLET_NATTR]);
/* Pick among untrained skills by those weights. draw is in
 * [0, weight_sum). The skill id, or -1. */
int hamlet_skills_pick_adaptable(const hamlet_skills *s,
                                 const int attr[HAMLET_NATTR],
                                 unsigned draw);

/*
 * Per-worker speed in the same units as HAMLET_WORK_PLAIN, from
 * attribute, skill bonus and a tool factor (per mille). PLACEHOLDER
 * weights, as above. tool_pmille of 0 is treated as bare hands.
 */
int hamlet_work_speed(int attr, int skill_bonus, int tool_pmille);
/* PLACEHOLDER tool table: no Edition 1 tool forms yet, so this is
 * always HAMLET_WORK_TOOL_BARE. The hook is here so a held form can
 * plug in later. */
int hamlet_work_tool_factor(int form, int skill);

#endif
