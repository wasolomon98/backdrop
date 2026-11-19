/*
 * test/ground.c -- request E1-01, criterion 4: the plate's ground in
 * athanor's box. Compiled by test.sh; not part of any binary.
 *
 * Usage: ground MODE ...
 *   tiles A B   seeds A to B: every tile of the first edition's box
 *               is 64 cells of one kind in athanor's chunks, and that
 *               kind is the land rule's (WORLD-9, WORLD-12); a tile
 *               in every 97 is read again through
 *               hamlet_ground_cells
 *   banks A B   seeds A to B: every height is from 0 to the relief,
 *               and no two columns that share a face differ by more
 *               than one tile, in the box and eight tiles beyond it
 *   order SEED  athanor's own check: the box made forwards and made
 *               backwards has the same checksums
 *   flat        a board's ground: flat, dirt over stone, and dry
 * Prints its counts, the breaks last as "breaks N", and exits 0; or
 * says why it could not run and exits 1.
 */

/* Local Headers */
#include "hamlet_ground.h"

/* Standard Headers */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int die(const char *what)
{
    fprintf(stderr, "ground: %s\n", what);
    return 1;
}

/* The breaks in one ground: tiles that are not 64 cells of the kind
 * its rule gives them. *tiles gets how many were looked at. */
static long long tile_breaks(hamlet_ground *g, long long *tiles)
{
    const hamlet_tab_world *w = hamlet_tab_world_get();
    int edge = w->chunk_edge, per = HAMLET_CELLS_PER_TILE;
    long long breaks = 0, seen = 0;
    int cx, cy, cz, i, j, k, a, b, c;

    for (cz = g->box.oz; cz < g->box.oz + g->box.nz; cz++) {
        for (cy = g->box.oy; cy < g->box.oy + g->box.ny; cy++) {
            for (cx = g->box.ox; cx < g->box.ox + g->box.nx; cx++) {
                const chunk *ch = chunk_box_chunk(&g->box, cx, cy, cz);

                if (ch == NULL)
                    return -1;
                for (k = 0; k < edge; k++) {
                    for (j = 0; j < edge; j++) {
                        for (i = 0; i < edge; i++) {
                            int x = cx * edge + i, y = cy * edge + j;
                            int z = cz * edge + k, bad = 0;
                            int want = hamlet_ground_kind(g, x, y, z);

                            /* A board's box may be wider than the
                             * board. */
                            if (want < 0)
                                continue;
                            seen++;
                            for (c = 0; c < per && !bad; c++) {
                                for (b = 0; b < per && !bad; b++) {
                                    for (a = 0; a < per && !bad; a++)
                                        bad = chunk_get(ch, i * per + a,
                                                        j * per + b,
                                                        k * per + c) != want;
                                }
                            }
                            if (!bad && seen % 97 == 0) {
                                int count[HAMLET_TAB_KINDS];

                                bad = hamlet_ground_cells(g, x, y, z,
                                                          count) != 0 ||
                                      count[want] != HAMLET_PARTS;
                            }
                            breaks += bad;
                        }
                    }
                }
            }
        }
    }
    *tiles = seen;
    return breaks;
}

static int mode_tiles(int a, int b)
{
    const hamlet_edition *e = hamlet_tab_edition(0);
    long long tiles = 0, breaks = 0, dense = 0;
    int seed;

    for (seed = a; seed <= b; seed++) {
        hamlet_ground g;
        long long n = 0, bad;

        if (hamlet_ground_open(&g, (uint32_t)seed, e->box[0], e->box[1],
                               e->box[2]) != 0)
            return die("a ground could not be made");
        bad = tile_breaks(&g, &n);
        if (bad < 0)
            return die("a chunk could not be made");
        breaks += bad;
        tiles += n;
        dense += (long long)g.box.dense;
        hamlet_ground_close(&g);
    }
    printf("tiles %lld\n", tiles);
    printf("dense %lld\n", dense);
    printf("breaks %lld\n", breaks);
    return 0;
}

