# Vendored lexicon tables

Copied from `/workspace/hamlet-design/defs/` on 2026-11-15
(America/Chicago), including Solomon's 7:05 PM CT ruling that folk are
humanoids, and Shamash's 7:06 PM CT tables.
These are data, not the design source. Edits belong in the
design tree, then a fresh copy here.

Source sha256 at the copy:

    7db34c17e1d4f8d5bb6d4dab33b171958e008c18ba86abb2d58f3ab7aec494c5  README.md
    96e1c2c1b0fb3d48fa93cc31d01af11095f55ae2f25634e3b592f54cc213c9a3  categories.txt
    08ba5b9bbcf76190f7431373840f8ff62a6cc96d6c738753ec43a427136cb83f  kinds.txt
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
