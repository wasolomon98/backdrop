/*
 * test/tables.c -- request E1-01: the plate's tables. Compiled by
 * test.sh with hamlet_tables.c, hamlet_defs.c, hamlet_sha256.c and
 * athanor's chunk.c; not part of the hamlet binary.
 *
 * Modes:
 *   load      the tables in $HAMLET_DEFS load, and the figures that
 *             follow from them are the ones worked by hand
 *   text      prints the tables as the plate reads them, then their
 *             sha256
 *   text-marked
 *             the same with the marks loaded as well: they are no
 *             part of that text
 *   schema    prints each key the loader takes, for the sheet to hold
 *             the .fields files to
 *   calendar  TIME-23: 360 days after any date, the day and the month
 *             are the same and the year is one more; a day is 5,760
 *             ticks; a tick turned into a date and back is the tick
 *   refuse    a copy of the tables with one fault is refused, and the
 *             complaint names the fault; then the good copy loads.
 *             The faults here are in the six new tables
 *   old CASE  the same for a fault in materials or kinds, which the
 *             old loader reads first: one case to a process
 *   seven     a folder with the old seven tables alone still loads
 *             them, and the plate's load is refused by name
 *   marks     request E1-01a: the marks in $HAMLET_DEFS load, after
 *             the six, and are the ones written; before that there
 *             are none
 *   marks-refuse
 *             a copy of the marks with one fault is refused by the
 *             fault's name, the six having loaded; then the good
 *             copy loads. And a folder without marks still loads the
 *             six
 * refuse, old, seven and marks-refuse work in $HAMLET_TEST_TMP, on a
 * copy of the tables in $HAMLET_TEST_SRC.
 */

/* Local Headers */
#include "hamlet_tables.h"

/* Standard Headers */
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { BAD_MODE = 91, PATH_CAP = 512, BODY_CAP = 16384 };

static const char *const OLD[] = {
    "categories.txt", "kinds.txt", "flags.txt", "materials.txt",
    "tiles.txt", "feats.txt", "callings.txt", NULL
};
static const char *const NEW[] = {
    "world.txt", "time.txt", "forms.txt", "nodes.txt", "verbs.txt",
    "editions.txt", "marks.txt", NULL
};

/* What load_captured calls: the six, or the marks. */
static int (*g_load)(void) = hamlet_tables_load;

static const char *g_src, *g_tmp;
static char g_err[4096];

static int fail(const char *what)
{
    fprintf(stderr, "tables: %s\n", what);
    return 1;
}

static int path_of(char *out, const char *dir, const char *file)
{
    int n = snprintf(out, PATH_CAP, "%s/%s", dir, file);

    return n < 0 || n >= PATH_CAP ? -1 : 0;
}

static int slurp(const char *path, char *buf, size_t cap)
{
    FILE *fp = fopen(path, "r");
    size_t n;

    if (fp == NULL)
        return -1;
    n = fread(buf, 1, cap - 1, fp);
    buf[n] = '\0';
    fclose(fp);
    return n == cap - 1 ? -1 : 0;
}

static int spit(const char *path, const char *body)
{
    FILE *fp = fopen(path, "w");

    if (fp == NULL)
        return -1;
    fputs(body, fp);
    return fclose(fp);
}

/* A fresh copy of the tables in the work folder: the old seven, and
 * with news the six new ones. */
static int fresh(int news)
{
    char from[PATH_CAP], to[PATH_CAP], body[BODY_CAP];
    int i;

    if (mkdir(g_tmp, 0777) != 0 && errno != EEXIST)
        return -1;
    for (i = 0; OLD[i] != NULL; i++) {
        if (path_of(from, g_src, OLD[i]) != 0 || path_of(to, g_tmp, OLD[i]) != 0 ||
            slurp(from, body, sizeof body) != 0 || spit(to, body) != 0)
            return -1;
    }
    for (i = 0; NEW[i] != NULL; i++) {
        if (path_of(from, g_src, NEW[i]) != 0 || path_of(to, g_tmp, NEW[i]) != 0)
            return -1;
        if (!news) {
            remove(to);
            continue;
        }
        if (slurp(from, body, sizeof body) != 0 || spit(to, body) != 0)
            return -1;
    }
    return 0;
}

/* Put new where old first stands in a table of the work folder. An
 * old that is not there is the test's own mistake. */
static int edit(const char *file, const char *old, const char *new)
{
    char path[PATH_CAP], body[BODY_CAP], out[BODY_CAP];
    char *at;
    size_t head;

    if (path_of(path, g_tmp, file) != 0 || slurp(path, body, sizeof body) != 0)
        return -1;
    at = strstr(body, old);
    if (at == NULL) {
        fprintf(stderr, "tables: '%s' is not in %s\n", old, file);
        return -1;
    }
    head = (size_t)(at - body);
    if (head + strlen(new) + strlen(at + strlen(old)) >= sizeof out)
        return -1;
    memcpy(out, body, head);
    strcpy(out + head, new);
    strcat(out, at + strlen(old));
    return spit(path, out);
}

