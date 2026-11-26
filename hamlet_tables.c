/*
 * hamlet_tables.c -- parse the plate's tables into records (request
 * E1-01).
 * Provides: what hamlet_tables.h declares. Each table is read in the
 * house form of defs/ (blocks of "key value", a blank line or a full
 * line of comment between records), checked field by field, and then
 * checked against the others. The old seven tables are hamlet_defs.c's.
 * Assumptions: ISO C99, libc and POSIX fmemopen and open_memstream;
 * the files are small ASCII.
 */

/* Local Headers */
#include "hamlet_tables.h"
#include "hamlet_sha256.h"
#include "hamlet_tables_embed.h"
#include "vendor/athanor/chunk.h"

/* Standard Headers */
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

enum {
    LINE_CAP = 512,
    KEY_CAP = 32,
    VAL_CAP = 256,
    FIELD_MAX = 24,             /* lines in one record */
    TOK_CAP = 64,
    STOCK_MARK = '_'            /* how the map prints an empty stockpile
                                 * tile: no table's glyph may be it */
};

/* One line of a record, and one record, as text. */
typedef struct {
    char key[KEY_CAP];
    char val[VAL_CAP];
} field;

typedef struct {
    char name[HAMLET_DEFS_NAME];
    int nfield;
    field f[FIELD_MAX];
} record;

/* The loaded tables. Process-wide, as hamlet_defs.c's are. */
static int g_loaded;
static hamlet_tab_world g_world;
static hamlet_tab_time g_time;
static hamlet_form g_form[HAMLET_TAB_MAX];
static int g_nform;
static hamlet_node_kind g_node[HAMLET_TAB_MAX];
static int g_nnode;
static hamlet_verb g_verb[HAMLET_NDO];
static hamlet_edition g_edition[HAMLET_TAB_MAX];
static int g_nedition;
/* The marks, loaded apart (hamlet_marks_load). */
static int g_marks;
static hamlet_mark g_mark[HAMLET_TAB_MAX];
static int g_nmark;

static const char *const DO_NAME[HAMLET_NDO] = { "take", "lift", "put", "wait" };

/* The keys each table takes, in key order. hamlet_tables_schema
 * prints them and the sheet holds the .fields files to that. world
 * and time have a record for each subject, so their keys are written
 * record.field. */
static const char *const KEYS_WORLD[] = {
    "world", "chunk.edge", "kinds.air", "kinds.dirt", "kinds.sand",
    "kinds.stone", "kinds.water", "land.reach", "land.relief", "land.sea",
    "land.soil", "tile.edge", NULL
};
static const char *const KEYS_TIME[] = {
    "time", "day.seconds", "month.days", "tick.ms", "year.months", NULL
};
static const char *const KEYS_FORM[] = {
    "form", "matter", "size", "hands", "fixed", "glyph", "occupancy",
    "tags", "nutrition", NULL
};
static const char *const KEYS_NODE[] = {
    "node", "material", "amount", "piece", "work", "form", "grow", "ground",
    "wild", "bears", "glyph", NULL
};
static const char *const KEYS_VERB[] = {
    "verb", "stroke", "work", "time", NULL
};
static const char *const KEYS_EDITION[] = {
    "edition", "box", "kind", "founders", "stockpile", NULL
};
static const char *const KEYS_MARK[] = {
    "mark", "of", "shape", "size", "least", "depth", "fill", NULL
};

/* ---------------------------------------------------------------- */
/* Text                                                              */

static void trim(char *s)
{
    char *p = s, *e;

    while (*p == ' ' || *p == '\t')
        p++;
    if (p != s)
        memmove(s, p, strlen(p) + 1);
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' ||
                     e[-1] == '\n'))
        *--e = '\0';
}

/* A name of the tables: [a-z][a-z0-9_]*, and short enough to hold. */
static int good_name(const char *s)
{
    size_t i;

    if (s[0] < 'a' || s[0] > 'z')
        return 0;
    for (i = 1; s[i] != '\0'; i++) {
        if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') ||
              s[i] == '_'))
            return 0;
    }
    return i < HAMLET_DEFS_NAME;
}

static int parse_long(const char *s, long lo, long hi, long *out)
{
    char *end;
    long v;

    if (s == NULL || s[0] == '\0' || s[0] == '+')
        return -1;
    errno = 0;
    v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || errno == ERANGE || v < lo || v > hi)
        return -1;
    *out = v;
    return 0;
}

/* The n-th token of a line (from 0), or -1 when there are fewer. */
static int token(const char *val, int n, char *tok, size_t cap)
{
    const char *p = val;
    int i = 0;

    for (;;) {
        const char *b;
        size_t len;

        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '\0')
            return -1;
        b = p;
        while (*p != '\0' && *p != ' ' && *p != '\t')
            p++;
        len = (size_t)(p - b);
        if (i == n) {
            if (len >= cap)
                return -1;
            memcpy(tok, b, len);
            tok[len] = '\0';
            return 0;
        }
        i++;
    }
}

static int token_count(const char *val)
{
    char tok[VAL_CAP];
    int n = 0;

    while (token(val, n, tok, sizeof tok) == 0)
        n++;
    return n;
}

/* The value that follows a part's name on a line of named parts
 * ("spacing 2 share 600 wait -"), or -1 when the part is not there. */
static int part(const char *val, const char *name, char *tok, size_t cap)
{
    char t[TOK_CAP];
    int i;

    for (i = 0; token(val, i, t, sizeof t) == 0; i += 2) {
        if (strcmp(t, name) == 0)
            return token(val, i + 1, tok, cap);
    }
    return -1;
}

/* ---------------------------------------------------------------- */
/* Reading a table as text                                           */

static const char *embedded(const char *file)
{
    if (strcmp(file, "world.txt") == 0)
        return hamlet_embed_world;
    if (strcmp(file, "time.txt") == 0)
        return hamlet_embed_time;
    if (strcmp(file, "forms.txt") == 0)
        return hamlet_embed_forms;
    if (strcmp(file, "nodes.txt") == 0)
        return hamlet_embed_nodes;
    if (strcmp(file, "verbs.txt") == 0)
        return hamlet_embed_verbs;
    if (strcmp(file, "editions.txt") == 0)
        return hamlet_embed_editions;
    if (strcmp(file, "marks.txt") == 0)
        return hamlet_embed_marks;
    return NULL;
}

static FILE *open_table(const char *file)
{
    const char *dir = hamlet_defs_dir();
    char path[640];
    FILE *fp;
    int n;

    if (dir == NULL) {
        const char *text = embedded(file);

        fp = text == NULL ? NULL : fmemopen((void *)text, strlen(text), "r");
        if (fp == NULL)
            fprintf(stderr, "hamlet: cannot open embedded %s\n", file);
        return fp;
    }
    n = snprintf(path, sizeof path, "%s/%s", dir, file);
    fp = n < 0 || (size_t)n >= sizeof path ? NULL : fopen(path, "r");
    if (fp == NULL)
        fprintf(stderr, "hamlet: cannot open %s/%s\n", dir, file);
    return fp;
}

static int find_record(const record *recs, int n, const char *name)
{
    int i;

    for (i = 0; i < n; i++) {
        if (strcmp(recs[i].name, name) == 0)
            return i;
    }
    return -1;
}

