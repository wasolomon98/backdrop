/*
 * test/defs_load.c -- the lexicon tables load and resolve to ids, and
 * bad tables are refused by name.
 * Compiled by test.sh; not part of the hamlet binary.
 *
 * The loader keeps the first tables that load, so a process can test
 * one good load only. Refusals leave nothing loaded and may be
 * repeated; each mode below ends in at most one good load.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "hamlet_defs.h"

static const char *g_src;
static char g_tmp[256];
static char g_err[4096];        /* what the last load wrote to stderr */

static int write_file(const char *path, const char *mode, const char *body)
{
    FILE *fp = fopen(path, mode);

    if (fp == NULL)
        return -1;
    fputs(body, fp);
    return fclose(fp) == 0 ? 0 : -1;
}

/* dst = dir "/" name tail. 0 if it fit, -1 if it was cut short. */
static int join(char *dst, size_t cap, const char *dir, const char *name,
                const char *tail)
{
    int n = snprintf(dst, cap, "%s/%s%s", dir, name, tail);

    return (n < 0 || (size_t)n >= cap) ? -1 : 0;
}

static int copy_one(const char *src_dir, const char *dst_dir, const char *name)
{
    char from[256], to[256], buf[4096];
    FILE *in, *out;
    size_t n;

    if (join(from, sizeof from, src_dir, name, "") != 0 ||
        join(to, sizeof to, dst_dir, name, "") != 0)
        return -1;
    in = fopen(from, "r");
    out = fopen(to, "w");
    if (in == NULL || out == NULL) {
        if (in)
            fclose(in);
        if (out)
            fclose(out);
        return -1;
    }
    while ((n = fread(buf, 1, sizeof buf, in)) > 0)
        fwrite(buf, 1, n, out);
    fclose(in);
    fclose(out);
    return 0;
}

static int clone_defs(const char *dst)
{
    static const char *files[] = {
        "categories.txt", "kinds.txt", "flags.txt", "materials.txt",
        "tiles.txt", "feats.txt", "callings.txt", NULL
    };
    int i;

    if (mkdir(dst, 0777) != 0 && errno != EEXIST)
        return -1;
    for (i = 0; files[i] != NULL; i++) {
        if (copy_one(g_src, dst, files[i]) != 0)
            return -1;
    }
    return 0;
}

/* hamlet_defs_load(dir) with its stderr kept in g_err, so a refusal
 * can be checked for the reason it gives and not only for failing. */
static int load_captured(const char *dir, const char *tag)
{
    char path[256];
    FILE *fp;
    size_t n;
    int saved, fd, rc;

    g_err[0] = '\0';
    if (join(path, sizeof path, g_tmp, tag, ".err") != 0)
        return -2;
    fflush(stderr);
    saved = dup(STDERR_FILENO);
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (saved < 0 || fd < 0 || dup2(fd, STDERR_FILENO) < 0) {
        if (saved >= 0)
            close(saved);
        if (fd >= 0)
            close(fd);
        return -2;
    }
    close(fd);
    rc = hamlet_defs_load(dir);
    fflush(stderr);
    if (dup2(saved, STDERR_FILENO) < 0)
        rc = -2;                /* stderr is lost; nothing can be said */
    close(saved);

    fp = fopen(path, "r");
    if (fp == NULL)
        return -2;
    n = fread(g_err, 1, sizeof g_err - 1, fp);
    g_err[n] = '\0';
    fclose(fp);
    return rc;
}

/* Load a cloned tree after replacing one file. The load must be
 * refused, and the complaint must contain `want`. */