/* The load in hand (g_load) with its stderr kept in g_err. */
static int load_captured(void)
{
    char path[PATH_CAP];
    FILE *fp;
    size_t n;
    int saved, fd, rc;

    g_err[0] = '\0';
    if (path_of(path, g_tmp, "stderr.txt") != 0)
        return -2;
    fflush(stderr);
    saved = dup(STDERR_FILENO);
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (saved < 0 || fd < 0 || dup2(fd, STDERR_FILENO) < 0)
        return -2;
    close(fd);
    rc = g_load();
    fflush(stderr);
    if (dup2(saved, STDERR_FILENO) < 0)
        rc = -2;
    close(saved);
    fp = fopen(path, "r");
    if (fp == NULL)
        return -2;
    n = fread(g_err, 1, sizeof g_err - 1, fp);
    g_err[n] = '\0';
    fclose(fp);
    return rc;
}

typedef struct {
    const char *tag;
    const char *file;           /* the table to spoil */
    const char *old;            /* NULL: remove the file */
    const char *new;
    const char *want;           /* what the complaint must hold */
} fault;

static int must_refuse(const fault *c, int news)
{
    char path[PATH_CAP];
    int rc;

    if (fresh(news) != 0)
        return fail("cannot copy the tables");
    if (c->old == NULL) {
        if (path_of(path, g_tmp, c->file) != 0 || remove(path) != 0)
            return fail("cannot remove a table");
    } else if (edit(c->file, c->old, c->new) != 0) {
        return fail(c->tag);
    }
    rc = load_captured();
    if (rc == 0) {
        fprintf(stderr, "tables: %s should have been refused\n", c->tag);
        return 1;
    }
    if (rc != -1 || strstr(g_err, c->want) == NULL) {
        fprintf(stderr, "tables: %s was refused, but not by name:\n%s"
                "  wanted: %s\n", c->tag, g_err, c->want);
        return 1;
    }
    return 0;
}

/* Faults in the six new tables. The old seven load once, from the
 * work folder, and stay loaded. */