/* Reads file into recs (room for HAMLET_TAB_MAX). word is the record
 * word that opens a record. 0 and *n on success. */
static int read_table(const char *file, const char *word, record *recs, int *n)
{
    char line[LINE_CAP];
    FILE *fp = open_table(file);
    int open = 0, rc = -1;

    *n = 0;
    if (fp == NULL)
        return -1;
    while (fgets(line, sizeof line, fp) != NULL) {
        size_t len = strlen(line);
        char *val;

        if (len == sizeof line - 1 && line[len - 1] != '\n' && !feof(fp)) {
            fprintf(stderr, "hamlet: line too long in %s\n", file);
            goto done;
        }
        trim(line);
        /* A blank line or a full line of comment ends the record. */
        if (line[0] == '\0' || line[0] == '#') {
            open = 0;
            continue;
        }
        val = line;
        while (*val != '\0' && *val != ' ' && *val != '\t')
            val++;
        if (*val != '\0') {
            *val++ = '\0';
            while (*val == ' ' || *val == '\t')
                val++;
        }
        if (strcmp(line, word) == 0) {
            if (!good_name(val)) {
                fprintf(stderr, "hamlet: bad %s name '%s'\n", word, val);
                goto done;
            }
            if (find_record(recs, *n, val) >= 0) {
                fprintf(stderr, "hamlet: duplicate %s '%s'\n", word, val);
                goto done;
            }
            if (*n >= HAMLET_TAB_MAX) {
                fprintf(stderr, "hamlet: too many records in %s\n", file);
                goto done;
            }
            memset(&recs[*n], 0, sizeof recs[*n]);
            memcpy(recs[*n].name, val, strlen(val) + 1);
            (*n)++;
            open = 1;
            continue;
        }
        if (!open) {
            fprintf(stderr, "hamlet: %s: field '%s' outside a record\n",
                    file, line);
            goto done;
        }
        {
            record *r = &recs[*n - 1];

            if (strlen(line) >= KEY_CAP || strlen(val) >= VAL_CAP ||
                r->nfield >= FIELD_MAX) {
                fprintf(stderr, "hamlet: %s '%s': a field does not fit\n",
                        word, r->name);
                goto done;
            }
            memcpy(r->f[r->nfield].key, line, strlen(line) + 1);
            memcpy(r->f[r->nfield].val, val, strlen(val) + 1);
            r->nfield++;
        }
    }
    rc = 0;
done:
    fclose(fp);
    return rc;
}

/* ---------------------------------------------------------------- */
/* Reading a record's fields                                         */

static const char *get(const record *r, const char *key)
{
    int i;

    for (i = 0; i < r->nfield; i++) {
        if (strcmp(r->f[i].key, key) == 0)
            return r->f[i].val;
    }
    return NULL;
}

/* Every key is one the table takes, and none but those in many[] is
 * written twice. */
static int check_keys(const char *word, const record *r,
                      const char *const *keys, const char *const *many)
{
    int i, j;

    for (i = 0; i < r->nfield; i++) {
        int known = 0, repeat = 0;

        for (j = 1; keys[j] != NULL; j++) {
            if (strcmp(r->f[i].key, keys[j]) == 0)
                known = 1;
        }
        if (!known) {
            fprintf(stderr, "hamlet: %s '%s': unknown key '%s'\n",
                    word, r->name, r->f[i].key);
            return -1;
        }
        for (j = 0; many != NULL && many[j] != NULL; j++) {
            if (strcmp(r->f[i].key, many[j]) == 0)
                repeat = 1;
        }
        for (j = 0; !repeat && j < i; j++) {
            if (strcmp(r->f[i].key, r->f[j].key) == 0) {
                fprintf(stderr, "hamlet: %s '%s': '%s' written twice\n",
                        word, r->name, r->f[i].key);
                return -1;
            }
        }
    }
    return 0;
}

static int bad(const char *word, const record *r, const char *what)
{
    fprintf(stderr, "hamlet: %s '%s': bad %s\n", word, r->name, what);
    return -1;
}

static int lacks(const char *word, const record *r, const char *what)
{
    fprintf(stderr, "hamlet: %s '%s': no %s\n", word, r->name, what);
    return -1;
}

/* A whole number that must be written. */
static int need_long(const char *word, const record *r, const char *key,
                     long lo, long hi, long *out)
{
    const char *v = get(r, key);

    if (v == NULL)
        return lacks(word, r, key);
    if (parse_long(v, lo, hi, out) != 0)
        return bad(word, r, key);
    return 0;
}

/* A whole number that may be left out or written "-": then 0. */
static int may_long(const char *word, const record *r, const char *key,
                    long lo, long hi, long *out)
{
    const char *v = get(r, key);

    *out = 0;
    if (v == NULL || strcmp(v, "-") == 0)
        return 0;
    if (parse_long(v, lo, hi, out) != 0)
        return bad(word, r, key);
    return 0;
}

/* One named part of a line that must be written; dash lets the part
 * be "-", which gives 0. The line must hold exactly nparts parts. */
static int need_part(const char *word, const record *r, const char *key,
                     const char *name, int nparts, long lo, long hi,
                     int dash, long *out)
{
    const char *v = get(r, key);
    char tok[TOK_CAP];

    if (v == NULL)
        return lacks(word, r, key);
    if (token_count(v) != 2 * nparts || part(v, name, tok, sizeof tok) != 0)
        return bad(word, r, key);
    if (dash && strcmp(tok, "-") == 0) {
        *out = 0;
        return 0;
    }
    if (parse_long(tok, lo, hi, out) != 0)
        return bad(word, r, key);
    return 0;
}

static int glyph_ok(char c)
{
    return c >= 0x21 && c <= 0x7e;
}

/* ---------------------------------------------------------------- */
/* The six tables                                                    */

