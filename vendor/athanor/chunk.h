/* chunk.h -- the voxel world: cells, chunks, a box of chunks, the books and the probes
 *
 * The world is a grid of cubic cells. A cell is one byte, its `kind` (air, stone, dirt, sand,
 * water); a kind is a label and carries no behaviour here. Cells live in chunks of
 * CHUNK_EDGE^3 cells, and a finite box of chunks holds the world (DESIGN-WORLD.md, III).
 *
 * Addresses. A cell is three signed 32-bit integers (i, j, k): the cell whose minimum corner is
 * (i, j, k) * CHUNK_VOXEL_SIZE. Its chunk is the floor of the cell address over CHUNK_EDGE, and
 * its place inside the chunk is the remainder, 0 to CHUNK_EDGE - 1 (floor division: the same as
 * a shift and a mask on two's complement, written with / and % so it needs no assumption about
 * shifting negative numbers). A position belongs to the cell floor(x / size); a position exactly
 * on a face belongs to the cell on its positive side. Cell addresses fill the whole int32 range,
 * so chunk coordinates run from CHUNK_COORD_MIN to CHUNK_COORD_MAX.
 *
 * Forms. A chunk is uniform (one kind, no cell array) or dense (CHUNK_CELLS bytes, x fastest:
 * index = x + EDGE * (y + EDGE * z)). Uniform is canonical: a dense chunk whose cells are all one
 * kind is collapsed to uniform, and a uniform chunk that is written to expands first.
 *
 * The box. chunk_box holds NX * NY * NZ chunks in one array of pointers. A slot is NULL until
 * somebody looks at the chunk: its generator and seed are all it is. Looking (chunk_box_chunk,
 * chunk_box_get, a sample) makes it. Outside the box there is no chunk, which readers see as air.
 *
 * Books. The box counts the chunks it holds and how many are dense; its bytes are exact:
 * a header per chunk held plus CHUNK_CELLS per dense chunk, and the pointer array on its own.
 *
 * Pure C99 (integers, double and libm). SI units: m. World frame: x east, y north, z up.
 */

#ifndef CHUNK_H
#define CHUNK_H

/* Standard Headers */
#include <stddef.h>
#include <stdint.h>

/* Constants */
#define CHUNK_EDGE_BITS   5                         // log2 of the cells along a chunk edge
#define CHUNK_EDGE        (1 << CHUNK_EDGE_BITS)    // Cells along each axis of a chunk
#define CHUNK_CELLS       (CHUNK_EDGE * CHUNK_EDGE * CHUNK_EDGE)  // Cells in a chunk
#define CHUNK_VOXEL_SIZE  0.25                      // m, edge of a cell; a power of two: exact
#define CHUNK_EXTENT      (CHUNK_EDGE * CHUNK_VOXEL_SIZE)         // m, edge of a chunk
#define CHUNK_COORD_MIN   (-(1 << (31 - CHUNK_EDGE_BITS)))        // Smallest chunk coordinate
#define CHUNK_COORD_MAX   ((1 << (31 - CHUNK_EDGE_BITS)) - 1)     // Largest chunk coordinate
#define CHUNK_HALF_MAX    16.0                      // m, largest half-extent of a counted region

// The kinds, in code order. The table of names is data (chunk_kind_name); a code outside it
// is refused by readers.
enum {
    CHUNK_AIR = 0,                                  // Empty
    CHUNK_STONE,                                    // Stone
    CHUNK_DIRT,                                     // Dirt
    CHUNK_SAND,                                     // Sand
    CHUNK_WATER,                                    // Water
    CHUNK_KINDS                                     // How many kinds there are
};

// How a chunk holds its cells.
enum {
    CHUNK_UNIFORM = 0,                              // One kind; no cell array
    CHUNK_DENSE = 1                                 // CHUNK_CELLS bytes
};

/* Types */
// One chunk: its coordinates and its cells. The box owns the chunk and the chunk owns its cell
// array (malloc); a chunk handed out by the box is borrowed until the box is freed.
typedef struct {
    int32_t        cx, cy, cz;                      // Chunk coordinates
    unsigned char  form;                            // CHUNK_UNIFORM or CHUNK_DENSE
    unsigned char  kind;                            // The kind of every cell while uniform
    unsigned char *cell;                            // CHUNK_CELLS bytes while dense, else NULL
} chunk;

// Fills in a chunk the box has allocated, as a pure function of the seed and the coordinates;
// 0 on success, -1 with errno set. See fill.h.
typedef int (*chunk_gen)(chunk *out, unsigned long long seed, int32_t cx, int32_t cy, int32_t cz);