static const fault NEW_FAULTS[] = {
    { "no-world", "world.txt", NULL, NULL, "cannot open" },
    { "no-time", "time.txt", NULL, NULL, "cannot open" },
    { "no-forms", "forms.txt", NULL, NULL, "cannot open" },
    { "no-nodes", "nodes.txt", NULL, NULL, "cannot open" },
    { "no-verbs", "verbs.txt", NULL, NULL, "cannot open" },
    { "no-editions", "editions.txt", NULL, NULL, "cannot open" },
    /* An unknown field, in each. */
    { "key-world", "world.txt", "reach       16", "reach       16\nslope 1",
      "world 'land': unknown key 'slope'" },
    { "key-kinds", "world.txt", "water       water", "water       water\nlava stone",
      "world 'kinds': unknown key 'lava'" },
    { "key-time", "time.txt", "ms          250", "ms          250\nhz 4",
      "time 'tick': unknown key 'hz'" },
    { "key-form", "forms.txt", "hands       1", "hands       1\ncolour red",
      "form 'bunch': unknown key 'colour'" },
    { "key-node", "nodes.txt", "work        60", "work        60\nyield 2",
      "node 'tree': unknown key 'yield'" },
    { "key-verb", "verbs.txt", "time        4", "time        4\nnoise 1",
      "verb 'wait': unknown key 'noise'" },
    { "key-edition", "editions.txt", "founders    7", "founders    7\nseed 1",
      "edition 'e1': unknown key 'seed'" },
    /* A record or a field written twice; an unknown record. */
    { "dup-node", "nodes.txt", "node        tree", "node        bush",
      "duplicate node 'bush'" },
    { "dup-form", "forms.txt", "form        tree", "form        log",
      "duplicate form 'log'" },
    { "dup-field", "nodes.txt", "work        60", "work        60\nwork 61",
      "node 'tree': 'work' written twice" },
    { "dup-kind-line", "world.txt", "water       water",
      "water       water\nwater stone", "world 'kinds': 'water' written twice" },
    { "world-record", "world.txt", "world       tile", "world       hex",
      "unknown world record 'hex'" },
    { "time-record", "time.txt", "time        year", "time        week",
      "unknown time record 'week'" },
    { "verb-unknown", "verbs.txt", "verb        wait", "verb        dig",
      "unknown verb 'dig'" },
    { "verb-missing", "verbs.txt", "verb        take\nstroke      1\n", "",
      "verbs.txt lacks verb 'take'" },
    { "loose-field", "nodes.txt", "node        boulder", "amount 1\n\nnode        boulder",
      "nodes.txt: field 'amount' outside a record" },
    { "bad-name", "forms.txt", "form        log", "form        Log",
      "bad form name 'Log'" },
    /* A value out of range, or not a number. */
    { "range-amount", "nodes.txt", "amount      500000", "amount      0",
      "node 'tree': bad amount" },
    { "range-tick", "time.txt", "ms          250", "ms          0",
      "time 'tick': bad ms" },
    { "range-founders", "editions.txt", "founders    7", "founders    65",
      "edition 'e1': bad founders" },
    { "range-hands", "forms.txt", "hands       2\nfixed       0\noccupancy   4\nglyph       =",
      "hands       3\nfixed       0\noccupancy   4\nglyph       =", "form 'log': bad hands" },
    { "range-share", "nodes.txt", "share 600", "share 1001",
      "node 'tree': bad wild" },
    { "nan-work", "nodes.txt", "work        60", "work        sixty",
      "node 'tree': bad work" },
    { "plus-amount", "nodes.txt", "amount      4000", "amount      +4000",
      "node 'bush': bad amount" },
    { "part-missing", "editions.txt", "east 16  north 16  up 4",
      "east 16  north 16", "edition 'e1': bad box" },
    { "part-named", "forms.txt", "x 250  y 250  z 1000", "x 250  y 250  w 1000",
      "form 'log': bad size" },
    { "glyph-long", "nodes.txt", "glyph       T t", "glyph       TT t",
      "node 'tree': bad glyph" },
    /* A field left out. */
    { "lack-amount", "nodes.txt", "amount      500000\n", "",
      "node 'tree': no amount" },
    { "lack-size", "forms.txt", "size        x 250  y 250  z 1000\n", "",
      "form 'log': no size" },
    { "lack-kind", "editions.txt", "kind        folk\n", "",
      "edition 'e1': no kind" },
    { "lack-soil", "world.txt", "soil        2\n", "", "world 'land': no soil" },
    { "lack-kind-line", "world.txt", "sand        sand\n", "",
      "world 'kinds': no sand" },
    /* A name another table lacks. */
    { "ref-material", "nodes.txt", "material    wood", "material    woood",
      "node 'tree': no material 'woood'" },
    { "ref-piece", "nodes.txt", "piece       log", "piece       plank",
      "node 'tree': no form 'plank'" },
    { "ref-form", "nodes.txt", "form        bush", "form        shrub",
      "node 'bush': no form 'shrub'" },
    { "ref-ground", "nodes.txt", "ground      dirt sand", "ground      dirt mud",
      "node 'boulder': no material 'mud'" },
    { "ref-matter", "forms.txt", "body wood 62500", "body oak 62500",
      "form 'log': no material 'oak'" },
    { "ref-kind", "editions.txt", "kind        folk", "kind        elf",
      "edition 'e1': no kind 'elf'" },
    { "ref-world-kind", "world.txt", "dirt        dirt", "dirt        loam",
      "world 'kinds': no material 'loam'" },
    /* One table against another. */
    { "pieces", "nodes.txt", "amount      500000", "amount      500001",
      "node 'tree': amount is not a whole number of pieces" },
    { "piece-material", "nodes.txt", "piece       log", "piece       bunch",
      "node 'tree': its piece 'bunch' is not of its material" },
    { "piece-no-work", "nodes.txt", "work        60", "work        -",
      "node 'tree': piece and work go together" },
    { "bears-no-piece", "nodes.txt", "bears       -\nglyph       0 0",
      "bears       9\nglyph       0 0", "node 'boulder': bears, and has no piece" },
    { "wait-no-grow", "nodes.txt", "grow        3600", "grow        -",
      "node 'tree': what comes back grows" },
    { "loose-too-big", "nodes.txt", "amount      750000", "amount      1000001",
      "node 'boulder': a loose node holds more than a tile" },
    { "piece-fixture", "nodes.txt", "piece       log", "piece       tree",
      "node 'tree': its piece 'tree' is not of its material" },
    /* A tick of 7 s does not divide the day; one of 16 s divides the
     * day and not a bush's 5 s; one of 5 s divides those and not a
     * stroke of 1 s. */
    { "day-ticks", "time.txt", "ms          250", "ms          7000",
      "time 'day': seconds is not a whole number of ticks" },
    { "work-ticks", "time.txt", "ms          250", "ms          16000",
      "node 'bush': work is not a whole number of ticks" },
    { "stroke-ticks", "time.txt", "ms          250", "ms          5000",
      "verb 'take': bad stroke: not a whole number of ticks" },
    { "verb-shape-wait", "verbs.txt", "time        4", "time        4\nstroke 1",
      "verb 'wait': wait writes time alone" },
    { "verb-shape-take", "verbs.txt", "verb        take\nstroke      1",
      "verb        take\nstroke      1\nwork 3", "verb 'take': wait writes time" },
    { "verb-shape-lift", "verbs.txt", "verb        lift\nstroke      1\nwork        1",
      "verb        lift\nstroke      1", "verb 'lift': wait writes time" },
    { "chunk-edge", "world.txt", "edge        8", "edge        16",
      "world 'chunk': edge is not athanor's chunk" },
    { "tile-edge", "world.txt", "edge        1000", "edge        500",
      "world 'tile': edge is not 4 of athanor's cells" },
    { "relief", "world.txt", "relief      8", "relief      10",
      "world 'land': relief is too much for reach" },
    { "sea", "world.txt", "sea         2", "sea         9",
      "world 'land': sea is over relief" },
    { "box-odd", "editions.txt", "up 4", "up 3", "edition 'e1': box up is odd" },
    { "box-low", "editions.txt", "up 4", "up 2",
      "edition 'e1': box is too low for the land's relief" },
    { "stock-wide", "editions.txt", "north 2  east 8", "north 3  east 8",
      "edition 'e1': bad stockpile" },
    /* Two things printed alike. */
    { "glyph-clash-node", "nodes.txt", "glyph       & ,", "glyph       & t",
      "the glyph 't' of node 'tree' is also that of bush" },
    { "glyph-clash-form", "forms.txt", "glyph       =", "glyph       ~",
      "the glyph '~' of form 'log' is also that of water" },
    { "glyph-clash-mark", "forms.txt", "glyph       *", "glyph       _",
      "the glyph '_' of form 'bunch' is also that of an empty stockpile tile" },
    { "glyph-clash-kind", "nodes.txt", "glyph       0 0", "glyph       @ @",
      "the glyph '@' of kind 'folk' is also that of boulder" }
};

