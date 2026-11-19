/* chunk.c -- implementation of chunk.h */

/* Local Headers */
#include "chunk.h"

/* Standard Headers */
#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Addresses */

int32_t chunk_of_cell(int32_t i)
{
    int32_t q = i / CHUNK_EDGE;
    return i % CHUNK_EDGE < 0 ? q - 1 : q;
}

int chunk_in_cell(int32_t i)
{
    int r = (int)(i % CHUNK_EDGE);
    return r < 0 ? r + CHUNK_EDGE : r;
}

int chunk_index(int x, int y, int z)
{
    assert(x >= 0 && x < CHUNK_EDGE && y >= 0 && y < CHUNK_EDGE && z >= 0 && z < CHUNK_EDGE
           && "chunk_index: place outside the chunk");
    return x + CHUNK_EDGE * (y + CHUNK_EDGE * z);
}

int chunk_cell_of_pos(double x, int32_t *i)
{
    if (!isfinite(x)) return -1;
    double f = floor(x / CHUNK_VOXEL_SIZE);
    if (f < -2147483648.0 || f > 2147483647.0) return -1;
    *i = (int32_t)f;
    return 0;
}

double chunk_pos_of_cell(int32_t i)
{
    return (double)i * CHUNK_VOXEL_SIZE;
}

/* Kinds */

// The table of kinds is data: names and glyphs in code order.
static const struct { const char *name; char glyph; int solid; } kinds[CHUNK_KINDS] = {
    { "air", '.', 0 }, { "stone", '#', 1 }, { "dirt", 'd', 1 }, { "sand", 's', 1 },
    { "water", '~', 0 },
};

const char *chunk_kind_name(int kind)
{
    return kind >= 0 && kind < CHUNK_KINDS ? kinds[kind].name : NULL;
}

char chunk_kind_glyph(int kind)
{
    return kind >= 0 && kind < CHUNK_KINDS ? kinds[kind].glyph : '?';
}

int chunk_kind_solid(int kind)
{
    return kind >= 0 && kind < CHUNK_KINDS && kinds[kind].solid;
}

/* Chunks */

void chunk_init(chunk *c, int32_t cx, int32_t cy, int32_t cz, int kind)
{
    assert(kind >= 0 && kind < CHUNK_KINDS && "chunk_init: kind outside the table");
    c->cx = cx;
    c->cy = cy;
    c->cz = cz;
    c->form = CHUNK_UNIFORM;
    c->kind = (unsigned char)kind;
    c->cell = NULL;
}

void chunk_release(chunk *c)
{
    free(c->cell);
    c->cell = NULL;
    c->form = CHUNK_UNIFORM;
    c->kind = CHUNK_AIR;
}

int chunk_expand(chunk *c)
{
    if (c->form == CHUNK_DENSE) return 0;
    unsigned char *cells = malloc(CHUNK_CELLS);
    if (!cells) { errno = ENOMEM; return -1; }
    memset(cells, c->kind, CHUNK_CELLS);
    c->cell = cells;
    c->form = CHUNK_DENSE;
    return 0;
}

int chunk_collapse(chunk *c)
{
    if (c->form == CHUNK_UNIFORM) return 0;
    unsigned char first = c->cell[0];
    for (int n = 1; n < CHUNK_CELLS; n++)
        if (c->cell[n] != first) return 0;
    free(c->cell);
    c->cell = NULL;
    c->form = CHUNK_UNIFORM;
    c->kind = first;
    return 1;
}

int chunk_get(const chunk *c, int x, int y, int z)
{
    return c->form == CHUNK_DENSE ? c->cell[chunk_index(x, y, z)] : c->kind;
}

int chunk_set(chunk *c, int x, int y, int z, int kind)
{
    assert(kind >= 0 && kind < CHUNK_KINDS && "chunk_set: kind outside the table");
    int at = chunk_index(x, y, z);
    if (c->form == CHUNK_UNIFORM) {
        if (c->kind == kind) return 0;
        if (chunk_expand(c) != 0) return -1;
    }
    c->cell[at] = (unsigned char)kind;
    return 0;
}

// FNV-1a 64 over the bytes in index order. A uniform chunk is hashed as the bytes it would have,
// without making them.
unsigned long long chunk_checksum(const chunk *c)
{
    unsigned long long h = 0xcbf29ce484222325ULL;
    for (int n = 0; n < CHUNK_CELLS; n++) {
        unsigned char b = c->form == CHUNK_DENSE ? c->cell[n] : c->kind;
        h = (h ^ b) * 0x100000001b3ULL;
    }
    return h;
}

void chunk_count(const chunk *c, unsigned long counts[CHUNK_KINDS])
{
    memset(counts, 0, CHUNK_KINDS * sizeof counts[0]);
    if (c->form == CHUNK_UNIFORM) {
        counts[c->kind] = CHUNK_CELLS;
        return;
    }
    for (int n = 0; n < CHUNK_CELLS; n++) {
        assert(c->cell[n] < CHUNK_KINDS && "chunk_count: cell outside the table");
        counts[c->cell[n]]++;
    }
}

size_t chunk_bytes(const chunk *c)
{
    return sizeof *c + (c->form == CHUNK_DENSE ? CHUNK_CELLS : 0);
}

/* The box */

// The one place a chunk's coordinates become a slot: -1 outside the box.
static long slot_index(const chunk_box *b, int32_t cx, int32_t cy, int32_t cz)
{
    long long x = (long long)cx - b->ox, y = (long long)cy - b->oy, z = (long long)cz - b->oz;
    if (x < 0 || x >= b->nx || y < 0 || y >= b->ny || z < 0 || z >= b->nz) return -1;
    return (long)(x + (long long)b->nx * (y + (long long)b->ny * z));
}

int chunk_box_contains(const chunk_box *b, int32_t cx, int32_t cy, int32_t cz)
{
    return slot_index(b, cx, cy, cz) >= 0;
}

int chunk_box_new(chunk_box *b, unsigned long long seed, chunk_gen gen,
                  int32_t ox, int32_t oy, int32_t oz, int nx, int ny, int nz)
{
    *b = (chunk_box){ 0 };
    if (!gen || nx < 1 || ny < 1 || nz < 1) { errno = EINVAL; return -1; }
    if (ox < CHUNK_COORD_MIN || oy < CHUNK_COORD_MIN || oz < CHUNK_COORD_MIN
        || (long long)ox + nx - 1 > CHUNK_COORD_MAX || (long long)oy + ny - 1 > CHUNK_COORD_MAX
        || (long long)oz + nz - 1 > CHUNK_COORD_MAX) { errno = ERANGE; return -1; }
    size_t count = (size_t)nx;
    if (count > (size_t)-1 / (size_t)ny || count * (size_t)ny > (size_t)-1 / (size_t)nz
        || count * (size_t)ny * (size_t)nz > (size_t)-1 / sizeof(chunk *)) {
        errno = ERANGE;
        return -1;
    }
    count *= (size_t)ny * (size_t)nz;
    chunk **slot = calloc(count, sizeof *slot);
    if (!slot) { errno = ENOMEM; return -1; }
    b->seed = seed;
    b->gen = gen;
    b->ox = ox; b->oy = oy; b->oz = oz;
    b->nx = nx; b->ny = ny; b->nz = nz;
    b->count = count;
    b->slot = slot;
    return 0;
}

