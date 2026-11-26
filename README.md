# hamlet

Working name for a small Dwarf Fortress-style "true sim" roguelike. The
final name is Solomon's. GREY GOO owns the project at his request
(2026-11-15). A first cut only: one village, a few live scenes, no world
history. The batch program still dumps text; `--ppm` writes a Graphite
still of the starting village for the 94rd3n monitor (via vigil).

This is a batch program: it reads flags and a command script on stdin,
then prints a state dump on stdout (and also on `look`). It is not a
live terminal UI. There is no raw mode and no screen to restore. The
same `--seed` and the same inputs produce byte-identical output. A
live input source drives a world through the library's input queue
(see Input frames); `--replay` runs a recorded session of it.

Beside that world there is now a second one, the plate: the first
request of Edition 1 of the Core Rulebook. It is a form of the command
of its own and changes nothing above (see The plate). A tool of its
own, `hamlet-view`, draws the plate in the round through sigl (see
The plate in the round).

## Build and test

    make
    make test

The binaries are `bin/hamlet` and `bin/hamlet-batch`, the batch
runner (see Batch runner). `make view` builds a third,
`bin/hamlet-view`, where sigl is built beside this repository or
where `SIGL` says (see The plate in the round); `make` and
`make test` do not need it.

To look at the plate locally:

    make -C ../sigl libsigl.a && make view     # or: make view SIGL=DIR
    bin/hamlet-view --seed 1 --ticks 0 --tile 16 -s 640x360 -o ppm:plate.ppm
    bin/hamlet-view --seed 1 --days 3 --every 192 --delay 240 --loop --tile 8 -s 640x360 -o gif:plate.gif
    bin/hamlet-view --seed 1 --ticks 16 --every 1 --frames-per-tick 4 --delay 240 --tile 16 -s 640x360 -o gif:glide.gif

`ppm:PATH` is the last frame; `gif:PATH` is the run. A live window uses
spellbook's `frame` and `-o shm:...` (see The plate in the round).

Nothing is installed. The sheet writes
scratch files under `out/` (gitignored). `make batch` plays the first
200 seeds and writes their numbers to `out/batch/`.

## Usage

    hamlet [--seed N] [--ticks N] [--replay] [--events]
    hamlet [--seed N] [--time SEC] [--ppm PATH]
    hamlet [--seed N] (--from SEC --to SEC --every SEC | --at SEC[,SEC...])
           [--frames-out DIR] [--sheet PATH] [--drift X,Y | --drift vigil]
           [--dim F] [--max-frames N]
    hamlet [--seed N] --cycle-stats
    hamlet --plate [--seed N] (--ticks N | --days N) [--map W,H]
           [--events] [--hash] [--edition NAME] [--watch [--speed N]]
    hamlet -h | --help

The command has five forms and they do not mix: a batch run, one
display frame, a dump of display frames (see Frame dump), cycle
statistics, and the plate (see The plate). A flag of one form beside
a flag of another is refused, and nothing is run. `--help` prints
these lines and says the same.

`--seed` defaults to 1. `--ticks N` runs N fixed ticks before reading
commands, with N at most 10,000,000. `--replay` reads stdin as a
replay log of input frames, not as commands (see Input frames).
`--events` prints the log's records after the final dump (see Event
records). `--time SEC` and `--ppm PATH` are the display path (see
below); neither can be combined with `--ticks`, and neither `--events`
nor `--replay` can be combined with them or with `--cycle-stats`.
Without `--replay`, commands come on stdin, one per line, to EOF:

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
- `eat ID`
- `sleep ID`
- `flee ID`

A line longer than 95 characters would be cut and end in `...`; no
line comes near that: each is made from the numbers of its event, and
the widest is 53 characters.

## Event records

Every log line has a record beside it, filled in when the event
happens and never changed: `hamlet_log_event` in `hamlet_world.h`.
The log line is one of its fields, so readers take what they need
from the record and do not parse text.

- `tick`: the world tick when it was logged. An event of a tick
  carries that tick's number; one a command makes between ticks
  (`create`, and the `evict` a step can cause) carries the number of
  the tick already completed.
- `seq`: how many events were logged before it. The first is 0.
- `verb`: `HAMLET_VERB_SPAWN`, `_CREATE`, `_FIGHT`, `_DIE`, `_GROW`,
  `_EVICT`, `_EAT`, `_SLEEP`, `_FLEE`, numbered 0 to 8. The numbers are
  append-only. `hamlet_log_verb_name` gives the word of the log line.
- `subj`, `obj`: actor ids, or 0 for none. Only a fight has an object,
  and its subject is the lower id. An evict has no subject.
- `subj_faction`, `obj_faction`: the faction at the time, or -1.
- `subj_kind`, `obj_kind`: the kind id at the time, or -1.
- `sx`, `sy`: the subject's scene, or the scene evicted. Always set:
  -1 is a real scene coordinate.
- `x`, `y`: the subject's tile when the event was logged, or -1 -1
  for an evict. Within a tick an actor grows, then takes at most one
  step, then fights: a grow is where it began the tick, and every
  other event is where it stood after its step. Only the subject's
  tile is recorded; a fight's object stands on a tile beside it.
- `raw`: the log line, the same text as `hamlet_log_entry` returns.

`hamlet_log_len` is the number of events in the ring,
`hamlet_log_event_at(w, i, &ev)` copies entry `i` (0 is the oldest
still held), and `hamlet_log_seq_first` is the seq of entry 0, so that
first plus length is the number of events so far. A reader that wants
every event once keeps the seq it expects next, starting at 0:

    first = hamlet_log_seq_first(w);  len = hamlet_log_len(w);
    if (first + len < next)  next = 0;       /* the world began again */
    if (first > next)        next = first;   /* first - next were dropped */
    /* read entries next - first .. len - 1 */
    next = first + len;