/* Faults in materials and kinds, the old loader's tables: the plate's
 * new fields are asked for only when the plate's tables load. */
static const fault OLD_FAULTS[] = {
    { "density-none", "materials.txt", "density         700\n", "",
      "material 'wood' has no density" },
    { "density-bad", "materials.txt", "density         700\n", "density         0\n",
      "bad density for 'wood'" },
    { "ground-glyph", "materials.txt", "glyph           :\n", "",
      "world 'kinds': material 'sand' has no glyph" },
    { "glyph-bad", "materials.txt", "glyph           :", "glyph           ::",
      "bad glyph for 'sand'" },
    { "speed-none", "kinds.txt", "speed       1400\n", "",
      "edition 'e1': kind 'folk' lacks speed, step, room or carry" },
    { "speed-mm", "kinds.txt", "speed       1400", "speed       1401",
      "the speed of kind 'folk' is not whole millimetres a tick" },
    { "room-bad", "kinds.txt", "room        24", "room        65",
      "bad room for 'tabula_rasa'" },
    { "no-verbs-of-work", "kinds.txt", " take lift put", "",
      "edition 'e1': kind 'folk' cannot take, lift and put" },
    { "glyph-clash-ground", "materials.txt", "glyph           :", "glyph           .",
      "the glyph '.' of material" }
};

enum {
    NNEW = (int)(sizeof NEW_FAULTS / sizeof NEW_FAULTS[0]),
    NOLD = (int)(sizeof OLD_FAULTS / sizeof OLD_FAULTS[0])
};

static int mode_refuse(void)
{
    int i;

    for (i = 0; i < NNEW; i++) {
        if (must_refuse(&NEW_FAULTS[i], 1) != 0)
            return 1;
    }
    /* And after all that, the good copy loads. */
    if (fresh(1) != 0 || load_captured() != 0) {
        fprintf(stderr, "tables: the good copy was refused:\n%s", g_err);
        return 1;
    }
    return 0;
}

static int mode_old(const char *tag)
{
    int i;

    if (tag != NULL && strcmp(tag, "list") == 0) {
        for (i = 0; i < NOLD; i++)
            printf("%s\n", OLD_FAULTS[i].tag);
        return 0;
    }
    for (i = 0; tag != NULL && i < NOLD; i++) {
        if (strcmp(OLD_FAULTS[i].tag, tag) == 0)
            return must_refuse(&OLD_FAULTS[i], 1);
    }
    return fail("unknown case");
}

static int mode_seven(void)
{
    if (fresh(0) != 0)
        return fail("cannot copy the tables");
    /* The old world's load is whole and good... */
    if (hamlet_defs_load(NULL) != 0 || hamlet_defs_kind_id("folk") < 0)
        return fail("the old seven were refused without the new six");
    /* ...and the plate's is refused, by the name of what is missing. */
    if (load_captured() != -1 || strstr(g_err, "cannot open") == NULL ||
        strstr(g_err, "world.txt") == NULL) {
        fprintf(stderr, "tables: a folder of seven: %s", g_err);
        return 1;
    }
    if (hamlet_tab_world_get() != NULL || hamlet_tab_node_count() != 0)
        return fail("a refused load left tables behind");
    return 0;
}

/* Faults in the marks (request E1-01a). One record of the table, to
 * take whole out of a copy. */
#define MARK_REC(name, of, shape, size, least, depth, fill) \
    "mark        " name "\nof          " of "\nshape       " shape \
    "\nsize        " size "\nleast       " least "\ndepth       " depth \
    "\nfill        " fill "\n"

