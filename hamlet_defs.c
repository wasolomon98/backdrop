/*
 * hamlet_defs.c -- parse vendored defs/ tables into id tables.
 * Assumptions: ISO C99 and libc; files are small ASCII key/value
 * blocks as described in hamlet-design/defs and lexicon.proposal.md.
 */
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hamlet_defs.h"
#include "hamlet_defs_embed.h"

typedef struct {
    char name[HAMLET_DEFS_NAME];
} named;

typedef struct {
    char name[HAMLET_DEFS_NAME];
    int plant;
    int density;                /* kg for a cubic metre; 0: not written */
    int weight;                 /* 0..10 scale; -1: not written */
    char glyph;                 /* the plate's map; 0: not written */
} material_rec;

typedef struct {
    char name[HAMLET_DEFS_NAME];
    unsigned bit;
    int need_present[HAMLET_NNEED];
    int need_rate[HAMLET_NNEED];
    unsigned need_sat[HAMLET_NNEED];
    unsigned adds_action;
} flag_rec;

typedef struct {
    char name[HAMLET_DEFS_NAME];
    char parent[HAMLET_DEFS_NAME];
    int has_parent;
    unsigned attr_mask;
    int attr[HAMLET_NATTR];
    int has_flags;
    unsigned flags;
    unsigned flags_remove;
    int has_glyph;
    char glyph;
    unsigned need_mask;         /* need lines written on this record */
    hamlet_need_spec need[HAMLET_NNEED];
    unsigned temper_mask;
    int temper[HAMLET_NTEMPER];
    int has_actions;
    unsigned actions;
    int has_feats;
    char feats_line[256];
    unsigned long long feats;
    unsigned long long feats_remove;
    int has_body, has_organs, has_skills, has_skill_w;
    int has_size, has_material, has_sense, has_life, has_grow;
    int has_faction, has_attitude;
    int has_speed, has_step, has_room, has_carry;   /* the plate's */
    int speed, step, room, carry;
    int resolved;
    int resolving;
} kind_raw;

static int g_loaded;
static char g_dir[512];         /* where the tables came from; "": baked in */
static int g_nkind, g_nmat, g_nfeat, g_ncall, g_ncat, g_ntile, g_nflag;
static kind_raw g_raw[HAMLET_DEFS_MAX];
static hamlet_kind g_kind[HAMLET_DEFS_MAX];
static material_rec g_mat[HAMLET_DEFS_MAX];
static named g_feat[HAMLET_DEFS_MAX];
static named g_call[HAMLET_DEFS_MAX];
static hamlet_category g_cat[HAMLET_DEFS_MAX];
static hamlet_tile g_tile[HAMLET_DEFS_MAX];
static flag_rec g_flag[HAMLET_DEFS_MAX];

static void trim(char *s)
{
    char *e;

    while (*s == ' ' || *s == '\t')
        memmove(s, s + 1, strlen(s));
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' ||
                     e[-1] == '\n')) {
        e--;
        *e = '\0';
    }
}

/* Comments are full-line only, so "glyph #" is a value (wall). */
static int skip_line(char *s)
{
    trim(s);
    return s[0] == '\0' || s[0] == '#';
}

static int parse_int(const char *s, long min, long max, long *out)
{
    char *end;
    long v;

    if (s == NULL || s[0] == '\0')
        return -1;
    errno = 0;
    v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || errno == ERANGE || v < min || v > max)
        return -1;
    *out = v;
    return 0;
}

static int def_getline(FILE *fp, char *buf, int cap, const char *what)
{
    size_t n;

    if (fgets(buf, cap, fp) == NULL)
        return 0;
    n = strlen(buf);
    if (n == (size_t)cap - 1 && buf[n - 1] != '\n' && !feof(fp)) {
        fprintf(stderr, "hamlet: line too long in %s\n",
                what ? what : "defs");
        return -1;
    }
    return 1;
}

static int known_key(const char *key, const char *const *keys)
{
    int i;

    for (i = 0; keys[i] != NULL; i++) {
        if (strcmp(key, keys[i]) == 0)
            return 1;
    }
    return 0;
}

static int copy_name(char *dst, const char *src)
{
    size_t n;

    if (src == NULL || src[0] == '\0' || src[0] == '-')
        return -1;
    n = strlen(src);
    if (n >= HAMLET_DEFS_NAME)
        return -1;
    memcpy(dst, src, n + 1);
    return 0;
}

static int find_named(const named *tab, int n, const char *name)
{
    int i;

    if (name == NULL)
        return -1;
    for (i = 0; i < n; i++) {
        if (strcmp(tab[i].name, name) == 0)
            return i;
    }
    return -1;
}

static int find_mat(const char *name)
{
    int i;

    if (name == NULL)
        return -1;
    for (i = 0; i < g_nmat; i++) {
        if (strcmp(g_mat[i].name, name) == 0)
            return i;
    }
    return -1;
}

static int add_named(named *tab, int *n, const char *name, const char *what)
{
    if (*n >= HAMLET_DEFS_MAX) {
        fprintf(stderr, "hamlet: too many %s\n", what);
        return -1;
    }
    if (copy_name(tab[*n].name, name) != 0) {
        fprintf(stderr, "hamlet: bad %s name\n", what);
        return -1;
    }
    if (find_named(tab, *n, name) >= 0) {
        fprintf(stderr, "hamlet: duplicate %s '%s'\n", what, name);
        return -1;
    }
    (*n)++;
    return *n - 1;
}

static const char *attr_name(int i)
{
    static const char *n[HAMLET_NATTR] = {
        "str", "agi", "tou", "int", "wis", "spi", "ego"
    };
    if (i < 0 || i >= HAMLET_NATTR)
        return "";
    return n[i];
}

