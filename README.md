# hamlet

Working name for a small Dwarf Fortress-style "true sim" roguelike. The
final name is Solomon's. GREY GOO owns the project at his request
(2026-11-15). A first cut only: one village, a few live scenes, no world
history. The batch program still dumps text; `--ppm` writes a Graphite
still of the starting village for the 94rd3n monitor (via vigil).

This is a batch program: it reads flags and a command script on stdin,
then prints a state dump on stdout (and also on `look`). It is not a
live terminal UI. There is no raw mode and no screen to restore. The
same `--seed` and the same inputs produce byte-identical output.

## Build and test

    make
    make test

The binary is `bin/hamlet`. Nothing is installed. The sheet writes
scratch files under `out/` (gitignored).

## Usage

    hamlet [--seed N] [--ticks N] [--time SEC] [--ppm PATH] [--cycle-stats] [-h | --help]

`--seed` defaults to 1. `--ticks N` runs N fixed ticks before reading
commands, with N at most 10,000,000. `--time SEC` and `--ppm PATH` are
the display path (see below); they cannot be combined with `--ticks`.
Commands come on stdin, one per line, to EOF:

- `possess <id>` — take over an existing living character
- `create` — make a new character in the current scene and possess it
- `n` `s` `e` `w` — move the possessed character one tile (one tick)
- `tick` / `tick N` — advance N ticks (default 1) with no player move
- `look` — print the current state now
- `quit` — stop reading commands

Blank lines are ignored. After commands (and after `--ticks` alone) the
program prints one state dump. A bad command prints a refusal on
stderr, is skipped, and later commands still run; the dump is still
printed and the process exits 1. Flag and usage errors still exit 1
without a dump.

If the world finds one of its own invariants broken (for example, no
free actor slot for a village founder), it stops; it does not end the
process. A stopped world does not tick, and `create`, `possess` and
moves do nothing. Commands are still read: a malformed one is still
refused, and a well-formed one is skipped without a word. `look` and
the final dump still print, with one
`error <reason>` line. The last line on stderr is
`hamlet: world stopped: <reason>` and the process exits 1. No command
script can cause this today: these are the checks that used to end
the process from inside the library.

## State dump

    seed 1
    tick 20
    view 0 0
    player 1
    live 1 0,0
    map
    ###########
    #.........#
    ...
    chars
    1 0 20 4 6 3 3 0 0
    log
    log truncated 12
    2 fight 1 2

`chars` columns are: id, faction, age, str, hp, x, y, scene-x, scene-y.
The map is the `view` scene: `#` wall, `.` floor, `@` the possessed
character, `A`/`B`/… other living characters by faction. `live` lists
every loaded scene, sorted by x then y.

A stopped world adds one line, `error <reason>`, after `live` and
before `map`. The reasons are `out of actors`, `no scene slot`,
`no scene to evict`, `unknown kind id`, `view scene missing` and
`world not initialised`; with the last two, `map` has no rows.

The dump's log is a ring of the most recent 256 events. If any earlier
event was dropped, the first line is `log truncated N`, where N is the
number dropped. Log lines (one event each):

- `spawn ID faction x y`
- `create ID`
- `fight IDA IDB`
- `die ID`
- `grow ID`
- `evict sx sy`

A line longer than 95 characters would be cut and end in `...`; no
line comes near that today.

## Defaults (first cut)

- 11x11 rooms with a wall border and a door at the midpoint of each edge.
- Scene (0,0) is the village: two characters of hostile factions start
  at (2,3) and (4,3) and walk toward each other. Newcomers may spawn in
  the village only, never on the door corridors, up to 16 living
  characters.
- The village at (0,0) stays live and does not count toward the
  3-scene cap. This is a design default, open to Solomon's ruling.
  Entering a fourth *other* room evicts the least recently visited
  non-village scene (tie: lower x, then lower y). An evicted scene is
  forgotten; walking back regenerates it from the seed and its
  coordinates.
- Other scenes start empty and do not spawn. NPCs cannot walk between
  scenes, and they cannot step onto the door corridors.

## Display frame

`--time SEC` / `--ppm PATH` drive a 1920x1080 Graphite still of the
starting village, the same frame vigil pins with `--scene hamlet` (that
flag is the primary-display mode). This path does not print the batch
dump: it prints `base`, `cycle`, `seed`, `tick`, and `time`. `--time`
defaults to 0 when only `--ppm` is given. `--cycle-stats` runs eight
hours of the display clock and prints how many cycles ran, how many
ended within 10 ticks, and how many ran the full 600 ticks.

The village stays loaded. The clock is 4 ticks per second. At the start
of each cycle the two founders are placed on a farthest pair of floor
tiles, so they do not wipe the village in the first ticks. A cycle
rerolls the village from a fresh seed (derived from the base seed and
the cycle number; cycle 1 keeps the base seed) after 600 ticks or when
no one is left alive, whichever is first.

`hamlet_world.c`, `hamlet_view.c` and `hamlet_defs.c` are the files
vigil links, and nothing in them ends the process. If the world stops
on an error (`hamlet_world_error()` says which), the frame shows only
`THE GARDEN` until that cycle's 600 ticks are up on the display clock,
and the next cycle starts as usual. `--time` and `--ppm` still write
the frame and the meta, then exit 1 with the same
`world stopped: <reason>` line. `--time`, `--ppm` and `--cycle-stats`
also exit 1, saying `failed to load defs`, when the tables do not
load; then no PPM is written. In the display view (vigil), a failed
load is retried, and so logged, at most once per 600-tick cycle on
the display clock, not on every frame.

If `--seed` is omitted, the display path reads `hamlet.seed` in the
current directory (a single non-negative integer) at each cycle start,
so a running vigil can be re-seeded without a rebuild. Only a regular
file is read: a FIFO, directory, or other special file is ignored, as
is a missing or bad file (including a leading `+`). A trailing CR is
stripped. Missing or ignored files keep the current base (1 at first
open). `--seed N` pins the base and ignores the file.

The header shows `THE GARDEN`, the cycle, the current seed, and the
tick; the event log sits in the bottom band, worded for reading
(`A3 fights B1`, `B2 grows`, `A14 arrives`). A reused founder slot
can show as A2: `faction_of` looks up the live actor by id and falls
back to faction 0 (letter A) when that id is gone. Those labels stay
outside the Super+Enter write-panel box at (480, 280) 960x520. The
frame never shows a host name, IP, user name, or path. The 25 s still
is pinned by sha256 in `test/gold/seed1-time25.ppm.sha256`.

The still is Graphite (`bg` `#FAFAFA`, crimson accent only on the title)
with 8-point layout and 4-point detail spacing.
- Factions are hostile when they differ. Strength is `2 + age/10`;
  starting hp is 6. A fight is one clash between 4-adjacent hostiles
  each tick; both deal their current strength at once.

Repo: `/workspace/hamlet`. Local commits only; do not push.
