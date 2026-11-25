/*
 * hamlet_plate_text.c -- the plate as text (request E1-01, design H):
 * the map, the state and its hash, the dump and the table of events.
 * Provides: the Text part of hamlet_plate.h. Everything here reads
 * the plate and changes nothing; none of it looks into athanor's box,
 * so none of it makes a chunk.
 * Assumptions: ISO C99, and open_memstream of POSIX.1-2008 for the
 * hash. Records are written by name and never by their place in a
 * table, so a table that gains a row leaves every state as it was.
 */

/* Local Headers */
#include "hamlet_plate.h"
#include "hamlet_plate_in.h"
#include "hamlet_sha256.h"

/* Standard Headers */
#include <stdlib.h>
#include <string.h>

enum {
    STOCK_GLYPH = '_',          /* an empty stockpile tile; the tables
                                 * keep every other glyph off it */
    NO_GLYPH = '?'
};

static const char *const VERB_NAME[HAMLET_NPEV] = {
    "job", "take", "lift", "put", "spent", "sprout", "grow", "bear", "idle",
    "drop", "build", "mine", "fell", "fi" "sh", "plant", "chop"
};

static const char *const JOB_NAME[HAMLET_NJOB] = {
    "-", "take", "haul", "stock", "build", "mine", "fell", "fi" "sh", "plant",
    "chop"
};

static const char *const ACT_NAME[HAMLET_NACT] = {
    "none", "walk", "work", "lift", "put", "wait"
};

const char *hamlet_plate_verb_name(int verb)
{
    return verb >= 0 && verb < HAMLET_NPEV ? VERB_NAME[verb] : "?";
}

const char *hamlet_plate_job_name(int job)
{
    return job >= 0 && job < HAMLET_NJOB ? JOB_NAME[job] : "?";
}

const char *hamlet_plate_act_name(int act)
{
    return act >= 0 && act < HAMLET_NACT ? ACT_NAME[act] : "?";
}

static const char *form_name(int id)
{
    const hamlet_form *f = hamlet_tab_form(id);

    return f != NULL ? f->name : "-";
}

static const char *material_name(int id)
{
    const char *name = hamlet_defs_material_name(id);

    return name != NULL ? name : "-";
}

static char or_none(char glyph)
{
    return glyph != 0 ? glyph : NO_GLYPH;
}

/* What a column shows with nothing lying or standing in it. */
static char ground_glyph(const hamlet_plate *p, int col)
{
    const hamlet_tab_world *w = hamlet_tab_world_get();
    int kind, node;
    long long ml;

    ml = hamlet_pl_node_amount(p, col, &node);
    if (node >= 0)
        return hamlet_tab_node(node)->glyph[ml > 0 ? 0 : 1];
    if (hamlet_pl_stock_index(p, col) >= 0)
        return STOCK_GLYPH;
    kind = hamlet_ground_face(&p->ground, pl_x(p, col), pl_y(p, col));
    if (kind < 0 || kind >= HAMLET_TAB_KINDS)
        return NO_GLYPH;
    return or_none(hamlet_defs_material_glyph(w->kind_material[kind]));
}

void hamlet_plate_map(const hamlet_plate *p, int cx, int cy, int w, int h,
                      FILE *out)
{
    int x0 = cx - w / 2, y0 = cy - h / 2, i, x, y;
    char *glyph;
    int *lies;

    if (w < 1 || h < 1 || w > 4096 || h > 4096)
        return;
    glyph = malloc((size_t)w * (size_t)h);
    lies = calloc((size_t)w * (size_t)h, sizeof *lies);
    if (glyph == NULL || lies == NULL) {
        free(glyph);
        free(lies);
        return;
    }
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            int col = pl_col(p, x0 + x, y0 + y);

            glyph[y * w + x] = col < 0 ? ' ' : ground_glyph(p, col);
        }
    }
    /* Of the stacks lying in a tile, the one with the lowest id. */
    for (i = 0; i < p->nthing; i++) {
        const hamlet_thing *t = &p->thing[i];
        int at;

        if (t->id == 0 || t->holder != 0 || t->x < x0 || t->x >= x0 + w ||
            t->y < y0 || t->y >= y0 + h)
            continue;
        at = (t->y - y0) * w + (t->x - x0);
        if (lies[at] == 0 || t->id < lies[at]) {
            lies[at] = t->id;
            glyph[at] = or_none(hamlet_tab_form(t->form)->glyph);
        }
    }
    for (i = 0; i < p->ncreature; i++) {
        const hamlet_creature *c = &p->creature[i];

        if (c->id == 0 || c->x < x0 || c->x >= x0 + w || c->y < y0 ||
            c->y >= y0 + h)
            continue;
        glyph[(c->y - y0) * w + (c->x - x0)] =
            or_none(hamlet_defs_kind(c->kind)->glyph);
    }
    /* North at the top. */
    for (y = h - 1; y >= 0; y--) {
        fwrite(glyph + (size_t)y * (size_t)w, 1, (size_t)w, out);
        putc('\n', out);
    }
    free(glyph);
    free(lies);
}

