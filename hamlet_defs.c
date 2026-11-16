/*
 * hamlet_defs.c -- parse vendored defs/ tables into id tables.
 * Assumptions: ISO C99 and libc; files are small ASCII key/value
 * blocks as described in hamlet-design/defs and lexicon.proposal.md.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hamlet_defs.h"

typedef struct {
    char name[HAMLET_DEFS_NAME];
} named;

typedef struct {
    char name[HAMLET_DEFS_NAME];
    char parent[HAMLET_DEFS_NAME];
    int has_parent;
    int has_attr;
    int attr[HAMLET_NATTR];
    int has_flags;
    unsigned flags;
    unsigned flags_remove;
    int has_glyph;
    char glyph;
    int resolved;
} kind_raw;

static int g_loaded;
static int g_nkind, g_nmat, g_nfeat, g_ncall, g_ncat, g_ntile;
static kind_raw g_raw[HAMLET_DEFS_MAX];
static hamlet_kind g_kind[HAMLET_DEFS_MAX];
static named g_mat[HAMLET_DEFS_MAX];
static named g_feat[HAMLET_DEFS_MAX];
static named g_call[HAMLET_DEFS_MAX];
static hamlet_category g_cat[HAMLET_DEFS_MAX];
static hamlet_tile g_tile[HAMLET_DEFS_MAX];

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
    for (tok = strtok_r(buf, " \t", &save); tok != NULL;
         tok = strtok_r(NULL, " \t", &save)) {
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

static int parse_attr(const char *val, int *attr)
{
    char buf[256], *tok, *save;
    int seen = 0;

    if (val == NULL || strlen(val) >= sizeof buf)
        return -1;
    memcpy(buf, val, strlen(val) + 1);
    tok = strtok_r(buf, " \t", &save);
    while (tok != NULL) {
        char *num;
        int idx, v;
        idx = attr_index(tok);
        num = strtok_r(NULL, " \t", &save);
        if (idx < 0 || num == NULL)
            return -1;
        v = atoi(num);
        if (v < 0 || v > 20)
            return -1;
        attr[idx] = v;
        seen++;
        tok = strtok_r(NULL, " \t", &save);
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
    int open = 0;

    memset(&cur, 0, sizeof cur);
    while (fgets(line, sizeof line, fp) != NULL) {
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
                fprintf(stderr, "hamlet: bad kind name\n");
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
            if (parse_attr(val, cur.attr) != 0) {
                fprintf(stderr, "hamlet: bad attr for '%s'\n", cur.name);
                return -1;
            }
            cur.has_attr = 1;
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
        }
        /* other keys (body, organ, need, ...) are accepted and ignored */
    }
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
    r = &g_raw[id];
    k = &g_kind[id];
    memset(k, 0, sizeof *k);
    if (copy_name(k->name, r->name) != 0)
        return -1;
    if (r->parent[0] == '\0') {
        int i;
        k->parent = -1;
        for (i = 0; i < HAMLET_NATTR; i++)
            k->attr[i] = r->has_attr ? r->attr[i] : 10;
        k->flags = r->flags & ~r->flags_remove;
        k->glyph = r->has_glyph ? r->glyph : '?';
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
    if (r->has_attr) {
        int i;
        for (i = 0; i < HAMLET_NATTR; i++)
            k->attr[i] = r->attr[i];
    }
    if (r->has_flags) {
        k->flags |= r->flags;
        k->flags &= ~r->flags_remove;
    }
    if (r->has_glyph)
        k->glyph = r->glyph;
    r->resolved = 1;
    return 0;
}

static int parse_named_file(FILE *fp, named *tab, int *n, const char *type,
                            const char *what)
{
    char line[512];
    char cur[HAMLET_DEFS_NAME];
    int open = 0;

    cur[0] = '\0';
    while (fgets(line, sizeof line, fp) != NULL) {
        char *key, *val;
        if (skip_line(line)) {
            open = 0;
            cur[0] = '\0';
            continue;
        }
        if (!split_kv(line, &key, &val))
            continue;
        if (strcmp(key, type) == 0) {
            if (add_named(tab, n, val, what) < 0)
                return -1;
            if (copy_name(cur, val) != 0)
                return -1;
            open = 1;
        } else if (!open) {
            fprintf(stderr, "hamlet: %s field '%s' outside a record\n",
                    what, key);
            return -1;
        }
        /* other keys ignored */
        (void)cur;
    }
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
    int open = 0;

    memset(&cur, 0, sizeof cur);
    while (fgets(line, sizeof line, fp) != NULL) {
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
        }
    }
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
    int open = 0, has_mat = 0;
    char matname[HAMLET_DEFS_NAME];

    memset(&cur, 0, sizeof cur);
    cur.material = -1;
    matname[0] = '\0';
    while (fgets(line, sizeof line, fp) != NULL) {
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
        }
    }
    if (open) {
        if (has_mat)
            cur.material = hamlet_defs_material_id(matname);
        if (g_ntile >= HAMLET_DEFS_MAX)
            return -1;
        g_tile[g_ntile++] = cur;
    }
    return 0;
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

static int load_dir(const char *dir)
{
    FILE *fp;
    int i;

    g_nkind = g_nmat = g_nfeat = g_ncall = g_ncat = g_ntile = 0;
    memset(g_raw, 0, sizeof g_raw);
    memset(g_kind, 0, sizeof g_kind);
    memset(g_cat, 0, sizeof g_cat);
    memset(g_tile, 0, sizeof g_tile);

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

    fp = open_def(dir, "materials.txt");
    if (!fp) {
        fprintf(stderr, "hamlet: cannot open %s/materials.txt\n", dir);
        return -1;
    }
    if (parse_named_file(fp, g_mat, &g_nmat, "material", "material") != 0) {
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
    if (parse_named_file(fp, g_feat, &g_nfeat, "feat", "feat") != 0) {
        fclose(fp);
        return -1;
    }
    fclose(fp);

    fp = open_def(dir, "callings.txt");
    if (!fp) {
        fprintf(stderr, "hamlet: cannot open %s/callings.txt\n", dir);
        return -1;
    }
    if (parse_named_file(fp, g_call, &g_ncall, "calling", "calling") != 0) {
        fclose(fp);
        return -1;
    }
    fclose(fp);

    if (g_nkind < 1 || strcmp(g_raw[0].name, "tabula_rasa") != 0) {
        fprintf(stderr, "hamlet: kinds.txt must start with tabula_rasa\n");
        return -1;
    }
    for (i = 0; i < g_nkind; i++) {
        if (resolve_kind(i) != 0)
            return -1;
    }
    return 0;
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
        else
            dir = "defs";
    }
    if (load_dir(dir) != 0)
        return -1;
    g_loaded = 1;
    return 0;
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
    return find_named(g_mat, g_nmat, name);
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
