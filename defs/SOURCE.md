# Vendored lexicon tables

Copied from `/workspace/hamlet-design/defs/` on 2026-11-15
(America/Chicago), including Solomon's 7:05 PM CT ruling that folk are
humanoids, and Shamash's 7:06 PM CT tables.
These are data, not the design source. Edits belong in the
design tree, then a fresh copy here.

Source sha256 at the copy:

    7db34c17e1d4f8d5bb6d4dab33b171958e008c18ba86abb2d58f3ab7aec494c5  README.md
    3c3589d3a1819c4edd07ed1bd405db8da1e3a91ee8bfb653de57a2644a33eed5  categories.txt
    e130dbef5655e3843f86f86d257a16080409a6f579a8db82a60357bf4bcc9a95  kinds.txt
    eaf93deae786f2a7317f8c60aeae96c2f733272580cf3469f15b3ad90d184159  flags.txt
    1f137b0bad0ca34cda55e67a63e414b0b4ed1d197d4da6c8a6dc1206f414c275  materials.txt
    b661819384099427bdc9827f70352d027549473620698e627689fd0a3b0d911f  tiles.txt
    d07ebdffe64ade1c44a67587702ace9b2424c530c95689bcc6d916d80f32c389  feats.txt
    656a02d99db4a7a8f692f0ab6596944433b57f0fc5891a2b4f4f1f106fbdf7a9  callings.txt

Load order is categories, kinds, flags, materials, tiles,
feats, callings. `tabula_rasa` is first in kinds.txt.
Comments are full-line only, so a wall tile's `glyph #`
is a value. Kind glyphs: tabula_rasa `?`, folk `@`,
leftover `%`. A stray draws as its base kind. Faction
is colour-only. `living` adds hunger, rest, eat, and
sleep if they are missing (flags.txt). Child keys merge
as in lexicon.proposal.md II.A.6: scalars replace; attr
and temper merge field by field; flags and feats are
additive, and `-name` removes one; body, actions and
skills replace as a whole.

## Request E1-01: ahead of the design tree

Written on 2026-11-19 (America/Chicago) by Mythos. The plate's tables
were made in this repository, with request E1-01, and the design tree
does not have them yet. Until it takes them this folder is not a copy
of it: two of the files above differ from the design source, and
thirteen are new. `e1-01-defs.patch`, handed back with the request in
`~/code/hamlet-mythos/out/`, is the whole difference as one patch
against the design tree (from `hamlet-design/`, `patch -p1 <
e1-01-defs.patch`). When the design tree has taken it, copy afresh
and replace this section with the copy's date and hashes.

Changed, sha256 now:

    e130dbef5655e3843f86f86d257a16080409a6f579a8db82a60357bf4bcc9a95  kinds.txt
    1f137b0bad0ca34cda55e67a63e414b0b4ed1d197d4da6c8a6dc1206f414c275  materials.txt

- `kinds.txt`: `tabula_rasa` gains `speed`, `step`, `room` and `carry`;
  `folk` may `take`, `lift` and `put`.
- `materials.txt`: every record gains `density`; `dirt`, `sand`,
  `stone` and `water` gain a `glyph`; new records `air`, `dirt`,
  `fruit` and `sand`.

New, sha256 now:

    335e699059c7448acd1aee3fc90678259b488e12badcbc33be95c11e069d7bc2  world.txt
    37cac2b7326ab8cd0af4f77e7805b896c5d6f458a9a576cca4cbefcbf08ec3b2  world.fields
    163c638ac76d5ac88dfdab9f6858c15b0417064d70bf2f12d990adfefeca6681  time.txt
    2a53d190f3f4f748a95358f093e7c1df492bab5871cf32f9753d2a243255f9d2  time.fields
    cab0baffdab2086fc4ed82564ee3fd5c64ad00d1be7f54a30d565de82de2f514  forms.txt
    d7c7d16f1dc17dad18bcc87e87d254325e5feb5dce3c8b25f42b6eb47ab9732c  forms.fields
    19f4df49ad780b86bd8a312b773dfa51f9c4f16e30859c9bc89e17e56ff30cea  nodes.txt
    540040caf4522f933b8c27bed1c6a697e47b14d6ae8408a6a17ecb3dcfbe90d7  nodes.fields
    7bceb65c7e1b0441aea734ae4532e1f487ca8f77d526cae6c98ff861a137a2f6  verbs.txt
    f6db96e57016d90d0d66b2205492faeb40965f7681fadfe4724b33beecbc00a4  verbs.fields
    3aa737894709241f9dbb414158a89fbe4e4cac28b94aa8433c498584ea846113  editions.txt
    bf155c38404bebc427e52f9e4245de03748d582e2b22307745b4d6a93f7e1212  editions.fields
    2cab6bf9c2621169aafbd7f9c88e96267b39787d9fe2c368966ed21eccf82094  materials.sources.txt

The load order of the six new tables is world, time, forms, nodes,
verbs, editions, after the old seven. The densities in `materials.txt`
are written from memory of reference figures and are marked so in
`materials.sources.txt` until Scribe cites them (MAT-5).

## Request E1-01a: the marks

Written on 2026-11-19 (America/Chicago) by Mythos. `marks.txt` and its
schema were made in this repository, with request E1-01a, and the
design tree does not have them. They are how a view draws each sort
of thing on the plate. The look is the Screen chapter's to settle:
these are first values, no state depends on one of them, and the
plate loads without them. `e1-01a-defs.patch`, handed back with the
request in `~/code/hamlet-mythos/out/`, adds the two files to the
design tree (from `hamlet-design/`, `patch -p1 < e1-01a-defs.patch`,
after `e1-01-defs.patch`).

New, sha256 now:

    fe46219528dc20840297ff1e830eaff712cf25657ee3fd14e7e813f7e24f9b7a  marks.txt
    ece3e5b5bc40a7b4943925a0ab114f3403ca20822a231b7ce7077a010fc9fa95  marks.fields

## Slice H3: forms, marks, and a PLACEHOLDER ore

Written on 2026-11-20 (America/Chicago). New forms for mined and fished
stacks (`dirt`, `sand`, `stone`, `placeholder_ore`, `fish`), a
PLACEHOLDER ore material (name and properties are Solomon's), and
marks for those. The hashes above are the files as they stand.

## Slice H4a: work, ores, felling, occupancy, Lucky INTERIM

Written on 2026-11-21 (America/Chicago). Replaces the PLACEHOLDER ore
with tin, copper and iron (room for a fuller tier stack). Adds trunk,
stump and root forms, a fish category, fish tags Meat/Food/Raw, and
stockpile occupancy (64 units a cell, stone 2; other occupancies and
nutrition are PLACEHOLDER). Feats.txt gains Lucky (INTERIM; ranks
I-V; not granted by default). The sha256 figures in the sections
above are the files as they stand after this slice.
