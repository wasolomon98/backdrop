# defs

Starter lexicon tables for hamlet. Shamash, 2026-11-15,
revised 7:06 PM CT. Names are Ruled-provisional (Solomon:
go with favorites, he will tweak).

The design (scope, qualifying tests, checks, lore
extension flags E1-E12, GREY GOO defaults, and Solomon's
rulings) is:

    /workspace/athanor-spec/lexicon.proposal.md

These files are data, not code. They follow the `key value`
block form in `/workspace/hamlet-design/tabula-rasa.md`,
with the declared extensions in the proposal (V.A).
Do not edit `/workspace/hamlet` from here.

Load order:

1. `categories.txt`
2. `kinds.txt`
3. `flags.txt`
4. `materials.txt`
5. `tiles.txt`
6. `feats.txt`
7. `callings.txt`

`tabula_rasa` is first in `kinds.txt`; every other name is
ASCII-sorted. Child kinds list only what they change.
Sense organs are `organ` lines parented to `head`.
`stray` is a category and an `unstable` mix, not a kind.
Only `populated` categories have members or documented
mixes. `humanoid` is populated, with `folk` as its first
member (Solomon, 7:05 PM CT). `grown` is retired. Folk
keep the `@` glyph; the humanoid category uses that same
fallback. The letter `h` is freed and unused. Named-only
suggestions stay listed for now.
Each kind and category has a single-character ASCII
`glyph`. Kind glyphs are unique and do not collide with
tiles. Category glyphs are fallbacks; a stray still
draws as its base kind. Faction is colour-only, never a
letter. Tiles load after materials because each tile
names a material. Names are unique within a table, not
across tables. `flags.txt` lists what a flag adds on an
individual (living adds hunger, rest, eat, and sleep).