static int by_id(const void *a, const void *b)
{
    const hamlet_thing *x = *(const hamlet_thing *const *)a;
    const hamlet_thing *y = *(const hamlet_thing *const *)b;

    return (x->id > y->id) - (x->id < y->id);
}

void hamlet_plate_write(const hamlet_plate *p, FILE *out)
{
    const hamlet_edition *e = hamlet_tab_edition(p->edition);
    const hamlet_thing **order = NULL;
    int i, j, n = 0;

    if (e == NULL)
        return;
    fprintf(out, "hamlet-plate 1\n");
    fprintf(out, "tables %s\n", p->tables_sha);
    fprintf(out, "seed %lu\n", (unsigned long)p->seed);
    fprintf(out, "tick %lld\n", p->tick);
    fprintf(out, "edition %s\n", e->name);
    if (p->board)
        fprintf(out, "ground board %d %d\n", p->ground.nx, p->ground.ny);
    else
        fprintf(out, "ground box %d %d %d\n", e->box[0], e->box[1],
                e->box[2]);
    fprintf(out, "founding %d %d\n", p->found_x, p->found_y);
    fprintf(out, "stockpile %d %d east %d north %d\n", p->stock_x, p->stock_y,
            p->stock_east, p->stock_north);
    fprintf(out, "next thing %d\n", p->next_thing);
    fprintf(out, "events %lld\n", p->nevent);
    fprintf(out, "creatures %d\n", p->ncreature);
    for (i = 0; i < p->ncreature; i++) {
        const hamlet_creature *c = &p->creature[i];

        fprintf(out, "creature %d kind %s tile %d %d %d point %d %d %d rate "
                "%d holds %d idle %d job %s stage %d target %d %d thing %d "
                "stock %d %lld freed %lld act %s begun %lld banked %lld due "
                "%lld", c->id, hamlet_defs_kind(c->kind)->name, c->x, c->y,
                c->z, c->mx, c->my, c->mz, c->rate, c->holds, c->idle,
                hamlet_plate_job_name(c->job), c->stage, c->job_x, c->job_y,
                c->job_thing, c->stock, c->stock_ml, c->freed_mg,
                hamlet_plate_act_name(c->act), c->act_begin, c->act_banked,
                c->due);
        if (c->act == HAMLET_ACT_WALK) {
            fprintf(out, " walk from %d %d walked %lld of %lld blocked %d "
                    "route %d", c->ox, c->oy, c->walked_mm, c->route_mm,
                    c->blocked, c->nroute);
            for (j = 0; j < c->nroute; j++)
                fprintf(out, " %d,%d", pl_x(p, c->route[j]),
                        pl_y(p, c->route[j]));
        }
        putc('\n', out);
    }
    /* Things, in order of id: where each slot lies in memory is not
     * state. */
    for (i = 0; i < p->nthing; i++)
        n += p->thing[i].id != 0;
    if (n > 0)
        order = malloc((size_t)n * sizeof *order);
    if (order != NULL) {
        for (i = 0, j = 0; i < p->nthing; i++) {
            if (p->thing[i].id != 0)
                order[j++] = &p->thing[i];
        }
        qsort(order, (size_t)n, sizeof *order, by_id);
    }
    fprintf(out, "things %d\n", order != NULL ? n : 0);
    for (i = 0; order != NULL && i < n; i++) {
        const hamlet_thing *t = order[i];

        fprintf(out, "thing %d form %s material %s count %ld ", t->id,
                form_name(t->form), material_name(t->material), t->count);
        if (t->holder != 0)
            fprintf(out, "held %d", t->holder);
        else
            fprintf(out, "at %d %d %d", t->x, t->y, t->z);
        fprintf(out, " owner %d reserved %d\n", t->owner, t->reserved);
    }
    free(order);
    /* A board's nodes are laid by hand, and no seed gives them. */
    for (i = 0; p->board && i < p->nsite; i++) {
        int col = p->site_col[i];

        fprintf(out, "site %d %d kind %s\n", pl_x(p, col), pl_y(p, col),
                hamlet_tab_node(p->site[col])->name);
    }
    /* Every node that is not as its seed made it, in order of
     * address. A node stands only on a site. */
    fprintf(out, "nodes %d\n", p->nnode);
    for (i = 0; i < p->nsite; i++) {
        int col = p->site_col[i];
        const hamlet_pnode *nd;

        if (p->node_at[col] < 0)
            continue;
        nd = &p->node[p->node_at[col]];
        fprintf(out, "node %d %d %d kind %s standing %d born %lld grown %lld "
                "taken %lld banked %lld bears %lld sprouts %lld reserved "
                "%d\n", nd->x, nd->y, pl_z(p, col),
                hamlet_tab_node(nd->kind)->name, nd->standing, nd->born,
                nd->grown, nd->taken, nd->banked, nd->bear_day,
                nd->sprout_day, nd->reserved);
    }
    for (i = 0; i < hamlet_pl_nstock(p); i++) {
        if (p->stock_reserved[i] != 0)
            fprintf(out, "reserved %d %lld\n", i, p->stock_reserved[i]);
    }
    fprintf(out, "end\n");
}