static int mode_banks(int a, int b)
{
    const hamlet_tab_world *w = hamlet_tab_world_get();
    const hamlet_edition *e = hamlet_tab_edition(0);
    int nx = e->box[0] * w->chunk_edge, ny = e->box[1] * w->chunk_edge;
    long long breaks = 0, columns = 0, wet = 0, sand = 0;
    int seed, x, y, margin = 8;

    for (seed = a; seed <= b; seed++) {
        for (y = -ny / 2 - margin; y < ny / 2 + margin; y++) {
            for (x = -nx / 2 - margin; x < nx / 2 + margin; x++) {
                int h = hamlet_land_height((uint32_t)seed, x, y);
                int east = hamlet_land_height((uint32_t)seed, x + 1, y);
                int north = hamlet_land_height((uint32_t)seed, x, y + 1);

                columns++;
                breaks += h < 0 || h > w->relief;
                breaks += east - h > 1 || h - east > 1;
                breaks += north - h > 1 || h - north > 1;
                wet += hamlet_land_kind(h, h + 1) == CHUNK_WATER;
                sand += hamlet_land_kind(h, h) == CHUNK_SAND &&
                        hamlet_land_kind(h, h + 1) == CHUNK_AIR;
            }
        }
    }
    printf("columns %lld\n", columns);
    printf("water %lld per mille\n", wet * 1000 / columns);
    printf("sand %lld per mille\n", sand * 1000 / columns);
    printf("breaks %lld\n", breaks);
    return 0;
}

static int mode_order(int seed)
{
    const hamlet_edition *e = hamlet_tab_edition(0);
    hamlet_ground f, r;
    long long breaks = 0, chunks = 0;
    int cx, cy, cz;

    if (hamlet_ground_open(&f, (uint32_t)seed, e->box[0], e->box[1],
                           e->box[2]) != 0 ||
        hamlet_ground_open(&r, (uint32_t)seed, e->box[0], e->box[1],
                           e->box[2]) != 0)
        return die("a ground could not be made");
    if (chunk_box_make_all(&f.box) != 0)
        return die("the box could not be made forwards");
    for (cz = r.box.oz + r.box.nz - 1; cz >= r.box.oz; cz--) {
        for (cy = r.box.oy + r.box.ny - 1; cy >= r.box.oy; cy--) {
            for (cx = r.box.ox + r.box.nx - 1; cx >= r.box.ox; cx--) {
                if (chunk_box_chunk(&r.box, cx, cy, cz) == NULL)
                    return die("the box could not be made backwards");
            }
        }
    }
    for (cz = f.box.oz; cz < f.box.oz + f.box.nz; cz++) {
        for (cy = f.box.oy; cy < f.box.oy + f.box.ny; cy++) {
            for (cx = f.box.ox; cx < f.box.ox + f.box.nx; cx++) {
                const chunk *a = chunk_box_peek(&f.box, cx, cy, cz);
                const chunk *b = chunk_box_peek(&r.box, cx, cy, cz);

                chunks++;
                breaks += a == NULL || b == NULL || a->form != b->form ||
                          chunk_checksum(a) != chunk_checksum(b);
            }
        }
    }
    breaks += f.box.held != r.box.held || f.box.dense != r.box.dense ||
              chunk_box_bytes(&f.box) != chunk_box_bytes(&r.box);
    printf("chunks %lld\n", chunks);
    printf("breaks %lld\n", breaks);
    hamlet_ground_close(&f);
    hamlet_ground_close(&r);
    return 0;
}

static int mode_flat(void)
{
    const hamlet_tab_world *w = hamlet_tab_world_get();
    hamlet_ground g;
    long long tiles = 0, breaks;
    int x, y;

    if (hamlet_ground_flat(&g, 11, 5) != 0)
        return die("a board's ground could not be made");
    breaks = tile_breaks(&g, &tiles);
    if (breaks < 0)
        return die("a chunk could not be made");
    for (y = 0; y < 5; y++) {
        for (x = 0; x < 11; x++) {
            breaks += hamlet_ground_top(&g, x, y) != 0;
            breaks += !hamlet_ground_dry(&g, x, y);
            breaks += hamlet_ground_kind(&g, x, y, 0) != CHUNK_DIRT;
            breaks += hamlet_ground_kind(&g, x, y, 1) != CHUNK_AIR;
            breaks += hamlet_ground_kind(&g, x, y, -w->soil) != CHUNK_STONE;
        }
    }
    breaks += hamlet_ground_has(&g, 11, 0) || hamlet_ground_has(&g, -1, 0) ||
              hamlet_ground_has(&g, 0, 5);
    printf("tiles %lld\n", tiles);
    printf("breaks %lld\n", breaks);
    hamlet_ground_close(&g);
    return 0;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (hamlet_tables_load() != 0)
        return die("the tables did not load");
    if (strcmp(mode, "tiles") == 0 && argc == 4)
        return mode_tiles(atoi(argv[2]), atoi(argv[3]));
    if (strcmp(mode, "banks") == 0 && argc == 4)
        return mode_banks(atoi(argv[2]), atoi(argv[3]));
    if (strcmp(mode, "order") == 0 && argc == 3)
        return mode_order(atoi(argv[2]));
    if (strcmp(mode, "flat") == 0 && argc == 2)
        return mode_flat();
    return die("usage: ground tiles|banks A B | order SEED | flat");
}