void chunk_box_free(chunk_box *b)
{
    for (size_t n = 0; n < b->count; n++) {
        if (!b->slot[n]) continue;
        chunk_release(b->slot[n]);
        free(b->slot[n]);
    }
    free(b->slot);
    *b = (chunk_box){ 0 };
}

const chunk *chunk_box_peek(const chunk_box *b, int32_t cx, int32_t cy, int32_t cz)
{
    long at = slot_index(b, cx, cy, cz);
    return at < 0 ? NULL : b->slot[at];
}

chunk *chunk_box_chunk(chunk_box *b, int32_t cx, int32_t cy, int32_t cz)
{
    long at = slot_index(b, cx, cy, cz);
    if (at < 0) { errno = ERANGE; return NULL; }
    if (b->slot[at]) return b->slot[at];
    chunk *c = malloc(sizeof *c);
    if (!c) { errno = ENOMEM; return NULL; }
    if (b->gen(c, b->seed, cx, cy, cz) != 0) {
        int e = errno;
        free(c);
        errno = e;
        return NULL;
    }
    b->slot[at] = c;
    b->held++;
    if (c->form == CHUNK_DENSE) b->dense++;
    return c;
}

chunk *chunk_box_neighbour(chunk_box *b, const chunk *c, int dir)
{
    static const int d[6][3] = {
        { -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 },
    };
    assert(dir >= 0 && dir < 6 && "chunk_box_neighbour: direction is 0 to 5");
    return chunk_box_chunk(b, c->cx + d[dir][0], c->cy + d[dir][1], c->cz + d[dir][2]);
}

int chunk_box_make_all(chunk_box *b)
{
    for (int z = 0; z < b->nz; z++)
        for (int y = 0; y < b->ny; y++)
            for (int x = 0; x < b->nx; x++)
                if (!chunk_box_chunk(b, b->ox + x, b->oy + y, b->oz + z)) return -1;
    return 0;
}

int chunk_box_get(chunk_box *b, int32_t i, int32_t j, int32_t k)
{
    int32_t cx = chunk_of_cell(i), cy = chunk_of_cell(j), cz = chunk_of_cell(k);
    if (slot_index(b, cx, cy, cz) < 0) return CHUNK_AIR;
    chunk *c = chunk_box_chunk(b, cx, cy, cz);
    if (!c) return CHUNK_AIR;
    return chunk_get(c, chunk_in_cell(i), chunk_in_cell(j), chunk_in_cell(k));
}

int chunk_box_set(chunk_box *b, int32_t i, int32_t j, int32_t k, int kind)
{
    chunk *c = chunk_box_chunk(b, chunk_of_cell(i), chunk_of_cell(j), chunk_of_cell(k));
    if (!c) return -1;
    int was_dense = c->form == CHUNK_DENSE;
    if (chunk_set(c, chunk_in_cell(i), chunk_in_cell(j), chunk_in_cell(k), kind) != 0) return -1;
    if (!was_dense && c->form == CHUNK_DENSE) b->dense++;
    return 0;
}

void chunk_box_settle(chunk_box *b)
{
    for (size_t n = 0; n < b->count; n++)
        if (b->slot[n] && chunk_collapse(b->slot[n]) == 1) b->dense--;
}

size_t chunk_box_bytes(const chunk_box *b)
{
    return b->held * sizeof(chunk) + b->dense * CHUNK_CELLS;
}

size_t chunk_box_index_bytes(const chunk_box *b)
{
    return b->count * sizeof(chunk *);
}

/* Sampling */

int chunk_box_sample_cell(chunk_box *b, double x, double y, double z, int *kind)
{
    int32_t i, j, k;
    if (chunk_cell_of_pos(x, &i) != 0 || chunk_cell_of_pos(y, &j) != 0
        || chunk_cell_of_pos(z, &k) != 0) { errno = ERANGE; return -1; }
    *kind = chunk_box_get(b, i, j, k);
    return 0;
}

// Cell addresses of the centres within [lo, hi] on one axis: the smallest i with
// (i + 1/2) size >= lo and the largest with (i + 1/2) size <= hi. Empty when last < first.
static int centre_range(double lo, double hi, int32_t *first, int32_t *last)
{
    double f = ceil(lo / CHUNK_VOXEL_SIZE - 0.5), l = floor(hi / CHUNK_VOXEL_SIZE - 0.5);
    if (!(f >= -2147483648.0 && f <= 2147483647.0 && l >= -2147483648.0 && l <= 2147483647.0))
        return -1;
    *first = (int32_t)f;
    *last = (int32_t)l;
    return 0;
}

int chunk_box_sample_box(chunk_box *b, double x, double y, double z, double half,
                         unsigned long counts[CHUNK_KINDS])
{
    if (!(half > 0.0 && half <= CHUNK_HALF_MAX)) { errno = EDOM; return -1; }
    int32_t i0, i1, j0, j1, k0, k1;
    if (!isfinite(x) || !isfinite(y) || !isfinite(z)
        || centre_range(x - half, x + half, &i0, &i1) != 0
        || centre_range(y - half, y + half, &j0, &j1) != 0
        || centre_range(z - half, z + half, &k0, &k1) != 0) { errno = ERANGE; return -1; }
    memset(counts, 0, CHUNK_KINDS * sizeof counts[0]);
    for (long long k = k0; k <= k1; k++)
        for (long long j = j0; j <= j1; j++)
            for (long long i = i0; i <= i1; i++)
                counts[chunk_box_get(b, (int32_t)i, (int32_t)j, (int32_t)k)]++;
    return 0;
}