`tick` and `seq` count from the last `hamlet_world_init`, and what the
old world logged after the reader's last look is gone with it. The
first test above sees a new world only until it has logged as many
events as the reader had taken, so a reader that knows of one sets
next = 0 itself.

The display (`hamlet_view`) starts a new world at every cycle, inside
the call that runs the old cycle's last tick, and again from its first
cycle when it is sought backwards. A reader that follows a view (the
world is `v->w`, the cycle number `v->cycle`) sets next = 0 when the
cycle number changes and after any backward seek. It can never see the
events of a cycle's last tick, and it loses nothing else only if it
looks after every tick. A program that needs whole cycles drives the
world itself, as the view does: `hamlet_world_init` with
`hamlet_cycle_seed(base, cycle)`, then `hamlet_world_space_village`,
then `hamlet_world_tick` until the world's tick is 600 or
`hamlet_village_alive` is 0, checked after each tick.

The log is not a census: the two founders have no `spawn` line, actors
lost with an evicted scene have no `die` line, and a step that is only
a step is not logged.

`--events` prints the ring after the final dump: a header line of
column names, then one line per event, oldest first, with one tab
between columns.

    seq	tick	verb	subj	obj	subj_faction	obj_faction	subj_kind	obj_kind	sx	sy	x	y
    0	0	create	3	0	0	-1	folk	-	0	0	5	5

It is the dump's log again, field by field: at most the newest 256
events, and the first row's `seq` is the number dropped. It is not a
record of a whole run; a program that needs every event links the
library and reads after each tick. Verbs and kinds print by name. A
kind is `-` where the record has none and `-?` if the tables do not
have its id; no kind's name begins with `-`, so neither can be taken
for a name. A control byte, DEL or backslash in a kind's name prints
as a backslash and three octal digits, and every other byte as it is.
The table is printed once, after the last dump, whatever the exit
code: also after a refused command, after `quit`, and for a world
that stopped.

## Input frames

A live input source (a keyboard bridge) or a replay log drives a world
a frame at a time, through the `hamlet_input` calls in
`hamlet_world.h`. The stdin commands above do not go through them, and
the library reads no device and no file.

- `hamlet_input(w, cmd)` queues one command for the next frame. Each
  world has its own queue of 32 (`HAMLET_INPUT_QMAX`). The spaces and
  tabs around the command are dropped. It returns 0, or -1 with
  nothing queued: for a text a frame's text could not carry (empty,
  `.`, over 255 bytes, or holding `;` or a byte outside 0x20..0x7e),
  or because 32 are waiting already. Only that last case counts in
  `hamlet_input_dropped(w)`. What the command says is not looked at
  until its frame.
- `hamlet_input_tick(w)` is the frame step. It applies the waiting
  commands in order, as the batch CLI would, empties the queue, and
  then runs one tick if the clock did not move during the frame. So
  an idle frame is one tick, a move is one tick, `tick 5` is five,
  two moves are two, and a frame of nothing but refused commands is
  one: the clock never freezes. It returns the ticks the frame
  advanced. That is 0 only for a stopped world, whose waiting
  commands are dropped unread. `hamlet_world_tick` never applies the
  queue.
- Three things the batch CLI allows are refused in a frame: `look`,
  `quit`, and `tick N` with N over 600 (`HAMLET_FRAME_TICKS_MAX`). A
  refused command complains on stderr and is skipped, and the rest of
  its frame still runs. `hamlet_input_refused(w)` is how many commands
  the last frame refused.
- `hamlet_input_last_frame(w)` is the text of the last frame: the
  commands it was handed, joined by `;`, or `.` for a frame with none.
  A command the frame refused is in it, and so is one a stopped world
  left unread; one a full queue turned away never was in a frame. It
  is at most 8,191 bytes. One such line per frame is a replay log; the
  caller writes it.
- `hamlet_input_replay_frame(w, line)` runs one frame from such a
  line. A blank line or `.` is an idle frame. A line that is not a
  frame queues nothing, runs no frame and returns -1: one over 8,191
  bytes, one with more than 32 commands, one with a command the queue
  would turn away (an empty one too, as in `n;;e`), or any line while
  commands are already waiting.

The replay law: drive a world from `hamlet_world_init` by frames
alone, and a second world from the same seed, handed each frame's text
in order, is the same world, byte for byte. The one thing a replay
does not give back is the count of dropped commands, since it is
handed only what was queued. A tick or a command given to the first
world outside a frame is in no text, and the law does not cover it.

`--replay` reads stdin as a replay log, one frame a line, then prints
the dump as after a command script:

    printf 'create\n.\nn;n\ntick 5\n' | bin/hamlet --seed 1 --replay

`--ticks N` runs first, and `--events` prints its table after the
dump. A frame's refused commands are named on stderr and the exit is
1, as for a refused command on stdin. A line that is not a frame is
refused with its number and its text, as
`hamlet: bad frame at line 3: n;;e`, and ends the replay there: the
frames after it were recorded on a world this one no longer is. The
dump of the frames before it is still printed, and the exit is 1. In
that text a control byte or a backslash prints as a backslash and
three octal digits. A line that holds a NUL byte is refused the same
way, as `hamlet: NUL byte at line N`. A line over 8,191 bytes ends the
run with `line too long` and no dump, as an over-long command line
does. A CR before the newline is stripped. A last line with no
newline is a frame, and so is a blank line, which is an idle one.

