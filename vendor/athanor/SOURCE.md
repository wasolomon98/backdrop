# Vendored from athanor

`chunk.c` and `chunk.h` are athanor's, copied unchanged from
`~/code/athanor` at its `master`,
`234203bb35ab885e29ef91767a1ce8a43b57f74b`, on 2026-11-19
(America/Chicago). They are the voxel world: cells of a quarter of a
metre in chunks of 32, in a finite box (athanor's `DESIGN-WORLD.md`).
The plate's ground is that box (WORLD-3, WORLD-11).

These are athanor's files, not hamlet's. A change belongs in athanor,
then a fresh copy here.

Source sha256 at the copy, and the blobs of that commit's tree:

    405e1fe167879958706300b0e0f6331a0ccf9fd54a08fbc91a274a326bcebe84  chunk.c   blob 01abc2169a5d8c1ad2f7da8cdaa3a148fd7f81ed
    aaf360460d31b2c5006601d757f06dc77f9aed827d9113a991fcef03740fe468  chunk.h   blob 373ec91568f62049194178aae684ad82df4e1c9a

How hamlet builds and uses them:

- With `-DNDEBUG`. `chunk.c` has five `assert` calls in its library
  code, each guarding an argument (a kind outside the table, a place
  outside a chunk, a direction that is not 0 to 5). hamlet's rule is
  that library code never ends the process, so the asserts are
  compiled out and `hamlet_ground.c` checks those arguments itself
  before it calls.
- Only the calls that take whole numbers: `chunk_box_new`,
  `chunk_box_free`, `chunk_box_chunk`, `chunk_box_get`, `chunk_init`,
  `chunk_expand`, `chunk_checksum`, `chunk_box_bytes`,
  `chunk_kind_name` and the address helpers. The calls that take a
  `double` are for a view. The sim holds no fraction.
- hamlet supplies its own generator. athanor's `fill.c` shapes the
  land a cell at a time, and the first plate's ground is whole tiles
  (WORLD-9), so it is not vendored.
- `chunk.c` includes `<math.h>`, so what links it links `-lm`.
- Its own tests are in the file, under `CHUNK_TEST`. The sheet builds
  and runs them as they are (`athanor-chunk`).