// Amanatides and Woo's grid walk: t is the distance along the unit direction; tmax[a] is the
// distance to the next cell boundary on axis a and tdelta[a] the distance between boundaries.
int chunk_box_sample_ray(chunk_box *b, double x, double y, double z, double dx, double dy,
                         double dz, double range, chunk_hit *hit)
{
    double len = sqrt(dx * dx + dy * dy + dz * dz);
    if (!isfinite(len) || len == 0.0 || !(range > 0.0) || !isfinite(range)) {
        errno = EDOM;
        return -1;
    }
    int32_t cell[3];
    if (chunk_cell_of_pos(x, &cell[0]) != 0 || chunk_cell_of_pos(y, &cell[1]) != 0
        || chunk_cell_of_pos(z, &cell[2]) != 0) { errno = ERANGE; return -1; }
    double p[3] = { x, y, z }, d[3] = { dx / len, dy / len, dz / len };
    double tmax[3], tdelta[3];
    int step[3];
    for (int a = 0; a < 3; a++) {
        if (d[a] > 0.0) {
            step[a] = 1;
            tmax[a] = (chunk_pos_of_cell(cell[a]) + CHUNK_VOXEL_SIZE - p[a]) / d[a];
            tdelta[a] = CHUNK_VOXEL_SIZE / d[a];
        } else if (d[a] < 0.0) {
            step[a] = -1;
            tmax[a] = (chunk_pos_of_cell(cell[a]) - p[a]) / d[a];
            tdelta[a] = -CHUNK_VOXEL_SIZE / d[a];
        } else {
            step[a] = 0;
            tmax[a] = tdelta[a] = HUGE_VAL;
        }
    }
    double t = 0.0;
    hit->kind = -1;
    hit->dist = hit->x = hit->y = hit->z = 0.0;
    for (;;) {
        int kind = chunk_box_get(b, cell[0], cell[1], cell[2]);
        if (kind != CHUNK_AIR) {
            hit->kind = kind;
            hit->dist = t;
            hit->x = p[0] + d[0] * t;
            hit->y = p[1] + d[1] * t;
            hit->z = p[2] + d[2] * t;
            return 0;
        }
        int a = tmax[0] <= tmax[1] ? (tmax[0] <= tmax[2] ? 0 : 2) : (tmax[1] <= tmax[2] ? 1 : 2);
        if (tmax[a] > range) return 0;
        if ((step[a] > 0 && cell[a] == INT32_MAX) || (step[a] < 0 && cell[a] == INT32_MIN))
            return 0;
        t = tmax[a];
        cell[a] += step[a];
        tmax[a] += tdelta[a];
    }
}

/* Probes */

// The cell beyond a chunk's face, in the chunk next door: x, y, z are the place of the cell in
// the chunk that is stepped out of, and the result is read from the neighbour's wrapped place.
static int beyond_kind(const chunk *next, int x, int y, int z)
{
    if (!next) return CHUNK_AIR;
    return chunk_get(next, (x + CHUNK_EDGE) % CHUNK_EDGE, (y + CHUNK_EDGE) % CHUNK_EDGE,
                     (z + CHUNK_EDGE) % CHUNK_EDGE);
}

// A face of a non-air cell is exposed when the cell beyond it is air, or is water and the cell is
// not water. Outside the box is air.
static int exposed(int here, int beyond)
{
    if (here == CHUNK_AIR) return 0;
    if (beyond == CHUNK_AIR) return 1;
    return beyond == CHUNK_WATER && here != CHUNK_WATER;
}

int chunk_box_probe(chunk_box *b, int cross, unsigned long long *faces)
{
    static const int d[6][3] = {
        { -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 },
    };
    if (chunk_box_make_all(b) != 0) return -1;
    unsigned long long total = 0;
    for (size_t n = 0; n < b->count; n++) {
        const chunk *c = b->slot[n];
        const chunk *next[6];
        for (int f = 0; f < 6; f++) {
            next[f] = chunk_box_neighbour(b, c, f);
        }
        for (int z = 0; z < CHUNK_EDGE; z++)
            for (int y = 0; y < CHUNK_EDGE; y++)
                for (int x = 0; x < CHUNK_EDGE; x++) {
                    int here = chunk_get(c, x, y, z);
                    for (int f = 0; f < 6; f++) {
                        int nx = x + d[f][0], ny = y + d[f][1], nz = z + d[f][2];
                        int inside = nx >= 0 && nx < CHUNK_EDGE && ny >= 0 && ny < CHUNK_EDGE
                                     && nz >= 0 && nz < CHUNK_EDGE;
                        if (!inside && !cross) continue;
                        int beyond = inside ? chunk_get(c, nx, ny, nz)
                                            : beyond_kind(next[f], nx, ny, nz);
                        total += (unsigned long long)exposed(here, beyond);
                    }
                }
    }
    *faces = total;
    return 0;
}

/* Tests */

#ifdef CHUNK_TEST
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks;
static int failures;

#define CHECK(cond, name) do { checks++; if (!(cond)) { failures++; \
    printf("FAIL %s (line %d)\n", (name), __LINE__); } } while (0)

/* The checksum, written again here and independent of chunk_checksum: FNV-1a 64. */
static unsigned long long fnv(const unsigned char *p, size_t n)
{
    unsigned long long h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001b3ULL; }
    return h;
}

/* A generator that makes the world all air, so tests edit it by hand. */
static int gen_air(chunk *out, unsigned long long seed, int32_t cx, int32_t cy, int32_t cz)
{
    (void)seed;
    chunk_init(out, cx, cy, cz, CHUNK_AIR);
    return 0;
}

/* A generator with every form: the chunks at cz == 0 are dense with a varied pattern, the rest
   are uniform with a kind that depends on the coordinates. */
static int pattern_kind(int32_t i, int32_t j, int32_t k)
{
    return (int)(((i * 7 + j * 13 + k * 3) % CHUNK_KINDS + CHUNK_KINDS) % CHUNK_KINDS);
}

static int gen_pattern(chunk *out, unsigned long long seed, int32_t cx, int32_t cy, int32_t cz)
{
    (void)seed;
    if (cz != 0) {
        chunk_init(out, cx, cy, cz, (int)(((cx + cy + cz) % 4 + 4) % 4));
        return 0;
    }
    chunk_init(out, cx, cy, cz, CHUNK_AIR);
    if (chunk_expand(out) != 0) return -1;
    for (int z = 0; z < CHUNK_EDGE; z++)
        for (int y = 0; y < CHUNK_EDGE; y++)
            for (int x = 0; x < CHUNK_EDGE; x++)
                out->cell[chunk_index(x, y, z)] = (unsigned char)pattern_kind(
                    cx * CHUNK_EDGE + x, cy * CHUNK_EDGE + y, z);
    return 0;
}

static int gen_fails(chunk *out, unsigned long long seed, int32_t cx, int32_t cy, int32_t cz)
{
    (void)out; (void)seed; (void)cx; (void)cy; (void)cz;
    errno = ENOMEM;
    return -1;
}