static int attr_index(const char *s)
{
    int i;

    for (i = 0; i < HAMLET_NATTR; i++) {
        if (strcmp(s, attr_name(i)) == 0)
            return i;
    }
    return -1;
}

unsigned hamlet_trait_bit(const char *name)
{
    if (name == NULL)
        return 0;
    if (strcmp(name, "living") == 0)
        return HAMLET_TRAIT_LIVING;
    if (strcmp(name, "sapient") == 0)
        return HAMLET_TRAIT_SAPIENT;
    if (strcmp(name, "incomplete") == 0)
        return HAMLET_TRAIT_INCOMPLETE;
    if (strcmp(name, "awake") == 0)
        return HAMLET_TRAIT_AWAKE;
    if (strcmp(name, "unstable") == 0)
        return HAMLET_TRAIT_UNSTABLE;
    if (strcmp(name, "made") == 0)
        return HAMLET_TRAIT_MADE;
    if (strcmp(name, "possessed") == 0)
        return HAMLET_TRAIT_POSSESSED;
    return 0;
}

unsigned hamlet_action_bit(const char *name)
{
    if (name == NULL)
        return 0;
    if (strcmp(name, "move") == 0)
        return HAMLET_ACT_MOVE;
    if (strcmp(name, "wait") == 0)
        return HAMLET_ACT_WAIT;
    if (strcmp(name, "look") == 0)
        return HAMLET_ACT_LOOK;
    if (strcmp(name, "eat") == 0)
        return HAMLET_ACT_EAT;
    if (strcmp(name, "sleep") == 0)
        return HAMLET_ACT_SLEEP;
    if (strcmp(name, "fight") == 0)
        return HAMLET_ACT_FIGHT;
    if (strcmp(name, "flee") == 0)
        return HAMLET_ACT_FLEE;
    if (strcmp(name, "hide") == 0)
        return HAMLET_ACT_HIDE;
    if (strcmp(name, "talk") == 0)
        return HAMLET_ACT_TALK;
    if (strcmp(name, "take") == 0)
        return HAMLET_ACT_TAKE;
    if (strcmp(name, "lift") == 0)
        return HAMLET_ACT_LIFT;
    if (strcmp(name, "put") == 0)
        return HAMLET_ACT_PUT;
    return 0;
}

static int need_index(const char *s)
{
    if (s == NULL)
        return -1;
    if (strcmp(s, "hunger") == 0)
        return HAMLET_NEED_HUNGER;
    if (strcmp(s, "rest") == 0)
        return HAMLET_NEED_REST;
    if (strcmp(s, "safety") == 0)
        return HAMLET_NEED_SAFETY;
    if (strcmp(s, "social") == 0)
        return HAMLET_NEED_SOCIAL;
    if (strcmp(s, "aggression") == 0)
        return HAMLET_NEED_AGGRESSION;
    return -1;
}

static int temper_index(const char *s)
{
    if (s == NULL)
        return -1;
    if (strcmp(s, "bold") == 0)
        return HAMLET_TEMPER_BOLD;
    if (strcmp(s, "curious") == 0)
        return HAMLET_TEMPER_CURIOUS;
    if (strcmp(s, "social") == 0)
        return HAMLET_TEMPER_SOCIAL;
    if (strcmp(s, "greedy") == 0)
        return HAMLET_TEMPER_GREEDY;
    return -1;
}

static int parse_need_line(const char *val, int *idx, hamlet_need_spec *out)
{
    char buf[256], *tok, *save;
    int nidx;

    if (val == NULL || strlen(val) >= sizeof buf)
        return -1;
    memcpy(buf, val, strlen(val) + 1);
    tok = strtok_r(buf, " 	", &save);
    if (tok == NULL)
        return -1;
    nidx = need_index(tok);
    if (nidx < 0)
        return -1;
    memset(out, 0, sizeof *out);
    out->present = 1;
    tok = strtok_r(NULL, " 	", &save);
    while (tok != NULL) {
        if (strcmp(tok, "rate") == 0) {
            tok = strtok_r(NULL, " 	", &save);
            if (tok == NULL)
                return -1;
            {
                long v;
                if (parse_int(tok, 0, 100, &v) != 0)
                    return -1;
                out->rate = (int)v;
            }
        } else if (strcmp(tok, "satisfied_by") == 0) {
            tok = strtok_r(NULL, " 	", &save);
            while (tok != NULL) {
                unsigned b = hamlet_action_bit(tok);
                if (b == 0)
                    return -1;
                out->satisfied_by |= b;
                tok = strtok_r(NULL, " 	", &save);
            }
            break;
        } else {
            return -1;
        }
        if (tok != NULL)
            tok = strtok_r(NULL, " 	", &save);
    }
    *idx = nidx;
    return 0;
}

static int parse_actions(const char *val, unsigned *out)
{
    char buf[256], *tok, *save;

    *out = 0;
    if (val == NULL || val[0] == '\0' || strcmp(val, "-") == 0)
        return 0;
    if (strlen(val) >= sizeof buf)
        return -1;
    memcpy(buf, val, strlen(val) + 1);
    for (tok = strtok_r(buf, " 	", &save); tok != NULL;
         tok = strtok_r(NULL, " 	", &save)) {
        unsigned b = hamlet_action_bit(tok);
        if (b == 0) {
            fprintf(stderr, "hamlet: unknown action '%s'\n", tok);
            return -1;
        }
        *out |= b;
    }
    return 0;
}