static int load_world(record *recs)
{
    static const char *const names[] = { "chunk", "kinds", "land", "tile", NULL };
    int n, i, k;
    long v;

    if (read_table("world.txt", "world", recs, &n) != 0)
        return -1;
    for (i = 0; i < n; i++) {
        int known = 0;

        for (k = 0; names[k] != NULL; k++) {
            if (strcmp(recs[i].name, names[k]) == 0)
                known = 1;
        }
        if (!known) {
            fprintf(stderr, "hamlet: unknown world record '%s'\n",
                    recs[i].name);
            return -1;
        }
    }
    for (k = 0; names[k] != NULL; k++) {
        if (find_record(recs, n, names[k]) < 0) {
            fprintf(stderr, "hamlet: world.txt lacks world '%s'\n", names[k]);
            return -1;
        }
    }
    {
        static const char *const keys[] = { "world", "edge", NULL };
        const record *r = &recs[find_record(recs, n, "chunk")];

        if (check_keys("world", r, keys, NULL) != 0 ||
            need_long("world", r, "edge", 1, 1024, &v) != 0)
            return -1;
        g_world.chunk_edge = (int)v;
        if (g_world.chunk_edge * HAMLET_CELLS_PER_TILE != CHUNK_EDGE) {
            fprintf(stderr, "hamlet: world 'chunk': edge is not athanor's "
                    "chunk of %d cells, in tiles\n", CHUNK_EDGE);
            return -1;
        }
        r = &recs[find_record(recs, n, "tile")];
        if (check_keys("world", r, keys, NULL) != 0 ||
            need_long("world", r, "edge", 1, 100000, &v) != 0)
            return -1;
        g_world.tile_edge = (int)v;
        if (g_world.tile_edge != HAMLET_CELL_MM * HAMLET_CELLS_PER_TILE) {
            fprintf(stderr, "hamlet: world 'tile': edge is not %d of "
                    "athanor's cells of %d mm\n", HAMLET_CELLS_PER_TILE,
                    HAMLET_CELL_MM);
            return -1;
        }
    }
    {
        static const char *const keys[] = {
            "world", "reach", "relief", "sea", "soil", NULL
        };
        const record *r = &recs[find_record(recs, n, "land")];

        if (check_keys("world", r, keys, NULL) != 0 ||
            need_long("world", r, "reach", 2, 1024, &v) != 0)
            return -1;
        g_world.reach = (int)v;
        if (need_long("world", r, "relief", 0, 64, &v) != 0)
            return -1;
        g_world.relief = (int)v;
        if (need_long("world", r, "sea", 0, 64, &v) != 0)
            return -1;
        g_world.sea = (int)v;
        if (need_long("world", r, "soil", 1, 64, &v) != 0)
            return -1;
        g_world.soil = (int)v;
        /* The height is a smooth step between points reach apart, so
         * its steepest is 3 / 2 of (relief + 1) / reach to a tile.
         * Under 1, no two neighbours differ by more than a tile. */
        if (3 * (g_world.relief + 1) >= 2 * g_world.reach) {
            fprintf(stderr, "hamlet: world 'land': relief is too much for "
                    "reach: a bank would be over a tile\n");
            return -1;
        }
        if (g_world.sea > g_world.relief) {
            fprintf(stderr, "hamlet: world 'land': sea is over relief\n");
            return -1;
        }
    }
    {
        /* One line for each of athanor's kinds, under the name it has
         * there. */
        const char *keys[CHUNK_KINDS + 2];
        const record *r = &recs[find_record(recs, n, "kinds")];

        keys[0] = "world";
        for (k = 0; k < CHUNK_KINDS; k++)
            keys[k + 1] = chunk_kind_name(k);
        keys[CHUNK_KINDS + 1] = NULL;
        if (check_keys("world", r, keys, NULL) != 0)
            return -1;
        for (k = 0; k < CHUNK_KINDS; k++) {
            const char *m = get(r, chunk_kind_name(k));
            int id;

            if (m == NULL)
                return lacks("world", r, chunk_kind_name(k));
            id = hamlet_defs_material_id(m);
            if (id < 0) {
                fprintf(stderr, "hamlet: world 'kinds': no material '%s'\n",
                        m);
                return -1;
            }
            g_world.kind_material[k] = id;
            /* Whatever can be the top of a column is printed. */
            if (k != CHUNK_AIR && !glyph_ok(hamlet_defs_material_glyph(id))) {
                fprintf(stderr, "hamlet: world 'kinds': material '%s' has "
                        "no glyph\n", m);
                return -1;
            }
        }
    }
    return 0;
}

static int load_time(record *recs)
{
    static const char *const names[] = { "day", "month", "tick", "year", NULL };
    static const char *const field_of[] = { "seconds", "days", "ms", "months" };
    static const long hi[] = { 86400, 1000, 60000, 1000 };
    long v[4];
    int n, i, k;

    if (read_table("time.txt", "time", recs, &n) != 0)
        return -1;
    for (i = 0; i < n; i++) {
        int known = 0;

        for (k = 0; names[k] != NULL; k++) {
            if (strcmp(recs[i].name, names[k]) == 0)
                known = 1;
        }
        if (!known) {
            fprintf(stderr, "hamlet: unknown time record '%s'\n",
                    recs[i].name);
            return -1;
        }
    }
    for (k = 0; names[k] != NULL; k++) {
        const char *keys[3];
        int at = find_record(recs, n, names[k]);

        if (at < 0) {
            fprintf(stderr, "hamlet: time.txt lacks time '%s'\n", names[k]);
            return -1;
        }
        keys[0] = "time";
        keys[1] = field_of[k];
        keys[2] = NULL;
        if (check_keys("time", &recs[at], keys, NULL) != 0 ||
            need_long("time", &recs[at], field_of[k], 1, hi[k], &v[k]) != 0)
            return -1;
    }
    g_time.day_seconds = (int)v[0];
    g_time.month_days = (int)v[1];
    g_time.tick_ms = (int)v[2];
    g_time.year_months = (int)v[3];
    if ((long)g_time.day_seconds * 1000 % g_time.tick_ms != 0) {
        fprintf(stderr, "hamlet: time 'day': seconds is not a whole number "
                "of ticks\n");
        return -1;
    }
    g_time.ticks_per_day = (long)g_time.day_seconds * 1000 / g_time.tick_ms;
    return 0;
}

/* Seconds as ticks, or -1 when they are not a whole number of them. */
static long ticks_of(long seconds)
{
    long ms = seconds * 1000;

    return ms % g_time.tick_ms != 0 ? -1 : ms / g_time.tick_ms;
}

static int load_forms(record *recs)
{
    static const char *const many[] = { "matter", NULL };
    int n, i;

    if (read_table("forms.txt", "form", recs, &n) != 0)
        return -1;
    g_nform = 0;
    for (i = 0; i < n; i++) {
        const record *r = &recs[i];
        hamlet_form *f = &g_form[i];
        const char *v;
        long x, a;
        int j;

        memset(f, 0, sizeof *f);
        memcpy(f->name, r->name, sizeof f->name);
        if (check_keys("form", r, KEYS_FORM, many) != 0)
            return -1;
        f->material = -1;
        for (j = 0; j < r->nfield; j++) {
            char comp[TOK_CAP], mat[TOK_CAP], ml[TOK_CAP];

            if (strcmp(r->f[j].key, "matter") != 0)
                continue;
            v = r->f[j].val;
            if (f->material >= 0) {
                /* THING-4 allows several; no form needs two yet. */
                fprintf(stderr, "hamlet: form '%s': more than one matter "
                        "line is not built yet\n", r->name);
                return -1;
            }
            if (token_count(v) != 3 || token(v, 0, comp, sizeof comp) != 0 ||
                token(v, 1, mat, sizeof mat) != 0 ||
                token(v, 2, ml, sizeof ml) != 0 || !good_name(comp) ||
                parse_long(ml, 1, HAMLET_ML_PER_TILE, &a) != 0)
                return bad("form", r, "matter");
            f->material = hamlet_defs_material_id(mat);
            if (f->material < 0) {
                fprintf(stderr, "hamlet: form '%s': no material '%s'\n",
                        r->name, mat);
                return -1;
            }
            if (hamlet_defs_material_density(f->material) <= 0) {
                fprintf(stderr, "hamlet: form '%s': material '%s' has no "
                        "density\n", r->name, mat);
                return -1;
            }
            f->ml = a;
        }
        {
            /* The box of its size inside one tile, in millilitres:
             * each side in mm, and a thousand cubic mm to the ml. */
            long long box = 1;

            for (j = 0; j < 3; j++) {
                static const char *const axis[] = { "x", "y", "z" };

                if (need_part("form", r, "size", axis[j], 3, 1, 100000, 0,
                              &x) != 0)
                    return -1;
                f->size[j] = (int)x;
                box *= x > g_world.tile_edge ? g_world.tile_edge : x;
            }
            f->room_ml = (long)((box + 999) / 1000);
        }
        if (need_long("form", r, "hands", 0, 2, &x) != 0)
            return -1;
        f->hands = (int)x;
        if (need_long("form", r, "fixed", 0, 1, &x) != 0)
            return -1;
        f->fixed = (int)x;
        v = get(r, "glyph");
        if (v != NULL) {
            if (v[0] == '\0' || v[1] != '\0' || !glyph_ok(v[0]))
                return bad("form", r, "glyph");
            f->glyph = v[0];
        }
        /* occupancy may be left out (0). Stone writes 2; other item
         * forms write a PLACEHOLDER. */
        if (may_long("form", r, "occupancy", 1, 64, &x) != 0)
            return -1;
        f->occupancy = (int)x;
        v = get(r, "tags");
        if (v != NULL) {
            int ti, tn = token_count(v);

            for (ti = 0; ti < tn; ti++) {
                char tok[TOK_CAP];

                if (token(v, ti, tok, sizeof tok) != 0)
                    return bad("form", r, "tags");
                if (strcmp(tok, "Meat") == 0)
                    f->tags |= HAMLET_TAG_MEAT;
                else if (strcmp(tok, "Food") == 0)
                    f->tags |= HAMLET_TAG_FOOD;
                else if (strcmp(tok, "Raw") == 0)
                    f->tags |= HAMLET_TAG_RAW;
                else
                    return bad("form", r, "tags");
            }
        }
        if (may_long("form", r, "nutrition", 1, 1000000L, &x) != 0)
            return -1;
        f->nutrition = (int)x;
        g_nform = i + 1;
    }
    return 0;
}