static void test_addresses(void)
{
    /* the cell address splits into chunk and place by floor division */
    struct { int32_t i; int32_t chunk; int in; } t[] = {
        { 0, 0, 0 }, { 31, 0, 31 }, { 32, 1, 0 }, { 33, 1, 1 }, { -1, -1, 31 },
        { -32, -1, 0 }, { -33, -2, 31 }, { -64, -2, 0 },
        { INT32_MIN, CHUNK_COORD_MIN, 0 }, { INT32_MAX, CHUNK_COORD_MAX, 31 },
    };
    for (size_t n = 0; n < sizeof t / sizeof t[0]; n++) {
        CHECK(chunk_of_cell(t[n].i) == t[n].chunk, "addressing: chunk of a cell");
        CHECK(chunk_in_cell(t[n].i) == t[n].in, "addressing: place in the chunk");
    }
    /* floor division is the shift and mask of two's complement, and the pieces put it back */
    int bad = 0;
    for (long v = -3000; v <= 3000; v++) {
        int32_t i = (int32_t)v;
        if (chunk_of_cell(i) != (i >> CHUNK_EDGE_BITS)) bad++;
        if (chunk_in_cell(i) != (i & (CHUNK_EDGE - 1))) bad++;
        if (chunk_of_cell(i) * CHUNK_EDGE + chunk_in_cell(i) != i) bad++;
    }
    CHECK(bad == 0, "addressing: floor division, shift and mask agree and round-trip");
    CHECK(CHUNK_COORD_MIN * (long long)CHUNK_EDGE == INT32_MIN,
          "addressing: min chunk is int32 min");
    CHECK((CHUNK_COORD_MAX + 1) * (long long)CHUNK_EDGE - 1 == INT32_MAX, "addressing: max chunk");

    /* the index is one function and is a bijection onto 0..CELLS-1, x fastest */
    CHECK(chunk_index(0, 0, 0) == 0 && chunk_index(1, 0, 0) == 1, "index: x fastest");
    CHECK(chunk_index(0, 1, 0) == CHUNK_EDGE && chunk_index(0, 0, 1) == CHUNK_EDGE * CHUNK_EDGE,
          "index: y then z");
    CHECK(chunk_index(CHUNK_EDGE - 1, CHUNK_EDGE - 1, CHUNK_EDGE - 1) == CHUNK_CELLS - 1,
          "index: last cell");
    static unsigned char seen[CHUNK_CELLS];
    memset(seen, 0, sizeof seen);
    for (int z = 0; z < CHUNK_EDGE; z++)
        for (int y = 0; y < CHUNK_EDGE; y++)
            for (int x = 0; x < CHUNK_EDGE; x++) seen[chunk_index(x, y, z)]++;
    bad = 0;
    for (int n = 0; n < CHUNK_CELLS; n++) bad += seen[n] != 1;
    CHECK(bad == 0, "index: every cell has its own index");

    /* positions: the cell on the positive side of a face, floor for negatives */
    struct { double x; int32_t i; } p[] = {
        { 0.0, 0 }, { -0.0, 0 }, { 0.125, 0 }, { 0.25, 1 }, { 0.2499999999, 0 }, { 1.0, 4 },
        { -0.125, -1 }, { -0.25, -1 }, { -0.2500000001, -2 }, { 8.0, 32 }, { -8.0, -32 },
        { 7.999999999, 31 }, { -536870912.0, INT32_MIN }, { 536870911.75, INT32_MAX },
    };
    for (size_t n = 0; n < sizeof p / sizeof p[0]; n++) {
        int32_t i = 12345;
        CHECK(chunk_cell_of_pos(p[n].x, &i) == 0 && i == p[n].i,
              "position: the cell containing it");
    }
    int32_t i = 7;
    CHECK(chunk_cell_of_pos(NAN, &i) == -1, "position: NaN is refused");
    CHECK(chunk_cell_of_pos(INFINITY, &i) == -1 && chunk_cell_of_pos(-INFINITY, &i) == -1,
          "position: infinity is refused");
    CHECK(chunk_cell_of_pos(536870912.0, &i) == -1, "position: one past the largest cell");
    CHECK(chunk_cell_of_pos(-536870912.25, &i) == -1, "position: one before the smallest cell");
    CHECK(chunk_cell_of_pos(1e300, &i) == -1, "position: far out of range");
    CHECK(i == 7, "position: a refusal leaves the output alone");
    bad = 0;
    for (long v = -2000; v <= 2000; v += 7) {
        int32_t c = (int32_t)v, back = 0;
        if (chunk_cell_of_pos(chunk_pos_of_cell(c), &back) != 0 || back != c) bad++;
        if (chunk_cell_of_pos(chunk_pos_of_cell(c) + CHUNK_VOXEL_SIZE / 2, &back) != 0
              || back != c) bad++;
    }
    CHECK(bad == 0, "position: a cell's corner and middle map back to it");
}

static void test_kinds(void)
{
    CHECK(CHUNK_KINDS == 5, "kinds: five");
    CHECK(strcmp(chunk_kind_name(CHUNK_AIR), "air") == 0, "kinds: air");
    CHECK(strcmp(chunk_kind_name(CHUNK_STONE), "stone") == 0, "kinds: stone");
    CHECK(strcmp(chunk_kind_name(CHUNK_DIRT), "dirt") == 0, "kinds: dirt");
    CHECK(strcmp(chunk_kind_name(CHUNK_SAND), "sand") == 0, "kinds: sand");
    CHECK(strcmp(chunk_kind_name(CHUNK_WATER), "water") == 0, "kinds: water");
    CHECK(chunk_kind_name(CHUNK_KINDS) == NULL && chunk_kind_name(-1) == NULL,
          "kinds: a code outside the table has no name");
    CHECK(chunk_kind_glyph(CHUNK_AIR) == '.' && chunk_kind_glyph(CHUNK_STONE) == '#'
          && chunk_kind_glyph(CHUNK_DIRT) == 'd' && chunk_kind_glyph(CHUNK_SAND) == 's'
          && chunk_kind_glyph(CHUNK_WATER) == '~' && chunk_kind_glyph(9) == '?', "kinds: glyphs");
    CHECK(!chunk_kind_solid(CHUNK_AIR) && chunk_kind_solid(CHUNK_STONE)
          && chunk_kind_solid(CHUNK_DIRT)
          && chunk_kind_solid(CHUNK_SAND)
          && !chunk_kind_solid(CHUNK_WATER), "kinds: what is solid");
}