static int parse_temper(const char *val, unsigned *mask, int *temper)
{
    char buf[256], *tok, *save;

    if (val == NULL || strlen(val) >= sizeof buf)
        return -1;
    memcpy(buf, val, strlen(val) + 1);
    tok = strtok_r(buf, " 	", &save);
    while (tok != NULL) {
        char *num;
        int idx, v;
        idx = temper_index(tok);
        num = strtok_r(NULL, " 	", &save);
        if (idx < 0 || num == NULL)
            return -1;
        {
            long lv;
            if (parse_int(num, -20, 20, &lv) != 0)
                return -1;
            v = (int)lv;
        }
        temper[idx] = v;
        *mask |= 1u << idx;
        tok = strtok_r(NULL, " 	", &save);
    }
    return *mask != 0 ? 0 : -1;
}

static int parse_flags(const char *val, unsigned *add, unsigned *sub)
{
    char buf[256], *tok, *save;

    *add = 0;
    *sub = 0;
    if (val == NULL || val[0] == '\0' || strcmp(val, "-") == 0)
        return 0;
    if (strlen(val) >= sizeof buf)
        return -1;
    memcpy(buf, val, strlen(val) + 1);
    for (tok = strtok_r(buf, " 	", &save); tok != NULL;
         tok = strtok_r(NULL, " 	", &save)) {
        unsigned bit;
        int rem = 0;
        const char *nm = tok;
        if (tok[0] == '-') {
            rem = 1;
            nm = tok + 1;
        }
        bit = hamlet_trait_bit(nm);
        if (bit == 0) {
            fprintf(stderr, "hamlet: unknown flag '%s'\n", tok);
            return -1;
        }
        if (rem)
            *sub |= bit;
        else
            *add |= bit;
    }
    return 0;
}

static int parse_attr(const char *val, int *attr, unsigned *mask)
{
    char buf[256], *tok, *save;
    int seen = 0;

    if (val == NULL || strlen(val) >= sizeof buf)
        return -1;
    memcpy(buf, val, strlen(val) + 1);
    tok = strtok_r(buf, " 	", &save);
    while (tok != NULL) {
        char *num;
        int idx, v;
        idx = attr_index(tok);
        num = strtok_r(NULL, " 	", &save);
        if (idx < 0 || num == NULL)
            return -1;
        {
            long lv;
            if (parse_int(num, 0, 20, &lv) != 0)
                return -1;
            v = (int)lv;
        }
        attr[idx] = v;
        *mask |= 1u << idx;
        seen++;
        tok = strtok_r(NULL, " 	", &save);
    }
    return seen > 0 ? 0 : -1;
}

static int split_kv(char *line, char **key, char **val)
{
    char *p;

    trim(line);
    if (line[0] == '\0')
        return 0;
    p = line;
    while (*p && *p != ' ' && *p != '\t')
        p++;
    if (*p == '\0') {
        *key = line;
        *val = line + strlen(line);
        return 1;
    }
    *p = '\0';
    p++;
    while (*p == ' ' || *p == '\t')
        p++;
    *key = line;
    *val = p;
    return 1;
}

static int flush_kind(kind_raw *cur, int *open)
{
    if (!*open)
        return 0;
    if (cur->name[0] == '\0') {
        fprintf(stderr, "hamlet: kind record missing name\n");
        return -1;
    }
    {
        int i;
        for (i = 0; i < g_nkind; i++) {
            if (strcmp(g_raw[i].name, cur->name) == 0) {
                fprintf(stderr, "hamlet: duplicate kind '%s'\n", cur->name);
                return -1;
            }
        }
    }
    if (g_nkind >= HAMLET_DEFS_MAX) {
        fprintf(stderr, "hamlet: too many kinds\n");
        return -1;
    }
    g_raw[g_nkind] = *cur;
    g_nkind++;
    memset(cur, 0, sizeof *cur);
    *open = 0;
    return 0;
}

