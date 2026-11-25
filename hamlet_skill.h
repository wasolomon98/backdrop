/*
 * hamlet_skill.h -- PF2e ranks for the Edition 1 skill list.
 *
 * Five skills: Chopping, Mining, Fishing, Planting, Construction
 * (Solomon, 20 November 2026). Bonuses are +0, +2, +4, +6, +8.
 * A rank is granted by a job or a trainer. Whether use also raises
 * a rank is open and is not implemented here.
 *
 * Rank names are open (GROW-8). The PF2e words are placeholders
 * only and are not book names.
 *
 * Every creature is Human / folk with Adaptable, which grants one
 * free skill training (unspent until spent). Lucky is not
 * implemented. Integer math only. C99.
 */
#ifndef HAMLET_SKILL_H
#define HAMLET_SKILL_H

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

typedef struct {
    int rank[HAMLET_NSKILL];    /* 0..4; 0 is the first rank (+0) */
    int adaptable_unspent;      /* 1: the free Adaptable training */
} hamlet_skills;

/* Placeholder rank names (open). Not for display in the book. */
const char *hamlet_skill_name(int skill);
const char *hamlet_skill_rank_name(int rank);

void hamlet_skills_init(hamlet_skills *s);          /* ranks 0, one unspent */
int hamlet_skill_bonus(int rank);                   /* 0,2,4,6,8 or -1 */
int hamlet_skills_bonus(const hamlet_skills *s, int skill);
/* Spend the Adaptable training on a skill: raise it one rank. 0, or -1. */
int hamlet_skills_spend_adaptable(hamlet_skills *s, int skill);
/* A job or trainer grants one rank. 0, or -1 if the skill is at the cap. */
int hamlet_skills_grant(hamlet_skills *s, int skill);

#endif