static const fault MARK_FAULTS[] = {
    { "no-marks", "marks.txt", NULL, NULL, "cannot open" },
    { "key", "marks.txt", "least       400", "least       400\nglow 1",
      "mark 'tree': unknown key 'glow'" },
    { "dup-mark", "marks.txt", "mark        tree_bare", "mark        tree",
      "duplicate mark 'tree'" },
    { "dup-field", "marks.txt", "least       400", "least       400\nleast 500",
      "mark 'tree': 'least' written twice" },
    /* What it draws. */
    { "dup-subject", "marks.txt", "of          node tree bare",
      "of          node tree full", "mark 'tree_bare': draws what mark 'tree' draws" },
    { "dup-stock", "marks.txt", "of          ground stone", "of          stock",
      "mark 'stone': draws what mark 'stock' draws" },
    { "no-of", "marks.txt", "of          node tree full\n", "",
      "mark 'tree': no of" },
    { "of-word", "marks.txt", "of          node tree full",
      "of          forest tree full", "mark 'tree': bad of" },
    { "of-state", "marks.txt", "of          node tree full",
      "of          node tree tall", "mark 'tree': bad of" },
    { "of-short", "marks.txt", "of          node tree full",
      "of          node tree", "mark 'tree': bad of" },
    { "of-long", "marks.txt", "of          stock", "of          stock pile",
      "mark 'stock': bad of" },
    { "of-node", "marks.txt", "of          node tree full",
      "of          node elm full", "mark 'tree': no node 'elm'" },
    { "of-material", "marks.txt", "of          ground dirt",
      "of          ground mud", "mark 'dirt': no material 'mud'" },
    { "of-form", "marks.txt", "of          thing log", "of          thing plank",
      "mark 'log': no form 'plank'" },
    { "of-held", "marks.txt", "of          held log", "of          held plank",
      "mark 'log_held': no form 'plank'" },
    { "of-kind", "marks.txt", "of          creature folk",
      "of          creature nobody", "mark 'folk': no kind 'nobody'" },
    /* Its shape and its size. */
    { "no-shape", "marks.txt", "of          node tree full\nshape       disc\n",
      "of          node tree full\n", "mark 'tree': no shape" },
    { "shape", "marks.txt", "of          node tree full\nshape       disc",
      "of          node tree full\nshape       star", "mark 'tree': bad shape" },
    { "ground-disc", "marks.txt", "of          ground dirt\nshape       rect",
      "of          ground dirt\nshape       disc",
      "mark 'dirt': ground and stock are rect" },
    { "stock-disc", "marks.txt", "of          stock\nshape       rect",
      "of          stock\nshape       disc",
      "mark 'stock': ground and stock are rect" },
    { "ground-size", "marks.txt", "shape       rect\nsize        -\nleast       -\ndepth       0\nfill        ECE7DB",
      "shape       rect\nsize        x 100  y 100\nleast       -\ndepth       0\nfill        ECE7DB",
      "mark 'dirt': ground and stock are their tiles" },
    { "no-size", "marks.txt", "size        x 900  y 900  z 6000\nleast       400",
      "size        -\nleast       400", "mark 'tree': no size" },
    { "size-gone", "marks.txt", "size        x 900  y 900  z 6000\nleast       400",
      "least       400", "mark 'tree': no size" },
    { "size-odd", "marks.txt", "size        x 900  y 900  z 6000\nleast       400",
      "size        x 850  y 900  z 6000\nleast       400",
      "mark 'tree': size is not in whole hundreds" },
    { "size-odd-y", "marks.txt", "size        x 900  y 900  z 6000\nleast       400",
      "size        x 900  y 910  z 6000\nleast       400",
      "mark 'tree': size is not in whole hundreds" },
    { "size-big", "marks.txt", "size        x 900  y 900  z 6000\nleast       400",
      "size        x 4100  y 900  z 6000\nleast       400", "mark 'tree': bad size" },
    { "size-none", "marks.txt", "size        x 900  y 900  z 6000\nleast       400",
      "size        x 0  y 900  z 6000\nleast       400", "mark 'tree': bad size" },
    { "size-part", "marks.txt", "size        x 900  y 900  z 6000\nleast       400",
      "size        x 900  y 900\nleast       400", "mark 'tree': bad size" },
    { "size-name", "marks.txt", "size        x 900  y 900  z 6000\nleast       400",
      "size        x 900  w 900  z 6000\nleast       400", "mark 'tree': bad size" },
    { "size-tall", "marks.txt", "size        x 900  y 900  z 6000\nleast       400",
      "size        x 900  y 900  z 8100\nleast       400", "mark 'tree': bad size" },
    { "size-odd-z", "marks.txt", "size        x 900  y 900  z 6000\nleast       400",
      "size        x 900  y 900  z 6050\nleast       400",
      "mark 'tree': size is not in whole hundreds" },
    /* Its least. */
    { "least-creature", "marks.txt", "size        x 600  y 600  z 1700\nleast       -",
      "size        x 600  y 600  z 1700\nleast       300",
      "mark 'folk': least is for a thing or a full node" },
    { "least-bare", "marks.txt", "size        x 300  y 300  z 600\nleast       -\ndepth       4",
      "size        x 300  y 300  z 600\nleast       300\ndepth       4",
      "mark 'tree_bare': least is for a thing or a full node" },
    { "least-over", "marks.txt", "least       400", "least       1000",
      "mark 'tree': least is for a thing or a full node, and is no more "
      "than size x" },
    { "least-small", "marks.txt", "least       400", "least       50",
      "mark 'tree': bad least" },
    { "least-word", "marks.txt", "least       400", "least       some",
      "mark 'tree': bad least" },
    /* Its depth and its fill. */
    { "no-depth", "marks.txt", "least       400\ndepth       4\n",
      "least       400\n", "mark 'tree': no depth" },
    { "depth", "marks.txt", "least       400\ndepth       4",
      "least       400\ndepth       16", "mark 'tree': bad depth" },
    { "depth-under", "marks.txt", "least       400\ndepth       4",
      "least       400\ndepth       -1", "mark 'tree': bad depth" },
    { "no-fill", "marks.txt", "fill        2E6E32\n", "",
      "mark 'tree': no fill" },
    { "fill-short", "marks.txt", "fill        2E6E32", "fill        2E6E3",
      "mark 'tree': bad fill" },
    { "fill-long", "marks.txt", "fill        2E6E32", "fill        2E6E320",
      "mark 'tree': bad fill" },
    { "fill-hex", "marks.txt", "fill        2E6E32", "fill        2E6E3G",
      "mark 'tree': bad fill" },
    { "fill-hash", "marks.txt", "fill        2E6E32", "fill        #2E6E3",
      "mark 'tree': bad fill" },
    /* Everything the plate can show has its mark. */
    { "lacks-ground", "marks.txt",
      MARK_REC("sand", "ground sand", "rect", "-", "-", "0", "E3D5A3"), "",
      "marks.txt has no mark of ground sand" },
    { "lacks-stock", "marks.txt",
      MARK_REC("stock", "stock", "rect", "-", "-", "1", "D4CCB8"), "",
      "marks.txt has no mark of stock" },
    { "lacks-full", "marks.txt",
      MARK_REC("tree", "node tree full", "disc", "x 900  y 900  z 6000", "400",
               "4",
               "2E6E32"), "", "marks.txt has no mark of node tree full" },
    { "lacks-bare", "marks.txt",
      MARK_REC("bush_bare", "node bush bare", "disc", "x 700  y 700  z 800", "-",
               "4", "6F9B4A"), "", "marks.txt has no mark of node bush bare" },
    { "lacks-thing", "marks.txt",
      MARK_REC("log", "thing log", "rect", "x 900  y 900  z 900", "300", "2",
               "8A5A2B"), "", "marks.txt has no mark of thing log" },
    { "lacks-held", "marks.txt",
      MARK_REC("bunch_held", "held bunch", "disc", "x 300  y 300  z 300", "-",
               "6",
               "8E2B57"), "", "marks.txt has no mark of held bunch" },
    { "lacks-creature", "marks.txt",
      MARK_REC("folk", "creature folk", "disc", "x 600  y 600  z 1700", "-", "5",
               "202124"), "", "marks.txt has no mark of creature folk" }
};
enum { NMARK_FAULTS = sizeof MARK_FAULTS / sizeof MARK_FAULTS[0] };