All of this is for a world that is driven directly. The display
(`hamlet_view`) runs its world from the display clock with
`hamlet_world_tick`, and begins a new world at every cycle: a command
queued on a view's world is never applied, and is gone at the next
cycle. A frame step for the monitor's world belongs to the request
that adds look mode.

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
  coordinates: its terrain is the same, tile for tile (see Rolls).
- Other scenes start empty and do not spawn. NPCs cannot walk between
  scenes, and they cannot step onto the door corridors, so a creature
  lives and dies in the quarter of the village it was born in.

## Rolls

Everything the world leaves to chance is one call,
`hamlet_roll(seed, tick, who, why, n)` (`hamlet_roll.h`): a whole
number from 0 to n - 1 that depends on those five numbers and on
nothing else. There is no generator and no state: a draw cannot move
another draw, there is nothing of the dice to save, and any draw can
be worked out again afterwards, on any machine. `hamlet_world.c`
needs `hamlet_roll.c` wherever it is linked: a host that vendors the
world, as vigil does, takes `hamlet_roll.c` and `hamlet_roll.h` too.

A draw's name is the first four numbers. `seed` is the world's seed.
`tick` is the tick being played, or 0 for terrain, which may not
depend on when a scene is first walked into. `who` is whose draw it
is, and `why` what it decides:

| why | number | who | tick | n | the rule |
| --- | --- | --- | --- | --- | --- |
| `HAMLET_WHY_TERRAIN_WALL` | 1 | the tile's key | 0 | 7 | a tile off the edge and the door cross is a wall on 0 |
| `HAMLET_WHY_TERRAIN_BRUSH` | 2 | the tile's key | 0 | 5 | a floor tile off the cross grows brush on 0 |
| `HAMLET_WHY_WANDER_DIR` | 3 | the creature's id | the tick | 4 | a wanderer's step: 0 north, 1 south, 2 east, 3 west |
| `HAMLET_WHY_SPAWN_GATE` | 4 | the village's key | the tick | `spawn_mod` | the village may spawn on 0 |
| `HAMLET_WHY_SPAWN_PICK` | 5 | the village's key | the tick | the free tiles | which of them, counted in row order |
| `HAMLET_WHY_SPAWN_FACTION` | 6 | the village's key | the tick | 2 | the newborn's faction |

When each is drawn is the rules' business, as it always was:

- The two founders' tiles of the village, (2,3) and (4,3), are floor
  whatever their rolls say.
- A creature whose mind chose to wander draws its step, unless an
  enemy stands beside it: then it steps away from the enemy and draws
  nothing (`last_act` says `wander` all the same).
- The village's gate is drawn on every tick, before anything else is
  asked. The pick and the faction are drawn only if the gate opened,
  the village is under its cap and a tile is free. A tile is free if
  it can be walked on (floor or brush), is off the door cross and has
  no living creature on it, as the board stands after that tick's
  moves and fights.