static int load_nodes(record *recs)
{
    int n, i, j;

    if (read_table("nodes.txt", "node", recs, &n) != 0)
        return -1;
    g_nnode = 0;
    for (i = 0; i < n; i++) {
        const record *r = &recs[i];
        hamlet_node_kind *k = &g_node[i];
        const char *v;
        char tok[TOK_CAP];
        long x;

        memset(k, 0, sizeof *k);
        memcpy(k->name, r->name, sizeof k->name);
        if (check_keys("node", r, KEYS_NODE, NULL) != 0)
            return -1;

        v = get(r, "material");
        if (v == NULL)
            return lacks("node", r, "material");
        k->material = hamlet_defs_material_id(v);
        if (k->material < 0) {
            fprintf(stderr, "hamlet: node '%s': no material '%s'\n",
                    r->name, v);
            return -1;
        }
        if (hamlet_defs_material_density(k->material) <= 0) {
            fprintf(stderr, "hamlet: node '%s': material '%s' has no "
                    "density\n", r->name, v);
            return -1;
        }
        if (need_long("node", r, "amount", 1, 1000000000L, &x) != 0)
            return -1;
        k->amount = x;

        v = get(r, "form");
        if (v == NULL)
            return lacks("node", r, "form");
        k->form = hamlet_tab_form_id(v);
        if (k->form < 0) {
            fprintf(stderr, "hamlet: node '%s': no form '%s'\n", r->name, v);
            return -1;
        }
        k->rooted = g_form[k->form].fixed;
        if (!k->rooted && k->amount > HAMLET_ML_PER_TILE) {
            fprintf(stderr, "hamlet: node '%s': a loose node holds more "
                    "than a tile\n", r->name);
            return -1;
        }

        k->piece = -1;
        v = get(r, "piece");
        if (v != NULL && strcmp(v, "-") != 0) {
            const hamlet_form *p;

            k->piece = hamlet_tab_form_id(v);
            if (k->piece < 0) {
                fprintf(stderr, "hamlet: node '%s': no form '%s'\n",
                        r->name, v);
                return -1;
            }
            p = &g_form[k->piece];
            if (p->material != k->material) {
                fprintf(stderr, "hamlet: node '%s': its piece '%s' is not "
                        "of its material\n", r->name, v);
                return -1;
            }
            if (p->fixed || p->hands < 1 || !glyph_ok(p->glyph)) {
                fprintf(stderr, "hamlet: node '%s': its piece '%s' cannot "
                        "be carried or has no glyph\n", r->name, v);
                return -1;
            }
            if (k->amount % p->ml != 0) {
                fprintf(stderr, "hamlet: node '%s': amount is not a whole "
                        "number of pieces\n", r->name);
                return -1;
            }
            k->piece_ml = p->ml;
            k->pieces = k->amount / p->ml;
        }
        if (may_long("node", r, "work", 1, 1000000, &x) != 0)
            return -1;
        k->work = (int)x;
        if ((k->piece >= 0) != (k->work > 0)) {
            fprintf(stderr, "hamlet: node '%s': piece and work go "
                    "together\n", r->name);
            return -1;
        }
        if (k->work > 0) {
            long t = ticks_of(k->work);

            if (t < 0) {
                fprintf(stderr, "hamlet: node '%s': work is not a whole "
                        "number of ticks\n", r->name);
                return -1;
            }
            k->work_units = (long long)t * HAMLET_WORK_UNIT;
        }

        if (may_long("node", r, "grow", 1, 1000000, &x) != 0)
            return -1;
        k->grow = (int)x;
        if (may_long("node", r, "bears", 1, 1000000, &x) != 0)
            return -1;
        k->bears = (int)x;
        if (k->bears > 0 && k->piece < 0) {
            fprintf(stderr, "hamlet: node '%s': bears, and has no piece\n",
                    r->name);
            return -1;
        }

        v = get(r, "ground");
        if (v == NULL)
            return lacks("node", r, "ground");
        k->nground = token_count(v);
        if (k->nground < 1 || k->nground > HAMLET_TAB_GROUND)
            return bad("node", r, "ground");
        for (j = 0; j < k->nground; j++) {
            if (token(v, j, tok, sizeof tok) != 0)
                return bad("node", r, "ground");
            k->ground[j] = hamlet_defs_material_id(tok);
            if (k->ground[j] < 0) {
                fprintf(stderr, "hamlet: node '%s': no material '%s'\n",
                        r->name, tok);
                return -1;
            }
        }

        if (need_part("node", r, "wild", "spacing", 3, 0, 16, 0, &x) != 0)
            return -1;
        k->spacing = (int)x;
        if (need_part("node", r, "wild", "share", 3, 0, 1000, 0, &x) != 0)
            return -1;
        k->share = (int)x;
        if (need_part("node", r, "wild", "wait", 3, 1, 1000000, 1, &x) != 0)
            return -1;
        k->wait = (int)x;
        if ((k->wait > 0) != (k->grow > 0)) {
            fprintf(stderr, "hamlet: node '%s': what comes back grows, and "
                    "what grows comes back: wait and grow go together\n",
                    r->name);
            return -1;
        }
        if (k->grow > 0 && k->piece < 0) {
            fprintf(stderr, "hamlet: node '%s': grows, and has no piece to "
                    "grow by\n", r->name);
            return -1;
        }

        v = get(r, "glyph");
        if (v == NULL)
            return lacks("node", r, "glyph");
        if (token_count(v) != 2)
            return bad("node", r, "glyph");
        for (j = 0; j < 2; j++) {
            if (token(v, j, tok, sizeof tok) != 0 || tok[1] != '\0' ||
                !glyph_ok(tok[0]))
                return bad("node", r, "glyph");
            k->glyph[j] = tok[0];
        }
        g_nnode = i + 1;
    }
    return 0;
}

