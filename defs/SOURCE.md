# Vendored lexicon tables

Copied from `/workspace/hamlet-design/defs/` on 2026-11-15
(America/Chicago), including Shamash's 6:50 PM CT revision.
These are data, not the design source. Edits belong in the
design tree, then a fresh copy here.

Source sha256 at the copy:

    ccebd86394d62f44868381e5c5077e4cd2b301b9ddf4197bc892d1619a028cfa  README.md
    615b839b903f73327b562d9c163b69a74658d7e89ebcaba3f35e5d02f5cbfa50  categories.txt
    113363e9d0562c340cb112835203938a6879cbccc1462049b6cab612c90d3064  kinds.txt
    015622a55edee0e6e929f7b51d096cdca77ed9f6de2f4dcd47b91610b230  materials.txt
    b661819384099427bdc9827f70352d027549473620698e627689fd0a3b0d911f  tiles.txt
    d91ef0a015c0beb15979e713b67c1552cb30b8714a3435ebb04d30a47e8327bc  feats.txt
    656a02d99db4a7a8f692f0ab6596944433b57f0fc5891a2b4f4f1f106fbdf7a9  callings.txt

Load order is categories, kinds, materials, tiles, feats,
callings. `tabula_rasa` is first in kinds.txt. Comments are
full-line only, so a wall tile's `glyph #` is a value.
Kind glyphs: tabula_rasa `?`, folk `@`, leftover `%`.
A stray draws as its base kind. Faction is colour-only.