static int parse_kinds(FILE *fp)
{
    char line[512];
    kind_raw cur;
    int open = 0, rd = 0;
    const char *what = "kinds.txt";

    memset(&cur, 0, sizeof cur);
    while ((rd = def_getline(fp, line, sizeof line, what)) == 1) {
        char *key, *val;
        if (skip_line(line)) {
            if (flush_kind(&cur, &open) != 0)
                return -1;
            continue;
        }
        if (!split_kv(line, &key, &val))
            continue;
        if (strcmp(key, "kind") == 0) {
            if (flush_kind(&cur, &open) != 0)
                return -1;
            if (copy_name(cur.name, val) != 0) {
                fprintf(stderr, "hamlet: bad kind name '%s'\n", val);
                return -1;
            }
            open = 1;
        } else if (!open) {
            fprintf(stderr, "hamlet: kind field '%s' outside a record\n", key);
            return -1;
        } else if (strcmp(key, "parent") == 0) {
            cur.has_parent = 1;
            if (strcmp(val, "-") != 0 && copy_name(cur.parent, val) != 0)
                return -1;
        } else if (strcmp(key, "attr") == 0) {
            if (parse_attr(val, cur.attr, &cur.attr_mask) != 0) {
                fprintf(stderr, "hamlet: bad attr for '%s'\n", cur.name);
                return -1;
            }
        } else if (strcmp(key, "flags") == 0) {
            if (parse_flags(val, &cur.flags, &cur.flags_remove) != 0)
                return -1;
            cur.has_flags = 1;
        } else if (strcmp(key, "glyph") == 0) {
            if (val[0] == '\0' || val[1] != '\0') {
                fprintf(stderr, "hamlet: bad glyph for '%s'\n", cur.name);
                return -1;
            }
            cur.glyph = val[0];
            cur.has_glyph = 1;
        } else if (strcmp(key, "need") == 0) {
            hamlet_need_spec ns;
            int ni;
            if (parse_need_line(val, &ni, &ns) != 0) {
                fprintf(stderr, "hamlet: bad need for '%s'\n", cur.name);
                return -1;
            }
            cur.need[ni] = ns;
            cur.need_mask |= 1u << ni;
        } else if (strcmp(key, "temper") == 0) {
            if (parse_temper(val, &cur.temper_mask, cur.temper) != 0) {
                fprintf(stderr, "hamlet: bad temper for '%s'\n", cur.name);
                return -1;
            }
        } else if (strcmp(key, "actions") == 0) {
            if (parse_actions(val, &cur.actions) != 0)
                return -1;
            cur.has_actions = 1;
        } else if (strcmp(key, "feats") == 0) {
            if (strlen(val) >= sizeof cur.feats_line) {
                fprintf(stderr, "hamlet: feats line too long for '%s'\n",
                        cur.name);
                return -1;
            }
            memcpy(cur.feats_line, val, strlen(val) + 1);
            cur.has_feats = 1;
        } else if (strcmp(key, "body") == 0) {
            cur.has_body = 1;
        } else if (strcmp(key, "organ") == 0) {
            cur.has_organs = 1;
        } else if (strcmp(key, "skills") == 0) {
            cur.has_skills = 1;
        } else if (strcmp(key, "skill_w") == 0) {
            cur.has_skill_w = 1;
        } else if (strcmp(key, "size") == 0) {
            long v;
            if (parse_int(val, 0, 1000, &v) != 0) {
                fprintf(stderr, "hamlet: bad size for '%s'\n", cur.name);
                return -1;
            }
            cur.has_size = 1;
        } else if (strcmp(key, "speed") == 0 || strcmp(key, "step") == 0 ||
                   strcmp(key, "room") == 0 || strcmp(key, "carry") == 0) {
            /* The plate's (request E1-01): mm a second, mm, parts of
             * a tile's 64, grams. */
            long v, max = key[0] == 'r' ? 64 :
                          key[0] == 'c' ? 1000000000L : 100000;
            if (parse_int(val, key[0] == 'r' ? 1 : 0, max, &v) != 0) {
                fprintf(stderr, "hamlet: bad %s for '%s'\n", key, cur.name);
                return -1;
            }
            if (strcmp(key, "speed") == 0) {
                cur.speed = (int)v;
                cur.has_speed = 1;
            } else if (strcmp(key, "step") == 0) {
                cur.step = (int)v;
                cur.has_step = 1;
            } else if (strcmp(key, "room") == 0) {
                cur.room = (int)v;
                cur.has_room = 1;
            } else {
                cur.carry = (int)v;
                cur.has_carry = 1;
            }
        } else if (strcmp(key, "material") == 0) {
            cur.has_material = 1;
        } else if (strcmp(key, "sense") == 0) {
            cur.has_sense = 1;
        } else if (strcmp(key, "life") == 0) {
            cur.has_life = 1;
        } else if (strcmp(key, "grow") == 0) {
            cur.has_grow = 1;
        } else if (strcmp(key, "faction") == 0) {
            cur.has_faction = 1;
        } else if (strcmp(key, "attitude") == 0) {
            cur.has_attitude = 1;
        } else if (strcmp(key, "note") == 0) {
            /* annotation only */
        } else if (strcmp(key, "kind") != 0 && strcmp(key, "parent") != 0) {
            fprintf(stderr, "hamlet: unknown key '%s' in kind '%s'\n",
                    key, cur.name[0] ? cur.name : "?");
            return -1;
        }
    }
    if (rd < 0)
        return -1;
    return flush_kind(&cur, &open);
}

static int raw_id(const char *name)
{
    int i;

    for (i = 0; i < g_nkind; i++) {
        if (strcmp(g_raw[i].name, name) == 0)
            return i;
    }
    return -1;
}

static int resolve_kind(int id)
{
    kind_raw *r;
    hamlet_kind *k;
    int p;

    if (id < 0 || id >= g_nkind)
        return -1;
    if (g_raw[id].resolved)
        return 0;
    if (g_raw[id].resolving) {
        fprintf(stderr, "hamlet: kind '%s' parent cycle\n", g_raw[id].name);
        return -1;
    }
    r = &g_raw[id];
    k = &g_kind[id];
    r->resolving = 1;
    memset(k, 0, sizeof *k);
    if (copy_name(k->name, r->name) != 0)
        return -1;
    if (r->parent[0] == '\0') {
        int i;
        k->parent = -1;
        for (i = 0; i < HAMLET_NATTR; i++)
            k->attr[i] = (r->attr_mask & (1u << i)) ? r->attr[i] : 10;
        k->flags = r->flags & ~r->flags_remove;
        k->glyph = r->has_glyph ? r->glyph : '?';
        for (i = 0; i < HAMLET_NNEED; i++) {
            if (r->need_mask & (1u << i))
                k->need[i] = r->need[i];
        }
        k->actions = r->has_actions ? r->actions : 0;
        for (i = 0; i < HAMLET_NTEMPER; i++) {
            if (r->temper_mask & (1u << i))
                k->temper[i] = r->temper[i];
        }
        k->speed = r->has_speed ? r->speed : -1;
        k->step = r->has_step ? r->step : -1;
        k->room = r->has_room ? r->room : -1;
        k->carry = r->has_carry ? r->carry : -1;
        r->resolved = 1;
        return 0;
    }
    p = raw_id(r->parent);
    if (p < 0) {
        fprintf(stderr, "hamlet: kind '%s' parent '%s' missing\n",
                r->name, r->parent);
        return -1;
    }
    if (resolve_kind(p) != 0)
        return -1;
    *k = g_kind[p];
    if (copy_name(k->name, r->name) != 0)
        return -1;
    k->parent = p;
    /* II.A.6: attr and temper merge field by field; flags and feats
     * are additive with -name; scalars, actions, body, skills replace
     * as a whole; a need line replaces the need of the same name. */
    {
        int i;
        for (i = 0; i < HAMLET_NATTR; i++) {
            if (r->attr_mask & (1u << i))
                k->attr[i] = r->attr[i];
        }
        for (i = 0; i < HAMLET_NTEMPER; i++) {
            if (r->temper_mask & (1u << i))
                k->temper[i] = r->temper[i];
        }
        for (i = 0; i < HAMLET_NNEED; i++) {
            if (r->need_mask & (1u << i))
                k->need[i] = r->need[i];
        }
    }
    if (r->has_flags) {
        k->flags |= r->flags;
        k->flags &= ~r->flags_remove;
    }
    if (r->has_glyph)
        k->glyph = r->glyph;
    if (r->has_actions)
        k->actions = r->actions;
    if (r->has_speed)
        k->speed = r->speed;
    if (r->has_step)
        k->step = r->step;
    if (r->has_room)
        k->room = r->room;
    if (r->has_carry)
        k->carry = r->carry;
    r->resolved = 1;
    return 0;
}