static int load_verbs(record *recs)
{
    int n, i, d;

    if (read_table("verbs.txt", "verb", recs, &n) != 0)
        return -1;
    memset(g_verb, 0, sizeof g_verb);
    for (i = 0; i < n; i++) {
        int known = 0;

        for (d = 0; d < HAMLET_NDO; d++) {
            if (strcmp(recs[i].name, DO_NAME[d]) == 0)
                known = 1;
        }
        if (!known) {
            fprintf(stderr, "hamlet: unknown verb '%s'\n", recs[i].name);
            return -1;
        }
    }
    for (d = 0; d < HAMLET_NDO; d++) {
        int at = find_record(recs, n, DO_NAME[d]);
        const record *r;
        hamlet_verb *v = &g_verb[d];
        long x, t;

        if (at < 0) {
            fprintf(stderr, "hamlet: verbs.txt lacks verb '%s'\n", DO_NAME[d]);
            return -1;
        }
        r = &recs[at];
        if (check_keys("verb", r, KEYS_VERB, NULL) != 0 ||
            may_long("verb", r, "stroke", 1, 3600, &x) != 0)
            return -1;
        v->stroke = (int)x;
        if (may_long("verb", r, "work", 1, 1000000, &x) != 0)
            return -1;
        v->work = (int)x;
        if (may_long("verb", r, "time", 1, 86400, &x) != 0)
            return -1;
        v->time = (int)x;
        /* wait lasts a time and changes nothing; the others are work.
         * take's work is its node's, lift's and put's are their own. */
        if (d == HAMLET_DO_WAIT ? (v->time == 0 || v->stroke != 0 ||
                                   v->work != 0)
                                : (v->stroke == 0 || v->time != 0 ||
                                   (v->work == 0) != (d == HAMLET_DO_TAKE))) {
            fprintf(stderr, "hamlet: verb '%s': wait writes time alone, "
                    "take writes stroke alone, lift and put write stroke "
                    "and work\n", r->name);
            return -1;
        }
        if (v->stroke > 0) {
            t = ticks_of(v->stroke);
            if (t < 1)
                return bad("verb", r, "stroke: not a whole number of ticks");
            v->stroke_ticks = (int)t;
        }
        if (v->work > 0) {
            t = ticks_of(v->work);
            if (t < 1)
                return bad("verb", r, "work: not a whole number of ticks");
            v->work_units = (long long)t * HAMLET_WORK_UNIT;
        }
        if (v->time > 0) {
            t = ticks_of(v->time);
            if (t < 1)
                return bad("verb", r, "time: not a whole number of ticks");
            v->time_ticks = (int)t;
        }
    }
    return 0;
}

static int load_editions(record *recs)
{
    int n, i, j;

    if (read_table("editions.txt", "edition", recs, &n) != 0)
        return -1;
    if (n < 1) {
        fprintf(stderr, "hamlet: editions.txt has no edition\n");
        return -1;
    }
    g_nedition = 0;
    for (i = 0; i < n; i++) {
        static const char *const side[] = { "east", "north", "up" };
        static const long most[] = { 1024, 1024, 64 };
        const record *r = &recs[i];
        hamlet_edition *e = &g_edition[i];
        const hamlet_kind *k;
        const char *v;
        long x;

        memset(e, 0, sizeof *e);
        memcpy(e->name, r->name, sizeof e->name);
        if (check_keys("edition", r, KEYS_EDITION, NULL) != 0)
            return -1;
        for (j = 0; j < 3; j++) {
            if (need_part("edition", r, "box", side[j], 3, j == 2 ? 2 : 1,
                          most[j], 0, &x) != 0)
                return -1;
            e->box[j] = (int)x;
        }
        if (e->box[2] % 2 != 0) {
            fprintf(stderr, "hamlet: edition '%s': box up is odd, and half "
                    "of it lies below the ground's lowest\n", r->name);
            return -1;
        }
        /* The land must fit the upper half, with a tile to stand in. */
        if (g_world.relief + 2 > e->box[2] / 2 * g_world.chunk_edge) {
            fprintf(stderr, "hamlet: edition '%s': box is too low for the "
                    "land's relief\n", r->name);
            return -1;
        }
        v = get(r, "kind");
        if (v == NULL)
            return lacks("edition", r, "kind");
        e->kind = hamlet_defs_kind_id(v);
        k = hamlet_defs_kind(e->kind);
        if (k == NULL) {
            fprintf(stderr, "hamlet: edition '%s': no kind '%s'\n",
                    r->name, v);
            return -1;
        }
        if (k->speed < 0 || k->step < 0 || k->room < 0 || k->carry < 0) {
            fprintf(stderr, "hamlet: edition '%s': kind '%s' lacks speed, "
                    "step, room or carry\n", r->name, v);
            return -1;
        }
        if (k->speed < 1 || (long)k->speed * g_time.tick_ms % 1000 != 0) {
            fprintf(stderr, "hamlet: edition '%s': the speed of kind '%s' "
                    "is not whole millimetres a tick\n", r->name, v);
            return -1;
        }
        e->mm_per_tick = (int)((long)k->speed * g_time.tick_ms / 1000);
        if (!(k->actions & HAMLET_ACT_TAKE) || !(k->actions & HAMLET_ACT_LIFT) ||
            !(k->actions & HAMLET_ACT_PUT)) {
            fprintf(stderr, "hamlet: edition '%s': kind '%s' cannot take, "
                    "lift and put\n", r->name, v);
            return -1;
        }
        if (need_long("edition", r, "founders", 1, 64, &x) != 0)
            return -1;
        e->founders = (int)x;
        if (need_part("edition", r, "stockpile", "north", 2, 1, 2, 0, &x) != 0)
            return -1;
        e->stock_north = (int)x;
        if (need_part("edition", r, "stockpile", "east", 2, 1, 64, 0, &x) != 0)
            return -1;
        e->stock_east = (int)x;
        g_nedition = i + 1;
    }
    return 0;
}