static int mode_marks_refuse(void)
{
    char path[PATH_CAP];
    int i;

    /* A folder with no marks still loads the six. */
    if (fresh(1) != 0 || path_of(path, g_tmp, "marks.txt") != 0 ||
        remove(path) != 0)
        return fail("cannot copy the tables");
    if (load_captured() != 0 || hamlet_tab_node_count() < 1) {
        fprintf(stderr, "tables: the six were refused without the marks:\n%s",
                g_err);
        return 1;
    }
    g_load = hamlet_marks_load;
    for (i = 0; i < NMARK_FAULTS; i++) {
        if (must_refuse(&MARK_FAULTS[i], 1) != 0)
            return 1;
        if (hamlet_tab_mark_count() != 0 ||
            hamlet_tab_mark_of(HAMLET_MARK_STOCK, -1) != NULL)
            return fail("refused marks were left behind");
    }
    if (fresh(1) != 0 || load_captured() != 0) {
        fprintf(stderr, "tables: the good marks were refused:\n%s", g_err);
        return 1;
    }
    printf("faults %d\n", NMARK_FAULTS);
    return 0;
}

/* The marks as they are written (defs/marks.txt), a few by hand. */
static int mode_marks(void)
{
    const hamlet_mark *m;
    int tree, bush, boulder, log, bunch, folk, dirt, i, n;

    if (hamlet_tab_mark_count() != 0 || hamlet_tab_mark(0) != NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_STOCK, -1) != NULL)
        return fail("there are marks before any were loaded");
    if (hamlet_marks_load() != 0)
        return fail("the marks were refused");
    /* The load brought the six with it, and a second load is kept. */
    if (hamlet_tab_world_get() == NULL || hamlet_marks_load() != 0)
        return fail("the marks loaded without the six, or not twice");
    tree = hamlet_tab_node_id("tree");
    bush = hamlet_tab_node_id("bush");
    boulder = hamlet_tab_node_id("boulder");
    log = hamlet_tab_form_id("log");
    bunch = hamlet_tab_form_id("bunch");
    folk = hamlet_defs_kind_id("folk");
    dirt = hamlet_defs_material_id("dirt");
    n = hamlet_tab_mark_count();
    if (n < 15 || hamlet_tab_mark(n) != NULL || hamlet_tab_mark(-1) != NULL)
        return fail("the marks did not load");
    if (hamlet_tab_mark_of(HAMLET_MARK_THING, hamlet_tab_form_id("fish")) == NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_THING, hamlet_tab_form_id("stone")) == NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_THING, hamlet_tab_form_id("dirt")) == NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_THING, hamlet_tab_form_id("trunk")) == NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_THING, hamlet_tab_form_id("stump")) == NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_THING, hamlet_tab_form_id("root")) == NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_GROUND,
                           hamlet_defs_material_id("tin")) == NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_GROUND,
                           hamlet_defs_material_id("copper")) == NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_GROUND,
                           hamlet_defs_material_id("iron")) == NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_GROUND,
                           hamlet_defs_material_id("wood")) == NULL)
        return fail("an H4a mark is missing");
    for (i = 0; i < n; i++) {
        m = hamlet_tab_mark(i);
        if (m == NULL || hamlet_tab_mark_of(m->of, m->ref) != m)
            return fail("a mark is not the mark of what it draws");
    }
    m = hamlet_tab_mark_of(HAMLET_MARK_NODE_FULL, tree);
    if (m == NULL || strcmp(m->name, "tree") != 0 ||
        m->shape != HAMLET_SHAPE_DISC || m->size[0] != 900 ||
        m->size[1] != 900 || m->size[2] != 6000 || m->least != 400 ||
        m->depth != 4 ||
        m->fill != 0x2E6E32ul)
        return fail("the mark of a full tree is not as written");
    m = hamlet_tab_mark_of(HAMLET_MARK_NODE_BARE, tree);
    if (m == NULL || m->size[0] != 300 || m->least != 0 ||
        m->fill != 0x7FAE82ul)
        return fail("the mark of a bare tree is not as written");
    m = hamlet_tab_mark_of(HAMLET_MARK_GROUND, dirt);
    if (m == NULL || m->shape != HAMLET_SHAPE_RECT || m->size[0] != 0 ||
        m->size[1] != 0 || m->size[2] != 0 || m->least != 0 ||
        m->depth != 0 || m->fill != 0xECE7DBul)
        return fail("the mark of dirt is not as written");
    m = hamlet_tab_mark_of(HAMLET_MARK_STOCK, 7);
    if (m == NULL || m->ref != -1 || m->depth != 1 || m->fill != 0xD4CCB8ul)
        return fail("the mark of the stockpile is not as written");
    m = hamlet_tab_mark_of(HAMLET_MARK_THING, log);
    if (m == NULL || m->shape != HAMLET_SHAPE_RECT || m->least != 300 ||
        m->depth != 2)
        return fail("the mark of a log is not as written");
    m = hamlet_tab_mark_of(HAMLET_MARK_HELD, bunch);
    if (m == NULL || m->shape != HAMLET_SHAPE_DISC || m->size[0] != 300 ||
        m->depth != 6 || m->fill != 0x8E2B57ul)
        return fail("the mark of a bunch in hand is not as written");
    m = hamlet_tab_mark_of(HAMLET_MARK_CREATURE, folk);
    if (m == NULL || m->size[0] != 600 || m->size[2] != 1700 ||
        m->depth != 5 || m->fill != 0x202124ul)
        return fail("the mark of the founders' kind is not as written");
    /* A boulder is never bare, and has no such mark; a bush has. */
    if (hamlet_tab_mark_of(HAMLET_MARK_NODE_BARE, boulder) != NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_NODE_BARE, bush) == NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_GROUND, -1) != NULL ||
        hamlet_tab_mark_of(HAMLET_MARK_THING, 999) != NULL)
        return fail("there is a mark of what nothing draws");
    return 0;
}