The numbers only grow: a why is never given another purpose, or every
world would change. `HAMLET_WHY_TEST` (255) is for tests. In unsigned
32-bit arithmetic the key of scene (sx, sy) is `((sx & 0x7ff) << 21) |
((sy & 0x7ff) << 10)`, and the key of its tile at x, y is that with
`1 + y * 11 + x` in the low 10 bits (11 is the plate's width). Keys
are distinct for scenes from -1024 to 1023 each way and up to 1,023
tiles a scene, and wrap beyond: a scene 2,048 scenes away has the
same terrain.

`n` is not part of the name. It scales the same draw: the roll is the
whole part of a fraction of n, and the fraction is the name's alone.
A run under another `spawn_mod` therefore has the terrain it had, and
every draw of the same name falls where it fell (who is there to draw
it may differ, since other creatures are born). The gate itself
nests: a tick on which it opens under one `spawn_mod` is a tick on
which it opens under every smaller one. The header says how the number is worked out
(SplitMix64's finaliser over the four words, then a multiply and a
shift) in enough words to write it again; the sheet does, in Python.

So "why did a creature appear there?" has an answer that can be
checked. For seed 1 the village's gate first opens at tick 3
(`hamlet_roll(1, 3, 0, 4, 8)` is 0), the newborn is of faction 1
(`hamlet_roll(1, 3, 0, 6, 2)`), and its tile is the one
`hamlet_roll(1, 3, 0, 5, k)` counts to among the k tiles then free.

A world asks for its rolls in one place, and a roll with no outcomes
(n of 0), which no rule can ask for, stops the world with `a roll
with no outcomes`. The seeds of the display's cycles are still made
by `hamlet_cycle_seed`, which was a pure function already.

## Tuning

Seven of the rules' numbers can be changed for one run, so that an
experiment can try one rule at a time without a rebuild. They are the
fields of `hamlet_tuning` (`hamlet_world.h`):

| name | default | range | what it is |
| --- | --- | --- | --- |
| `hp_start` | 6 | 1 to 1000 | full health: what a creature starts with, heals up to, and counts as hurt below |
| `str_start` | 2 | 0 to 1000 | strength at age 0 |
| `grow_every` | 10 | 1 to 1000000 | ticks of age for one more strength |
| `spawn_mod` | 8 | 1 to 1000000 | the village spawns on one tick in this many, by its dice |
| `village_cap` | 16 | 0 to 64 | no spawn while this many live in the village |
| `agg_fight` | 50 | 0 to 101 | aggression from which a creature closes with an enemy and a pair trades blows; needs stop at 100, so 101 is never |
| `cycle_ticks` | 600 | 1 to 10000000 | a display cycle's length; read by the view and the batch runner, not by the world |

The defaults are the constants the rules used to read, and a world
with no tuning is the world it always was, byte for byte:
`hamlet_world_init(w, seed)` is `hamlet_world_init_tuned(w, seed,
NULL)`. A world keeps its own copy of what it was begun with, in
`w->tune`. A value out of range is refused: no world is made, and the
one handed in is left zeroed, as when the tables do not load.
`hamlet_view_tune` gives a view a tuning, which it carries into every
cycle; a view it refuses is left as it was. The tunables are also
reached by number and by name (`hamlet_tuning_name`, `_find`, `_get`,
`_set`, `_range`), in an order that only grows. That is how the batch
runner's `--set` finds them, and what a save will need to list the
ones that differ.

Two fields of an actor are written for a reader and read by no rule:
`last_act`, what its mind chose on its last turn (`flee`, `eat`,
`sleep`, `fight`, `wander`), and `last_block`, what refused the first
step it then tried (`wall`, `corridor`, `creature`, `edge`). The dump
does not print them.

## Batch runner

    hamlet-batch --seeds 1..1000 --cycles 8 -j 4 \
        --rows out/batch/rows.tsv --reports out/batch/reports.tsv

plays many seeds with no window and prints numbers: how cycles end,
how often the lead changes, what creatures do, and where minds
misbehave. It takes flags only and reads nothing from stdin.

- **Display mode** (the default) plays `--cycles K` cycles of each
  seed as the monitor does: the world of the cycle's seed with its
  founders spaced, ticked until the cycle's ticks are up or the
  village is empty. It runs its own loop over the library's pieces,
  so it sees every tick, the last one too, and every event, read
  through the log's accessors after each tick. **World mode**
  (`--mode world --ticks N`) plays one bare world a seed for N ticks,
  with no spacing and no reroll. Defaults: seeds 1..1000, 8 cycles,
  5000 ticks. `--seeds A` alone is the one seed A. A run is a million
  cycles at most.
- **`--rows PATH`** writes a tab-separated line for each cycle, after
  lines of settings that begin `# ` and one line of column names.
  Counts are whole numbers; rates and shares are worked out only in
  the summary. `outcome` is `both`, `f0`, `f1` or `none` by which
  factions have someone alive at the end (`error` if the world
  stopped). `first_zero_tick` is the first tick at which either
  faction had nobody, and `gone_tick` the tick from which the faction
  absent at the end stayed absent; each is `-` if there was none.
  With both absent, `gone_tick` is the earlier of the two.
  `lead_changes` counts the times the faction with more living
  members changed; a tie is nobody's lead. `n_<verb>` counts events,
  for every verb of the log; `verbs_seen` is how many verbs have a
  count, and `lost` counts events the log's ring let go before they
  were read (0 unless a tick logs more than 256). `creatures` is how
  many creatures lived in the village during the cycle.
  `creature_ticks`, `f0_ticks` and `f1_ticks` are living-member-ticks,
  the denominators of a share: one for each living creature after
  each tick.
- **The summary** on stdout has one `name value` line for each
  metric, tab-separated, after the run's settings: outcome counts and
  shares, percentiles of the two elimination ticks (by the rule
  `sorted[n * p / 100]`), lead changes, the larger faction's share of
  a cycle's living-member-ticks (`dominance`), events for each verb
  and per 1,000 ticks, and the detectors' totals. Shares, means and
  rates have three decimals, rounded to nearest with halves up. A
  share is of all the cycles (`first_zero_before_100_share` too), and
  a percentile is over the cycles that have the value
  (`stuck_longest`: all of them). A metric that cannot be worked out
  prints `-`. Everything on stdout and in the
  files is worked out in whole numbers from the worlds alone, so two
  runs, and runs with any `-j`, give the same bytes. The time taken
  and the ticks a second are one line on stderr.
- **Two detectors** look at every living creature of the village
  before the first tick and after every tick. A creature is first
  seen where it stands then: for a founder that is tick 0, so one
  that never moves is stuck at tick K, and its tile at tick 0 is the
  first of its M positions. A creature is **stuck** when for
  `--stuck K` ticks (100; 1 or more) it has not changed tile and has
  not eaten, slept, fled, fought or been fought; growing, spawning
  and being created do not count as its doing. It is reported once
  for each such wait, at the tick the wait reaches K. A creature that
  sleeps in place is not stuck. An **oscillation** is `--osc M`
  positions (8; 4 to 64), one a tick, that step between two tiles
  turn and turn about; it is reported once an episode.
  `--reports PATH` writes a line for each: seed, cycle, tick,
  detector, id, kind, x, y, the creature's last choice and what
  blocked it. In the rows, `stuck` and `osc` count the reports;
  `stuck_longest` is the longest wait of any creature in the cycle,
  whether or not it reached K; `stuck_ticks` is the creature-ticks
  spent in waits that reached K, the first K of each included; and
  `stuck_act_<choice>` and `stuck_by_<block>` sort the stuck by their
  last choice and by what was in the way. The player's creature, if
  there is one, counts in the populations and is followed by neither
  detector.
- **`--set NAME=VALUE`** changes one tunable (see Tuning) for the
  run, and may be given more than once. The run says what was set, on
  stdout and in the rows file. A value that is the default is no
  setting. `cycle_ticks` is for display mode only.
- **`-j N`** uses up to N processes, never more than there are
  seeds. What is printed does not depend on N. If a worker dies the
  run fails by name and writes nothing.
- **`--compare A.tsv B.tsv`** prints each metric of the summary for
  two rows files, and the second less the first. Columns are found by
  name, so files from different builds compare; a metric a file lacks
  prints `-`. A file must have its rows in seed and cycle order, as
  they are written.

A refusal is named on stderr and the exit is 1: an unknown flag or
name, a value out of range, one file named for both `--rows` and
`--reports`, a file or a stdout that cannot be written, a file that
is not rows. An unknown flag or an operand prints the usage lines as
well. The exit is also 1 if a world stopped; its cycle's outcome is
`error` and the rest is printed as usual.

The numbers are of factions 0 and 1 and of the village, which is all
there is to count until the tables name more.

`--mode plate` is the plate's runner, with flags and rows of its own
(see The plate). It shares `--seeds`, `-j`, `--rows`, `--stuck` and
`--osc` with the modes above and takes none of their other flags.

## Frame dump

    hamlet --seed 1 --from 0 --to 30 --every 0.25 \
        --frames-out out/dump --sheet out/dump/sheet.ppm

writes the frames the display shows at each of those times, so that a
change to the display can be looked at without the monitor. Seeds work
as on the display path: `--seed N` pins the base seed, and without it
`hamlet.seed` is read at each cycle start.

- **Times** are display seconds, written as decimals with at most
  three places (no sign, no exponent), from 0 to 2,500,000. `--to` is
  inclusive, so 0 to 30 every 0.25 is 121 frames. `--at 0,25,60,150`
  names the times one by one, each later than the one before. The
  times are kept as whole milliseconds, and the frame at t is the
  frame of display tick t x 4, rounded down: the tick `--time` draws
  for the same decimal. One tick is 0.25 s, so a finer step writes
  some frames more than once. Reaching a time means running the
  display up to it, which for the latest time takes over a minute.
- **The index** is always written: a header line and one line per
  frame, with one tab between columns: `n t_sec cycle seed tick
  state_hash frame_sha256 drift dim tile`. `n` counts from 0, `cycle`
  from 1; `seed` is that cycle's world seed and `tick` the world's own
  tick, which starts again at 0 with each cycle. `state_hash` is the
  sha256 of the state dump of the world the frame shows,
  `frame_sha256` that of the frame's bytes, `drift` and `dim` say how
  the frame was moved and darkened, and `tile` is its tile on the
  contact sheet, from 0, or `-`. The index goes to stdout, or with
  `--frames-out` to `DIR/index.tsv`. With neither `--frames-out` nor
  `--sheet` it is all there is.
- **`--frames-out DIR`** writes `DIR/frame-NNNNN.ppm`, numbered from
  0, beside the index. DIR is made if it is not there (the directory
  above it must be). A dump makes its files and replaces none: a DIR
  that already holds an `index.tsv` is refused, and a frame that is
  already there stops the dump. With no `--drift` and no `--dim` each
  frame is the file `--time T --ppm` writes, byte for byte. A row of
  the index is written out as soon as its frame is, so a dump can be
  watched, and one that was cut short names the frames that are there.
- **`--sheet PATH`** writes a contact sheet: up to 16 of the frames at
  a quarter of their size (480x270), four to a row, on `bg_alt` with
  8 px margins and gutters. It is 1960 px wide and 8 + 278 px for each
  row high. With more than 16 frames every Kth gets a tile, from the
  first, K the least that fits. A tile's pixel is the mean of a 4x4
  block of the frame, rounded to nearest. PATH is replaced if it is
  there, and may be in DIR.
- **`--drift X,Y`** moves the drawing by whole pixels, X to the right
  and Y down, each 64 at most either way. The compositor moves every
  scene on a circle of 8 px, one radian every 480 s, and **`--drift
  vigil`** works that offset out for each frame's time: at t = 25 it
  is 8,0. **`--dim F`**, with F over 0 and at most 1, multiplies each
  channel by F and rounds to nearest, as a preview of the monitor at
  night; the sheet's gutters are dimmed with its tiles. With neither,
  the frames are as hamlet draws them: before the compositor's drift
  and dim.
- No more than 2,400 frames (four full cycles, about 15 GB) are
  written unless `--max-frames N` says otherwise, up to 99,999.

A refusal is named on stderr and leaves nothing behind, neither a new
directory nor an emptied sheet: a time that is not such a decimal, a
step of nothing, a range that runs backwards, a list that does not
ascend, a drift or dim out of range, too many frames, a directory or
sheet that cannot be written, tables that do not load (a dump writes
nothing then, as `--ppm` writes no file). What it echoes from the
command line is escaped as in the event table. A dump that fails
once it is under way (a full disk, a frame that is already there)
leaves what it had written whole, the index included. The dump reads
no stdin. If the world stopped on an error the frames are the title
alone, as on the monitor; they are dumped like any others, and the
exit is 1 with `world stopped: <reason>`.

The loop is `hamlet_dump_run` in `hamlet_dump.c`, which takes a view
that is already open, so another tool can dump a view it has prepared
itself; `hamlet_dump.h` is its contract. `hamlet_dump.c` and
`hamlet_sha256.c` are not among the files vigil links. The dump needs
libm, and POSIX beyond what the view uses; the hash is plain C99.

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

`hamlet_world.c`, `hamlet_roll.c`, `hamlet_view.c` and `hamlet_defs.c`
are the files a host such as vigil links, and nothing in them ends
the process. If the world stops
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
tick; the event log sits in the bottom band, worded for reading from
the event records (`@1 fights @3`, `@2 grows`, `@14 arrives`). Each
actor has the glyph of the kind recorded with the event, so a line
reads the same after the actor is gone and its slot is someone
else's. Those labels stay outside the Super+Enter write-panel box at
(480, 280) 960x520. The frame never shows a host name, IP, user name,
or path. The 25 s still is pinned by sha256 in
`test/gold/seed1-time25.ppm.sha256`.

The still is Graphite (`bg` `#FAFAFA`, crimson accent only on the title)
with 8-point layout and 4-point detail spacing.
- Factions are hostile when they differ. Strength is `2 + age/10`;
  starting hp is 6. A fight is one clash between 4-adjacent hostiles
  each tick; both deal their current strength at once.

Repo: `/workspace/hamlet`. Local commits only; do not push.

## The plate

    hamlet --plate --seed 1 --days 2 --hash --map 79,31
    hamlet --plate --seed 1 --ticks 600 --events
    hamlet --plate --seed 1 --days 3 --watch --speed 40
    hamlet-batch --mode plate --seeds 1..100 --days 2 -j 4 --ledger

A second world beside the old one: request E1-01, the first turn of
Edition 1's loop (Core Rulebook, GAME-43). On a plate made from a seed
a founding party fells trees, picks bushes and carries what it takes
to a stockpile. Every act takes time on one clock, the books of matter
balance at every tick, and the same seed gives the same run. The old
world, the monitor and both old golds are as they were: nothing above
this section changed but the usage lines. The request and the book
are in `~/code/hamlet-mythos/out/`; where the two and this text
disagree, the book governs, then the request.

**The world.** A tile is a cube of a metre: three whole numbers, x
east, y north, z up. The ground is athanor's box of chunks
(`vendor/athanor/`, unchanged, at a commit `SOURCE.md` there names): a
tile is four of its cells on a side, and every tile is 64 cells of one
kind. Hamlet's own generator fills a chunk a tile at a time from the
land rule, a height for each column that is a function of the seed and
the place alone (`hamlet_ground.c`). The first edition's box is 128 by
128 tiles and 32 deep. A chunk is made when somebody looks at it, and
a chunk that only a look made is not state.

**The tables.** `defs/world.txt`, `time.txt`, `forms.txt`, `nodes.txt`,
`verbs.txt` and `editions.txt`, each with a `.fields` schema beside it,
and new fields of `materials.txt` and `kinds.txt`. They are baked in
and replaced by `$HAMLET_DEFS` as the old seven are, and are asked for
only when a plate is made, so an older folder still serves the old
world. No rule of the plate names a record: a kind, a form or a
material is known by its fields. `hamlet_tables.h` is the loader, and
it gives the tables as one text with a sha256 by which a state names
the tables it was made under.

**The clock.** A tick is 250 ms of bodies' time; a day of the calendar
is 1,440 s of it, so 5,760 ticks; a year is twelve months of thirty
days. Tick 0 is midnight on 1-01-01. A tick runs in one order: the
wheel hands over what is filed under it; every creature that is due
with nothing in hand chooses, each from the plate as the tick began;
then creatures act in order of id, one that chose first taking up what
it chose if it is still there; then, on the first tick of a day, nodes
sprout, bear and grow in order of address; then the events are
written. A step of n ticks that begins in tick t ends in tick
t + n - 1 and its events carry that tick. Work is counted in
thousandths of a tick of plain labour and is banked at strokes, so an
act broken off keeps what its last stroke banked and no more.

**Bodies and things.** A creature's place is a point in whole
millimetres, and the tile that holds the point is the tile it is in. A
walk is a route of tiles, a step to a side 1,000 mm and a diagonal one
1,414, covered at the kind's speed; a diagonal step needs both tiles
it passes between. A tile has 1,000,000 ml of room: what lies there
takes its volume, a rooted node its form's box, a body its kind's
room. Nothing enters or is put where the sum would pass that, and a
body waits at a tile's edge for as long as an idle one waits before
it gives its job up. Things alike in one tile are one stack. Mass is
density times volume, and a creature lifts as many of a stack as its
load allows.

**Jobs.** A free creature hauls before it takes: the nearest stack
lying outside the stockpile, then the nearest node with a piece left,
while the stockpile has room nobody has reserved. Taking a job
reserves its target and, for a haul, the room it will fill; of two
that choose one target in a tick the lower id has it. A step that
cannot be done drops the job and frees what it reserved; what is left
in hand is carried to the stockpile, or put down. With nothing to do a
creature waits four seconds and looks again. This is the plainest form
of GAME-44 and stands in for chapters the book has not written.

**Growth.** The seed names the sites of each kind of node; a plate
begins with a full-grown node on every open site, and a node nobody
has touched is not in the state. A node that is worked to nothing is
gone, unless its kind bears, and its site comes up again after a wait
the seed sets; what came up grows a piece at a time. Growing and
bearing are the only ways matter enters the plate, and each is an
event that declares its volume.

**What the command prints.** The dump: `plate`, the seed, the edition,
the tick and its date, the founding spot and the stockpile, a line for
each creature (`id kind x y z job act` and what it holds), the things
by form in the stockpile, lying outside it and in hands, and the nodes
spent and come up. With `--hash`, a line `hash` and the state's sha256.
With `--map W,H`, a line `map W H` and the surface about the founding
spot, north at the top, a glyph to a tile: of a creature, a lying
thing, a node, an empty stockpile tile (`_`) and the ground, the first
there is. With `--events`, the table of every event of the run, a
header and a tab-separated line each: `seq tick time verb who job node
thing form material count ml owner x y z`. The verbs are `job`,
`take`, `lift`, `put`, `spent`, `sprout`, `grow`, `bear`, `idle` and
`drop`. `--watch` draws the map in place as the plate runs, at
`--speed N` times the pace of bodies; it reads the wall clock and the
plate does not. The form reads no stdin.

**The state.** `hamlet_plate_write` puts the whole state out as text
in a fixed order, a record to a line with every table's record by
name: the tables' sha256, the seed, the tick, the next ids, each
creature with its job, its act and its route, each thing, each node
that is not as its seed made it, and the room reserved in the
stockpile. No chunk is in it. `hamlet_plate_hash` is its sha256.
Loading it back is a later request.

**The runner.** `hamlet-batch --mode plate [--seeds A..B] [--days N]
[-j N] [--rows PATH] [--ledger] [--stuck K] [--osc M] [--edition
NAME]` plays the plate of each seed for N days (seeds 1..100, 2 days)
and prints a summary; `--rows` writes a line a seed with its final
state hash, the things stockpiled and elsewhere by form, the nodes
spent and come up, the events, the jobs dropped, creature-ticks and
those spent waiting, the route searches, and what athanor held at the
end. Three counts must be 0, and the exit is 1 if one is not:
`ledger_breaks`, the ticks after which the matter of the plate,
counted afresh, was not what the tick's events declared (counted with
`--ledger`, `-` without); `missed_jobs`, the choices to wait at which
a plainer search found a job the creature could take; and
`stuck_with_job`, the creatures a detector caught standing or
stepping between two tiles while it had a job or one was open. The
plainer search and the detectors are `tools/plate_check.h`, which the
sheet's harnesses share.