/* No two things the map can print are printed alike. */
static int check_glyphs(void)
{
    char seen[128];
    const char *who[128];
    int i, k;

    memset(seen, 0, sizeof seen);
    seen[STOCK_MARK] = 1;
    who[STOCK_MARK] = "an empty stockpile tile";
    for (k = 0; k < CHUNK_KINDS; k++) {
        int id = g_world.kind_material[k];
        char c = hamlet_defs_material_glyph(id);

        if (k == CHUNK_AIR)
            continue;
        /* Two of athanor's kinds may be one material. */
        if (seen[(int)c] &&
            strcmp(who[(int)c], hamlet_defs_material_name(id)) != 0) {
            fprintf(stderr, "hamlet: the glyph '%c' of material '%s' is "
                    "also that of %s\n", c, hamlet_defs_material_name(id),
                    who[(int)c]);
            return -1;
        }
        seen[(int)c] = 1;
        who[(int)c] = hamlet_defs_material_name(id);
    }
    for (i = 0; i < g_nform; i++) {
        char c = g_form[i].glyph;

        if (c == 0)
            continue;
        if (seen[(int)c]) {
            fprintf(stderr, "hamlet: the glyph '%c' of form '%s' is also "
                    "that of %s\n", c, g_form[i].name, who[(int)c]);
            return -1;
        }
        seen[(int)c] = 1;
        who[(int)c] = g_form[i].name;
    }
    for (i = 0; i < g_nnode; i++) {
        int j;

        for (j = 0; j < 2; j++) {
            char c = g_node[i].glyph[j];

            if (j == 1 && c == g_node[i].glyph[0])
                continue;
            if (seen[(int)c]) {
                fprintf(stderr, "hamlet: the glyph '%c' of node '%s' is "
                        "also that of %s\n", c, g_node[i].name, who[(int)c]);
                return -1;
            }
            seen[(int)c] = 1;
            who[(int)c] = g_node[i].name;
        }
    }
    for (i = 0; i < g_nedition; i++) {
        const hamlet_kind *k2 = hamlet_defs_kind(g_edition[i].kind);
        char c = k2->glyph;

        if (seen[(int)c] && strcmp(who[(int)c], k2->name) != 0) {
            fprintf(stderr, "hamlet: the glyph '%c' of kind '%s' is also "
                    "that of %s\n", c, k2->name, who[(int)c]);
            return -1;
        }
        seen[(int)c] = 1;
        who[(int)c] = k2->name;
    }
    return 0;
}

/* ---------------------------------------------------------------- */
/* The marks                                                         */

static const hamlet_mark *mark_of(int of, int ref)
{
    int i;

    for (i = 0; i < g_nmark; i++) {
        if (g_mark[i].of == of &&
            (of == HAMLET_MARK_STOCK || g_mark[i].ref == ref))
            return &g_mark[i];
    }
    return NULL;
}

/* A mark's subject: what it draws, and of which record. */
static int mark_subject(const record *r, hamlet_mark *m)
{
    const char *v = get(r, "of"), *table = NULL;
    char what[TOK_CAP], name[TOK_CAP], state[TOK_CAP];
    int n;

    if (v == NULL)
        return lacks("mark", r, "of");
    n = token_count(v);
    what[0] = name[0] = state[0] = '\0';
    if (n < 1 || n > 3 || token(v, 0, what, sizeof what) != 0 ||
        (n > 1 && token(v, 1, name, sizeof name) != 0) ||
        (n > 2 && token(v, 2, state, sizeof state) != 0))
        return bad("mark", r, "of");
    m->ref = -1;
    if (strcmp(what, "stock") == 0 && n == 1) {
        m->of = HAMLET_MARK_STOCK;
        return 0;
    }
    if (strcmp(what, "ground") == 0 && n == 2) {
        m->of = HAMLET_MARK_GROUND;
        m->ref = hamlet_defs_material_id(name);
        table = "material";
    } else if (strcmp(what, "node") == 0 && n == 3 &&
               (strcmp(state, "full") == 0 || strcmp(state, "bare") == 0)) {
        m->of = state[0] == 'f' ? HAMLET_MARK_NODE_FULL
                                : HAMLET_MARK_NODE_BARE;
        m->ref = hamlet_tab_node_id(name);
        table = "node";
    } else if (strcmp(what, "thing") == 0 && n == 2) {
        m->of = HAMLET_MARK_THING;
        m->ref = hamlet_tab_form_id(name);
        table = "form";
    } else if (strcmp(what, "held") == 0 && n == 2) {
        m->of = HAMLET_MARK_HELD;
        m->ref = hamlet_tab_form_id(name);
        table = "form";
    } else if (strcmp(what, "creature") == 0 && n == 2) {
        m->of = HAMLET_MARK_CREATURE;
        m->ref = hamlet_defs_kind_id(name);
        table = "kind";
    } else {
        return bad("mark", r, "of");
    }
    if (m->ref < 0) {
        fprintf(stderr, "hamlet: mark '%s': no %s '%s'\n", r->name, table,
                name);
        return -1;
    }
    return 0;
}

/* Six hex digits as 0xRRGGBB. */
static int parse_fill(const char *v, unsigned long *out)
{
    unsigned long rgb = 0;
    int i;

    if (v == NULL || strlen(v) != 6)
        return -1;
    for (i = 0; i < 6; i++) {
        char c = v[i];
        int d = c >= '0' && c <= '9' ? c - '0' :
                c >= 'A' && c <= 'F' ? c - 'A' + 10 :
                c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;

        if (d < 0)
            return -1;
        rgb = rgb * 16 + (unsigned long)d;
    }
    *out = rgb;
    return 0;
}

static int no_mark(const char *what, const char *name)
{
    fprintf(stderr, "hamlet: marks.txt has no mark of %s%s%s\n", what,
            name != NULL ? " " : "", name != NULL ? name : "");
    return -1;
}