/* type is the record word ("feat"); file is where it is read from
 * ("feats.txt"), named when a line is too long (N110). */
static int parse_named_file(FILE *fp, named *tab, int *n, const char *type,
                            const char *file)
{
    char line[512];
    char cur[HAMLET_DEFS_NAME];
    int open = 0, rd = 0;

    cur[0] = '\0';
    while ((rd = def_getline(fp, line, sizeof line, file)) == 1) {
        char *key, *val;
        if (skip_line(line)) {
            open = 0;
            cur[0] = '\0';
            continue;
        }
        if (!split_kv(line, &key, &val))
            continue;
        if (strcmp(key, type) == 0) {
            if (add_named(tab, n, val, type) < 0)
                return -1;
            if (copy_name(cur, val) != 0)
                return -1;
            open = 1;
        } else if (!open) {
            fprintf(stderr, "hamlet: %s field '%s' outside a record\n",
                    type, key);
            return -1;
        } else if (strcmp(type, "feat") == 0) {
            static const char *keys[] = {
                "feat", "hook", "adds", "requires", "note", NULL
            };
            if (!known_key(key, keys)) {
                fprintf(stderr, "hamlet: unknown key '%s' in feat\n", key);
                return -1;
            }
        } else if (strcmp(type, "calling") == 0) {
            static const char *keys[] = {
                "calling", "feats", "attr_w", "skill_w", "note", NULL
            };
            if (!known_key(key, keys)) {
                fprintf(stderr, "hamlet: unknown key '%s' in calling\n", key);
                return -1;
            }
        }
        (void)cur;
    }
    if (rd < 0)
        return -1;
    return 0;
}

static int parse_one_glyph(const char *val, char *out)
{
    if (val == NULL || val[0] == '\0' || val[1] != '\0')
        return -1;
    *out = val[0];
    return 0;
}

static int parse_categories(FILE *fp)
{
    char line[512];
    hamlet_category cur;
    int open = 0, rd = 0;
    const char *what = "categories.txt";

    memset(&cur, 0, sizeof cur);
    while ((rd = def_getline(fp, line, sizeof line, what)) == 1) {
        char *key, *val;
        if (skip_line(line)) {
            if (open) {
                if (g_ncat >= HAMLET_DEFS_MAX)
                    return -1;
                g_cat[g_ncat++] = cur;
                memset(&cur, 0, sizeof cur);
                open = 0;
            }
            continue;
        }
        if (!split_kv(line, &key, &val))
            continue;
        if (strcmp(key, "category") == 0) {
            if (open) {
                if (g_ncat >= HAMLET_DEFS_MAX)
                    return -1;
                g_cat[g_ncat++] = cur;
                memset(&cur, 0, sizeof cur);
            }
            if (copy_name(cur.name, val) != 0)
                return -1;
            open = 1;
        } else if (!open) {
            fprintf(stderr, "hamlet: category field '%s' outside a record\n", key);
            return -1;
        } else if (strcmp(key, "glyph") == 0) {
            if (parse_one_glyph(val, &cur.glyph) != 0) {
                fprintf(stderr, "hamlet: bad category glyph\n");
                return -1;
            }
        } else {
            static const char *keys[] = {
                "category", "status", "source", "members", "glyph", "note",
                NULL
            };
            if (!known_key(key, keys)) {
                fprintf(stderr, "hamlet: unknown key '%s' in category\n", key);
                return -1;
            }
        }
    }
    if (rd < 0)
        return -1;
    if (open) {
        if (g_ncat >= HAMLET_DEFS_MAX)
            return -1;
        g_cat[g_ncat++] = cur;
    }
    return 0;
}

