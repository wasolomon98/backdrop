# hamlet

Working name for a small Dwarf Fortress-style "true sim" roguelike. The
final name is Solomon's. GREY GOO owns the project at his request
(2026-11-15). A first cut only: one village, a few live scenes, no world
history, no graphics.

The same `--seed` and the same inputs produce byte-identical output.

## Build and test

    make
    make test

The binary is `bin/hamlet`. Nothing is installed.

## Usage

    hamlet [--seed N] [--ticks N] [-h | --help]

`--seed` defaults to 1. `--ticks N` runs N fixed ticks before reading
commands. Commands come on stdin, one per line, to EOF:

- `possess <id>` — take over an existing living character
- `create` — make a new character in the current scene and possess it
- `n` `s` `e` `w` — move the possessed character one tile (one tick)
- `tick` / `tick N` — advance N ticks (default 1) with no player move
- `look` — print the current state now
- `quit` — stop reading commands

Blank lines are ignored. After commands (and after `--ticks` alone) the
program prints one state dump and exits 0. Complaints go to stderr and
exit 1.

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
    1 0 20 4 5 3 3 0 0
    log
    2 fight 1 2

`chars` columns are: id, faction, age, str, hp, x, y, scene-x, scene-y.
The map is the `view` scene: `#` wall, `.` floor, `@` the possessed
character, `A`/`B`/… other living characters by faction. `live` lists
every loaded scene, sorted by x then y.

Log lines (one event each):

- `spawn ID faction x y`
- `create ID`
- `fight IDA IDB`
- `die ID`
- `grow ID`
- `evict sx sy`

## Defaults (first cut)

- 11×11 rooms with a wall border and a door at the midpoint of each edge.
- Scene (0,0) is the village: two characters of hostile factions start at
  (2,3) and (4,3) and walk toward each other. Newcomers may spawn in the
  village only, never on the door corridors.
- Other scenes start empty and do not spawn. NPCs cannot walk between
  scenes, and they cannot step onto the door corridors.
- Factions are hostile when they differ. Strength is `2 + age/10`;
  starting hp is 5. A fight is one clash between 4-adjacent hostiles
  each tick; both deal their current strength at once.
- At most three scenes are live. Entering a fourth evicts the least
  recently visited (tie: lower x, then lower y). An evicted scene is
  forgotten; walking back regenerates it from the seed and its
  coordinates.

Repo: `/workspace/hamlet`. Local commits only; do not push.
