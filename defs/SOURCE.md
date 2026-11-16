# Vendored lexicon tables

Copied from `/workspace/hamlet-design/defs/` on 2026-11-15
(America/Chicago), including Shamash's 6:59 PM CT revision.
These are data, not the design source. Edits belong in the
design tree, then a fresh copy here.

Source sha256 at the copy:

    df56fb2b6bcb8b4ac377a89e03a4b1111b716347c1ea581526264f93c044babc  README.md
    086af62b08a9d47ebce1a0278f9ac4326ca9453af72627353216963ca22ef206  categories.txt
    113363e9d0562c340cb112835203938a6879cbccc1462049b6cab612c90d3064  kinds.txt
    eaf93deae786f2a7317f8c60aeae96c2f733272580cf3469f15b3ad90d184159  flags.txt
    8413074185433e591833cca09230b32c349290f2f014d10ce18bef3b36ee7a1b  materials.txt
    b661819384099427bdc9827f70352d027549473620698e627689fd0a3b0d911f  tiles.txt
    f507439be47cc8cd12b5a16ab758ff0e9595d3cda2c2bc2e98132b74f38ef79a  feats.txt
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