static int parse_tiles(FILE *fp)
{
    char line[512];
    hamlet_tile cur;
    int open = 0, has_mat = 0, rd = 0;
    char matname[HAMLET_DEFS_NAME];
    const char *what = "tiles.txt";

    memset(&cur, 0, sizeof cur);
    cur.material = -1;
    matname[0] = '\0';
    while ((rd = def_getline(fp, line, sizeof line, what)) == 1) {
        char *key, *val;
        if (skip_line(line)) {
            if (open) {
                if (has_mat)
                    cur.material = hamlet_defs_material_id(matname);
                if (g_ntile >= HAMLET_DEFS_MAX)
                    return -1;
                g_tile[g_ntile++] = cur;
                memset(&cur, 0, sizeof cur);
                cur.material = -1;
                matname[0] = '\0';
                has_mat = 0;
                open = 0;
            }
            continue;
        }
        if (!split_kv(line, &key, &val))
            continue;
        if (strcmp(key, "tile") == 0) {
            if (open) {
                if (has_mat)
                    cur.material = hamlet_defs_material_id(matname);
                if (g_ntile >= HAMLET_DEFS_MAX)
                    return -1;
                g_tile[g_ntile++] = cur;
                memset(&cur, 0, sizeof cur);
                cur.material = -1;
                matname[0] = '\0';
                has_mat = 0;
            }
            if (copy_name(cur.name, val) != 0)
                return -1;
            open = 1;
        } else if (!open) {
            fprintf(stderr, "hamlet: tile field '%s' outside a record\n", key);
            return -1;
        } else if (strcmp(key, "glyph") == 0) {
            if (parse_one_glyph(val, &cur.glyph) != 0) {
                fprintf(stderr, "hamlet: bad tile glyph for '%s'\n", cur.name);
                return -1;
            }
        } else if (strcmp(key, "walkable") == 0) {
            if (strcmp(val, "0") == 0)
                cur.walkable = 0;
            else if (strcmp(val, "1") == 0)
                cur.walkable = 1;
            else {
                fprintf(stderr, "hamlet: bad walkable for '%s'\n", cur.name);
                return -1;
            }
        } else if (strcmp(key, "material") == 0) {
            if (copy_name(matname, val) != 0)
                return -1;
            has_mat = 1;
        } else if (strcmp(key, "note") != 0 && strcmp(key, "tile") != 0) {
            fprintf(stderr, "hamlet: unknown key '%s' in tile\n", key);
            return -1;
        }
    }
    if (rd < 0)
        return -1;
    if (open) {
        if (has_mat)
            cur.material = hamlet_defs_material_id(matname);
        if (g_ntile >= HAMLET_DEFS_MAX)
            return -1;
        g_tile[g_ntile++] = cur;
    }
    return 0;
}

static int flush_flag(flag_rec *cur, int *open)
{
    if (!*open)
        return 0;
    if (cur->name[0] == '\0' || cur->bit == 0) {
        fprintf(stderr, "hamlet: flag record missing name\n");
        return -1;
    }
    if (g_nflag >= HAMLET_DEFS_MAX) {
        fprintf(stderr, "hamlet: too many flags\n");
        return -1;
    }
    g_flag[g_nflag++] = *cur;
    memset(cur, 0, sizeof *cur);
    *open = 0;
    return 0;
}

static int parse_flag_file(FILE *fp)
{
    char line[512];
    flag_rec cur;
    int open = 0, rd = 0;
    const char *what = "flags.txt";

    memset(&cur, 0, sizeof cur);
    while ((rd = def_getline(fp, line, sizeof line, what)) == 1) {
        char *key, *val;
        if (skip_line(line)) {
            if (flush_flag(&cur, &open) != 0)
                return -1;
            continue;
        }
        if (!split_kv(line, &key, &val))
            continue;
        if (strcmp(key, "flag") == 0) {
            if (flush_flag(&cur, &open) != 0)
                return -1;
            if (copy_name(cur.name, val) != 0)
                return -1;
            cur.bit = hamlet_trait_bit(val);
            if (cur.bit == 0) {
                fprintf(stderr, "hamlet: unknown flag '%s'\n", val);
                return -1;
            }
            open = 1;
        } else if (!open) {
            fprintf(stderr, "hamlet: flag field '%s' outside a record\n", key);
            return -1;
        } else if (strcmp(key, "adds_need") == 0) {
            hamlet_need_spec ns;
            int ni;
            if (parse_need_line(val, &ni, &ns) != 0) {
                fprintf(stderr, "hamlet: bad adds_need for '%s'\n", cur.name);
                return -1;
            }
            cur.need_present[ni] = 1;
            cur.need_rate[ni] = ns.rate;
            cur.need_sat[ni] = ns.satisfied_by;
        } else if (strcmp(key, "adds_action") == 0) {
            unsigned acts = 0;
            if (parse_actions(val, &acts) != 0)
                return -1;
            cur.adds_action |= acts;
        } else if (strcmp(key, "note") != 0 && strcmp(key, "flag") != 0) {
            fprintf(stderr, "hamlet: unknown key '%s' in flag\n", key);
            return -1;
        }
    }
    if (rd < 0)
        return -1;
    return flush_flag(&cur, &open);
}

static int flush_mat(material_rec *cur, int *open)
{
    if (!*open)
        return 0;
    if (cur->name[0] == '\0') {
        fprintf(stderr, "hamlet: material record missing name\n");
        return -1;
    }
    if (g_nmat >= HAMLET_DEFS_MAX) {
        fprintf(stderr, "hamlet: too many materials\n");
        return -1;
    }
    if (find_mat(cur->name) >= 0) {
        fprintf(stderr, "hamlet: duplicate material '%s'\n", cur->name);
        return -1;
    }
    g_mat[g_nmat++] = *cur;
    memset(cur, 0, sizeof *cur);
    *open = 0;
    return 0;
}