static int mode_load(void)
{
    const hamlet_tab_world *w;
    const hamlet_tab_time *t;
    const hamlet_node_kind *tree, *bush, *boulder;
    const hamlet_form *log;
    const hamlet_edition *e;
    char a[65], b[65];

    if (hamlet_tab_world_get() != NULL)
        return fail("tables before a load");
    if (hamlet_tables_load() != 0)
        return fail("the tables were refused");
    if (hamlet_tables_load() != 0)
        return fail("a second load failed");
    w = hamlet_tab_world_get();
    t = hamlet_tab_time_get();
    if (w->tile_edge != 1000 || w->chunk_edge != 8 || w->reach != 16 ||
        w->relief != 8 || w->sea != 2 || w->soil != 2)
        return fail("world is not as written");
    if (strcmp(hamlet_defs_material_name(w->kind_material[0]), "air") != 0 ||
        strcmp(hamlet_defs_material_name(w->kind_material[4]), "water") != 0)
        return fail("athanor's kinds are not their materials");
    /* 1,440 seconds at four ticks a second. */
    if (t->tick_ms != 250 || t->ticks_per_day != 5760 || t->month_days != 30 ||
        t->year_months != 12)
        return fail("time is not as written");
    tree = hamlet_tab_node(hamlet_tab_node_id("tree"));
    bush = hamlet_tab_node(hamlet_tab_node_id("bush"));
    boulder = hamlet_tab_node(hamlet_tab_node_id("boulder"));
    log = hamlet_tab_form(hamlet_tab_form_id("log"));
    if (tree == NULL || bush == NULL || boulder == NULL || log == NULL)
        return fail("a record is missing");
    /* A tree is eight logs of 62,500 ml; a log is 60 s of plain
     * labour, which is 240 ticks and 240,000 units. */
    if (tree->pieces != 8 || tree->piece_ml != 62500 ||
        tree->work_units != 240000 || !tree->rooted || tree->bears != 0 ||
        tree->wait != 90 || tree->grow != 3600 || tree->spacing != 2 ||
        tree->share != 600)
        return fail("tree is not as worked by hand");
    if (bush->pieces != 8 || bush->piece_ml != 500 || bush->bears != 30 ||
        bush->work_units != 20000)
        return fail("bush is not as worked by hand");
    if (boulder->piece != -1 || boulder->rooted || boulder->wait != 0 ||
        boulder->nground != 2 || boulder->pieces != 0)
        return fail("boulder is not as worked by hand");
    /* A log is a quarter by a quarter by one metre: four parts. A
     * tree's box fills its tile. */
    if (log->ml != 4 * HAMLET_ML_PER_PART || log->room_ml != 62500 ||
        hamlet_tab_form(tree->form)->room_ml != HAMLET_ML_PER_TILE)
        return fail("a form's room is not as worked by hand");
    if (hamlet_tab_verb(HAMLET_DO_TAKE)->stroke_ticks != 4 ||
        hamlet_tab_verb(HAMLET_DO_LIFT)->work_units != 4000 ||
        hamlet_tab_verb(HAMLET_DO_PUT)->stroke_ticks != 4 ||
        hamlet_tab_verb(HAMLET_DO_WAIT)->time_ticks != 16 ||
        hamlet_tab_verb(HAMLET_NDO) != NULL)
        return fail("a verb is not as worked by hand");
    e = hamlet_tab_edition(0);
    if (hamlet_tab_edition_count() != 1 || e->founders != 7 ||
        e->box[0] != 16 || e->box[2] != 4 || e->mm_per_tick != 350 ||
        e->stock_north != 2 || e->stock_east != 8 ||
        hamlet_tab_edition_id("e1") != 0 || hamlet_tab_edition_id("e2") != -1)
        return fail("the edition is not as worked by hand");
    hamlet_tables_sha256(a);
    hamlet_tables_sha256(b);
    if (strlen(a) != 64 || strcmp(a, b) != 0)
        return fail("the tables' hash is not steady");
    return 0;
}