// A finite box of chunks and its books. Owns the slot array and every chunk made.
typedef struct {
    unsigned long long seed;                        // Handed to the generator
    chunk_gen          gen;                         // Makes a chunk on first look
    int32_t            ox, oy, oz;                  // Chunk coordinates of the minimum corner
    int                nx, ny, nz;                  // Chunks along each axis
    size_t             count;                       // nx * ny * nz
    chunk            **slot;                        // count pointers; NULL: not made yet
    size_t             held;                        // Chunks made
    size_t             dense;                       // Of those, the dense ones
} chunk_box;

// What a ray found. kind is -1 when nothing but air lies within range.
typedef struct {
    int    kind;                                    // First non-air kind, or -1
    double dist;                                    // m, origin to where it enters the cell
    double x, y, z;                                 // m, where it enters the cell
} chunk_hit;

/* Addresses */
int32_t chunk_of_cell(int32_t i);                   // floor(i / EDGE): the chunk of a cell address
int     chunk_in_cell(int32_t i);                   // Place in its chunk, 0 to EDGE - 1
int     chunk_index(int x, int y, int z);           // Index in a dense array; each in 0..EDGE-1
int     chunk_cell_of_pos(double x, int32_t *i);    // Cell of x metres; -1: NaN, inf, int32
double  chunk_pos_of_cell(int32_t i);               // Minimum corner of cell i, m

/* Kinds */
const char *chunk_kind_name(int kind);              // Name of a kind; NULL outside the table
char        chunk_kind_glyph(int kind);             // One character for dumps; '?' outside
int         chunk_kind_solid(int kind);             // 1 for stone, dirt and sand

/* Chunks */
void chunk_init(chunk *c, int32_t cx, int32_t cy, int32_t cz,
                int kind);                          // A uniform chunk
void chunk_release(chunk *c);                       // Free the cells; uniform air; repeatable
int  chunk_expand(chunk *c);                        // Uniform to dense; -1: ENOMEM
int  chunk_collapse(chunk *c);                      // Dense, all one kind, to uniform; 1 if it did
int  chunk_get(const chunk *c, int x, int y, int z);            // Kind of a cell
int  chunk_set(chunk *c, int x, int y, int z, int kind);        // Write; 0, or -1 (ENOMEM)
unsigned long long chunk_checksum(const chunk *c);  // FNV-1a 64 over the cells; no expanding
void chunk_count(const chunk *c,
                 unsigned long counts[CHUNK_KINDS]);  // Cells of each kind
size_t chunk_bytes(const chunk *c);                 // Header plus cell array, exact

/* The box */
int    chunk_box_new(chunk_box *b, unsigned long long seed, chunk_gen gen,
                     int32_t ox, int32_t oy, int32_t oz,
                     int nx, int ny, int nz);       // 0; -1: EINVAL, ERANGE, ENOMEM
void   chunk_box_free(chunk_box *b);                // Free all; fine on a zeroed box
chunk *chunk_box_chunk(chunk_box *b, int32_t cx, int32_t cy,
                       int32_t cz);                 // Make if needed; NULL: ERANGE, ENOMEM
const chunk *chunk_box_peek(const chunk_box *b, int32_t cx, int32_t cy,
                            int32_t cz);            // Never makes; NULL if none
chunk *chunk_box_neighbour(chunk_box *b, const chunk *c,
                           int dir);                // dir 0..5: -x +x -y +y -z +z
int    chunk_box_make_all(chunk_box *b);            // Every chunk, in index order; 0 or -1
int    chunk_box_get(chunk_box *b, int32_t i, int32_t j,
                     int32_t k);                    // Kind of a cell; air outside
int    chunk_box_set(chunk_box *b, int32_t i, int32_t j, int32_t k,
                     int kind);                     // Edit a cell; 0, or -1
void   chunk_box_settle(chunk_box *b);              // Collapse the chunks of one kind
size_t chunk_box_bytes(const chunk_box *b);         // Headers plus dense cells held
size_t chunk_box_index_bytes(const chunk_box *b);   // The slot array
int    chunk_box_contains(const chunk_box *b, int32_t cx, int32_t cy,
                          int32_t cz);              // 1 inside the box

/* Sampling */
int chunk_box_sample_cell(chunk_box *b, double x, double y, double z,
                          int *kind);               // 0; -1: ERANGE
int chunk_box_sample_box(chunk_box *b, double x, double y, double z, double half,
                         unsigned long counts[CHUNK_KINDS]);  // Cell centres within half
int chunk_box_sample_ray(chunk_box *b, double x, double y, double z, double dx, double dy,
                         double dz, double range,
                         chunk_hit *hit);           // First non-air cell on a ray

/* Probes */
int chunk_box_probe(chunk_box *b, int cross,
                    unsigned long long *faces);     // Exposed faces; cross 0: in-chunk only

#endif