static int parse_materials(FILE *fp)
{
    char line[512];
    material_rec cur;
    int open = 0, rd = 0;
    const char *what = "materials.txt";

    memset(&cur, 0, sizeof cur);
    while ((rd = def_getline(fp, line, sizeof line, what)) == 1) {
        char *key, *val;
        if (skip_line(line)) {
            if (flush_mat(&cur, &open) != 0)
                return -1;
            continue;
        }
        if (!split_kv(line, &key, &val))
            continue;
        if (strcmp(key, "material") == 0) {
            if (flush_mat(&cur, &open) != 0)
                return -1;
            if (copy_name(cur.name, val) != 0)
                return -1;
            open = 1;
            cur.weight = -1;
        } else if (!open) {
            fprintf(stderr, "hamlet: material field '%s' outside a record\n",
                    key);
            return -1;
        } else if (strcmp(key, "plant") == 0) {
            long v;
            if (parse_int(val, 0, 1, &v) != 0) {
                fprintf(stderr, "hamlet: bad plant for '%s'\n", cur.name);
                return -1;
            }
            cur.plant = (int)v;
        } else if (strcmp(key, "density") == 0) {
            long v;
            /* The plate's (request E1-01): kg for a cubic metre. */
            if (parse_int(val, 1, 100000, &v) != 0) {
                fprintf(stderr, "hamlet: bad density for '%s'\n", cur.name);
                return -1;
            }
            cur.density = (int)v;
        } else if (strcmp(key, "glyph") == 0) {
            if (val[0] == '\0' || val[1] != '\0' ||
                val[0] < 0x21 || val[0] > 0x7e) {
                fprintf(stderr, "hamlet: bad glyph for '%s'\n", cur.name);
                return -1;
            }
            cur.glyph = val[0];
        } else if (strcmp(key, "weight") == 0) {
            long v;
            if (parse_int(val, 0, 10, &v) != 0) {
                fprintf(stderr, "hamlet: bad weight for '%s'\n", cur.name);
                return -1;
            }
            cur.weight = (int)v;
        } else if (strcmp(key, "hardness") == 0 ||
                   strcmp(key, "edge") == 0 ||
                   strcmp(key, "flammability") == 0) {
            long v;
            if (parse_int(val, 0, 10, &v) != 0) {
                fprintf(stderr, "hamlet: bad %s for '%s'\n", key, cur.name);
                return -1;
            }
        } else if (strcmp(key, "phase") != 0 && strcmp(key, "note") != 0 &&
                   strcmp(key, "material") != 0) {
            fprintf(stderr, "hamlet: unknown key '%s' in material\n", key);
            return -1;
        }
    }
    if (rd < 0)
        return -1;
    return flush_mat(&cur, &open);
}

static FILE *open_def(const char *dir, const char *file)
{
    char path[512];
    int n;

    n = snprintf(path, sizeof path, "%s/%s", dir, file);
    if (n < 0 || (size_t)n >= sizeof path)
        return NULL;
    return fopen(path, "r");
}

static int parse_feats(FILE *fp)
{
    return parse_named_file(fp, g_feat, &g_nfeat, "feat", "feats.txt");
}

static int parse_callings(FILE *fp)
{
    return parse_named_file(fp, g_call, &g_ncall, "calling", "callings.txt");
}

static int resolve_all(void)
{
    int i;

    for (i = 0; i < g_nkind; i++) {
        if (resolve_kind(i) != 0)
            return -1;
    }
    return 0;
}

static int load_mem(const char *what, const char *text, int (*parse)(FILE *))
{
    FILE *fp;
    int rc;

    if (text == NULL)
        return -1;
    fp = fmemopen((void *)text, strlen(text), "r");
    if (fp == NULL) {
        fprintf(stderr, "hamlet: cannot open embedded %s\n", what);
        return -1;
    }
    rc = parse(fp);
    fclose(fp);
    return rc;
}

static void reset_tables(void)
{
    g_nkind = g_nmat = g_nfeat = g_ncall = g_ncat = g_ntile = g_nflag = 0;
    memset(g_raw, 0, sizeof g_raw);
    memset(g_kind, 0, sizeof g_kind);
    memset(g_cat, 0, sizeof g_cat);
    memset(g_tile, 0, sizeof g_tile);
    memset(g_flag, 0, sizeof g_flag);
    memset(g_mat, 0, sizeof g_mat);
}

static int load_embedded(void)
{
    reset_tables();
    if (load_mem("categories.txt", hamlet_embed_categories, parse_categories) != 0)
        return -1;
    if (load_mem("kinds.txt", hamlet_embed_kinds, parse_kinds) != 0)
        return -1;
    if (load_mem("flags.txt", hamlet_embed_flags, parse_flag_file) != 0)
        return -1;
    if (load_mem("materials.txt", hamlet_embed_materials, parse_materials) != 0)
        return -1;
    if (load_mem("tiles.txt", hamlet_embed_tiles, parse_tiles) != 0)
        return -1;
    if (load_mem("feats.txt", hamlet_embed_feats, parse_feats) != 0)
        return -1;
    if (load_mem("callings.txt", hamlet_embed_callings, parse_callings) != 0)
        return -1;
    return resolve_all();
}

static int load_dir(const char *dir)
{
    FILE *fp;

    g_nkind = g_nmat = g_nfeat = g_ncall = g_ncat = g_ntile = g_nflag = 0;
    memset(g_raw, 0, sizeof g_raw);
    memset(g_kind, 0, sizeof g_kind);
    memset(g_cat, 0, sizeof g_cat);
    memset(g_tile, 0, sizeof g_tile);
    memset(g_flag, 0, sizeof g_flag);
    memset(g_mat, 0, sizeof g_mat);

    fp = open_def(dir, "categories.txt");
    if (!fp) {
        fprintf(stderr, "hamlet: cannot open %s/categories.txt\n", dir);
        return -1;
    }
    if (parse_categories(fp) != 0) {
        fclose(fp);
        return -1;
    }
    fclose(fp);

    fp = open_def(dir, "kinds.txt");
    if (!fp) {
        fprintf(stderr, "hamlet: cannot open %s/kinds.txt\n", dir);
        return -1;
    }
    if (parse_kinds(fp) != 0) {
        fclose(fp);
        return -1;
    }
    fclose(fp);

    fp = open_def(dir, "flags.txt");
    if (!fp) {
        fprintf(stderr, "hamlet: cannot open %s/flags.txt\n", dir);
        return -1;
    }
    if (parse_flag_file(fp) != 0) {
        fclose(fp);
        return -1;
    }
    fclose(fp);

    fp = open_def(dir, "materials.txt");
    if (!fp) {
        fprintf(stderr, "hamlet: cannot open %s/materials.txt\n", dir);
        return -1;
    }
    if (parse_materials(fp) != 0) {
        fclose(fp);
        return -1;
    }
    fclose(fp);

    fp = open_def(dir, "tiles.txt");
    if (!fp) {
        fprintf(stderr, "hamlet: cannot open %s/tiles.txt\n", dir);
        return -1;
    }
    if (parse_tiles(fp) != 0) {
        fclose(fp);
        return -1;
    }
    fclose(fp);

    fp = open_def(dir, "feats.txt");
    if (!fp) {
        fprintf(stderr, "hamlet: cannot open %s/feats.txt\n", dir);
        return -1;
    }
    if (parse_feats(fp) != 0) {
        fclose(fp);
        return -1;
    }
    fclose(fp);

    fp = open_def(dir, "callings.txt");
    if (!fp) {
        fprintf(stderr, "hamlet: cannot open %s/callings.txt\n", dir);
        return -1;
    }
    if (parse_callings(fp) != 0) {
        fclose(fp);
        return -1;
    }
    fclose(fp);

    return resolve_all();
}