static int mode_calendar(void)
{
    static const long long ticks[] = {
        0, 1, 247, 248, 5759, 5760, 5761, 172799, 172800, 2073599, 2073600,
        2073601, 9999999, 123456789
    };
    const hamlet_tab_time *t;
    hamlet_date d, e;
    char buf[40];
    size_t i;

    if (hamlet_tables_load() != 0)
        return fail("the tables were refused");
    t = hamlet_tab_time_get();
    hamlet_cal_date(0, &d);
    if (d.year != 1 || d.month != 1 || d.day != 1 || d.hour != 0 ||
        d.minute != 0 || d.second != 0)
        return fail("tick 0 is not midnight on the first day of year 1");
    /* The last tick of day 1 and the first of day 2. */
    hamlet_cal_date(5759, &d);
    hamlet_cal_date(5760, &e);
    if (d.day != 1 || d.hour != 23 || d.minute != 59 || d.second != 45 ||
        e.day != 2 || e.hour != 0 || e.second != 0 ||
        hamlet_cal_day(5759) != 0 || hamlet_cal_day(5760) != 1 ||
        hamlet_cal_day_tick(1) != 5760)
        return fail("a day is not 5,760 ticks");
    /* Thirty days to the month and twelve months to the year. */
    hamlet_cal_date(5760LL * 30, &d);
    hamlet_cal_date(5760LL * 360 - 1, &e);
    if (d.month != 2 || d.day != 1 || d.year != 1 || e.month != 12 ||
        e.day != 30 || e.year != 1)
        return fail("a month is not thirty days, or a year twelve months");
    for (i = 0; i < sizeof ticks / sizeof ticks[0]; i++) {
        hamlet_cal_date(ticks[i], &d);
        hamlet_cal_date(ticks[i] + 360 * t->ticks_per_day, &e);
        if (e.year != d.year + 1 || e.month != d.month || e.day != d.day ||
            e.hour != d.hour || e.minute != d.minute || e.second != d.second)
            return fail("360 days on is not the same day a year later");
        if (hamlet_cal_tick(&d) != ticks[i])
            return fail("a tick turned into a date and back is another tick");
    }
    hamlet_cal_stamp(248, buf, sizeof buf);
    if (strcmp(buf, "1-01-01 01:02:00") != 0)
        return fail("tick 248 is not two minutes past one");
    hamlet_cal_stamp(5760LL * (360 + 45) + 541, buf, sizeof buf);
    if (strcmp(buf, "2-02-16 02:15:15") != 0)
        return fail("a stamp in year 2 is wrong");
    d.year = 1;
    d.month = 13;
    d.day = 1;
    d.hour = d.minute = d.second = 0;
    if (hamlet_cal_tick(&d) != -1)
        return fail("month 13 is a date");
    d.month = 1;
    d.day = 31;
    if (hamlet_cal_tick(&d) != -1)
        return fail("day 31 is a date");
    return 0;
}

int main(int argc, char **argv)
{
    const char *m = argc > 1 ? argv[1] : "";

    if (strcmp(m, "load") == 0)
        return mode_load();
    if (strcmp(m, "calendar") == 0)
        return mode_calendar();
    if (strcmp(m, "schema") == 0) {
        hamlet_tables_schema(stdout);
        return 0;
    }
    if (strcmp(m, "text") == 0 || strcmp(m, "text-marked") == 0) {
        char hex[65];

        if (hamlet_tables_load() != 0 ||
            (m[4] == '-' && hamlet_marks_load() != 0))
            return 1;
        hamlet_tables_write(stdout);
        hamlet_tables_sha256(hex);
        printf("%s\n", hex);
        return 0;
    }
    if (strcmp(m, "marks") == 0)
        return mode_marks();
    if (strcmp(m, "old") == 0 && argc > 2 && strcmp(argv[2], "list") == 0)
        return mode_old("list");
    g_src = getenv("HAMLET_TEST_SRC");
    g_tmp = getenv("HAMLET_TEST_TMP");
    if (g_src == NULL || g_tmp == NULL)
        return fail("HAMLET_TEST_SRC and HAMLET_TEST_TMP are not set");
    if (setenv("HAMLET_DEFS", g_tmp, 1) != 0)
        return fail("cannot set HAMLET_DEFS");
    if (strcmp(m, "refuse") == 0)
        return mode_refuse();
    if (strcmp(m, "old") == 0)
        return mode_old(argc > 2 ? argv[2] : NULL);
    if (strcmp(m, "seven") == 0)
        return mode_seven();
    if (strcmp(m, "marks-refuse") == 0)
        return mode_marks_refuse();
    fprintf(stderr, "tables: unknown mode\n");
    return BAD_MODE;
}