static void test_chunk(void)
{
    /* known answers for the checksum, computed with an independent program (Python): FNV-1a 64
       of 32768 zero bytes and of 32768 bytes of 1, and of zeros with the first cell 4 and the
       last 3 */
    chunk c;
    chunk_init(&c, 1, -2, 3, CHUNK_AIR);
    CHECK(c.form == CHUNK_UNIFORM && c.cell == NULL && c.cx == 1 && c.cy == -2 && c.cz == 3,
          "chunk: init is uniform with no cells");
    CHECK(chunk_checksum(&c) == 0x8f6955bf94ec2325ULL, "checksum: known answer, all air");
    chunk_init(&c, 0, 0, 0, CHUNK_STONE);
    CHECK(chunk_checksum(&c) == 0x0aaa4542bbbca325ULL, "checksum: known answer, all stone");

    /* uniform and dense round trip: the same checksum before, after expanding, after collapsing */
    unsigned long long uni = chunk_checksum(&c);
    CHECK(chunk_expand(&c) == 0 && c.form == CHUNK_DENSE && c.cell != NULL, "round trip: expand");
    CHECK(chunk_expand(&c) == 0, "round trip: expanding twice is fine");
    CHECK(chunk_checksum(&c) == uni, "round trip: dense checksum equals the uniform one");
    CHECK(fnv(c.cell, CHUNK_CELLS) == uni, "round trip: the independent checksum agrees");
    CHECK(chunk_bytes(&c) == sizeof c + CHUNK_CELLS, "round trip: a dense chunk's bytes");
    CHECK(chunk_collapse(&c) == 1 && c.form == CHUNK_UNIFORM && c.cell == NULL
          && c.kind == CHUNK_STONE,
          "round trip: collapse");
    CHECK(chunk_collapse(&c) == 0, "round trip: collapsing a uniform chunk changes nothing");
    CHECK(chunk_checksum(&c) == uni && chunk_bytes(&c) == sizeof c,
          "round trip: and back to the same checksum");

    /* writing the kind it already has does not expand; writing another does, and collapse refuses
       while one cell differs and succeeds once it is put back */
    CHECK(chunk_set(&c, 3, 4, 5, CHUNK_STONE) == 0 && c.form == CHUNK_UNIFORM,
          "set: the same kind keeps it uniform");
    CHECK(chunk_set(&c, 0, 0, 0, CHUNK_DIRT) == 0 && c.form == CHUNK_DENSE,
          "set: another kind expands");
    CHECK(chunk_get(&c, 0, 0, 0) == CHUNK_DIRT && chunk_get(&c, 1, 0, 0) == CHUNK_STONE,
          "get: reads back");
    CHECK(chunk_collapse(&c) == 0 && c.form == CHUNK_DENSE,
          "collapse: refuses while a cell differs");
    CHECK(chunk_checksum(&c) != uni, "checksum: one different cell changes it");
    CHECK(chunk_checksum(&c) == fnv(c.cell, CHUNK_CELLS),
          "checksum: equals the independent one when dense");
    CHECK(chunk_set(&c, 0, 0, 0, CHUNK_STONE) == 0 && chunk_collapse(&c) == 1,
          "collapse: after the cell is put back");
    CHECK(chunk_checksum(&c) == uni, "collapse: and the checksum is the uniform one again");

    /* the checksum sees every position and the order: first and last cell, and a swap */
    chunk_init(&c, 0, 0, 0, CHUNK_AIR);
    chunk_set(&c, 0, 0, 0, CHUNK_WATER);
    chunk_set(&c, CHUNK_EDGE - 1, CHUNK_EDGE - 1, CHUNK_EDGE - 1, CHUNK_SAND);
    CHECK(chunk_checksum(&c) == 0x2c8406a432e41e08ULL,
          "checksum: known answer, first cell 4 and last 3");
    unsigned long long a = chunk_checksum(&c);
    chunk_set(&c, 0, 0, 0, CHUNK_SAND);
    chunk_set(&c, CHUNK_EDGE - 1, CHUNK_EDGE - 1, CHUNK_EDGE - 1, CHUNK_WATER);
    CHECK(chunk_checksum(&c) != a, "checksum: swapping two cells changes it");
    int same = 0;
    unsigned long long base = chunk_checksum(&c);
    for (int n = 0; n < CHUNK_CELLS; n += 997) {
        int x = n % CHUNK_EDGE, y = (n / CHUNK_EDGE) % CHUNK_EDGE;
        int z = n / (CHUNK_EDGE * CHUNK_EDGE);
        int was = chunk_get(&c, x, y, z);
        chunk_set(&c, x, y, z, (was + 1) % CHUNK_KINDS);
        if (chunk_checksum(&c) == base) same++;
        chunk_set(&c, x, y, z, was);
    }
    CHECK(same == 0, "checksum: a change at any sampled index shows");

    /* counting */
    unsigned long counts[CHUNK_KINDS];
    chunk_count(&c, counts);
    CHECK(counts[CHUNK_WATER] == 1 && counts[CHUNK_SAND] == 1
          && counts[CHUNK_AIR] == CHUNK_CELLS - 2
          && counts[CHUNK_STONE] == 0, "count: per kind, dense");
    chunk_release(&c);
    chunk_init(&c, 0, 0, 0, CHUNK_WATER);
    chunk_count(&c, counts);
    CHECK(counts[CHUNK_WATER] == CHUNK_CELLS && counts[CHUNK_AIR] == 0, "count: per kind, uniform");
    chunk_release(&c);
    chunk_release(&c);
    CHECK(c.form == CHUNK_UNIFORM && c.cell == NULL,
          "release: leaves a uniform chunk, twice is fine");
}

/* The books by hand: walk the slots and add up what is held. */
static void walk_books(const chunk_box *b, size_t *held, size_t *dense, size_t *bytes)
{
    *held = *dense = *bytes = 0;
    for (int z = 0; z < b->nz; z++)
        for (int y = 0; y < b->ny; y++)
            for (int x = 0; x < b->nx; x++) {
                size_t at = (size_t)x + (size_t)b->nx * ((size_t)y + (size_t)b->ny * (size_t)z);
                const chunk *c = b->slot[at];
                if (!c) continue;
                (*held)++;
                if (c->form == CHUNK_DENSE) (*dense)++;
                *bytes += sizeof *c + (c->form == CHUNK_DENSE ? CHUNK_CELLS : 0);
            }
}