static int load_marks(record *recs)
{
    int n, i, j, k;

    if (read_table("marks.txt", "mark", recs, &n) != 0)
        return -1;
    g_nmark = 0;
    for (i = 0; i < n; i++) {
        const record *r = &recs[i];
        hamlet_mark *m = &g_mark[i];
        const char *v;
        int tile;
        long x;

        memset(m, 0, sizeof *m);
        memcpy(m->name, r->name, sizeof m->name);
        if (check_keys("mark", r, KEYS_MARK, NULL) != 0 ||
            mark_subject(r, m) != 0)
            return -1;
        if (mark_of(m->of, m->ref) != NULL) {
            fprintf(stderr, "hamlet: mark '%s': draws what mark '%s' "
                    "draws\n", r->name, mark_of(m->of, m->ref)->name);
            return -1;
        }
        tile = m->of == HAMLET_MARK_GROUND || m->of == HAMLET_MARK_STOCK;
        v = get(r, "shape");
        if (v == NULL)
            return lacks("mark", r, "shape");
        if (strcmp(v, "disc") == 0)
            m->shape = HAMLET_SHAPE_DISC;
        else if (strcmp(v, "rect") == 0)
            m->shape = HAMLET_SHAPE_RECT;
        else
            return bad("mark", r, "shape");
        if (tile && m->shape != HAMLET_SHAPE_RECT) {
            fprintf(stderr, "hamlet: mark '%s': ground and stock are "
                    "rect\n", r->name);
            return -1;
        }
        v = get(r, "size");
        if (v == NULL || strcmp(v, "-") == 0) {
            if (!tile)
                return lacks("mark", r, "size");
        } else {
            static const char *const side[] = { "x", "y", "z" };

            if (tile) {
                fprintf(stderr, "hamlet: mark '%s': ground and stock are "
                        "their tiles, and write no size\n", r->name);
                return -1;
            }
            for (j = 0; j < 3; j++) {
                if (need_part("mark", r, "size", side[j], 3, 100,
                              j == 2 ? 8000 : 4000, 0, &x) != 0)
                    return -1;
                if (x % 100 != 0) {
                    fprintf(stderr, "hamlet: mark '%s': size is not in "
                            "whole hundreds of millimetres\n", r->name);
                    return -1;
                }
                m->size[j] = (int)x;
            }
        }
        if (may_long("mark", r, "least", 100, 4000, &x) != 0)
            return -1;
        if (x != 0 && (x > m->size[0] ||
                       (m->of != HAMLET_MARK_THING &&
                        m->of != HAMLET_MARK_NODE_FULL))) {
            fprintf(stderr, "hamlet: mark '%s': least is for a thing or a "
                    "full node, and is no more than size x\n", r->name);
            return -1;
        }
        m->least = (int)x;
        if (need_long("mark", r, "depth", 0, 15, &x) != 0)
            return -1;
        m->depth = (int)x;
        v = get(r, "fill");
        if (v == NULL)
            return lacks("mark", r, "fill");
        if (parse_fill(v, &m->fill) != 0)
            return bad("mark", r, "fill");
        g_nmark = i + 1;
    }
    /* Everything the plate can show has its mark. */
    for (k = 0; k < CHUNK_KINDS; k++) {
        int id = g_world.kind_material[k];

        if (k != CHUNK_AIR && mark_of(HAMLET_MARK_GROUND, id) == NULL)
            return no_mark("ground", hamlet_defs_material_name(id));
    }
    if (mark_of(HAMLET_MARK_STOCK, -1) == NULL)
        return no_mark("stock", NULL);
    for (i = 0; i < g_nnode; i++) {
        if (mark_of(HAMLET_MARK_NODE_FULL, i) == NULL) {
            fprintf(stderr, "hamlet: marks.txt has no mark of node %s "
                    "full\n", g_node[i].name);
            return -1;
        }
        if (g_node[i].piece < 0)
            continue;
        if (mark_of(HAMLET_MARK_NODE_BARE, i) == NULL) {
            fprintf(stderr, "hamlet: marks.txt has no mark of node %s "
                    "bare\n", g_node[i].name);
            return -1;
        }
        if (mark_of(HAMLET_MARK_THING, g_node[i].piece) == NULL)
            return no_mark("thing", g_form[g_node[i].piece].name);
        if (mark_of(HAMLET_MARK_HELD, g_node[i].piece) == NULL)
            return no_mark("held", g_form[g_node[i].piece].name);
    }
    for (i = 0; i < g_nedition; i++) {
        if (mark_of(HAMLET_MARK_CREATURE, g_edition[i].kind) == NULL)
            return no_mark("creature",
                           hamlet_defs_kind(g_edition[i].kind)->name);
    }
    return 0;
}

int hamlet_marks_load(void)
{
    record *recs;
    int rc;

    if (g_marks)
        return 0;
    if (hamlet_tables_load() != 0)
        return -1;
    recs = malloc(HAMLET_TAB_MAX * sizeof *recs);
    if (recs == NULL) {
        fprintf(stderr, "hamlet: out of memory reading the marks\n");
        return -1;
    }
    rc = load_marks(recs);
    free(recs);
    if (rc != 0) {
        g_nmark = 0;
        return -1;
    }
    g_marks = 1;
    return 0;
}

int hamlet_tab_mark_count(void)
{
    return g_marks ? g_nmark : 0;
}

const hamlet_mark *hamlet_tab_mark(int id)
{
    return g_marks && id >= 0 && id < g_nmark ? &g_mark[id] : NULL;
}

const hamlet_mark *hamlet_tab_mark_of(int of, int ref)
{
    return g_marks ? mark_of(of, ref) : NULL;
}

/* ---------------------------------------------------------------- */
/* Loading the six                                                   */

int hamlet_tables_load(void)
{
    record *recs;
    int rc = -1;

    if (g_loaded)
        return 0;
    if (hamlet_defs_load(NULL) != 0)
        return -1;
    recs = malloc(HAMLET_TAB_MAX * sizeof *recs);
    if (recs == NULL) {
        fprintf(stderr, "hamlet: out of memory reading the tables\n");
        return -1;
    }
    g_nform = g_nnode = g_nedition = 0;
    if (load_world(recs) == 0 && load_time(recs) == 0 &&
        load_forms(recs) == 0 && load_nodes(recs) == 0 &&
        load_verbs(recs) == 0 && load_editions(recs) == 0 &&
        check_glyphs() == 0)
        rc = 0;
    free(recs);
    if (rc != 0) {
        g_nform = g_nnode = g_nedition = 0;
        return -1;
    }
    g_loaded = 1;
    return 0;
}

/* ---------------------------------------------------------------- */
/* The records                                                       */

const hamlet_tab_world *hamlet_tab_world_get(void)
{
    return g_loaded ? &g_world : NULL;
}

const hamlet_tab_time *hamlet_tab_time_get(void)
{
    return g_loaded ? &g_time : NULL;
}

int hamlet_tab_form_count(void)
{
    return g_nform;
}

const hamlet_form *hamlet_tab_form(int id)
{
    return id >= 0 && id < g_nform ? &g_form[id] : NULL;
}

/* Also used while the tables load, so it reads what is there so far. */
int hamlet_tab_form_id(const char *name)
{
    int i;

    for (i = 0; name != NULL && i < g_nform; i++) {
        if (strcmp(g_form[i].name, name) == 0)
            return i;
    }
    return -1;
}

int hamlet_tab_node_count(void)
{
    return g_loaded ? g_nnode : 0;
}

const hamlet_node_kind *hamlet_tab_node(int id)
{
    return g_loaded && id >= 0 && id < g_nnode ? &g_node[id] : NULL;
}

int hamlet_tab_node_id(const char *name)
{
    int i;

    for (i = 0; g_loaded && name != NULL && i < g_nnode; i++) {
        if (strcmp(g_node[i].name, name) == 0)
            return i;
    }
    return -1;
}

const hamlet_verb *hamlet_tab_verb(int verb)
{
    return g_loaded && verb >= 0 && verb < HAMLET_NDO ? &g_verb[verb] : NULL;
}

const char *hamlet_tab_verb_name(int verb)
{
    return verb >= 0 && verb < HAMLET_NDO ? DO_NAME[verb] : NULL;
}

int hamlet_tab_edition_count(void)
{
    return g_loaded ? g_nedition : 0;
}

const hamlet_edition *hamlet_tab_edition(int id)
{
    return g_loaded && id >= 0 && id < g_nedition ? &g_edition[id] : NULL;
}

int hamlet_tab_edition_id(const char *name)
{
    int i;

    for (i = 0; g_loaded && name != NULL && i < g_nedition; i++) {
        if (strcmp(g_edition[i].name, name) == 0)
            return i;
    }
    return -1;
}

int hamlet_tab_glide_mm_s(int kind)
{
    const hamlet_kind *k = hamlet_defs_kind(kind);

    return k != NULL && k->speed > 0 ? k->speed : 0;
}

/* ---------------------------------------------------------------- */
/* The tables as text                                                */

static const char *mat(int id)
{
    const char *s = hamlet_defs_material_name(id);

    return s == NULL ? "-" : s;
}