static int must_refuse(const char *tag, const char *file, const char *body,
                       const char *want)
{
    char dir[256], path[256];
    int rc;

    if (join(dir, sizeof dir, g_tmp, tag, "") != 0 || clone_defs(dir) != 0) {
        fprintf(stderr, "defs_load: cannot clone for %s\n", tag);
        return -1;
    }
    if (join(path, sizeof path, dir, file, "") != 0 ||
        write_file(path, "w", body) != 0)
        return -1;
    rc = load_captured(dir, tag);
    if (rc == -2) {
        fprintf(stderr, "defs_load: cannot capture stderr for %s\n", tag);
        return -1;
    }
    if (rc == 0) {
        fprintf(stderr, "defs_load: %s should have been refused\n", tag);
        return -1;
    }
    if (strstr(g_err, want) == NULL) {
        fprintf(stderr, "defs_load: %s was refused, but not by name:\n"
                "  want: %s\n  got:  %s", tag, want,
                g_err[0] != '\0' ? g_err : "(nothing)\n");
        return -1;
    }
    return 0;
}

/* A kind record whose name is n characters long. */
static void kinds_with_name(char *body, size_t cap, char *name, int n)
{
    int i;

    for (i = 0; i < n; i++)
        name[i] = 'n';
    name[n] = '\0';
    snprintf(body, cap,
             "\nkind        %s\nparent      tabula_rasa\nglyph       z\n",
             name);
}

/* N106/N108: a name of exactly HAMLET_DEFS_NAME characters leaves no
 * room for the NUL. It must be refused at the name, with the name. */
static int mode_name32(void)
{
    char name[HAMLET_DEFS_NAME + 8];
    char rec[256], body[512], want[128];

    kinds_with_name(rec, sizeof rec, name, HAMLET_DEFS_NAME);
    snprintf(body, sizeof body,
             "kind        tabula_rasa\nparent      -\nglyph       ?\n%s", rec);
    snprintf(want, sizeof want, "bad kind name '%s'", name);
    if ((int)strlen(name) != HAMLET_DEFS_NAME)
        return 97;
    if (must_refuse("name32", "kinds.txt", body, want) != 0)
        return 98;
    return 0;
}

/* The longest name that fits loads and resolves under that name. */
static int mode_name31(void)
{
    char name[HAMLET_DEFS_NAME + 8];
    char rec[256], dir[256], path[256];
    const hamlet_kind *k;
    int id;

    kinds_with_name(rec, sizeof rec, name, HAMLET_DEFS_NAME - 1);
    if (join(dir, sizeof dir, g_tmp, "name31", "") != 0 || clone_defs(dir) != 0)
        return 90;
    if (join(path, sizeof path, dir, "kinds.txt", "") != 0 ||
        write_file(path, "a", rec) != 0)
        return 90;
    if (load_captured(dir, "name31") != 0) {
        fprintf(stderr, "defs_load: a %d-character kind name was refused:\n"
                "  %s", HAMLET_DEFS_NAME - 1, g_err);
        return 1;
    }
    id = hamlet_defs_kind_id(name);
    k = hamlet_defs_kind(id);
    if (id < 0 || k == NULL || strcmp(k->name, name) != 0)
        return 2;
    if (k->glyph != 'z' || k->parent != hamlet_defs_kind_id("tabula_rasa"))
        return 3;
    if (hamlet_defs_kind_id("folk") < 0)
        return 4;
    return 0;
}

/* N110: an over-long line is reported with the file it is in, in
 * every table. A comment is enough: the length is checked first. */
static int mode_longline(void)
{
    static const char *files[] = {
        "categories.txt", "kinds.txt", "flags.txt", "materials.txt",
        "tiles.txt", "feats.txt", "callings.txt", NULL
    };
    char longline[600], body[1024], want[64], tag[32];
    int i;

    memset(longline, 'x', 530);
    longline[530] = '\0';
    snprintf(body, sizeof body, "# %s\n", longline);
    for (i = 0; files[i] != NULL; i++) {
        snprintf(want, sizeof want, "line too long in %s", files[i]);
        snprintf(tag, sizeof tag, "long%d", i);
        if (must_refuse(tag, files[i], body, want) != 0)
            return 1 + i;
    }
    return 0;
}