**The sheet.** `test/path.c` holds reach and routes to a plain search;
`test/ground.c` the ground in athanor's box; `test/plate.c` the laws
over whole runs of seeds; `test/plate_board.c` the laws on boards laid
by hand (`test/board.h`), the request's scenario among them. Three
golds pin the scenario's events, the map of seed 1 at tick 0 and the
state of seed 1 at the end of day 2. The head of the plate's block in
`test.sh` says how far the long runs are thinned, and how much further
under `make sanitize`.

**Not built.** Eating, sleeping and night; building; arrivals; loading
a save; anything beyond the box; the plate on the monitor. They are
the requests after this one.

## The plate in the round

    make -C ../sigl libsigl.a && make view    # or: make view SIGL=DIR
    bin/hamlet-view --seed 1 --ticks 0 --tile 8 -o ppm:plate.ppm
    bin/hamlet-view --seed 1 --days 3 --every 192 --delay 240 --loop -o gif:three-days.gif
    frame -w -c "$XDG_RUNTIME_DIR/sigl/hamlet" &
    bin/hamlet-view --seed 1 --days 3 --loop -o "shm:$XDG_RUNTIME_DIR/sigl/hamlet"

Request E1-01a. The plate is a grid of cubes a metre on a side, and
`hamlet-view` draws it as one: every column of ground with its top
and the two sides that show, in the materials it is made of down its
side; water at the sea's level; and on the ground what stands and
lies there, each a box or a drum of its own height. The picture is
painted by sigl (`~/code/sigl`, a sibling house library, not
vendored), and goes wherever sigl can reach. hamlet itself draws
nothing and links nothing of sigl's: this is a tool beside it, and
vigil links none of it.