static void test_box(void)
{
    chunk_box b;
    CHECK(chunk_box_new(&b, 5, gen_pattern, -2, -1, 0, 2, 2, 2) == 0, "box: new");
    CHECK(b.count == 8 && b.held == 0 && chunk_box_bytes(&b) == 0,
          "box: nothing is made until it is looked at");
    CHECK(chunk_box_index_bytes(&b) == 8 * sizeof(chunk *), "books: the slot array");
    CHECK(chunk_box_peek(&b, -2, -1, 0) == NULL && b.held == 0, "box: peek does not make");
    CHECK(chunk_box_contains(&b, -2, -1, 0) && chunk_box_contains(&b, -1, 0, 1)
          && !chunk_box_contains(&b, 0, -1, 0) && !chunk_box_contains(&b, -3, -1, 0)
          && !chunk_box_contains(&b, -2, -1, 2), "box: contains");

    errno = 0;
    CHECK(chunk_box_chunk(&b, 0, 0, 0) == NULL && errno == ERANGE,
          "box: outside is refused with ERANGE");
    CHECK(b.held == 0, "box: a refusal makes nothing");
    chunk *c = chunk_box_chunk(&b, -2, -1, 0);
    CHECK(c && c->cx == -2 && c->cy == -1 && c->cz == 0 && c->form == CHUNK_DENSE,
          "box: looking makes the chunk");
    CHECK(chunk_box_chunk(&b, -2, -1, 0) == c && b.held == 1,
          "box: the same chunk the second time");
    CHECK(chunk_box_peek(&b, -2, -1, 0) == c, "box: peek finds it now");

    /* a cell address in negative space reaches the right chunk and the right cell */
    int32_t i = -2 * CHUNK_EDGE + 5, j = -1 * CHUNK_EDGE + 9, k = 3;
    CHECK(chunk_box_get(&b, i, j, k) == pattern_kind(i, j, k), "box: get in negative chunk space");
    CHECK(chunk_box_get(&b, 100, 0, 0) == CHUNK_AIR && b.held == 1,
          "box: outside is air and makes nothing");
    CHECK(chunk_box_get(&b, i, j, CHUNK_EDGE) == (((-2 - 1 + 1) % 4 + 4) % 4),
          "box: get in another chunk makes it");

    CHECK(chunk_box_make_all(&b) == 0 && b.held == 8, "box: make_all");
    size_t held, dense, bytes;
    walk_books(&b, &held, &dense, &bytes);
    CHECK(held == b.held && dense == b.dense, "books: counts equal a walk of the box");
    CHECK(bytes == chunk_box_bytes(&b), "books: bytes equal a walk of the box");
    CHECK(dense == 4 && bytes == 8 * sizeof(chunk) + 4 * CHUNK_CELLS,
          "books: 4 dense of 8, by hand");

    /* editing keeps the books: a uniform chunk written to becomes dense, and settling puts it
       back */
    chunk *u = chunk_box_chunk(&b, -2, -1, 1);
    CHECK(u && u->form == CHUNK_UNIFORM, "books: an upper chunk is uniform");
    int32_t ui = -2 * CHUNK_EDGE + 1, uj = -1 * CHUNK_EDGE + 2, uk = CHUNK_EDGE + 3;
    int was = chunk_box_get(&b, ui, uj, uk);
    CHECK(chunk_box_set(&b, ui, uj, uk, (was + 1) % CHUNK_KINDS) == 0, "books: set");
    CHECK(chunk_box_get(&b, ui, uj, uk) == (was + 1) % CHUNK_KINDS, "books: set reads back");
    walk_books(&b, &held, &dense, &bytes);
    CHECK(dense == 5 && b.dense == 5 && bytes == chunk_box_bytes(&b),
          "books: a write expands and is counted");
    CHECK(chunk_box_set(&b, ui, uj, uk, was) == 0, "books: set back");
    chunk_box_settle(&b);
    walk_books(&b, &held, &dense, &bytes);
    CHECK(dense == 4 && b.dense == 4 && bytes == chunk_box_bytes(&b),
          "books: settling collapses and is counted");
    CHECK(u->form == CHUNK_UNIFORM, "books: the edited chunk is uniform again");
    CHECK(chunk_box_set(&b, 1000, 0, 0, CHUNK_STONE) == -1 && errno == ERANGE,
          "box: set outside is refused");

    /* neighbours: one function; none past the edge */
    chunk *n = chunk_box_neighbour(&b, c, 1);
    CHECK(n && n->cx == -1 && n->cy == -1 && n->cz == 0, "neighbour: +x");
    CHECK(chunk_box_neighbour(&b, c, 3) && chunk_box_neighbour(&b, c, 5), "neighbour: +y and +z");
    errno = 0;
    CHECK(chunk_box_neighbour(&b, c, 0) == NULL && errno == ERANGE,
          "neighbour: -x is outside the box");
    CHECK(chunk_box_neighbour(&b, c, 2) == NULL && chunk_box_neighbour(&b, c, 4) == NULL,
          "neighbour: -y, -z");
    chunk_box_free(&b);
    chunk_box_free(&b);
    CHECK(b.slot == NULL && b.count == 0, "box: free is repeatable");

    /* refusals at construction */
    errno = 0;
    CHECK(chunk_box_new(&b, 1, gen_air, 0, 0, 0, 0, 1, 1) == -1 && errno == EINVAL,
          "box: empty is EINVAL");
    CHECK(chunk_box_new(&b, 1, gen_air, 0, 0, 0, 1, -1, 1) == -1 && errno == EINVAL,
          "box: negative size");
    CHECK(chunk_box_new(&b, 1, NULL, 0, 0, 0, 1, 1, 1) == -1 && errno == EINVAL,
          "box: no generator");
    errno = 0;
    CHECK(chunk_box_new(&b, 1, gen_air, CHUNK_COORD_MAX, 0, 0, 2, 1, 1) == -1 && errno == ERANGE,
          "box: past the largest chunk coordinate is ERANGE");
    CHECK(chunk_box_new(&b, 1, gen_air, CHUNK_COORD_MIN - 0, 0, 0, 1, 1, 1) == 0,
          "box: the smallest chunk is allowed");
    chunk_box_free(&b);
    CHECK(chunk_box_new(&b, 1, gen_air, CHUNK_COORD_MAX, 0, 0, 1, 1, 1) == 0,
          "box: the largest chunk is allowed");
    chunk_box_free(&b);
    errno = 0;
    CHECK(chunk_box_new(&b, 1, gen_air, 0, 0, 0, 2000000000, 2000000000, 2000000000) == -1
          && (errno == ERANGE || errno == ENOMEM), "box: a product that overflows is refused");

    /* a generator that fails leaves the box unchanged */
    CHECK(chunk_box_new(&b, 1, gen_fails, 0, 0, 0, 1, 1, 1) == 0,
          "box: new with a failing generator");
    errno = 0;
    CHECK(chunk_box_chunk(&b, 0, 0, 0) == NULL && errno == ENOMEM && b.held == 0,
          "box: a failed make is ENOMEM");
    CHECK(chunk_box_make_all(&b) == -1 && b.held == 0, "box: make_all reports it");
    chunk_box_free(&b);
}

/* A box of air and a block of stone in it for the samplers: cells 0..3 on each axis, which is the
   metre cube from 0 to 1, a dirt cell at (10, 10, 10) and a water cell at (10, 20, 10). */
static void build_block(chunk_box *b)
{
    CHECK(chunk_box_new(b, 1, gen_air, 0, 0, 0, 2, 2, 2) == 0, "samples: new");
    for (int k = 0; k < 4; k++)
        for (int j = 0; j < 4; j++)
            for (int i = 0; i < 4; i++) chunk_box_set(b, i, j, k, CHUNK_STONE);
    chunk_box_set(b, 10, 10, 10, CHUNK_DIRT);
    chunk_box_set(b, 10, 20, 10, CHUNK_WATER);
}