int main(int argc, char **argv)
{
    int folk, leftover, blank, hide, tender, flesh, wall, grass, deep;
    const hamlet_kind *k;
    const hamlet_tile *t;
    const hamlet_category *c;
    char longline[600];
    char body[2048];
    const char *tmp;

    g_src = getenv("HAMLET_DEFS");
    if (g_src == NULL || g_src[0] == '\0')
        g_src = "defs";
    /* The sheet names a folder inside its own scratch, which it
     * removes; run by hand, the copies stay under out/. */
    tmp = getenv("HAMLET_TEST_TMP");
    if (tmp == NULL || tmp[0] == '\0') {
        tmp = "out/defs_bad";
        if (mkdir("out", 0777) != 0 && errno != EEXIST)
            return 90;
    }
    if (strlen(tmp) >= sizeof g_tmp)
        return 90;
    memcpy(g_tmp, tmp, strlen(tmp) + 1);
    if (mkdir(g_tmp, 0777) != 0 && errno != EEXIST)
        return 90;

    if (argc > 1) {
        if (strcmp(argv[1], "name32") == 0)
            return mode_name32();
        if (strcmp(argv[1], "name31") == 0)
            return mode_name31();
        if (strcmp(argv[1], "longline") == 0)
            return mode_longline();
        fprintf(stderr, "usage: defs_load [name32|name31|longline]\n");
        return 89;
    }

    /* C27: folk <-> leftover parent cycle must refuse by name. */
    if (must_refuse("cycle", "kinds.txt",
                    "# cycle\n"
                    "kind        tabula_rasa\n"
                    "parent      -\n"
                    "glyph       ?\n"
                    "\n"
                    "kind        folk\n"
                    "parent      leftover\n"
                    "glyph       @\n"
                    "\n"
                    "kind        leftover\n"
                    "parent      folk\n"
                    "glyph       %\n",
                    "kind 'folk' parent cycle") != 0)
        return 91;

    /* N105: duplicate kind, bad number, overflow, unknown key, long line. */
    if (must_refuse("dup", "kinds.txt",
                    "kind        tabula_rasa\n"
                    "parent      -\n"
                    "glyph       ?\n"
                    "\n"
                    "kind        folk\n"
                    "parent      tabula_rasa\n"
                    "glyph       @\n"
                    "\n"
                    "kind        folk\n"
                    "parent      tabula_rasa\n"
                    "glyph       @\n",
                    "duplicate kind 'folk'") != 0)
        return 92;
    if (must_refuse("badnum", "materials.txt",
                    "material        stone\n"
                    "phase           solid\n"
                    "hardness        abc\n"
                    "weight          6\n"
                    "edge            1\n"
                    "flammability    0\n"
                    "plant           0\n",
                    "bad hardness for 'stone'") != 0)
        return 93;
    if (must_refuse("overflow", "kinds.txt",
                    "kind        tabula_rasa\n"
                    "parent      -\n"
                    "glyph       ?\n"
                    "size        99999999999999999999\n",
                    "bad size for 'tabula_rasa'") != 0)
        return 94;
    if (must_refuse("unknown", "kinds.txt",
                    "kind        tabula_rasa\n"
                    "parent      -\n"
                    "glyph       ?\n"
                    "colour      blue\n",
                    "unknown key 'colour' in kind 'tabula_rasa'") != 0)
        return 95;

    memset(longline, 'x', 520);
    longline[520] = '\0';
    snprintf(body, sizeof body,
             "kind        tabula_rasa\nparent      -\nglyph       ?\nnote        %s\n",
             longline);
    if (must_refuse("longline", "kinds.txt", body,
                    "line too long in kinds.txt") != 0)
        return 96;

    /* N110 split the record word from the file name: these two
     * refusals still speak of the record ("feat"), not of feats.txt. */
    if (must_refuse("dupfeat", "feats.txt",
                    "feat        alpha\n"
                    "\n"
                    "feat        alpha\n",
                    "duplicate feat 'alpha'") != 0)
        return 87;
    if (must_refuse("loosefeat", "feats.txt",
                    "hook        memory\n",
                    "feat field 'hook' outside a record") != 0)
        return 88;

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