**The view** is athanor's observer with a pose in three dimensions
(its `DESIGN-SCENE.md`, IV): orthographic, heading north-east and
looking down by thirty degrees, taken to whole pixels. A tile is
`--tile` pixels across on the canvas (8 to 128 in eights; 16) and
half that from front to back; a metre of height is five eighths of
it. `--at X,Y` puts a tile at the middle; the founding spot is there
otherwise. Nearer things cover farther ones because they are painted
later: columns from the north-east corner to the south-west one, each
from its ground up, and a body with the nearest tile it stands in.

**The drawing** (`tools/plate_draw.c`) is triangles on sigl's own
grid: every corner is worked in whole numbers from millimetres, no
fraction is kept and libm is not asked, and faces that share an edge
meet with no gap and no overlap (sigl's `docs/DESIGN-TRI.md`).
Terrain is painted by a per-sample integer rasterizer that follows
`sigl_tri_fx`'s fill rule: mixed tiles are a world-space Bayer mix
of their two largest materials; cavity AO and slope contours grade
the Lambert light (a fixed sun plus ambient); triplanar 8x8
ramp-shift patterns; and seeded decals sit on dry level ground.
Items, drums and boxes stay on solid `sigl_tri_fx`. Shadows fall
*onto* the surface: each is a polygon on the ground along the sun,
and a terrain sample inside it is lit 30 per cent lower on its own
material's ramp (floor 40), so grain, dither and contours stay
readable. The sea is a layer over its bed: the bed is painted first,
then the sea surface is written over it through a world-space Bayer
mask whose opacity runs from 10/64 at the shore to 48/64 at four
metres deep (a palettized frame has no partial alpha, so the blend is
a screen door and takes no palette entry). Every pixel is one of 222
exact colours (34 free), which is what sigl's gif target asks of a
frame. It reads the plate through its public header and changes
nothing; it looks into no chunk.

**The marks** (`defs/marks.txt`, with its `.fields`) are how each
sort of thing is drawn, as data: the ground by its material, a tile
of the stockpile, a node full and bare, a stack lying and in hand,
and a creature, each with a shape (scry's two kinds: `rect`, a box;
`disc`, a drum), a box in millimetres, a depth for a view from above
and a fill. A mark with a `least` grows with what it holds, by
volume: a stack by its share of a tile's room, a node by its share of
its full amount. No rule of the drawing names a record. The marks are
read only by what draws (`hamlet_marks_load`), so a folder without
them still makes a plate, and they are no part of the tables' text:
no state depends on how it is drawn. The look is the Screen chapter's
to settle; these are first values.

**Where the frames go**, with `-o` as sigl names a surface or a
target (`include/sigl.h`):

- `ppm:-`: every frame on stdout as P6 pictures back to back: one as
  the plate is made and one after every `--every` ticks (4). The
  default; refused if stdout is a terminal.
- `ppm:PATH`: the last frame, in a file.
- `shm:` or `shm:PATH`: sigl's shared canvas, which spellbook's
  `frame` presents on the Wayland display (and backdrop's extension
  under GNOME's windows). The picture is drawn at the canvas's own
  size, a frame at a time, at `--speed` times the pace of bodies (40;
  1 to 1000). It is written as backdrop writes it: drawn off to the
  side and copied in at once, and if `frame` puts a new canvas in the
  old one's place (a new size) the next frame follows it, so the two
  may start in either order. Ctrl-C finishes the frame in hand. This
  reads the wall clock for its pace; the plate does not.
- `gif:PATH`: every frame as a looping GIF at that pace, through
  sigl's gif target, or at `--delay N` milliseconds a frame when
  that flag is given. 240 ms is a calm watch (half of the 120 ms
  that `--every 192 --speed 400` had been producing).

`--loop` is a demo watch: when the stockpile is full and cannot grow,
and every creature has halted (idle, with nothing to do) for four
waits, the plate is closed and opened again from the same seed, and a
line is written on stderr. The tick itself is unchanged; a run
without `--loop` stays byte-identical to one from before this flag.
`--days` and `--ticks` still bound the whole run, including after a
reset.

`--frames-per-tick N` draws N poses through each stretch of `--every`
ticks (1 to 32; the default is 1). Bodies are already drawn at their
millimetre points (`mx`, `my`, `mz`), not snapped to a tile centre.
N > 1 interpolates from the last frame's point to the current one,
in integers only, and does not change the tick or the sim rules. The
glide rate is 1400 mm a second for folk: the kind's `speed`, equal to
the edition's `mm_per_tick * 1000 / tick_ms` (350 mm a tick at a 250
ms tick). Walk and default movement animations will sync to this rate
(`hamlet_tab_glide_mm_s`, `hamlet_plate_glide_mm_s`) once we move past
pawn marks. A smooth watch of a walk is `--every 1 --frames-per-tick 4
--delay 240`. Omitting the flag, or passing `--frames-per-tick 1`,
keeps existing view golds byte-identical.

`--from N` runs the plate from the seed as ever but draws frames only
from tick N on, then every `--every` ticks after it (`--from 0`, the
default, is the whole run). It is for watching one thing without the
wait before it; N past the last tick is refused.

**A tree going over.** Felling is still one tick: the cut lays the
trunk and the stump and spends the node. What the plate adds is a
record of the cut (`hamlet_pfall`: the tick, the tree, the heading,
the first lean, the stump's height, the tile and form of the trunk,
and how many pieces), the newest 32 in `fall[]` with `nfall` counting
all. It is no state: it is not written, not hashed, and nothing reads
it back, so every state hash and event is as before. The view reads
it and draws the time between the cut and the trunk lying, with the
tree's own green bar: it tips about the cut's edge on the side it
falls toward (the heading the fell already rolls), turning as a
hinged rod does, theta'' = k sin theta with k = 3 g / 2L, until its
tip meets the ground at pi / 2 + asin(stump / length); lies there a
second; and is then the trunk. The stump is drawn from the cut. A
cut leans from upright to its first lean (0.1 to 0.225 rad, from the
tree's seeded lean) over the stretch of `--every` ticks before it,
when a glide is on, and the trunk is left out of the picture until
the bar is gone. A 5.6 m bar from 0.1 rad takes 2190 ms, nearly nine
ticks. Under `--frames-per-tick N` every frame is the moment its
number says, so the fall is as smooth as the walk is; the watch is
`--from 1754 --every 1 --frames-per-tick 8 --delay 120 --tile 48
--at -5,2` for seed 1's first fell (tick 1757).

The stepper is `hamlet_hinge_fall_*` in `hamlet_hinge.c`: integer
only (theta and omega in Q30, a fixed 5 ms step, a 129-point sine
table, no libm), and the law is athanor's hinged rod, which GREY GOO
owns: athanor is not called, vendored or touched, and the
placeholder landing `hamlet_hinge_land` is unchanged. The picture is
not the sim: a trunk lies in the plate from the cut, and a body can
be sent at it (reserved as soon as two ticks after) before the bar is
down. None is chopped until at least 48 ticks after, against a
fall of nine and the second it lies (twelve ticks in all), in any cut
of seed 1's first six days (`test/plate_fall.c`).

`-s WxH` is the picture where the surface has no size of its own
(1280x720). The flags are refused by name; the form reads no stdin.

**The sheet.** `test/view.c` holds the drawing to figures worked by
hand and to boards laid by hand, pixel by pixel: where a point lands,
how a mark grows, each face's colour and light, what covers what, a
heap, a thing in hand, a body at a tile's edge. Drawing changes no
state hash and makes no chunk, a plate drawn twice is the same
pixels, and every pixel of a run is a palette colour. A canvas put
in the old one's place while the command runs gets its frames. Two
golds pin the whole plate of seed 1 and its founding spot after a
day. These
checks need sigl: where it is not built, at `../sigl` or where
`$SIGL` says, the sheet says `SKIP view-*` and counts none of them
(261 pass with them left out, 273 with them).

**Not built.** A timeline of scry records: the plate written out as
`DEF`, `PLACE` and `MOVE` for scry to compose. A first cut wrote the
plate flat, from above, and was set aside for that; the records that
fit this picture are boxes with their own heights, or a `TILE` once
scry freezes one. Text on the picture (sigl has no text call). The
observer as a seat with a camera to move.