void hamlet_plate_hash(const hamlet_plate *p, char hex[65])
{
    char *text = NULL;
    size_t len = 0;
    FILE *mem = open_memstream(&text, &len);

    hex[0] = '\0';
    if (mem == NULL)
        return;
    hamlet_plate_write(p, mem);
    if (fclose(mem) == 0 && text != NULL)
        hamlet_sha256_of(text, len, hex);
    free(text);
}

void hamlet_plate_dump(const hamlet_plate *p, FILE *out)
{
    const hamlet_edition *e = hamlet_tab_edition(p->edition);
    char stamp[40];
    int i, j;

    if (e == NULL)
        return;
    hamlet_cal_stamp(p->tick, stamp, sizeof stamp);
    fprintf(out, "plate\n");
    fprintf(out, "seed %lu\n", (unsigned long)p->seed);
    fprintf(out, "edition %s\n", e->name);
    fprintf(out, "tick %lld\n", p->tick);
    fprintf(out, "date %s\n", stamp);
    fprintf(out, "founding %d %d\n", p->found_x, p->found_y);
    fprintf(out, "stockpile %d %d east %d north %d\n", p->stock_x, p->stock_y,
            p->stock_east, p->stock_north);
    fprintf(out, "creatures %d\n", p->ncreature);
    for (i = 0; i < p->ncreature; i++) {
        const hamlet_creature *c = &p->creature[i];
        const hamlet_thing *held = NULL;

        for (j = 0; j < p->nthing; j++) {
            if (c->holds != 0 && p->thing[j].id == c->holds)
                held = &p->thing[j];
        }
        fprintf(out, "%d %s %d %d %d %s %s ", c->id,
                hamlet_defs_kind(c->kind)->name, c->x, c->y, c->z,
                hamlet_plate_job_name(c->job), hamlet_plate_act_name(c->act));
        if (held != NULL)
            fprintf(out, "%ld %s\n", held->count, form_name(held->form));
        else
            fprintf(out, "-\n");
    }
    /* The things by form: in the stockpile, lying outside it, and in
     * hands. A form with no matter of its own is no thing. */
    fprintf(out, "things\n");
    for (i = 0; i < hamlet_tab_form_count(); i++) {
        const hamlet_form *f = hamlet_tab_form(i);
        long in = 0, outside = 0, held = 0;

        if (f->ml <= 0)
            continue;
        for (j = 0; j < p->nthing; j++) {
            const hamlet_thing *t = &p->thing[j];

            if (t->id == 0 || t->form != i)
                continue;
            if (t->holder != 0)
                held += t->count;
            else if (t->owner != 0)
                in += t->count;
            else
                outside += t->count;
        }
        fprintf(out, "%s stockpile %ld outside %ld held %ld\n", f->name, in,
                outside, held);
    }
    fprintf(out, "nodes\n");
    fprintf(out, "spent %lld\n", p->spent);
    fprintf(out, "sprouted %lld\n", p->sprouts);
}

void hamlet_plate_event_header(FILE *out)
{
    fprintf(out, "seq\ttick\ttime\tverb\twho\tjob\tnode\tthing\tform\t"
            "material\tcount\tml\towner\tx\ty\tz\n");
}

void hamlet_plate_event_row(const hamlet_pevent *e, FILE *out)
{
    char stamp[40];

    hamlet_cal_stamp(e->tick, stamp, sizeof stamp);
    fprintf(out, "%lld\t%lld\t%s\t%s\t%d\t%s\t", e->seq, e->tick, stamp,
            hamlet_plate_verb_name(e->verb), e->who,
            hamlet_plate_job_name(e->job));
    if (e->node)
        fprintf(out, "%d,%d,%d", e->nx, e->ny, e->nz);
    else
        putc('-', out);
    fprintf(out, "\t%d\t%s\t%s\t%ld\t%lld\t%d\t%d\t%d\t%d\n", e->thing,
            form_name(e->form), material_name(e->material), e->count, e->ml,
            e->owner, e->x, e->y, e->z);
}