void hamlet_tables_write(FILE *out)
{
    int i, j;

    if (!g_loaded)
        return;
    fprintf(out, "hamlet-tables 1\n");
    fprintf(out, "world tile edge %d\n", g_world.tile_edge);
    fprintf(out, "world chunk edge %d\n", g_world.chunk_edge);
    fprintf(out, "world land reach %d relief %d sea %d soil %d\n",
            g_world.reach, g_world.relief, g_world.sea, g_world.soil);
    for (i = 0; i < CHUNK_KINDS; i++)
        fprintf(out, "world kinds %s %s\n", chunk_kind_name(i),
                mat(g_world.kind_material[i]));
    fprintf(out, "time tick ms %d\n", g_time.tick_ms);
    fprintf(out, "time day seconds %d\n", g_time.day_seconds);
    fprintf(out, "time month days %d\n", g_time.month_days);
    fprintf(out, "time year months %d\n", g_time.year_months);
    /* Of materials, what the plate reads: the density of whatever a
     * form or a node is made of, and the glyph of the ground's. */
    for (i = 0; i < hamlet_defs_material_count(); i++) {
        char c = hamlet_defs_material_glyph(i);

        fprintf(out, "material %s density %d glyph %c\n", mat(i),
                hamlet_defs_material_density(i), glyph_ok(c) ? c : '-');
    }
    for (i = 0; i < g_nform; i++) {
        const hamlet_form *f = &g_form[i];

        fprintf(out, "form %s matter %s %ld size %d %d %d hands %d fixed %d "
                "glyph %c\n", f->name, mat(f->material), f->ml, f->size[0],
                f->size[1], f->size[2], f->hands, f->fixed,
                f->glyph ? f->glyph : '-');
    }
    for (i = 0; i < g_nnode; i++) {
        const hamlet_node_kind *k = &g_node[i];

        fprintf(out, "node %s material %s amount %ld piece %s work %d form "
                "%s grow %d ground", k->name, mat(k->material), k->amount,
                k->piece < 0 ? "-" : g_form[k->piece].name, k->work,
                g_form[k->form].name, k->grow);
        for (j = 0; j < k->nground; j++)
            fprintf(out, " %s", mat(k->ground[j]));
        fprintf(out, " wild %d %d %d bears %d glyph %c %c\n", k->spacing,
                k->share, k->wait, k->bears, k->glyph[0], k->glyph[1]);
    }
    for (i = 0; i < HAMLET_NDO; i++)
        fprintf(out, "verb %s stroke %d work %d time %d\n", DO_NAME[i],
                g_verb[i].stroke, g_verb[i].work, g_verb[i].time);
    for (i = 0; i < g_nedition; i++) {
        const hamlet_edition *e = &g_edition[i];
        const hamlet_kind *k = hamlet_defs_kind(e->kind);

        fprintf(out, "edition %s box %d %d %d founders %d stockpile %d %d\n",
                e->name, e->box[0], e->box[1], e->box[2], e->founders,
                e->stock_north, e->stock_east);
        fprintf(out, "edition %s kind %s glyph %c speed %d step %d room %d "
                "carry %d\n", e->name, k->name, k->glyph, k->speed, k->step,
                k->room, k->carry);
    }
}

void hamlet_tables_sha256(char hex[65])
{
    char *text = NULL;
    size_t len = 0;
    FILE *mem = open_memstream(&text, &len);

    hex[0] = '\0';
    if (mem == NULL)
        return;
    hamlet_tables_write(mem);
    if (fclose(mem) == 0 && text != NULL)
        hamlet_sha256_of(text, len, hex);
    free(text);
}

void hamlet_tables_schema(FILE *out)
{
    static const struct {
        const char *table;
        const char *const *keys;
    } all[] = {
        { "world", KEYS_WORLD }, { "time", KEYS_TIME }, { "forms", KEYS_FORM },
        { "nodes", KEYS_NODE }, { "verbs", KEYS_VERB },
        { "editions", KEYS_EDITION }, { "marks", KEYS_MARK }
    };
    size_t t;
    int i;

    for (t = 0; t < sizeof all / sizeof all[0]; t++) {
        for (i = 0; all[t].keys[i] != NULL; i++)
            fprintf(out, "%s %s\n", all[t].table, all[t].keys[i]);
    }
}

/* ---------------------------------------------------------------- */
/* The calendar                                                      */

long long hamlet_cal_day(long long tick)
{
    if (!g_loaded || tick < 0)
        return 0;
    return tick / g_time.ticks_per_day;
}

long long hamlet_cal_day_tick(long long day)
{
    if (!g_loaded || day < 0)
        return 0;
    return day * g_time.ticks_per_day;
}

void hamlet_cal_date(long long tick, hamlet_date *out)
{
    long long day, month;
    long s;

    memset(out, 0, sizeof *out);
    out->year = 1;
    out->month = 1;
    out->day = 1;
    if (!g_loaded || tick < 0)
        return;
    day = tick / g_time.ticks_per_day;
    /* The time of day: the share of the day gone, of 86,400 seconds. */
    s = (long)((tick % g_time.ticks_per_day) * 86400 / g_time.ticks_per_day);
    out->hour = (int)(s / 3600);
    out->minute = (int)(s % 3600 / 60);
    out->second = (int)(s % 60);
    month = day / g_time.month_days;
    out->day = (int)(day % g_time.month_days) + 1;
    out->month = (int)(month % g_time.year_months) + 1;
    out->year = month / g_time.year_months + 1;
}

long long hamlet_cal_tick(const hamlet_date *d)
{
    long long day, s, num;

    if (!g_loaded || d->year < 1 || d->month < 1 ||
        d->month > g_time.year_months || d->day < 1 ||
        d->day > g_time.month_days || d->hour < 0 || d->hour > 23 ||
        d->minute < 0 || d->minute > 59 || d->second < 0 || d->second > 59)
        return -1;
    day = ((d->year - 1) * g_time.year_months + (d->month - 1)) *
          g_time.month_days + (d->day - 1);
    s = (long long)d->hour * 3600 + d->minute * 60 + d->second;
    /* The first tick whose time of day is not before s. */
    num = s * g_time.ticks_per_day;
    return day * g_time.ticks_per_day + (num + 86399) / 86400;
}

void hamlet_cal_stamp(long long tick, char *buf, size_t cap)
{
    hamlet_date d;

    hamlet_cal_date(tick, &d);
    snprintf(buf, cap, "%lld-%02d-%02d %02d:%02d:%02d", d.year, d.month,
             d.day, d.hour, d.minute, d.second);
}

int hamlet_tab_occupancy(int form)
{
    const hamlet_form *f = hamlet_tab_form(form);

    if (f == NULL)
        return 0;
    return f->occupancy > 0 ? f->occupancy : 1;
}

int hamlet_tab_form_has_tag(int form, unsigned tag)
{
    const hamlet_form *f = hamlet_tab_form(form);

    return f != NULL && tag != 0 && (f->tags & tag) == tag;
}

int hamlet_tab_form_bulk_density_milli(int form)
{
    const hamlet_form *f = hamlet_tab_form(form);
    int w, occ;

    if (f == NULL || f->material < 0)
        return -1;
    occ = f->occupancy;
    if (occ < 1)
        return -1;
    w = hamlet_defs_material_weight(f->material);
    if (w < 0)
        return -1;
    /* density = weight / occupancy, in thousandths. */
    return (int)((w * 1000L) / occ);
}