static void test_samples(void)
{
    chunk_box b;
    CHECK(chunk_box_new(&b, 1, gen_air, 0, 0, 0, 2, 2, 2) == 0, "sample: new");
    int kind = -9;
    CHECK(chunk_box_sample_cell(&b, 0.5, 0.5, 0.5, &kind) == 0 && kind == CHUNK_AIR && b.held == 1,
          "sample: looking at a cell makes only its chunk");
    chunk_box_free(&b);

    build_block(&b);
    CHECK(chunk_box_sample_cell(&b, 0.5, 0.5, 0.5, &kind) == 0 && kind == CHUNK_STONE,
          "cell: inside the block");
    CHECK(chunk_box_sample_cell(&b, 0.0, 0.0, 0.0, &kind) == 0 && kind == CHUNK_STONE,
          "cell: its minimum corner");
    CHECK(chunk_box_sample_cell(&b, 1.0, 0.5, 0.5, &kind) == 0 && kind == CHUNK_AIR,
          "cell: a face belongs to the positive side");
    CHECK(chunk_box_sample_cell(&b, 0.9999999, 0.5, 0.5, &kind) == 0 && kind == CHUNK_STONE,
          "cell: just inside");
    CHECK(chunk_box_sample_cell(&b, 2.6, 2.6, 2.6, &kind) == 0 && kind == CHUNK_DIRT,
          "cell: the dirt cell");
    CHECK(chunk_box_sample_cell(&b, 2.6, 5.1, 2.6, &kind) == 0 && kind == CHUNK_WATER,
          "cell: the water cell");
    CHECK(chunk_box_sample_cell(&b, 100.0, 0.0, 0.0, &kind) == 0 && kind == CHUNK_AIR,
          "cell: outside the box is air");
    CHECK(chunk_box_sample_cell(&b, -0.1, 0.5, 0.5, &kind) == 0 && kind == CHUNK_AIR,
          "cell: negative side, outside");
    errno = 0;
    CHECK(chunk_box_sample_cell(&b, NAN, 0.0, 0.0, &kind) == -1 && errno == ERANGE,
          "cell: NaN is refused");
    CHECK(chunk_box_sample_cell(&b, 0.0, 1e300, 0.0, &kind) == -1, "cell: out of range is refused");

    /* boxes count the cells whose centres lie within the closed region, so a boundary exactly on
       a centre is in; every value here is exact in binary */
    unsigned long n[CHUNK_KINDS];
    CHECK(chunk_box_sample_box(&b, 0.5, 0.5, 0.5, 0.5, n) == 0 && n[CHUNK_STONE] == 64
          && n[CHUNK_AIR] + n[CHUNK_DIRT] + n[CHUNK_SAND] + n[CHUNK_WATER] == 0,
          "box: the block, 4 cells a side");
    CHECK(chunk_box_sample_box(&b, 0.5, 0.5, 0.5, 0.25, n) == 0 && n[CHUNK_STONE] == 8,
          "box: the inner 2 cells a side");
    CHECK(chunk_box_sample_box(&b, 0.5, 0.5, 0.5, 0.625, n) == 0 && n[CHUNK_STONE] == 64
          && n[CHUNK_AIR] == 152 && n[CHUNK_STONE] + n[CHUNK_AIR] == 216,
          "box: a centre on the boundary is in; outside the box is air");
    CHECK(chunk_box_sample_box(&b, 2.625, 2.625, 2.625, 0.125, n) == 0 && n[CHUNK_DIRT] == 1
          && n[CHUNK_AIR] + n[CHUNK_DIRT] == 1, "box: a single cell");
    CHECK(chunk_box_sample_box(&b, 2.625, 5.125, 2.625, 0.375, n) == 0 && n[CHUNK_WATER] == 1
          && n[CHUNK_AIR] == 26, "box: 3 cells a side around the water");
    errno = 0;
    CHECK(chunk_box_sample_box(&b, 0.5, 0.5, 0.5, 0.0, n) == -1 && errno == EDOM,
          "box: half-extent 0 is refused");
    CHECK(chunk_box_sample_box(&b, 0.5, 0.5, 0.5, -1.0, n) == -1, "box: negative half-extent");
    CHECK(chunk_box_sample_box(&b, 0.5, 0.5, 0.5, CHUNK_HALF_MAX + 1, n) == -1,
          "box: past the largest half-extent");
    CHECK(chunk_box_sample_box(&b, 0.5, 0.5, 0.5, NAN, n) == -1, "box: NaN half-extent");
    CHECK(chunk_box_sample_box(&b, 0.5, 0.5, 0.5, 0.25, n) == 0, "box: still works after refusals");

    /* rays */
    chunk_hit h;
    CHECK(chunk_box_sample_ray(&b, 0.5, 0.5, 3.0, 0, 0, -1, 10.0, &h) == 0 && h.kind == CHUNK_STONE
          && fabs(h.dist - 2.0) < 1e-12 && fabs(h.x - 0.5) < 1e-12
          && fabs(h.z - 1.0) < 1e-12, "ray: straight down onto the block");
    CHECK(chunk_box_sample_ray(&b, 0.5, 0.5, 3.0, 0, 0, -1, 1.9, &h) == 0 && h.kind == -1,
          "ray: out of range is a miss");
    CHECK(chunk_box_sample_ray(&b, 0.5, 0.5, 3.0, 0, 0, -1, 2.0, &h) == 0 && h.kind == CHUNK_STONE,
          "ray: range is inclusive");
    CHECK(chunk_box_sample_ray(&b, 0.5, 0.5, 3.0, 0, 0, 1, 50.0, &h) == 0 && h.kind == -1,
          "ray: straight up is a miss");
    CHECK(chunk_box_sample_ray(&b, 0.5, 0.5, 0.5, 1, 0, 0, 5.0, &h) == 0 && h.kind == CHUNK_STONE
          && h.dist == 0.0 && h.x == 0.5, "ray: from inside the block, distance 0");
    CHECK(chunk_box_sample_ray(&b, -2.0, 0.5, 0.5, 1, 0, 0, 5.0, &h) == 0 && h.kind == CHUNK_STONE
          && fabs(h.dist - 2.0) < 1e-12
          && fabs(h.x - 0.0) < 1e-12, "ray: along +x from outside the box");
    CHECK(chunk_box_sample_ray(&b, 1.5, 0.5, 0.5, -3, 0, 0, 5.0, &h) == 0 && h.kind == CHUNK_STONE
          && fabs(h.dist - 0.5) < 1e-12, "ray: a direction that is not a unit vector");
    CHECK(chunk_box_sample_ray(&b, 1.0, 0.5, 0.5, -1, 0, 0, 5.0, &h) == 0 && h.kind == CHUNK_STONE
          && h.dist == 0.0, "ray: starting on a face and going negative enters at once");
    CHECK(chunk_box_sample_ray(&b, 1.5, 0.25, 0.5, -1, 0.5, 0, 5.0, &h) == 0
          && h.kind == CHUNK_STONE
          && fabs(h.dist - sqrt(0.3125)) < 1e-12 && fabs(h.x - 1.0) < 1e-12
          && fabs(h.y - 0.5) < 1e-12,
          "ray: a slanted ray hits the +x face of the block");
    CHECK(chunk_box_sample_ray(&b, 2.625, 2.625, 6.0, 0, 0, -1, 10.0, &h) == 0
          && h.kind == CHUNK_DIRT
          && fabs(h.dist - (6.0 - 2.75)) < 1e-12, "ray: stops on dirt");
    CHECK(chunk_box_sample_ray(&b, 2.625, 5.125, 6.0, 0, 0, -1, 10.0, &h) == 0
          && h.kind == CHUNK_WATER,
          "ray: water is not air");
    CHECK(chunk_box_sample_ray(&b, 0.3, 0.3, 0.3, 1, 1, 1, 0.0001, &h) == 0 && h.kind == CHUNK_STONE
          && h.dist == 0.0, "ray: a tiny range still looks at the first cell");
    errno = 0;
    CHECK(chunk_box_sample_ray(&b, 0.5, 0.5, 3.0, 0, 0, 0, 10.0, &h) == -1 && errno == EDOM,
          "ray: no direction");
    CHECK(chunk_box_sample_ray(&b, 0.5, 0.5, 3.0, NAN, 0, -1, 10.0, &h) == -1,
          "ray: NaN direction");
    CHECK(chunk_box_sample_ray(&b, 0.5, 0.5, 3.0, 0, 0, -1, 0.0, &h) == -1, "ray: range 0");
    CHECK(chunk_box_sample_ray(&b, 0.5, 0.5, 3.0, 0, 0, -1, NAN, &h) == -1, "ray: NaN range");
    errno = 0;
    CHECK(chunk_box_sample_ray(&b, NAN, 0.5, 3.0, 0, 0, -1, 10.0, &h) == -1 && errno == ERANGE,
          "ray: NaN origin");
    chunk_box_free(&b);
}