int hamlet_defs_load(const char *dir)
{
    const char *env;

    if (g_loaded)
        return 0;
    if (dir == NULL || dir[0] == '\0') {
        env = getenv("HAMLET_DEFS");
        if (env != NULL && env[0] != '\0')
            dir = env;
        else {
            /* No path and no $HAMLET_DEFS: use the tables baked into
             * the binary (C28). Vigil's cwd has no defs/. */
            if (load_embedded() != 0)
                return -1;
            g_loaded = 1;
            return 0;
        }
    }
    if (load_dir(dir) != 0)
        return -1;
    if (strlen(dir) >= sizeof g_dir) {
        fprintf(stderr, "hamlet: defs path too long\n");
        return -1;
    }
    memcpy(g_dir, dir, strlen(dir) + 1);
    g_loaded = 1;
    return 0;
}

const char *hamlet_defs_dir(void)
{
    return g_loaded && g_dir[0] != '\0' ? g_dir : NULL;
}

int hamlet_defs_kind_id(const char *name)
{
    int i;

    for (i = 0; i < g_nkind; i++) {
        if (strcmp(g_kind[i].name, name) == 0)
            return i;
    }
    return -1;
}

const hamlet_kind *hamlet_defs_kind(int id)
{
    if (id < 0 || id >= g_nkind)
        return NULL;
    return &g_kind[id];
}

int hamlet_defs_material_id(const char *name)
{
    return find_mat(name);
}

int hamlet_defs_material_count(void)
{
    return g_nmat;
}

const char *hamlet_defs_material_name(int id)
{
    return id >= 0 && id < g_nmat ? g_mat[id].name : NULL;
}

int hamlet_defs_material_density(int id)
{
    return id >= 0 && id < g_nmat ? g_mat[id].density : -1;
}

int hamlet_defs_material_weight(int id)
{
    return id >= 0 && id < g_nmat ? g_mat[id].weight : -1;
}

char hamlet_defs_material_glyph(int id)
{
    return id >= 0 && id < g_nmat ? g_mat[id].glyph : 0;
}

int hamlet_defs_material_plant(int id)
{
    if (id < 0 || id >= g_nmat)
        return -1;
    return g_mat[id].plant;
}

int hamlet_defs_flag_id(const char *name)
{
    int i;

    if (name == NULL)
        return -1;
    for (i = 0; i < g_nflag; i++) {
        if (strcmp(g_flag[i].name, name) == 0)
            return i;
    }
    return -1;
}

void hamlet_defs_apply_flag_adds(unsigned traits,
                                 int present[HAMLET_NNEED],
                                 int rate[HAMLET_NNEED],
                                 unsigned *actions)
{
    int i, n;

    if (present == NULL || rate == NULL || actions == NULL)
        return;
    for (i = 0; i < g_nflag; i++) {
        if ((traits & g_flag[i].bit) == 0)
            continue;
        for (n = 0; n < HAMLET_NNEED; n++) {
            if (!g_flag[i].need_present[n] || present[n])
                continue;
            present[n] = 1;
            rate[n] = g_flag[i].need_rate[n];
        }
        *actions |= g_flag[i].adds_action;
    }
}

int hamlet_defs_feat_id(const char *name)
{
    return find_named(g_feat, g_nfeat, name);
}

int hamlet_defs_calling_id(const char *name)
{
    return find_named(g_call, g_ncall, name);
}

int hamlet_defs_category_id(const char *name)
{
    int i;

    if (name == NULL)
        return -1;
    for (i = 0; i < g_ncat; i++) {
        if (strcmp(g_cat[i].name, name) == 0)
            return i;
    }
    return -1;
}

const hamlet_category *hamlet_defs_category(int id)
{
    if (id < 0 || id >= g_ncat)
        return NULL;
    return &g_cat[id];
}

int hamlet_defs_tile_id(const char *name)
{
    int i;

    if (name == NULL)
        return -1;
    for (i = 0; i < g_ntile; i++) {
        if (strcmp(g_tile[i].name, name) == 0)
            return i;
    }
    return -1;
}

const hamlet_tile *hamlet_defs_tile(int id)
{
    if (id < 0 || id >= g_ntile)
        return NULL;
    return &g_tile[id];
}

const hamlet_tile *hamlet_defs_tile_by_glyph(char glyph)
{
    int i;

    for (i = 0; i < g_ntile; i++) {
        if (g_tile[i].glyph == glyph)
            return &g_tile[i];
    }
    return NULL;
}