/* The exposure rule again, in the test: a face of a non-air cell is exposed when the cell beyond
   it is air, or is water and the cell is not water. Outside the box is air. */
static int exposed_face(int here, int beyond)
{
    if (here == CHUNK_AIR) return 0;
    if (beyond == CHUNK_AIR) return 1;
    return beyond == CHUNK_WATER && here != CHUNK_WATER;
}

static unsigned long long brute_faces(chunk_box *b, int cross)
{
    static const int d[6][3] = {
        { -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 },
    };
    unsigned long long total = 0;
    int32_t i0 = b->ox * CHUNK_EDGE, j0 = b->oy * CHUNK_EDGE, k0 = b->oz * CHUNK_EDGE;
    for (int32_t k = k0; k < k0 + b->nz * CHUNK_EDGE; k++)
        for (int32_t j = j0; j < j0 + b->ny * CHUNK_EDGE; j++)
            for (int32_t i = i0; i < i0 + b->nx * CHUNK_EDGE; i++) {
                int here = chunk_box_get(b, i, j, k);
                for (int f = 0; f < 6; f++) {
                    int32_t ni = i + d[f][0], nj = j + d[f][1], nk = k + d[f][2];
                    if (!cross && (chunk_of_cell(ni) != chunk_of_cell(i)
                                   || chunk_of_cell(nj) != chunk_of_cell(j)
                                   || chunk_of_cell(nk) != chunk_of_cell(k))) continue;
                    total += exposed_face(here, chunk_box_get(b, ni, nj, nk));
                }
            }
    return total;
}

static void test_probe(void)
{
    unsigned long long f;
    chunk_box b;

    /* by hand: one stone cell in air has six exposed faces, as does one water cell */
    CHECK(chunk_box_new(&b, 1, gen_air, 0, 0, 0, 1, 1, 1) == 0, "probe: new");
    chunk_box_set(&b, 5, 5, 5, CHUNK_STONE);
    CHECK(chunk_box_probe(&b, 1, &f) == 0 && f == 6, "probe: a stone cell in air");
    chunk_box_set(&b, 5, 5, 5, CHUNK_WATER);
    CHECK(chunk_box_probe(&b, 1, &f) == 0 && f == 6, "probe: a water cell in air");
    /* stone with water over it: the stone shows its four sides and its bottom to air and its top
       to the water (5 + 1 = 6); the water shows its top and four sides to air (5) and its
       bottom, resting on stone, is hidden */
    chunk_box_set(&b, 5, 5, 5, CHUNK_STONE);
    chunk_box_set(&b, 5, 5, 6, CHUNK_WATER);
    CHECK(chunk_box_probe(&b, 1, &f) == 0 && f == 6 + 5, "probe: water on stone, 6 and 5");
    chunk_box_set(&b, 5, 5, 6, CHUNK_STONE);
    CHECK(chunk_box_probe(&b, 1, &f) == 0 && f == 10,
          "probe: two stones, the shared faces are hidden");
    chunk_box_set(&b, 5, 5, 6, CHUNK_SAND);
    CHECK(chunk_box_probe(&b, 1, &f) == 0 && f == 10,
          "probe: stone and sand together are also hidden");
    CHECK(chunk_box_probe(&b, 0, &f) == 0 && f == 10,
          "probe: nothing near a border, so the same inside the chunk");
    chunk_box_free(&b);

    /* a world of one stone: the outside of the box is air, and inside a chunk nothing shows */
    CHECK(chunk_box_new(&b, 1, gen_air, 0, 0, 0, 2, 1, 1) == 0, "probe: a 2 x 1 x 1 box");
    for (int z = 0; z < CHUNK_EDGE; z++)
        for (int y = 0; y < CHUNK_EDGE; y++)
            for (int x = 0; x < 2 * CHUNK_EDGE; x++) chunk_box_set(&b, x, y, z, CHUNK_STONE);
    chunk_box_settle(&b);
    CHECK(b.dense == 0 && b.held == 2, "probe: both chunks collapse to uniform stone");
    unsigned long long outer = 2ULL * CHUNK_EDGE * CHUNK_EDGE
                             + 4ULL * (2 * CHUNK_EDGE) * CHUNK_EDGE;
    CHECK(chunk_box_probe(&b, 1, &f) == 0 && f == outer, "probe: the outer surface of the block");
    CHECK(chunk_box_probe(&b, 0, &f) == 0 && f == 0, "probe: inside a uniform chunk, nothing");
    chunk_box_free(&b);

    /* against a brute force over every cell, with the patterned world and a box at a negative
       origin */
    CHECK(chunk_box_new(&b, 1, gen_pattern, -1, -1, 0, 2, 2, 2) == 0, "probe: patterned box");
    unsigned long long cross = 0, inner = 0;
    CHECK(chunk_box_probe(&b, 1, &cross) == 0 && chunk_box_probe(&b, 0, &inner) == 0,
          "probe: both passes run");
    CHECK(cross == brute_faces(&b, 1), "probe: the cross-chunk pass equals the brute force");
    CHECK(inner == brute_faces(&b, 0), "probe: the in-chunk pass equals the brute force");
    CHECK(cross > inner, "probe: crossing chunks finds faces the in-chunk pass skips");
    CHECK(b.held == 8, "probe: it looks at every chunk");
    chunk_box_free(&b);
}

int main(void)
{
    test_addresses();
    test_kinds();
    test_chunk();
    test_box();
    test_samples();
    test_probe();
    if (failures) {
        printf("%d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("ok (%d checks)\n", checks);
    return 0;
}
#endif
